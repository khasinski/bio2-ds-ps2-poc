/* PS1 ordering tables and VRAM operations backed by the PS2 Graphics Synthesizer. */
#include <STDIO.H>
#include <LIBGPU.H>
#include "ps2_bridge.h"
unsigned short psx_vram[PSX_VRAM_W * PSX_VRAM_H] __attribute__((aligned(16)));

#define GP0(w, n) ps2_gs_gp0((const unsigned int *)(w), (n))

static int gpu_printf_stub(const char *fmt, ...) { (void)fmt; return 0; }
int (*GPU_printf)(const char *fmt, ...) = gpu_printf_stub;

static DRAWENV cur_draw;
static DISPENV cur_disp;
static int disp_mask;
static int graph_debug;
static void (*drawsync_cb)(void);

/* ------------------------------------------------------------------ OT and primitives */

void AddPrim(void *ot, void *p) { addPrim(ot, p); }
void AddPrims(void *ot, void *p0, void *p1) { addPrims(ot, p0, p1); }
void CatPrim(void *p0, void *p1) { catPrim(p0, p1); }
void TermPrim(void *p) { termPrim(p); }
void *NextPrim(void *p) { return nextPrim(p); }
int IsEndPrim(void *p) { return isendprim(p); }

u_long *ClearOTag(u_long *ot, int n)
{
    int i;
    for (i = 0; i < n - 1; i++)
        setaddr(&ot[i], &ot[i + 1]), setlen(&ot[i], 0);
    setaddr(&ot[n - 1], 0xffffff), setlen(&ot[n - 1], 0);
    return ot;
}

u_long *ClearOTagR(u_long *ot, int n)
{
    int i;
    setaddr(&ot[0], 0xffffff), setlen(&ot[0], 0);
    for (i = 1; i < n; i++)
        setaddr(&ot[i], &ot[i - 1]), setlen(&ot[i], 0);
    return ot;
}

int MargePrim(void *p0, void *p1)
{
    int len = getlen(p0) + getlen(p1) + 1;
    if (len > 16)
        return -1;
    setlen(p0, len);
    *(u_long *)p1 = 0;
    return 0;
}

/* links outside EE main RAM mean a corrupt list: stop instead of crashing */
static int valid_link(unsigned long a)
{
    return a >= 0x1000 && a < 0x2000000 && (a & 3) == 0;
}

void DrawOTag(u_long *p)
{
    unsigned long n = 0;
    unsigned int t0 = ps2_cycles();
    while (p) {
        int len = getlen(p);
        unsigned long next = getaddr(p);
        if (len)
            GP0(p + 1, len);
        if (next == 0xffffff)
            break;
        if (!valid_link(next) || ++n > 0x100000) {
            printf("[gpu] DrawOTag: bad link 0x%06lx after %lu packets\n", next, n);
            break;
        }
        p = (u_long *)next;
    }
    ps2_prof_add(PROF_DRAWOTAG, ps2_cycles() - t0);
    if (drawsync_cb)
        drawsync_cb();
}

void DrawOTagEnv(u_long *p, DRAWENV *env)
{
    PutDrawEnv(env);
    DrawOTag(p);
}

void DrawPrim(void *p)
{
    int len = getlen(p);
    if (len)
        GP0((u_long *)p + 1, len);
}

int DrawSync(int mode)
{
    (void)mode;
    ps2_gs_flush(0); /* packets are copied into GIF buffers: the game may reuse its own at once */
    return 0;
}
u_long DrawSyncCallback(void (*func)(void))
{
    void (*old)(void) = drawsync_cb;
    drawsync_cb = func;
    return (u_long)old;
}

/* ------------------------------------------------------------------ VRAM transfers */

int ClearImage(RECT *rect, u_char r, u_char g, u_char b)
{
    ps2_gs_vram_fill(rect->x, rect->y, rect->w, rect->h,
              (unsigned short)((r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10)));
    return 0;
}

int ClearImage2(RECT *rect, u_char r, u_char g, u_char b)
{
    /* ClearImage2 also sets the mask bit */
    ps2_gs_vram_fill(rect->x, rect->y, rect->w, rect->h,
              (unsigned short)(0x8000 | (r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10)));
    return 0;
}

