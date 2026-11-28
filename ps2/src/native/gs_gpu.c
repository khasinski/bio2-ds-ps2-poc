/*
 *  PS2 port: PS1 GPU on the GS (hardware rendering).
 *
 *  GS local memory map (8 KB pages):
 *    0-127    PS1 VRAM, 1024 x 512 PSMCT16 (FBW 16). Drawing, CLUTs, 15-bit textures and the
 *             display all live here, exactly where the PS1 has them.
 *    128-287  24-bit display buffer, 640 x 512 PSMCT32 (movies, and the soft-renderer fallback).
 *    288-511  texture cache: 28 slots of 8 pages, each a 256 x 256 PSMT4/PSMT8 copy of a PS1
 *             4/8-bit texture page.
 *
 *  GP0 words arrive from libgpu.c (DrawOTag) and become GIF packets (A+D), sent by DMA:
 *    - polygons / rectangles / lines -> GS TRIANGLE(STRIP) / SPRITE / LINE, vertex XY + draw offset
 *      in 12.4 with XYOFFSET 2048, SCISSOR = PS1 drawing area;
 *    - gouraud = IIP; textures: TFX MODULATE (0x80 = 1.0, as on the PS1) or DECAL for raw;
 *    - 15-bit pages are sampled straight from VRAM; 4/8-bit pages are converted to PSMT4/PSMT8
 *      in a cache slot (indices come from the EE copy of VRAM) and use the CLUT straight from
 *      VRAM (CSM2 + TEXCLUT), so CLUT changes cost nothing;
 *    - transparency: TEXA AEM=1, TA0=0x40, TA1=0x80, so texel 0x0000 has alpha 0 (discarded by
 *      the alpha test), STP=0 texels 0x40, STP=1 texels 0x80; semi-transparent textured
 *      primitives draw twice (opaque texels, then STP texels blended);
 *    - PS1 blend modes: ALPHA (Cs-Cd)*64+Cd, (Cs-0)*128+Cd, (Cd-Cs)*128+0, (Cs-0)*32+Cd, COLCLAMP;
 *    - mask bits: E6 set-mask = FBA, check-mask = DATE (destination alpha 0 passes);
 *    - texture window = CLAMP region-repeat (u = (u & MINU) | MAXU, the PS1 formula);
 *    - fill / VRAM copy / CPU upload = GS sprite / local->local / host->local transfers.
 *  The EE keeps its own copy of VRAM (psx_vram) up to date for every CPU-side write (uploads,
 *  fills, copies): it feeds the 4/8-bit texture conversion, StoreImage and 24-bit display.
 *  Not mirrored: what the GS draws (polygons) does not reach the EE copy, so a 4/8-bit texture
 *  page that the game renders into is sampled stale (15-bit pages and CLUTs are exact).
 *
 *  Display: the GS scans the PS1 display area out of VRAM directly (DISPFB = VRAM, DBX/DBY =
 *  display origin, magnified to the full screen). 24-bit areas are converted to the PSMCT32
 *  buffer and shown from there.
 */
#include <stdio.h>
#include <string.h>
#include <kernel.h>
#include <dma.h>
#include <graph.h>
#include <screenshot.h>
#include "ps2_bridge.h"

int psx_printf(const char *fmt, ...);

typedef unsigned long long u64;
typedef unsigned int u32;
typedef unsigned short u16;

/* ------------------------------------------------------------------ GS registers */
enum {
    R_PRIM = 0x00, R_RGBAQ = 0x01, R_UV = 0x03, R_XYZ2 = 0x05, R_TEX0 = 0x06, R_CLAMP = 0x08,
    R_TEX1 = 0x14, R_XYOFFSET = 0x18, R_PRMODECONT = 0x1a, R_TEXCLUT = 0x1c, R_TEXA = 0x3b,
    R_TEXFLUSH = 0x3f, R_SCISSOR = 0x40, R_ALPHA = 0x42, R_DTHE = 0x45, R_COLCLAMP = 0x46,
    R_TEST = 0x47, R_PABE = 0x49, R_FBA = 0x4a, R_FRAME = 0x4c, R_ZBUF = 0x4e,
    R_BITBLTBUF = 0x50, R_TRXPOS = 0x51, R_TRXREG = 0x52, R_TRXDIR = 0x53, R_FINISH = 0x61
};
#define PSM_CT32 0x00
#define PSM_CT16 0x02
#define PSM_T8 0x13
#define PSM_T4 0x14

#define P_TRI 3
#define P_STRIP 4
#define P_SPRITE 6
#define P_LINE 1
#define PRIM(type, iip, tme, abe) \
    ((u64)(type) | ((u64)(iip) << 3) | ((u64)(tme) << 4) | ((u64)(abe) << 6) | (1ull << 8))

#define VRAM_FBP 0
#define DISP24_FBP 128
#define TEXC_PAGE0 288
#define TEXC_SLOTS 28
#define TEXC_SLOT_PAGES 8

#define XYOFS 2048

/* ------------------------------------------------------------------ packet / DMA */
#define PKT_QW 16384
static u64 pkt[2][PKT_QW * 2] __attribute__((aligned(64)));
static int pkt_cur, pkt_pos, tag_pos = -1, tag_n, dma_busy;

/* waits for the GIF DMA; a stalled GIF (malformed packet) is reported instead of hanging */
static void dma_wait(void)
{
    if (dma_channel_wait(DMA_CHANNEL_GIF, 20000000) < 0) {
        static int reported;
        if (reported++ < 3)
            psx_printf("[gs] GIF DMA timeout (GS CSR %08x)\n", (unsigned int)*(volatile u64 *)0x12001000);
    }
}

