/*
 *  PS2 port: LIBPRESS (MDEC) in software, on top of ps2/src/mock/mdec_core.c.
 *
 *  Same calling protocol as PSY-Q, run synchronously on the EE:
 *    DecDCTvlc(bs, buf)   BS v1/v2/v3 bitstream -> RL codes; whole frame in one call, returns 0.
 *                         buf[0] = 0x38000000 | RL size in words (the MDEC command, as PSY-Q).
 *    DecDCTin(buf, mode)  starts a decode: mode bit 0 = 24-bit output, bit 1 = set STP (15-bit).
 *    DecDCTout(buf, size) decodes the next size words of pixels (whole 16x16 macroblocks, written
 *                         one after another, so consecutive macroblocks form a 16-pixel-wide
 *                         column strip as on the PS1), then calls the DecDCToutCallback if set.
 *                         The movie player (MOVIE.C Mdec_callback) calls DecDCTout again from
 *                         the callback; that nests one level per strip (<= 20 for 320 pixels).
 *    DecDCTinSync / DecDCToutSync: already complete, return 0.
 *  Used by Bg_draw (MAIN.C, BS v3 room backgrounds) and MOVIE.C (STR v2 frames).
 *  Verified on retail data with ps2/tests/mdec/bs2ppm.c.
 */
#include <STRINGS.H>
#include <LIBPRESS.H>

typedef unsigned short mdec_u16;
void mdec_reset_tables(void);
int  mdec_vlc(const void *bs, void *out);
int  mdec_decode_mb(const mdec_u16 **rl, const mdec_u16 *rl_end, void *out, int depth24, int stp);
extern unsigned char mdec_iq_y[64];
extern unsigned char mdec_iq_c[64];

static const mdec_u16 *rl_cur, *rl_end;
static int out_24, out_stp;
static void (*in_cb)(void);
static void (*out_cb)(void);
static int vlc_size;
static int tables_ready;

static void ensure_tables(void)
{
    if (!tables_ready) {
        mdec_reset_tables();
        tables_ready = 1;
    }
}

void DecDCTReset(int mode)
{
    ensure_tables();
    if (mode == 0) {
        mdec_reset_tables();
        in_cb = 0;
        out_cb = 0;
    }
    rl_cur = rl_end = 0;
}

DECDCTENV *DecDCTGetEnv(DECDCTENV *env)
{
    int i;
    ensure_tables();
    for (i = 0; i < 64; i++) {
        env->iq_y[i] = mdec_iq_y[i];
        env->iq_c[i] = mdec_iq_c[i];
        env->dct[i] = 0;
    }
    return env;
}

DECDCTENV *DecDCTPutEnv(DECDCTENV *env)
{
    int i;
    ensure_tables();
    for (i = 0; i < 64; i++) {
        mdec_iq_y[i] = env->iq_y[i];
        mdec_iq_c[i] = env->iq_c[i];
    }
    return env;
}

/* RL buffer size the frame needs, in words (RL size + the command word) */
int DecDCTBufSize(u_long *bs) { return (int)((const mdec_u16 *)bs)[0] + 1; }

int DecDCTvlc(u_long *bs, u_long *buf)
{
    ensure_tables();
    return mdec_vlc(bs, buf) < 0 ? -1 : 0;
}

int DecDCTvlc2(u_long *bs, u_long *buf, DECDCTTAB table)
{
    (void)table;
    return DecDCTvlc(bs, buf);
}

/* partial decoding is not needed: DecDCTvlc always finishes the frame in one call */
int DecDCTvlcSize(int size) { int old = vlc_size; vlc_size = size; return old; }
int DecDCTvlcSize2(int size) { return DecDCTvlcSize(size); }
void DecDCTvlcBuild(u_short *table) { (void)table; }

void DecDCTin(u_long *buf, int mode)
{
    ensure_tables();
    rl_cur = (const mdec_u16 *)(buf + 1);
    rl_end = rl_cur + (buf[0] & 0xFFFF) * 2;
    out_24 = mode & 1;
    out_stp = (mode & 2) != 0;
}

void DecDCTout(u_long *buf, int size)
{
    int mb_bytes = out_24 ? 16 * 16 * 3 : 16 * 16 * 2;
    int count = size * 4 / mb_bytes;
    unsigned char *o = (unsigned char *)buf;
    int i;

    for (i = 0; i < count; i++, o += mb_bytes) {
        if (!rl_cur || !mdec_decode_mb(&rl_cur, rl_end, o, out_24, out_stp))
            memset(o, 0, mb_bytes); /* RL data ran out: black, as an idle MDEC would leave it */
    }
    if (rl_cur && rl_cur >= rl_end && in_cb) {
        void (*cb)(void) = in_cb;
        cb();
    }
    if (out_cb)
        out_cb();
}

int DecDCTinSync(int mode) { (void)mode; return 0; }
int DecDCToutSync(int mode) { (void)mode; return 0; }
int DecDCTinCallback(void (*func)(void)) { in_cb = func; return 0; }
int DecDCToutCallback(void (*func)(void)) { out_cb = func; return 0; }

/* STR stores macroblocks down each column. Write directly into the GS upload
 * surface, skipping the PS1 strip callback and packed RGB24 conversion. */
int mdec_decode_strided(const mdec_u16 **rl, const mdec_u16 *end, void *out, int stride, int format, int stp);
void ps2_decode_movie(const unsigned long *buf, void *surface, int stride, int w, int h, int rgb24)
{
    const mdec_u16 *rl = (const mdec_u16 *)(buf + 1);
    const mdec_u16 *end = rl + (buf[0] & 0xffff) * 2;
    int x, y, bytes = rgb24 ? 4 : 2;
    ensure_tables();
    for (x = 0; x < w; x += 16)
        for (y = 0; y < h; y += 16) {
            unsigned char *block = (unsigned char *)surface + (y * stride + x) * bytes;
            if (!mdec_decode_strided(&rl, end, block, stride, rgb24 ? 2 : 0, 0)) {
                int row;
                for (row = 0; row < 16; row++) memset(block + row * stride * bytes, 0, 16 * bytes);
            }
        }
}