int LoadImage(RECT *rect, u_long *p)
{
    unsigned int t0 = ps2_cycles();
    const unsigned short *src = (const unsigned short *)p;
    int x, y;
    for (y = 0; y < rect->h; y++) {
        unsigned short *row = psx_vram + ((rect->y + y) & (PSX_VRAM_H - 1)) * PSX_VRAM_W;
        for (x = 0; x < rect->w; x++)
            row[(rect->x + x) & (PSX_VRAM_W - 1)] = *src++;
    }
    ps2_gs_vram_upload(rect->x, rect->y, rect->w, rect->h);
    ps2_prof_add(PROF_LOADIMAGE, ps2_cycles() - t0);
    return 0;
}

int StoreImage(RECT *rect, u_long *p)
{
    return ps2_gs_vram_read(rect->x, rect->y, rect->w, rect->h, (unsigned short *)p);
}

int MoveImage(RECT *rect, int x, int y)
{
    if (rect->w > 0 && rect->h > 0) {
        ps2_gs_vram_copy(rect->x, rect->y, x, y, rect->w, rect->h);
    }
    return 0;
}

/* ------------------------------------------------------------------ texture page / CLUT ids */

u_short GetClut(int x, int y) { return (u_short)getClut(x, y); }
u_short GetTPage(int tp, int abr, int x, int y) { return (u_short)getTPage(tp, abr, x, y); }

/* ------------------------------------------------------------------ TIM */

static u_long *tim_cursor;

int OpenTIM(u_long *addr)
{
    tim_cursor = addr;
    return 0;
}

TIM_IMAGE *ReadTIM(TIM_IMAGE *timimg)
{
    u_long *p = tim_cursor;
    if (!p || (p[0] & 0xFF) != 0x10)
        return NULL;
    timimg->mode = p[1];
    p += 2;
    if (timimg->mode & 8) {
        timimg->crect = (RECT *)(p + 1);
        timimg->caddr = p + 3;
        p += p[0] / 4;
    } else {
        timimg->crect = NULL;
        timimg->caddr = NULL;
    }
    timimg->prect = (RECT *)(p + 1);
    timimg->paddr = p + 3;
    p += p[0] / 4;
    tim_cursor = p;
    return timimg;
}

/* ------------------------------------------------------------------ GP0 word builders */

static u_long get_mode(int dfe, int dtd, int tpage)
{
    return 0xE1000000 | (dtd ? 0x200 : 0) | (dfe ? 0x400 : 0) | (tpage & 0x9FF);
}

static u_long get_tw(RECT *tw)
{
    if (tw) {
        u_long mx = (~(tw->w - 1) & 0xFF) >> 3;
        u_long my = (~(tw->h - 1) & 0xFF) >> 3;
        u_long ox = (tw->x >> 3) & 0x1F;
        u_long oy = (tw->y >> 3) & 0x1F;
        return 0xE2000000 | (oy << 15) | (ox << 10) | (my << 5) | mx;
    }
    return 0;
}

static u_long get_cs(int x, int y)
{
    if (x < 0) x = 0; if (x > 1023) x = 1023;
    if (y < 0) y = 0; if (y > 511) y = 511;
    return 0xE3000000 | ((y & 0x3FF) << 10) | (x & 0x3FF);
}

static u_long get_ce(int x, int y)
{
    if (x < 0) x = 0; if (x > 1023) x = 1023;
    if (y < 0) y = 0; if (y > 511) y = 511;
    return 0xE4000000 | ((y & 0x3FF) << 10) | (x & 0x3FF);
}

static u_long get_ofs(int x, int y)
{
    return 0xE5000000 | ((y & 0x7FF) << 11) | (x & 0x7FF);
}

void SetDrawMode(DR_MODE *p, int dfe, int dtd, int tpage, RECT *tw)
{
    setlen(p, 2);
    p->code[0] = get_mode(dfe, dtd, tpage);
    p->code[1] = get_tw(tw);
}