static void close_tag(void)
{
    if (tag_pos >= 0) {
        pkt[pkt_cur][tag_pos * 2] = (u64)tag_n | (1ull << 15) | (1ull << 60);
        pkt[pkt_cur][tag_pos * 2 + 1] = 0xE; /* A+D */
        tag_pos = -1;
    }
}

void ps2_gs_flush(int wait)
{
    int qwc;
    close_tag();
    qwc = pkt_pos;
    if (qwc) {
        if (dma_busy)
            dma_wait();
        FlushCache(0);
        dma_channel_send_normal(DMA_CHANNEL_GIF, pkt[pkt_cur], qwc, 0, 0);
        dma_busy = 1;
        pkt_cur ^= 1;
        pkt_pos = 0;
    }
    if (wait && dma_busy) {
        dma_wait();
        dma_busy = 0;
    }
}

static void need(int qw)
{
    if (pkt_pos + qw + 2 >= PKT_QW)
        ps2_gs_flush(0);
}

static void ad(int reg, u64 data)
{
    if (tag_pos < 0) {
        need(2);
        tag_pos = pkt_pos++;
        tag_n = 0;
    }
    pkt[pkt_cur][pkt_pos * 2] = data;
    pkt[pkt_cur][pkt_pos * 2 + 1] = (u64)reg;
    pkt_pos++;
    if (++tag_n == 0x7FFF || pkt_pos + 4 >= PKT_QW) {
        close_tag();
        if (pkt_pos + 4 >= PKT_QW)
            ps2_gs_flush(0);
    }
}

/* host -> local image transfer; data is copied into the packet buffer */
static void upload(int dbp_blocks, int dbw, int dpsm, int x, int y, int w, int h, const void *data, int bytes)
{
    const unsigned char *src = data;
    int qw_total = (bytes + 15) / 16;
    ad(R_BITBLTBUF, ((u64)dbp_blocks << 32) | ((u64)dbw << 48) | ((u64)dpsm << 56));
    ad(R_TRXPOS, ((u64)x << 32) | ((u64)y << 48));
    ad(R_TRXREG, (u64)w | ((u64)h << 32));
    ad(R_TRXDIR, 0);
    close_tag();
    while (qw_total > 0) {
        int n = qw_total;
        if (n > PKT_QW - 8)
            n = PKT_QW - 8;
        need(n + 1);
        pkt[pkt_cur][pkt_pos * 2] = (u64)n | (1ull << 15) | (2ull << 58); /* IMAGE, end of packet */
        pkt[pkt_cur][pkt_pos * 2 + 1] = 0;
        pkt_pos++;
        {
            int b = n * 16;
            if (b > bytes)
                b = bytes;
            memcpy(&pkt[pkt_cur][pkt_pos * 2], src, b);
            if (b < n * 16)
                memset((unsigned char *)&pkt[pkt_cur][pkt_pos * 2] + b, 0, n * 16 - b);
            src += b;
            bytes -= b;
        }
        pkt_pos += n;
        qw_total -= n;
    }
}

/* ------------------------------------------------------------------ state */
static u16 *ee_vram; /* psx_vram, the EE copy */
#define EEV(x, y) ee_vram[(((y) & 511) << 10) | ((x) & 1023)]

static struct {
    int clip_x0, clip_y0, clip_x1, clip_y1;
    int ofs_x, ofs_y;
    int tp_x, tp_y, tp_mode, abr;
    u32 tw;                 /* raw E2 word */
    int set_mask, check_mask;
} st;

/* GS register shadows (avoid resending) */
static u64 sh_scissor = ~0ull, sh_test = ~0ull, sh_alpha = ~0ull, sh_fba = ~0ull, sh_tex0 = ~0ull,
           sh_clamp = ~0ull, sh_texclut = ~0ull;

static void set_reg(int reg, u64 v, u64 *shadow)
{
    if (*shadow != v) {
        *shadow = v;
        ad(reg, v);
    }
}

static void apply_scissor(void)
{
    set_reg(R_SCISSOR, (u64)st.clip_x0 | ((u64)st.clip_x1 << 16) | ((u64)st.clip_y0 << 32) | ((u64)st.clip_y1 << 48),
            &sh_scissor);
}

static const u64 blend_mode[4] = {
    /* A B C D, FIX */
    0 | (1 << 2) | (2 << 4) | (1 << 6) | (0x40ull << 32), /* 0: (Cs-Cd)*0.5 + Cd */
    0 | (2 << 2) | (2 << 4) | (1 << 6) | (0x80ull << 32), /* 1: Cs + Cd */
    1 | (0 << 2) | (2 << 4) | (2 << 6) | (0x80ull << 32), /* 2: Cd - Cs */
    0 | (2 << 2) | (2 << 4) | (1 << 6) | (0x20ull << 32), /* 3: Cs/4 + Cd */
};

/* TEST: ATE/ATST/AREF + DATE from the mask-check flag; Z always passes (ZTE=1, ZTST=ALWAYS) */
static void set_test(int ate, int atst, int aref)
{
    u64 v = (u64)ate | ((u64)atst << 1) | ((u64)aref << 4) | (1ull << 16) | (1ull << 17);
    if (st.check_mask)
        v |= 1ull << 14; /* DATE, DATM=0: pass where destination alpha (mask bit) is 0 */
    set_reg(R_TEST, v, &sh_test);
}

static void apply_common(int semi_mode)
{
    apply_scissor();
    set_reg(R_FBA, st.set_mask ? 1 : 0, &sh_fba);
    if (semi_mode >= 0)
        set_reg(R_ALPHA, blend_mode[semi_mode], &sh_alpha);
}

/* ------------------------------------------------------------------ texture cache */
typedef struct {
    int valid, mode, tp_x, tp_y;
    unsigned int used;
} TSLOT;
static TSLOT tslot[TEXC_SLOTS];
static unsigned int tick;
static unsigned char conv[256 * 256] __attribute__((aligned(64)));

static void tex_invalidate(int x, int y, int w, int h)
{
    int i;
    for (i = 0; i < TEXC_SLOTS; i++) {
        TSLOT *t = &tslot[i];
        int tw;
        if (!t->valid)
            continue;
        tw = t->mode == 0 ? 64 : 128;
        if (x < t->tp_x + tw && x + w > t->tp_x && y < t->tp_y + 256 && y + h > t->tp_y)
            t->valid = 0;
    }
}

static int tex_slot(int mode, int tp_x, int tp_y)
{
    int i, best = 0;
    unsigned int oldest = ~0u;
    tick++;
    for (i = 0; i < TEXC_SLOTS; i++) {
        TSLOT *t = &tslot[i];
        if (t->valid && t->mode == mode && t->tp_x == tp_x && t->tp_y == tp_y) {
            t->used = tick;
            return i;
        }
        if (!t->valid) {
            if (oldest) {
                best = i;
                oldest = 0;
            }
        } else if (t->used < oldest) {
            best = i;
            oldest = t->used;
        }
    }
    /* convert: copy the page's index rows out of the EE copy (4-bit: 64 halfwords per row,
     * 8-bit: 128), packed as PSMT4/PSMT8 rows; the nibble/byte order is the same on both */
    {
        int row, hw = mode == 0 ? 64 : 128;
        unsigned char *d = conv;
        for (row = 0; row < 256; row++) {
            const u16 *s = &EEV(tp_x, tp_y + row);
            if (tp_x + hw <= 1024) {
                memcpy(d, s, hw * 2);
            } else {
                int k;
                for (k = 0; k < hw; k++)
                    ((u16 *)d)[k] = EEV(tp_x + k, tp_y + row);
            }
            d += hw * 2;
        }
        upload((TEXC_PAGE0 + best * TEXC_SLOT_PAGES) * 32, 4, mode == 0 ? PSM_T4 : PSM_T8, 0, 0, 256, 256,
               conv, 256 * hw * 2);
        ad(R_TEXFLUSH, 0);
    }
    tslot[best].valid = 1;
    tslot[best].mode = mode;
    tslot[best].tp_x = tp_x;
    tslot[best].tp_y = tp_y;
    tslot[best].used = tick;
    return best;
}

/* Set by every write to PS1 VRAM on the GS (draws, uploads, copies, fills). The GS texture cache
 * is not coherent with frame-buffer writes, and 15-bit textures and CLUTs are read straight from
 * VRAM: TEXFLUSH before the next textured primitive, or it may sample stale texels. */
static int gs_tex_dirty = 1;

/* sets TEX0/CLAMP/TEXCLUT for the current texpage and the given CLUT; raw = DECAL */
static void use_texture(int clut_x, int clut_y, int raw)
{
    u64 tex0, clamp;
    if (gs_tex_dirty) {
        ad(R_TEXFLUSH, 0);
        gs_tex_dirty = 0;
    }
    u64 tfx = raw ? 1 : 0; /* 0 MODULATE, 1 DECAL */
    u32 tw = st.tw;
    if (st.tp_mode >= 2) {
        int page = (st.tp_y >> 6) * 16 + (st.tp_x >> 6);
        tex0 = (u64)(page * 32) | (16ull << 14) | ((u64)PSM_CT16 << 20) | (8ull << 26) | (8ull << 30) |
               (1ull << 34) | (tfx << 35);
    } else {
        int s = tex_slot(st.tp_mode, st.tp_x, st.tp_y);
        tex0 = (u64)((TEXC_PAGE0 + s * TEXC_SLOT_PAGES) * 32) | (4ull << 14) |
               ((u64)(st.tp_mode == 0 ? PSM_T4 : PSM_T8) << 20) | (8ull << 26) | (8ull << 30) | (1ull << 34) |
               (tfx << 35) | ((u64)(VRAM_FBP * 32) << 37) | ((u64)PSM_CT16 << 51) | (1ull << 55) /* CSM2 */ |
               (1ull << 61) /* CLD: load */;
        set_reg(R_TEXCLUT, 16ull | ((u64)(clut_x >> 4) << 6) | ((u64)clut_y << 12), &sh_texclut);
    }
    /* texture window: u' = (u & ~mask) | (offset & mask), mask/offset in 8-texel units */
    if (tw & 0xFFFFF) {
        u32 mx = (tw & 0x1F) * 8, my = ((tw >> 5) & 0x1F) * 8;
        u32 ox = ((tw >> 10) & 0x1F) * 8, oy = ((tw >> 15) & 0x1F) * 8;
        clamp = 3 | (3 << 2) | ((u64)(~mx & 0xFF) << 4) | ((u64)(ox & mx) << 14) | ((u64)(~my & 0xFF) << 24) |
                ((u64)(oy & my) << 34);
    } else {
        clamp = 0; /* REPEAT: wraps at 256 */
    }
    set_reg(R_CLAMP, clamp, &sh_clamp);
    if (st.tp_mode < 2)
        sh_tex0 = ~0ull; /* CSM2 CLUT must be (re)loaded with each TEX0 write */
    set_reg(R_TEX0, tex0, &sh_tex0);
}

/* ------------------------------------------------------------------ vertices */
typedef struct {
    int x, y;
    u32 rgb;
    int u, v;
} V;