void SetDrawTPage(DR_TPAGE *p, int dfe, int dtd, int tpage)
{
    setlen(p, 1);
    p->code[0] = get_mode(dfe, dtd, tpage);
}

void SetDrawMove(DR_MOVE *p, RECT *rect, int x, int y)
{
    setlen(p, 5);
    p->code[0] = 0x01000000;
    p->code[1] = 0x80000000;
    p->code[2] = ((u_long)(u_short)rect->y << 16) | (u_short)rect->x;
    p->code[3] = ((u_long)(u_short)y << 16) | (u_short)x;
    p->code[4] = ((u_long)(u_short)rect->h << 16) | (u_short)rect->w;
    if (rect->w == 0 || rect->h == 0)
        setlen(p, 0);
}

void SetDrawArea(DR_AREA *p, RECT *r)
{
    setlen(p, 2);
    p->code[0] = get_cs(r->x, r->y);
    p->code[1] = get_ce(r->x + r->w - 1, r->y + r->h - 1);
}

void SetDrawOffset(DR_OFFSET *p, u_short *ofs)
{
    setlen(p, 2);
    p->code[0] = get_ofs((short)ofs[0], (short)ofs[1]);
    p->code[1] = 0;
}

void SetDrawStp(DR_STP *p, int pbw)
{
    setlen(p, 2);
    p->code[0] = 0xE6000000 | (pbw ? 1 : 0);
    p->code[1] = 0;
}

void SetTexWindow(DR_TWIN *p, RECT *tw)
{
    setlen(p, 2);
    p->code[0] = get_tw(tw);
    p->code[1] = 0;
}

/* DR_ENV: E1 E2 E3 E4 E5 [fill of the clip rect] */
void SetDrawEnv(DR_ENV *dr_env, DRAWENV *env)
{
    int n = 0;
    dr_env->code[n++] = get_mode(env->dfe, env->dtd, env->tpage);
    dr_env->code[n++] = get_tw(&env->tw);
    dr_env->code[n++] = get_cs(env->clip.x, env->clip.y);
    dr_env->code[n++] = get_ce(env->clip.x + env->clip.w - 1, env->clip.y + env->clip.h - 1);
    dr_env->code[n++] = get_ofs(env->ofs[0], env->ofs[1]);
    if (env->isbg) {
        dr_env->code[n++] = 0x02000000 | ((u_long)env->b0 << 16) | ((u_long)env->g0 << 8) | env->r0;
        dr_env->code[n++] = ((u_long)(u_short)env->clip.y << 16) | (u_short)env->clip.x;
        dr_env->code[n++] = ((u_long)(u_short)env->clip.h << 16) | (u_short)env->clip.w;
    }
    setlen(dr_env, n);
}

/* ------------------------------------------------------------------ environments */

DRAWENV *PutDrawEnv(DRAWENV *env)
{
    SetDrawEnv(&env->dr_env, env);
    GP0(env->dr_env.code, 5);
    if (env->isbg) {
        /* exact clip-rect clear (GP0 0x02 would round x and w to 16 pixels) */
        int w = env->clip.w, h = env->clip.h;
        if (env->clip.x + w > 1024) w = 1024 - env->clip.x;
        if (env->clip.y + h > 512) h = 512 - env->clip.y;
        if (w > 0 && h > 0)
            ps2_gs_vram_fill(env->clip.x, env->clip.y, w, h,
                      (unsigned short)((env->r0 >> 3) | ((env->g0 >> 3) << 5) |
                                       ((env->b0 >> 3) << 10)));
    }
    cur_draw = *env;
    return env;
}

DISPENV *PutDispEnv(DISPENV *env)
{
    cur_disp = *env;
    /* Hand the old front buffer back to the game before it uploads the next background. */
    if (!env->isrgb24)
        ps2_gs_select_display(env->disp.x, env->disp.y, env->disp.w, env->disp.h, 0);
    return env;
}

DRAWENV *GetDrawEnv(DRAWENV *env) { *env = cur_draw; return env; }
DISPENV *GetDispEnv(DISPENV *env) { *env = cur_disp; return env; }