static int sext11(u32 v) { v &= 0x7FF; return (v & 0x400) ? (int)v - 0x800 : (int)v; }

static void vtx(const V *v, int tex, int alpha)
{
    ad(R_RGBAQ, (u64)(v->rgb & 0xFFFFFF) | ((u64)alpha << 24) | (0x3F800000ull << 32));
    if (tex)
        ad(R_UV, (u64)(v->u << 4) | ((u64)(v->v << 4) << 16));
    ad(R_XYZ2, (u64)(((v->x + XYOFS) << 4) & 0xFFFF) | ((u64)(((v->y + XYOFS) << 4) & 0xFFFF) << 16));
}

static int tri_ok(const V *a, const V *b, const V *c)
{
    int minx = a->x, maxx = a->x, miny = a->y, maxy = a->y;
    if (b->x < minx) minx = b->x; if (b->x > maxx) maxx = b->x;
    if (c->x < minx) minx = c->x; if (c->x > maxx) maxx = c->x;
    if (b->y < miny) miny = b->y; if (b->y > maxy) maxy = b->y;
    if (c->y < miny) miny = c->y; if (c->y > maxy) maxy = c->y;
    return maxx - minx < 1024 && maxy - miny < 512;
}

/* draws the vertices with the given GS primitive in up to two passes (see header) */
static void emit(int type, const V *v, int n, int gour, int tex, int semi, int raw, int clut_x, int clut_y)
{
    int pass, i;
    int alpha = tex ? 0x80 : 0;
    apply_common(semi ? st.abr : -1);
    if (tex)
        use_texture(clut_x, clut_y, raw);
    for (pass = 0; pass < (tex && semi ? 2 : 1); pass++) {
        int abe = semi && (!tex || pass == 1);
        if (!tex)
            set_test(0, 1, 0);
        else if (!semi)
            set_test(1, 7, 0);            /* not 0: drop transparent texels */
        else if (pass == 0)
            set_test(1, 4, 0x40);         /* STP=0 texels, opaque */
        else
            set_test(1, 4, 0x80);         /* STP=1 texels, blended */
        ad(R_PRIM, PRIM(type, gour, tex, abe));
        for (i = 0; i < n; i++)
            vtx(&v[i], tex, alpha);
    }
}

/* ------------------------------------------------------------------ GP0 commands */
static void set_texpage(u32 tp)
{
    st.tp_x = (tp & 0xF) * 64;
    st.tp_y = ((tp >> 4) & 1) * 256;
    st.abr = (tp >> 5) & 3;
    st.tp_mode = (tp >> 7) & 3;
}

static int cmd_polygon(const u32 *w, int n)
{
    u32 cmd = w[0];
    int op = cmd >> 24;
    int gour = (op & 0x10) != 0, quad = (op & 8) != 0, tex = (op & 4) != 0, semi = (op & 2) != 0,
        raw = op & 1;
    int nv = quad ? 4 : 3, len = 1 + nv * (1 + tex) + (gour ? nv - 1 : 0);
    V v[4];
    int i, idx = 1, clut_x = 0, clut_y = 0;
    u32 rgb = cmd & 0xFFFFFF;
    gs_tex_dirty = 1;
    if (n < len)
        return n;
    for (i = 0; i < nv; i++) {
        u32 xy;
        if (i > 0 && gour)
            rgb = w[idx++] & 0xFFFFFF;
        xy = w[idx++];
        v[i].x = sext11(xy) + st.ofs_x;
        v[i].y = sext11(xy >> 16) + st.ofs_y;
        v[i].rgb = rgb;
        v[i].u = v[i].v = 0;
        if (tex) {
            u32 uv = w[idx++];
            v[i].u = uv & 0xFF;
            v[i].v = (uv >> 8) & 0xFF;
            if (i == 0) {
                clut_x = ((uv >> 16) & 0x3F) * 16;
                clut_y = (uv >> 22) & 0x1FF;
            } else if (i == 1) {
                set_texpage(uv >> 16);
            }
        }
    }
    if (tex && raw)
        for (i = 0; i < nv; i++)
            v[i].rgb = 0x808080;
    if (!quad) {
        if (tri_ok(&v[0], &v[1], &v[2]))
            emit(P_TRI, v, 3, gour, tex, semi, raw, clut_x, clut_y);
    } else {
        int a = tri_ok(&v[0], &v[1], &v[2]), b = tri_ok(&v[1], &v[2], &v[3]);
        if (a && b) {
            emit(P_STRIP, v, 4, gour, tex, semi, raw, clut_x, clut_y);
        } else {
            if (a)
                emit(P_TRI, v, 3, gour, tex, semi, raw, clut_x, clut_y);
            if (b)
                emit(P_TRI, v + 1, 3, gour, tex, semi, raw, clut_x, clut_y);
        }
    }
    return len;
}

static int is_term(u32 w) { return (w & 0xF000F000u) == 0x50005000u; }

static int cmd_line(const u32 *w, int n)
{
    u32 cmd = w[0];
    int op = cmd >> 24, gour = (op & 0x10) != 0, poly = (op & 8) != 0, semi = (op & 2) != 0;
    int idx = 1;
    V v[2];
    u32 xy;
    gs_tex_dirty = 1;
    v[0].rgb = cmd & 0xFFFFFF;
    v[0].u = v[0].v = v[1].u = v[1].v = 0;
    if (idx >= n)
        return n;
    xy = w[idx++];
    v[0].x = sext11(xy) + st.ofs_x;
    v[0].y = sext11(xy >> 16) + st.ofs_y;
    for (;;) {
        if (gour) {
            if (idx >= n || (poly && is_term(w[idx])))
                break;
            v[1].rgb = w[idx++] & 0xFFFFFF;
        } else {
            v[1].rgb = v[0].rgb;
        }
        if (idx >= n || (poly && is_term(w[idx])))
            break;
        xy = w[idx++];
        v[1].x = sext11(xy) + st.ofs_x;
        v[1].y = sext11(xy >> 16) + st.ofs_y;
        {
            int dx = v[1].x - v[0].x, dy = v[1].y - v[0].y;
            if (dx < 0) dx = -dx;
            if (dy < 0) dy = -dy;
            if (dx < 1024 && dy < 512)
                emit(P_LINE, v, 2, gour, 0, semi, 0, 0, 0);
        }
        v[0] = v[1];
        if (!poly)
            break;
    }
    if (poly && idx < n && is_term(w[idx]))
        idx++;
    return idx;
}

static int cmd_rect(const u32 *w, int n)
{
    u32 cmd = w[0];
    int op = cmd >> 24, size = (op >> 3) & 3, tex = (op & 4) != 0, semi = (op & 2) != 0, raw = op & 1;
    int len = 2 + tex + (size == 0 ? 1 : 0);
    int idx = 1, ww, hh, clut_x = 0, clut_y = 0;
    V v[2];
    u32 xy;
    gs_tex_dirty = 1;
    if (n < len)
        return n;
    xy = w[idx++];
    v[0].x = sext11(xy) + st.ofs_x;
    v[0].y = sext11(xy >> 16) + st.ofs_y;
    v[0].rgb = v[1].rgb = (tex && raw) ? 0x808080 : (cmd & 0xFFFFFF);
    v[0].u = v[0].v = 0;
    if (tex) {
        u32 uv = w[idx++];
        v[0].u = uv & 0xFF;
        v[0].v = (uv >> 8) & 0xFF;
        clut_x = ((uv >> 16) & 0x3F) * 16;
        clut_y = (uv >> 22) & 0x1FF;
    }
    switch (size) {
    case 0: { u32 wh = w[idx++]; ww = wh & 0x3FF; hh = (wh >> 16) & 0x1FF; break; }
    case 1: ww = hh = 1; break;
    case 2: ww = hh = 8; break;
    default: ww = hh = 16; break;
    }
    if (ww == 0 || hh == 0)
        return len;
    v[1].x = v[0].x + ww;
    v[1].y = v[0].y + hh;
    v[1].u = v[0].u + ww;
    v[1].v = v[0].v + hh;
    emit(P_SPRITE, v, 2, 0, tex, semi, raw, clut_x, clut_y);
    return len;
}

/* ------------------------------------------------------------------ VRAM transfers (GS + EE copy) */
static void gs_fill(int x, int y, int w, int h, u16 c)
{
    u32 rgb = ((c & 31) << 3) | (((c >> 5) & 31) << 11) | (((c >> 10) & 31) << 19);
    set_reg(R_SCISSOR, 0 | (1023ull << 16) | (0ull << 32) | (511ull << 48), &sh_scissor);
    set_reg(R_TEST, (1ull << 16) | (1ull << 17), &sh_test);
    set_reg(R_FBA, 0, &sh_fba);
    ad(R_PRIM, PRIM(P_SPRITE, 0, 0, 0));
    ad(R_RGBAQ, rgb | ((u64)((c & 0x8000) ? 0x80 : 0) << 24) | (0x3F800000ull << 32));
    ad(R_XYZ2, (u64)((x + XYOFS) << 4) | ((u64)((y + XYOFS) << 4) << 16));
    ad(R_XYZ2, (u64)((x + w + XYOFS) << 4) | ((u64)((y + h + XYOFS) << 4) << 16));
}

void ps2_gs_vram_fill(int x, int y, int w, int h, unsigned short c)
{
    int i, j;
    gs_tex_dirty = 1;
    if (w <= 0 || h <= 0)
        return;
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++)
            EEV(x + i, y + j) = c;
    /* split at the VRAM edge (the PS1 wraps) */
    if (x + w > 1024) {
        gs_fill(x, y, 1024 - x, h, c);
        gs_fill(0, y, x + w - 1024, h, c);
    } else {
        gs_fill(x, y, w, h, c);
    }
    tex_invalidate(x, y, w, h);
}

/* uploads the rectangle from the EE copy (already updated by the caller) */
static u16 upbuf[1024 * 512] __attribute__((aligned(64)));
void ps2_gs_vram_upload(int x, int y, int w, int h)
{
    int j, x0 = x, x1 = x + w;
    gs_tex_dirty = 1;
    if (w <= 0 || h <= 0)
        return;
    /* transfers move whole quadwords: widen to an 8-pixel multiple from the EE copy */
    if (((w * h) & 7) != 0) {
        x0 = x & ~7;
        x1 = (x + w + 7) & ~7;
    }
    if (x1 > 1024) {
        ps2_gs_vram_upload(x, y, 1024 - x, h);
        ps2_gs_vram_upload(0, y, x + w - 1024, h);
        return;
    }
    if (y + h > 512) {
        ps2_gs_vram_upload(x, y, w, 512 - y);
        ps2_gs_vram_upload(x, 0, w, y + h - 512);
        return;
    }
    for (j = 0; j < h; j++)
        memcpy(&upbuf[j * (x1 - x0)], &EEV(x0, y + j), (x1 - x0) * 2);
    upload(VRAM_FBP * 32, 16, PSM_CT16, x0, y, x1 - x0, h, upbuf, (x1 - x0) * h * 2);
    tex_invalidate(x0, y, x1 - x0, h);
}