int ResetGraph(int mode)
{
    if (mode == 0 || mode == 3) {
        ps2_gs_vram_fill(0, 0, 1024, 512, 0);
        ps2_gs_reset_state();
    }
    return 0;
}

int GetGraphType(void) { return 0; }
int GetGraphDebug(void) { return graph_debug; }
int SetGraphDebug(int level) { int old = graph_debug; graph_debug = level; return old; }
int SetGraphQueue(int mode) { (void)mode; return 0; }
void SetDispMask(int mask) { disp_mask = mask; }

DISPENV *SetDefDispEnv(DISPENV *env, int x, int y, int w, int h)
{
    setRECT(&env->disp, x, y, w, h);
    setRECT(&env->screen, 0, 0, 0, 0);
    env->isinter = 0;
    env->isrgb24 = 0;
    env->pad0 = env->pad1 = 0;
    return env;
}

DRAWENV *SetDefDrawEnv(DRAWENV *env, int x, int y, int w, int h)
{
    setRECT(&env->clip, x, y, w, h);
    env->ofs[0] = (short)x;
    env->ofs[1] = (short)y;
    setRECT(&env->tw, 0, 0, 0, 0);
    env->tpage = 0x0a;
    env->dtd = 1;
    env->dfe = 0;
    env->isbg = 0;
    env->r0 = env->g0 = env->b0 = 0;
    return env;
}

/* shows the current display area; called by VSync (libetc.c) */
void psx_gpu_present(void)
{
    static int first = 1;
    int w = cur_disp.disp.w, h = cur_disp.disp.h;
    if (w <= 0 || h <= 0) {
        w = 320;
        h = 240;
    }
    if (first) {
        first = 0;
        printf("[gpu] first frame: disp %d,%d %dx%d rgb24=%d mask=%d\n", cur_disp.disp.x,
               cur_disp.disp.y, w, h, cur_disp.isrgb24, disp_mask);
    }
    ps2_gs_display(cur_disp.disp.x, cur_disp.disp.y, w, h, cur_disp.isrgb24);
}

/* ------------------------------------------------------------------ primitive initialisers */

void SetPolyF3(POLY_F3 *p) { setPolyF3(p); }
void SetPolyF4(POLY_F4 *p) { setPolyF4(p); }
void SetPolyFT3(POLY_FT3 *p) { setPolyFT3(p); }
void SetPolyFT4(POLY_FT4 *p) { setPolyFT4(p); }
void SetPolyG3(POLY_G3 *p) { setPolyG3(p); }
void SetPolyG4(POLY_G4 *p) { setPolyG4(p); }
void SetPolyGT3(POLY_GT3 *p) { setPolyGT3(p); }
void SetPolyGT4(POLY_GT4 *p) { setPolyGT4(p); }
void SetSprt(SPRT *p) { setSprt(p); }
void SetSprt8(SPRT_8 *p) { setSprt8(p); }
void SetSprt16(SPRT_16 *p) { setSprt16(p); }
void SetTile(TILE *p) { setTile(p); }
void SetTile1(TILE_1 *p) { setTile1(p); }
void SetTile8(TILE_8 *p) { setTile8(p); }
void SetTile16(TILE_16 *p) { setTile16(p); }
void SetLineF2(LINE_F2 *p) { setLineF2(p); }
void SetLineF3(LINE_F3 *p) { setLineF3(p); }
void SetLineF4(LINE_F4 *p) { setLineF4(p); }
void SetLineG2(LINE_G2 *p) { setLineG2(p); }
void SetSemiTrans(void *p, int abe) { setSemiTrans(p, abe); }
void SetShadeTex(void *p, int tge) { setShadeTex(p, tge); }

/* ------------------------------------------------------------------ debug font (mocks) */

int FntOpen(int x, int y, int w, int h, int isbg, int n) { PSX_MOCK(); (void)x; (void)y; (void)w; (void)h; (void)isbg; (void)n; return 0; }
void FntLoad(int tx, int ty) { PSX_MOCK(); (void)tx; (void)ty; }
int FntPrint(const char *fmt, ...) { PSX_MOCK(); (void)fmt; return 0; }
u_long *FntFlush(int id) { PSX_MOCK(); (void)id; return 0; }