void ps2_gs_vram_copy(int sx, int sy, int dx, int dy, int w, int h)
{
    static u16 row[1024];
    int i, j, jj, dir;
    gs_tex_dirty = 1;
    if (w <= 0 || h <= 0)
        return;
    for (jj = 0; jj < h; jj++) {
        j = (dy > sy) ? h - 1 - jj : jj;
        for (i = 0; i < w; i++)
            row[i] = EEV(sx + i, sy + j);
        for (i = 0; i < w; i++)
            EEV(dx + i, dy + j) = row[i];
    }
    if (sx + w > 1024 || dx + w > 1024 || sy + h > 512 || dy + h > 512) {
        /* wrapping copy: rare; take the EE result */
        ps2_gs_vram_upload(dx, dy, w, h);
        return;
    }
    dir = 0;
    if (dy > sy || (dy == sy && dx > sx))
        dir = 3; /* lower-right to upper-left keeps overlapping copies correct */
    ad(R_BITBLTBUF, (u64)(VRAM_FBP * 32) | (16ull << 16) | ((u64)PSM_CT16 << 24) | ((u64)(VRAM_FBP * 32) << 32) |
                        (16ull << 48) | ((u64)PSM_CT16 << 56));
    ad(R_TRXPOS, (u64)sx | ((u64)sy << 16) | ((u64)dx << 32) | ((u64)dy << 48) | ((u64)dir << 59));
    ad(R_TRXREG, (u64)w | ((u64)h << 32));
    ad(R_TRXDIR, 2);
    tex_invalidate(dx, dy, w, h);
}

/* ------------------------------------------------------------------ GP0 entry */
void ps2_gs_gp0(const unsigned int *w, int n)
{
    int i = 0;
    while (i < n) {
        u32 cmd = w[i];
        int op = cmd >> 24, used;
        if (op >= 0x20 && op < 0x40) {
            used = cmd_polygon(&w[i], n - i);
        } else if (op >= 0x40 && op < 0x60) {
            used = cmd_line(&w[i], n - i);
        } else if (op >= 0x60 && op < 0x80) {
            used = cmd_rect(&w[i], n - i);
        } else if (op >= 0x80 && op < 0xA0) {
            used = 4;
            if (n - i >= 4) {
                u32 s = w[i + 1], d = w[i + 2], wh = w[i + 3];
                int ww = (((wh & 0xFFFF) - 1) & 0x3FF) + 1, hh = (((wh >> 16) - 1) & 0x1FF) + 1;
                ps2_gs_vram_copy(s & 0x3FF, (s >> 16) & 0x1FF, d & 0x3FF, (d >> 16) & 0x1FF, ww, hh);
            }
        } else if (op >= 0xA0 && op < 0xC0) {
            used = n - i;
            if (n - i >= 3) {
                u32 d = w[i + 1], wh = w[i + 2];
                int ww = (((wh & 0xFFFF) - 1) & 0x3FF) + 1, hh = (((wh >> 16) - 1) & 0x1FF) + 1;
                int words = (ww * hh + 1) / 2;
                if (3 + words <= n - i) {
                    const u16 *src = (const u16 *)&w[i + 3];
                    int x = d & 0x3FF, y = (d >> 16) & 0x1FF, a, b;
                    for (b = 0; b < hh; b++)
                        for (a = 0; a < ww; a++)
                            EEV(x + a, y + b) = *src++;
                    ps2_gs_vram_upload(x, y, ww, hh);
                    used = 3 + words;
                }
            }
        } else if (op >= 0xC0 && op < 0xE0) {
            used = 3;
        } else if (op == 0x02) {
            used = 3;
            if (n - i >= 3) {
                u32 xy = w[i + 1], wh = w[i + 2];
                int x = xy & 0x3F0, y = (xy >> 16) & 0x1FF;
                int ww = ((wh & 0x7FF) + 0xF) & ~0xF, hh = (wh >> 16) & 0x1FF;
                if (ww > 1024)
                    ww = 1024;
                ps2_gs_vram_fill(x, y, ww, hh,
                                 (u16)(((cmd & 0xFF) >> 3) | (((cmd >> 11) & 0x1F) << 5) | (((cmd >> 19) & 0x1F) << 10)));
            }
        } else {
            used = 1;
            switch (op) {
            case 0xE1: set_texpage(cmd); break;
            case 0xE2: st.tw = cmd & 0xFFFFF; break;
            case 0xE3: st.clip_x0 = cmd & 0x3FF; st.clip_y0 = (cmd >> 10) & 0x1FF; break;
            case 0xE4: st.clip_x1 = cmd & 0x3FF; st.clip_y1 = (cmd >> 10) & 0x1FF; break;
            case 0xE5: st.ofs_x = sext11(cmd); st.ofs_y = sext11(cmd >> 11); break;
            case 0xE6: st.set_mask = cmd & 1; st.check_mask = (cmd >> 1) & 1; break;
            default: break;
            }
        }
        if (used < 1)
            used = 1;
        i += used;
    }
}

void ps2_gs_reset_state(void)
{
    memset(&st, 0, sizeof st);
    st.clip_x1 = 1023;
    st.clip_y1 = 511;
    sh_scissor = sh_test = sh_alpha = sh_fba = sh_tex0 = sh_clamp = sh_texclut = ~0ull;
}

/* ------------------------------------------------------------------ init / display */

static int disp_w, disp_h, disp_x = -1, disp_y = -1, disp_24 = -1;
static int gs_on;

/* PCRTC (display) registers, written directly: libgraph's graph_set_screen/graph_enable_output
 * only write them after graph_initialize, so with libgraph alone PMODE stayed 0 and the GS put
 * out no picture (PCSX2: "No Image"). NTSC 240p: one output pixel = MAGH+1 video clocks of 2560. */
#define PCRTC_PMODE    (*(volatile u64 *)0x12000000)
#define PCRTC_DISPFB1  (*(volatile u64 *)0x12000070)
#define PCRTC_DISPLAY1 (*(volatile u64 *)0x12000080)
#define PCRTC_BGCOLOR  (*(volatile u64 *)0x120000E0)

static void pcrtc_screen(int w, int h)
{
    u64 mag = (u64)((2560 + w / 2) / w);           /* video clocks per pixel */
    u64 dw = (u64)w * mag - 1, dh = (u64)(h > 240 ? 240 : h) - 1;
    u64 dx = 652, dy = 26;   /* gsKit NTSC values; PCSX2 reports 224 lines as it crops the overscan */
    PCRTC_DISPLAY1 = dx | dy << 12 | (mag - 1) << 23 | 0ULL << 27 | dw << 32 | dh << 44;
}

static void pcrtc_framebuffer(unsigned int fbp, int fbw_pixels, int psm, int x, int y)
{
    PCRTC_DISPFB1 = (u64)fbp | (u64)(fbw_pixels / 64) << 9 | (u64)psm << 15 | (u64)x << 32 | (u64)y << 43;
}

static void pcrtc_init(void)
{
    SetGsCrt(0, 2, 0);                             /* non-interlaced NTSC */
    PCRTC_BGCOLOR = 0;
    /* EN1, CRTMD 1, MMOD 1 (fixed alpha), ALP 0xFF: read circuit 1 only, fully opaque */
    PCRTC_PMODE = 0x1 | 0x1 << 2 | 0x1 << 5 | 0xFFULL << 8;
}

void ps2_gs_gpu_init(unsigned short *vram)
{
    if (gs_on)
        return;
    ee_vram = vram;
    *(volatile u64 *)0x12001000 = 0x200; /* GS reset */
    GsPutIMR(0xFF00);
    pcrtc_init();
    pcrtc_screen(320, 240);
    pcrtc_framebuffer(VRAM_FBP, 1024, PSM_CT16, 0, 0);
    disp_w = 320;
    disp_h = 240;

    dma_channel_initialize(DMA_CHANNEL_GIF, NULL, 0);
    dma_channel_fast_waits(DMA_CHANNEL_GIF);

    ps2_gs_reset_state();
    ad(R_FRAME, (u64)VRAM_FBP | (16ull << 16) | ((u64)PSM_CT16 << 24));
    ad(R_ZBUF, (u64)(DISP24_FBP) | (0ull << 24) | (1ull << 32)); /* never written: ZMSK */
    ad(R_XYOFFSET, (u64)(XYOFS << 4) | ((u64)(XYOFS << 4) << 32));
    ad(R_PRMODECONT, 1);
    ad(R_COLCLAMP, 1);
    ad(R_DTHE, 0);
    ad(R_PABE, 0);
    ad(R_TEX1, 0);
    ad(R_TEXA, 0x40 | (1ull << 15) | (0x80ull << 32));
    ps2_gs_flush(1);
    gs_on = 1;
    psx_printf("[gs] hardware GPU on\n");
}

/* 24-bit areas: convert the EE copy into the PSMCT32 buffer and show that */
static u32 c32[640 * 512] __attribute__((aligned(64)));
static int movie24;
void ps2_decode_movie(const unsigned long *buf, void *surface, int stride, int w, int h, int rgb24);

int ps2_movie_frame(const unsigned long *buf, int x, int y, int w, int h, int rgb24)
{
    int page = y >= 240 ? 240 : 0;
    int px = rgb24 ? x * 2 / 3 : x;
    if (px < 0 || px + w > 320 || y < page || y + h > page + 240 || ((w | h) & 15))
        return 0;
    if (rgb24) {
        if (!movie24) {
            memset(c32, 0, 320 * 480 * sizeof(c32[0]));
            upload(DISP24_FBP * 32, 5, PSM_CT32, 0, 0, 320, 480, c32, 320 * 480 * 4);
        }
        movie24 = 1;
        ps2_decode_movie(buf, c32 + y * 320 + px, 320, w, h, 1);
        upload(DISP24_FBP * 32, 5, PSM_CT32, 0, y, 320, h, c32 + y * 320, 320 * h * 4);
    } else {
        ps2_decode_movie(buf, &EEV(x, y), 1024, w, h, 0);
        ps2_gs_vram_upload(x, y, w, h);
    }
    return 1;
}

void ps2_movie_surface_reset(void)
{
    movie24 = 0;
    disp_x = -1;
}

static void show24(int x, int y, int w, int h)
{
    int i, j;
    if (w > 640) w = 640;
    if (h > 512) h = 512;
    for (j = 0; j < h; j++) {
        const unsigned char *p = (const unsigned char *)&ee_vram[((y + j) & 511) * 1024] + x * 2;
        u32 *d = &c32[j * w];
        for (i = 0; i < w; i++, p += 3)
            d[i] = p[0] | (p[1] << 8) | (p[2] << 16);
    }
    upload(DISP24_FBP * 32, (w + 63) / 64, PSM_CT32, 0, 0, w, h, c32, w * h * 4);
}

#define MAX_DUMPS 64
static unsigned int dump_at[MAX_DUMPS];
static int dump_n, dump_loaded;
/* ps2_screenshot derives the buffer width from the read width, so whole 1024-pixel VRAM rows
 * are read and the display area is cropped out of them */
static u16 rb[1024 * 512] __attribute__((aligned(64)));

int ps2_gs_readback(void *pDest, unsigned int VramAdress, unsigned int x, unsigned int y,
                    unsigned int Width, unsigned int Height, unsigned int Psm);

/* StoreImage can target rendered pixels. Read whole GS rows for the
 * framebuffer stride and split transfers below the DMA QWC limit. */
int ps2_gs_vram_read(int x, int y, int w, int h, unsigned short *dest)
{
    ps2_gs_flush(1);
    while (h > 0 && w > 0) {
        int start = x & 1023;
        int width = (w + 7) & ~7;
        int rows = 512 - (y & 511);
        if (start + width > 1024) {
            start = 0;
            width = 1024;
        }
        if (rows > h) rows = h;
        if (rows > 524280 / width) rows = 524280 / width;
        if (!ps2_gs_readback(rb, VRAM_FBP, start, y & 511, width, rows, PSM_CT16))
            return -1;
        for (int j = 0; j < rows; j++) {
            const u16 *src = rb + j * width;
            if ((x & 1023) + w <= 1024)
                memcpy(dest, src + ((x & 1023) - start), w * sizeof(*dest));
            else
                for (int i = 0; i < w; i++) dest[i] = src[(x + i) & 1023];
            dest += w;
        }
        y += rows;
        h -= rows;
    }
    return 0;
}

/* test aid: set over PINE; when non-zero, a frame is dumped every that many vblanks */
volatile unsigned int ps2_dbg_dump_every;

static void dumps(int x, int y, int w, int h, int rgb24)
{
    unsigned int now = ps2_vblank_count();
    int k;
    static unsigned int last_extra;
    if (ps2_dbg_dump_every && now - last_extra >= ps2_dbg_dump_every && dump_n < MAX_DUMPS) {
        last_extra = now;
        dump_at[dump_n++] = now;   /* handled by the loop below in this same call */
    }
    if (!dump_loaded) {
        FILE *f = fopen("host:dump.txt", "r");
        unsigned int v;
        dump_loaded = 1;
        if (f) {
            while (dump_n < MAX_DUMPS && fscanf(f, "%u", &v) == 1)
                dump_at[dump_n++] = v;
            fclose(f);
        }
    }
    for (k = 0; k < dump_n; k++) {
        if (dump_at[k] && now >= dump_at[k]) {
            char name[64];
            FILE *f;
            int i, j;
            static unsigned char row[640 * 3];
            snprintf(name, sizeof name, "host:frame_%05u.ppm", dump_at[k]);
            dump_at[k] = 0;
            if (w > 640) w = 640;
            if (!rgb24) {
                ps2_gs_flush(1);
                if (!ps2_gs_readback(rb, VRAM_FBP, 0, y, 1024, h, PSM_CT16)) {
                    psx_printf("[ps2] dump %s skipped: GS readback timed out\n", name);
                    continue;
                }
            }
            f = fopen(name, "wb");
            if (!f)
                continue;
            fprintf(f, "P6\n%d %d\n255\n", w, h);
            for (j = 0; j < h; j++) {
                for (i = 0; i < w; i++) {
                    if (rgb24 && movie24) {
                        u32 pixel = (i < 320 && (unsigned)(y + j) < 480) ? c32[(y + j) * 320 + i] : 0;
                        row[i * 3] = (unsigned char)pixel;
                        row[i * 3 + 1] = (unsigned char)(pixel >> 8);
                        row[i * 3 + 2] = (unsigned char)(pixel >> 16);
                    } else if (rgb24) {
                        const unsigned char *b = (const unsigned char *)&ee_vram[((y + j) & 511) * 1024] + x * 2 + i * 3;
                        row[i * 3] = b[0]; row[i * 3 + 1] = b[1]; row[i * 3 + 2] = b[2];
                    } else {
                        u16 p = rb[j * 1024 + ((x + i) & 1023)];
                        row[i * 3] = (unsigned char)((p & 31) << 3);
                        row[i * 3 + 1] = (unsigned char)(((p >> 5) & 31) << 3);
                        row[i * 3 + 2] = (unsigned char)(((p >> 10) & 31) << 3);
                    }
                }
                fwrite(row, 1, w * 3, f);
            }
            fclose(f);
            psx_printf("[ps2] dumped %s (%dx%d at %d,%d%s, GS)\n", name, w, h, x, y, rgb24 ? " 24-bit" : "");
        }
    }
}

volatile unsigned int ps2_present_count;   /* frames shown; test aid (read over PINE) */

void ps2_gs_select_display(int x, int y, int w, int h, int rgb24)
{
    if (!gs_on || w <= 0 || h <= 0)
        return;
    if (w != disp_w || h != disp_h) {
        pcrtc_screen(w, h);
        disp_w = w;
        disp_h = h;
        disp_x = -1;
    }
    if (x != disp_x || y != disp_y || rgb24 != disp_24) {
        if (rgb24)
            pcrtc_framebuffer(DISP24_FBP, movie24 ? 320 : (w + 63) & ~63, PSM_CT32, 0, movie24 ? y : 0);
        else
            pcrtc_framebuffer(VRAM_FBP, 1024, PSM_CT16, x, y);
        disp_x = x;
        disp_y = y;
        disp_24 = rgb24;
    }
}

void ps2_gs_display(int x, int y, int w, int h, int rgb24)
{
    ps2_present_count++;
    if (w <= 0) w = 320;
    if (h <= 0) h = 240;
    if (rgb24 && !movie24)
        show24(x, y, w, h);
    ps2_gs_flush(0);
    dumps(x, y, w, h, rgb24);
    ps2_gs_select_display(x, y, w, h, rgb24);
}
