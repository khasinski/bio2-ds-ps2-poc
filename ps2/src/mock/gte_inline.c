/*
 *  PS2 port: software GTE (PS1 COP2 geometry transformation engine).
 *
 *  Emulates the GTE on a copy of its register file (psx_gte), behind the INLINE_C.H/GTEMAC.H
 *  macros. Every command the PS1 has is implemented with the hardware's fixed-point rules:
 *  44-bit MAC1-3 accumulators with overflow flags checked after every partial sum, 32-bit
 *  MAC0, IR saturation (lm bit), SXY/SZ/RGB FIFOs, OTZ, the UNR reciprocal table used by
 *  RTPS/RTPT, the FLAG register (bit 31 = error summary) and the RTPS IR3 flag quirk.
 *  Reference: psx-spx "Geometry Transformation Engine (GTE)".
 *
 *  Data registers:    0 VXY0  1 VZ0  2 VXY1  3 VZ1  4 VXY2  5 VZ2  6 RGBC  7 OTZ  8 IR0
 *                     9 IR1  10 IR2 11 IR3  12-14 SXY0-2  15 SXYP  16-19 SZ0-3  20-22 RGB0-2
 *                    23 RES1 24 MAC0 25-27 MAC1-3 28 IRGB 29 ORGB 30 LZCS 31 LZCR
 *  Control registers: 0-4 rotation  5-7 translation  8-12 light  13-15 back colour
 *                    16-20 colour  21-23 far colour  24 OFX 25 OFY 26 H 27 DQA 28 DQB 29 ZSF3
 *                    30 ZSF4 31 FLAG
 *
 *  Registers are kept the way the PS1 stores them (16-bit pairs packed, IR/SZ/OTZ as 16-bit
 *  values); every read narrows to the hardware width, so direct writes from the load macros
 *  with full-width values behave like the PS1's mtc2/lwc2.
 */
#include <LIBGTE.H>
#include <LIBGPU.H>

typedef long long s64;

PSX_GTE_REGS psx_gte __attribute__((aligned(16)));

#define D psx_gte.d
#define C psx_gte.c

/* ---------------------------------------------------------------- register access --- */

static long pack16(long lo, long hi) { return (long)(((unsigned long)(unsigned short)hi << 16) | (unsigned short)lo); }
static short lo16(long v) { return (short)v; }
static short hi16(long v) { return (short)((unsigned long)v >> 16); }

static short VX(int n) { return lo16(D[n * 2]); }
static short VY(int n) { return hi16(D[n * 2]); }
static short VZ(int n) { return lo16(D[n * 2 + 1]); }
static short IR(int i) { return lo16(D[8 + i]); }      /* i = 0..3 */
static unsigned short SZ(int i) { return (unsigned short)D[16 + i]; }
static short SXn(int i) { return lo16(D[12 + i]); }
static short SYn(int i) { return hi16(D[12 + i]); }

/* matrix element (row r, column c) of a packed 3x3 matrix at control register base */
static short MAT(int base, int r, int c)
{
    int k = r * 3 + c;
    long w = C[base + k / 2];
    return (k & 1) ? hi16(w) : lo16(w);
}

#define H_REG    ((unsigned short)C[26])
#define DQA_REG  ((short)C[27])
#define DQB_REG  (C[28])
#define ZSF3_REG ((short)C[29])
#define ZSF4_REG ((short)C[30])
#define OFX_REG  (C[24])
#define OFY_REG  (C[25])
#define FLAG     C[31]

/* ---------------------------------------------------------------- arithmetic --- */

/* 44-bit MAC overflow check for MAC1-3 (i = 1..3); returns the value wrapped to 44 bits */
static s64 A(int i, s64 v)
{
    if (v > 0x7FFFFFFFFFFLL)
        FLAG |= 1L << (31 - i);  /* 30, 29, 28 */
    else if (v < -0x80000000000LL)
        FLAG |= 1L << (28 - i);  /* 27, 26, 25 */
    return (v << 20) >> 20;
}

static s64 F(s64 v) /* MAC0 overflow check */
{
    if (v > 0x7FFFFFFFLL)
        FLAG |= 1L << 16;
    else if (v < -0x80000000LL)
        FLAG |= 1L << 15;
    return v;
}

static long limB(int i, s64 v, int lm) /* IR1-3 saturation, i = 1..3 */
{
    s64 lo = lm ? 0 : -0x8000;
    if (v < lo) { FLAG |= 1L << (25 - i); return (long)lo; }
    if (v > 0x7FFF) { FLAG |= 1L << (25 - i); return 0x7FFF; }
    return (long)v;
}

static long limC(int i, s64 v) /* colour saturation 0..255, i = 1..3 -> bits 21,20,19 */
{
    if (v < 0) { FLAG |= 1L << (22 - i); return 0; }
    if (v > 255) { FLAG |= 1L << (22 - i); return 255; }
    return (long)v;
}

static long limD(s64 v) /* SZ3 / OTZ 0..0xFFFF */
{
    if (v < 0) { FLAG |= 1L << 18; return 0; }
    if (v > 0xFFFF) { FLAG |= 1L << 18; return 0xFFFF; }
    return (long)v;
}

static long limG(int xy, s64 v) /* SX2 (bit 14) / SY2 (bit 13): -0x400..0x3FF */
{
    if (v < -0x400) { FLAG |= 1L << (xy ? 13 : 14); return -0x400; }
    if (v > 0x3FF) { FLAG |= 1L << (xy ? 13 : 14); return 0x3FF; }
    return (long)v;
}

static long limH(s64 v) /* IR0 0..0x1000 */
{
    if (v < 0) { FLAG |= 1L << 12; return 0; }
    if (v > 0x1000) { FLAG |= 1L << 12; return 0x1000; }
    return (long)v;
}

static void set_mac_ir(s64 m1, s64 m2, s64 m3, int sf, int lm)
{
    int sh = sf ? 12 : 0;
    D[25] = (long)(m1 >> sh);
    D[26] = (long)(m2 >> sh);
    D[27] = (long)(m3 >> sh);
    D[9]  = limB(1, D[25], lm);
    D[10] = limB(2, D[26], lm);
    D[11] = limB(3, D[27], lm);
}

static void push_color(void)
{
    long r = limC(1, D[25] >> 4);
    long g = limC(2, D[26] >> 4);
    long b = limC(3, D[27] >> 4);
    D[20] = D[21];
    D[21] = D[22];
    D[22] = (long)(((unsigned long)D[6] & 0xFF000000UL) | ((unsigned long)b << 16) | ((unsigned long)g << 8) | (unsigned long)r);
}

static void push_sz(long z)
{
    D[16] = D[17];
    D[17] = D[18];
    D[18] = D[19];
    D[19] = z;
}

static void push_sxy(long x, long y)
{
    D[12] = D[13];
    D[13] = D[14];
    D[14] = pack16(x, y);
    D[15] = D[14];
}

/* ---------------------------------------------------------------- UNR division --- */

static unsigned char unr_table[257];
static int unr_ready;

static void unr_init(void)
{
    int i;
    for (i = 0; i < 257; i++) {
        int v = (0x40000 / (i + 0x100) + 1) / 2 - 0x101;
        unr_table[i] = (unsigned char)(v < 0 ? 0 : v);
    }
    unr_ready = 1;
}

static int clz16(unsigned int v)
{
    int n = 0;
    if (v == 0)
        return 16;
    while (!(v & 0x8000)) {
        v <<= 1;
        n++;
    }
    return n;
}

static unsigned long gte_divide(unsigned int h, unsigned int sz3)
{
    unsigned int z;
    unsigned long long n, d, u;
    if (h >= sz3 * 2) {
        FLAG |= 1L << 17;
        return 0x1FFFF;
    }
    if (!unr_ready)
        unr_init();
    z = clz16(sz3);
    n = (unsigned long long)h << z;
    d = (unsigned long long)sz3 << z;
    u = unr_table[(d - 0x7FC0) >> 7] + 0x101;
    d = (0x2000080ULL - d * u) >> 8;
    d = (0x0000080ULL + d * u) >> 8;
    n = (n * d + 0x8000) >> 16;
    if (n > 0x1FFFF)
        n = 0x1FFFF;
    return (unsigned long)n;
}

/* ---------------------------------------------------------------- commands --- */

/* R5900 MMI multiplies the first eight signed matrix elements in parallel.
 * Keep the partial sums in order for the game's overflow flags. */
static void transform_rows(int base, short x, short y, short z, const s64 t[3], s64 out[3])
{
#ifdef _EE
    int lo[4] __attribute__((aligned(16))), hi[4] __attribute__((aligned(16)));
    const short vector[8] __attribute__((aligned(16))) = {x, y, z, x, y, z, x, y};
    __asm__ volatile ("lq $8, 0(%0)\n\tlq $9, 0(%1)\n\t"
                      "pmulth $0, $8, $9\n\tpmflo $8\n\tpmfhi $9\n\t"
                      "sq $8, 0(%2)\n\tsq $9, 0(%3)"
                      :: "r"(&C[base]), "r"(vector), "r"(lo), "r"(hi)
                      : "$8", "$9", "hi", "lo", "memory");
    out[0] = A(1, A(1, A(1, (t[0] << 12) + lo[0]) + lo[1]) + hi[0]);
    out[1] = A(2, A(2, A(2, (t[1] << 12) + hi[1]) + lo[2]) + lo[3]);
    out[2] = A(3, A(3, A(3, (t[2] << 12) + hi[2]) + hi[3]) + MAT(base, 2, 2) * z);
#else
    int i;
    for (i = 0; i < 3; i++)
        out[i] = A(i+1, A(i+1, A(i+1, (t[i] << 12) + MAT(base,i,0)*x) + MAT(base,i,1)*y) + MAT(base,i,2)*z);
#endif
}

static void rtp(int n, int sf, int lm, int last)
{
    s64 m1, m2, m3;
    long div;
    s64 mac0;
    int sh = sf ? 12 : 0;

    const s64 translation[3] = {C[5], C[6], C[7]};
    s64 position[3];
    transform_rows(0, VX(n), VY(n), VZ(n), translation, position);
    m1 = position[0];
    m2 = position[1];
    m3 = position[2];

    D[25] = (long)(m1 >> sh);
    D[26] = (long)(m2 >> sh);
    D[27] = (long)(m3 >> sh);
    D[9]  = limB(1, D[25], lm);
    D[10] = limB(2, D[26], lm);
    /* IR3 quirk: the value saturates from MAC3, the flag is judged on MAC3 >> 12 */
    {
        s64 v = D[27];
        s64 lo = lm ? 0 : -0x8000;
        s64 fz = m3 >> 12;
        if (fz < -0x8000 || fz > 0x7FFF)
            FLAG |= 1L << 22;
        D[11] = (long)(v < lo ? lo : v > 0x7FFF ? 0x7FFF : v);
    }

    push_sz(limD(m3 >> 12));
    div = (long)gte_divide(H_REG, SZ(3));

    mac0 = F((s64)div * IR(1) + OFX_REG);
    {
        long x = limG(0, mac0 >> 16);
        mac0 = F((s64)div * IR(2) + OFY_REG);
        push_sxy(x, limG(1, mac0 >> 16));
    }
    if (last) {
        mac0 = F((s64)div * DQA_REG + DQB_REG);
        D[24] = (long)mac0;
        D[8] = limH(mac0 >> 12);
    }
}

static void nclip(void)
{
    s64 v = (s64)SXn(0) * SYn(1) + (s64)SXn(1) * SYn(2) + (s64)SXn(2) * SYn(0)
          - (s64)SXn(0) * SYn(2) - (s64)SXn(1) * SYn(0) - (s64)SXn(2) * SYn(1);
    D[24] = (long)F(v);
}

static void avsz3(void)
{
    s64 v = F((s64)ZSF3_REG * ((s64)SZ(1) + SZ(2) + SZ(3)));
    D[24] = (long)v;
    D[7] = limD(v >> 12);
}

static void avsz4(void)
{
    s64 v = F((s64)ZSF4_REG * ((s64)SZ(0) + SZ(1) + SZ(2) + SZ(3)));
    D[24] = (long)v;
    D[7] = limD(v >> 12);
}

/* MVMVA core: out = (T << 12) + M * V, with M/V/T selected by register bases */
static void mvmva_core(int mat, const short v[3], const s64 t[3], int sf, int lm)
{
    s64 m[3];
    transform_rows(mat, v[0], v[1], v[2], t, m);
    set_mac_ir(m[0], m[1], m[2], sf, lm);
}

static void transform(int base, int vector, int translation, int sf, int lm)
{
    short v[3];
    s64 t[3] = {0, 0, 0};
    if (vector == 3) {
        v[0] = IR(1); v[1] = IR(2); v[2] = IR(3);
    } else {
        v[0] = VX(vector); v[1] = VY(vector); v[2] = VZ(vector);
    }
    if (translation >= 0) {
        t[0] = C[translation]; t[1] = C[translation + 1]; t[2] = C[translation + 2];
    }
    mvmva_core(base, v, t, sf, lm);
}

static void op(int sf, int lm)
{
    s64 d1 = MAT(0, 0, 0), d2 = MAT(0, 1, 1), d3 = MAT(0, 2, 2);
    s64 m1 = A(1, (s64)IR(3) * d2 - (s64)IR(2) * d3);
    s64 m2 = A(2, (s64)IR(1) * d3 - (s64)IR(3) * d1);
    s64 m3 = A(3, (s64)IR(2) * d1 - (s64)IR(1) * d2);
    set_mac_ir(m1, m2, m3, sf, lm);
}

static void sqr(int sf, int lm)
{
    set_mac_ir((s64)IR(1) * IR(1), (s64)IR(2) * IR(2), (s64)IR(3) * IR(3), sf, lm);
}

/* depth-cue interpolation of unshifted MAC values m[] towards the far colour; then push */
static void interp_push(s64 m[3], int sf, int lm)
{
    int i, sh = sf ? 12 : 0;
    long ir[3];
    s64 fc[3] = { C[21], C[22], C[23] };
    for (i = 0; i < 3; i++)
        ir[i] = limB(i + 1, A(i + 1, (fc[i] << 12) - m[i]) >> sh, 0);
    for (i = 0; i < 3; i++)
        m[i] = A(i + 1, (s64)ir[i] * IR(0) + m[i]);
    set_mac_ir(m[0], m[1], m[2], sf, lm);
    push_color();
}

static void finish_push(s64 m[3], int sf, int lm)
{
    set_mac_ir(A(1, m[0]), A(2, m[1]), A(3, m[2]), sf, lm);
    push_color();
}

static void rgbc(long rgb, s64 *r, s64 *g, s64 *b)
{
    *r = (unsigned char)rgb;
    *g = (unsigned char)(rgb >> 8);
    *b = (unsigned char)(rgb >> 16);
}

/* normal-colour core: IR = LLM * V(n); IR = BK + LCM * IR; mode 0 NC, 1 NCC, 2 NCD */
static void nc_core(int n, int sf, int lm, int kind)
{
    short v[3];
    s64 t0[3] = { 0, 0, 0 };
    s64 bk[3] = { C[13], C[14], C[15] };
    s64 m[3], r, g, b;

    if (n >= 0) { v[0] = VX(n); v[1] = VY(n); v[2] = VZ(n); }
    else { v[0] = IR(1); v[1] = IR(2); v[2] = IR(3); }
    if (n >= 0) {
        mvmva_core(8, v, t0, sf, lm);
    }
    v[0] = IR(1); v[1] = IR(2); v[2] = IR(3);
    mvmva_core(16, v, bk, sf, lm);

    if (kind == 0) {
        push_color();
        return;
    }
    rgbc(D[6], &r, &g, &b);
    m[0] = ((s64)r * IR(1)) << 4;
    m[1] = ((s64)g * IR(2)) << 4;
    m[2] = ((s64)b * IR(3)) << 4;
    if (kind == 1)
        finish_push(m, sf, lm);
    else
        interp_push(m, sf, lm);
}

static void dpcs(long rgb, int sf, int lm)
{
    s64 m[3], r, g, b;
    rgbc(rgb, &r, &g, &b);
    m[0] = r << 16;
    m[1] = g << 16;
    m[2] = b << 16;
    interp_push(m, sf, lm);
}

static void dcpl(int sf, int lm)
{
    s64 m[3], r, g, b;
    rgbc(D[6], &r, &g, &b);
    m[0] = ((s64)r * IR(1)) << 4;
    m[1] = ((s64)g * IR(2)) << 4;
    m[2] = ((s64)b * IR(3)) << 4;
    interp_push(m, sf, lm);
}

static void intpl(int sf, int lm)
{
    s64 m[3];
    m[0] = (s64)IR(1) << 12;
    m[1] = (s64)IR(2) << 12;
    m[2] = (s64)IR(3) << 12;
    interp_push(m, sf, lm);
}

static void gpf(int sf, int lm)
{
    s64 m[3];
    m[0] = (s64)IR(0) * IR(1);
    m[1] = (s64)IR(0) * IR(2);
    m[2] = (s64)IR(0) * IR(3);
    finish_push(m, sf, lm);
}

static void gpl(int sf, int lm)
{
    int sh = sf ? 12 : 0;
    s64 m[3];
    m[0] = A(1, ((s64)D[25] << sh) + (s64)IR(0) * IR(1));
    m[1] = A(2, ((s64)D[26] << sh) + (s64)IR(0) * IR(2));
    m[2] = A(3, ((s64)D[27] << sh) + (s64)IR(0) * IR(3));
    finish_push(m, sf, lm);
}

static void finish_flags(void)
{
    if (FLAG & 0x7F87E000L) FLAG |= (long)0x80000000UL;
}

void ps2_geom_rtps(void)
{
    FLAG = 0;
    rtp(0, 1, 0, 1);
    finish_flags();
}

void ps2_geom_rtpt(void)
{
    FLAG = 0;
    rtp(0, 1, 0, 0);
    rtp(1, 1, 0, 0);
    rtp(2, 1, 0, 1);
    finish_flags();
}

void ps2_geom_nclip(void)
{
    FLAG = 0;
    nclip();
    finish_flags();
}

void ps2_geom_avsz3(void)
{
    FLAG = 0;
    avsz3();
    finish_flags();
}

void ps2_geom_avsz4(void)
{
    FLAG = 0;
    avsz4();
    finish_flags();
}

void ps2_geom_op0(void)
{
    FLAG = 0;
    op(0, 0);
    finish_flags();
}

void ps2_geom_op12(void)
{
    FLAG = 0;
    op(1, 0);
    finish_flags();
}

void ps2_geom_sqr0(void)
{
    FLAG = 0;
    sqr(0, 1);
    finish_flags();
}

void ps2_geom_sqr12(void)
{
    FLAG = 0;
    sqr(1, 1);
    finish_flags();
}

void ps2_geom_dpcs(void)
{
    FLAG = 0;
    dpcs(D[6], 1, 0);
    finish_flags();
}

void ps2_geom_dpct(void)
{
    FLAG = 0;
    dpcs(D[20], 1, 0);
    dpcs(D[20], 1, 0);
    dpcs(D[20], 1, 0);
    finish_flags();
}

void ps2_geom_intpl(void)
{
    FLAG = 0;
    intpl(1, 0);
    finish_flags();
}

void ps2_geom_dcpl(void)
{
    FLAG = 0;
    dcpl(1, 0);
    finish_flags();
}

void ps2_geom_ncs(void)
{
    FLAG = 0;
    nc_core(0, 1, 1, 0);
    finish_flags();
}

void ps2_geom_nct(void)
{
    FLAG = 0;
    nc_core(0, 1, 1, 0);
    nc_core(1, 1, 1, 0);
    nc_core(2, 1, 1, 0);
    finish_flags();
}

void ps2_geom_ncds(void)
{
    FLAG = 0;
    nc_core(0, 1, 1, 2);
    finish_flags();
}

void ps2_geom_ncdt(void)
{
    FLAG = 0;
    nc_core(0, 1, 1, 2);
    nc_core(1, 1, 1, 2);
    nc_core(2, 1, 1, 2);
    finish_flags();
}

void ps2_geom_nccs(void)
{
    FLAG = 0;
    nc_core(0, 1, 1, 1);
    finish_flags();
}

void ps2_geom_ncct(void)
{
    FLAG = 0;
    nc_core(0, 1, 1, 1);
    nc_core(1, 1, 1, 1);
    nc_core(2, 1, 1, 1);
    finish_flags();
}

void ps2_geom_cc(void)
{
    FLAG = 0;
    nc_core(-1, 1, 1, 1);
    finish_flags();
}

void ps2_geom_cdp(void)
{
    FLAG = 0;
    nc_core(-1, 1, 1, 2);
    finish_flags();
}

void ps2_geom_gpf0(void)
{
    FLAG = 0;
    gpf(0, 0);
    finish_flags();
}

void ps2_geom_gpf12(void)
{
    FLAG = 0;
    gpf(1, 0);
    finish_flags();
}

void ps2_geom_gpl0(void)
{
    FLAG = 0;
    gpl(0, 0);
    finish_flags();
}

void ps2_geom_gpl12(void)
{
    FLAG = 0;
    gpl(1, 0);
    finish_flags();
}

void ps2_geom_rt(void)
{
    FLAG = 0;
    transform(0, 0, 5, 1, 0);
    finish_flags();
}

void ps2_geom_rtv0tr(void)
{
    FLAG = 0;
    transform(0, 0, 5, 1, 0);
    finish_flags();
}

void ps2_geom_rtv0(void)
{
    FLAG = 0;
    transform(0, 0, -1, 1, 0);
    finish_flags();
}

void ps2_geom_rtv1(void)
{
    FLAG = 0;
    transform(0, 1, -1, 1, 0);
    finish_flags();
}

void ps2_geom_rtv2(void)
{
    FLAG = 0;
    transform(0, 2, -1, 1, 0);
    finish_flags();
}

void ps2_geom_rtir(void)
{
    FLAG = 0;
    transform(0, 3, -1, 1, 0);
    finish_flags();
}

void ps2_geom_rtir0(void)
{
    FLAG = 0;
    transform(0, 3, -1, 0, 0);
    finish_flags();
}

void ps2_geom_llv0(void)
{
    FLAG = 0;
    transform(8, 0, -1, 1, 1);
    finish_flags();
}

void ps2_geom_llir(void)
{
    FLAG = 0;
    transform(8, 3, -1, 1, 0);
    finish_flags();
}

void ps2_geom_lcv0(void)
{
    FLAG = 0;
    transform(16, 0, -1, 1, 0);
    finish_flags();
}

void ps2_geom_lcir(void)
{
    FLAG = 0;
    transform(16, 3, -1, 1, 0);
    finish_flags();
}

void ps2_geom_lcv0bk(void)
{
    FLAG = 0;
    transform(16, 0, 5, 1, 0);
    finish_flags();
}
/* ---------------------------------------------------------------- loads --- */

static void load_matrix(int base, const MATRIX *m)
{
    C[base + 0] = pack16(m->m[0][0], m->m[0][1]);
    C[base + 1] = pack16(m->m[0][2], m->m[1][0]);
    C[base + 2] = pack16(m->m[1][1], m->m[1][2]);
    C[base + 3] = pack16(m->m[2][0], m->m[2][1]);
    C[base + 4] = m->m[2][2];
}

static void store_matrix(int base, MATRIX *m)
{
    int r, c;
    for (r = 0; r < 3; r++)
        for (c = 0; c < 3; c++)
            m->m[r][c] = MAT(base, r, c);
}

static void load_sv(int reg, const void *p)
{
    const SVECTOR *v = (const SVECTOR *)p;
    D[reg] = pack16(v->vx, v->vy);
    D[reg + 1] = v->vz;
}

void psxgte_ldv0(const void *v) { load_sv(0, v); }
void psxgte_ldv1(const void *v) { load_sv(2, v); }
void psxgte_ldv2(const void *v) { load_sv(4, v); }
void psxgte_ldv3(const void *v0, const void *v1, const void *v2) { load_sv(0, v0); load_sv(2, v1); load_sv(4, v2); }
void psxgte_ldv3c(const void *v) { const SVECTOR *s = (const SVECTOR *)v; load_sv(0, &s[0]); load_sv(2, &s[1]); load_sv(4, &s[2]); }
void psxgte_ldlv0(const void *v)
{
    const VECTOR *l = (const VECTOR *)v;
    D[0] = pack16(l->vx, l->vy);
    D[1] = lo16(l->vz);
}
void psxgte_ldsv(const void *v) { const SVECTOR *s = (const SVECTOR *)v; D[9] = s->vx; D[10] = s->vy; D[11] = s->vz; }
void psxgte_ldclmv(const void *m)
{
    const short *p = (const short *)m; /* one matrix column: elements 0, 3, 6 */
    D[9] = p[0]; D[10] = p[3]; D[11] = p[6];
}
void psxgte_ldrgb(const void *c) { D[6] = *(const long *)c; }
void psxgte_ldrgb3(const void *c0, const void *c1, const void *c2)
{ D[20] = *(const long *)c0; D[21] = *(const long *)c1; D[22] = *(const long *)c2; D[6] = D[22]; }
void psxgte_ldlvl(const void *v) { const VECTOR *l = (const VECTOR *)v; D[9] = lo16(l->vx); D[10] = lo16(l->vy); D[11] = lo16(l->vz); }
void psxgte_lddp(long p) { D[8] = lo16(p); }
void psxgte_ldIR0(long ir0) { D[8] = lo16(ir0); }
void psxgte_ldsxy3(long s0, long s1, long s2) { D[12] = s0; D[13] = s1; D[14] = s2; D[15] = s2; }
void psxgte_ldsxy3c(const void *p) { const long *l = (const long *)p; psxgte_ldsxy3(l[0], l[1], l[2]); }
void psxgte_ldsz3(long z0, long z1, long z2) { D[17] = (unsigned short)z0; D[18] = (unsigned short)z1; D[19] = (unsigned short)z2; }
void psxgte_ldsz4(long z0, long z1, long z2, long z3)
{ D[16] = (unsigned short)z0; D[17] = (unsigned short)z1; D[18] = (unsigned short)z2; D[19] = (unsigned short)z3; }
void psxgte_ldotz(long otz) { D[7] = (unsigned short)otz; }

/* ---------------------------------------------------------------- stores --- */

void psxgte_stsxy(void *p) { *(long *)p = D[14]; }
void psxgte_stsxy3(void *p0, void *p1, void *p2) { *(long *)p0 = D[12]; *(long *)p1 = D[13]; *(long *)p2 = D[14]; }
/* the _ft3/_gt3/_ft4/_gt4 forms write straight into a primitive's x0/x1/x2 words */
void psxgte_stsxy3_ft3(void *prim) { POLY_FT3 *p = prim; *(long *)&p->x0 = D[12]; *(long *)&p->x1 = D[13]; *(long *)&p->x2 = D[14]; }
void psxgte_stsxy3_gt3(void *prim) { POLY_GT3 *p = prim; *(long *)&p->x0 = D[12]; *(long *)&p->x1 = D[13]; *(long *)&p->x2 = D[14]; }
void psxgte_stsxy3_ft4(void *prim) { POLY_FT4 *p = prim; *(long *)&p->x0 = D[12]; *(long *)&p->x1 = D[13]; *(long *)&p->x2 = D[14]; }
void psxgte_stsxy3_gt4(void *prim) { POLY_GT4 *p = prim; *(long *)&p->x0 = D[12]; *(long *)&p->x1 = D[13]; *(long *)&p->x2 = D[14]; }
void psxgte_stsz(void *p) { *(long *)p = (unsigned short)D[19]; }
void psxgte_stotz(void *p) { *(long *)p = (unsigned short)D[7]; }
void psxgte_stopz(void *p) { *(long *)p = D[24]; }
void psxgte_stszotz(void *p) { *(long *)p = (long)((unsigned short)D[19] >> 2); }
void psxgte_stsv(void *p) { SVECTOR *s = p; s->vx = IR(1); s->vy = IR(2); s->vz = IR(3); }
void psxgte_stlvl(void *p) { VECTOR *l = p; l->vx = IR(1); l->vy = IR(2); l->vz = IR(3); }
void psxgte_stlvnl(void *p) { VECTOR *l = p; l->vx = D[25]; l->vy = D[26]; l->vz = D[27]; }
void psxgte_stclmv(void *m) { short *p = m; p[0] = IR(1); p[3] = IR(2); p[6] = IR(3); }
void psxgte_strgb(void *p) { *(long *)p = D[22]; }
void psxgte_strgb3(void *p0, void *p1, void *p2) { *(long *)p0 = D[20]; *(long *)p1 = D[21]; *(long *)p2 = D[22]; }
/* swc2 of whole RGB FIFO words (code byte included) into the primitives' colour words */
void psxgte_strgb3_gt3(void *prim)
{
    POLY_GT3 *p = prim;
    *(long *)&p->r0 = D[20];
    *(long *)&p->r1 = D[21];
    *(long *)&p->r2 = D[22];
}
void psxgte_strgb3_gt4(void *prim)
{
    POLY_GT4 *p = prim;
    *(long *)&p->r0 = D[20];
    *(long *)&p->r1 = D[21];
    *(long *)&p->r2 = D[22];
}
void psxgte_stflg(void *p) { *(long *)p = FLAG; }

/* ---------------------------------------------------------------- control registers --- */

void psxgte_SetRotMatrix(const void *m) { load_matrix(0, (const MATRIX *)m); }
void psxgte_SetTransMatrix(const void *m) { const MATRIX *mm = m; C[5] = mm->t[0]; C[6] = mm->t[1]; C[7] = mm->t[2]; }
void psxgte_SetLightMatrix(const void *m) { load_matrix(8, (const MATRIX *)m); }
void psxgte_SetColorMatrix(const void *m) { load_matrix(16, (const MATRIX *)m); }
void psxgte_SetBackColor(long r, long g, long b) { C[13] = r << 4; C[14] = g << 4; C[15] = b << 4; }
void psxgte_SetFarColor(long r, long g, long b) { C[21] = r << 4; C[22] = g << 4; C[23] = b << 4; }
void psxgte_SetGeomOffset(long x, long y) { C[24] = x << 16; C[25] = y << 16; }
void psxgte_SetGeomScreen(long h) { C[26] = h; }
void psxgte_ReadRotMatrix(void *m) { MATRIX *mm = m; store_matrix(0, mm); mm->t[0] = C[5]; mm->t[1] = C[6]; mm->t[2] = C[7]; }

/* ---------------------------------------------------------------- GTEMAC sequences --- */

/* gte_ApplyRotMatrix: ldv0; rtv0; stlvnl */
void psxgte_ApplyRotMatrix(const void *v, void *out)
{
    psxgte_ldv0(v);
    ps2_geom_rtv0();
    psxgte_stlvnl(out);
}

/* gte_MulMatrix0(m0, m1, m2): RT = m0; m2 = m0 * m1 column by column through rtir */
void psxgte_MulMatrix0(const void *m0, const void *m1, void *out)
{
    int c;
    MATRIX tmp;
    psxgte_SetRotMatrix(m0);
    for (c = 0; c < 3; c++) {
        psxgte_ldclmv(&((const MATRIX *)m1)->m[0][c]);
        ps2_geom_rtir();
        psxgte_stclmv(&tmp.m[0][c]);
    }
    for (c = 0; c < 9; c++)
        ((MATRIX *)out)->m[c / 3][c % 3] = tmp.m[c / 3][c % 3];
}

/* gte_LoadAverageShort12(v0, v1, p0, p1, out): out = (v0 * p0 + v1 * p1) >> 12 */
void psxgte_LoadAverageShort12(const void *v0, const void *v1, long p0, long p1, void *out)
{
    psxgte_ldsv(v0);
    psxgte_lddp(p0);
    ps2_geom_gpf12();
    psxgte_ldsv(v1);
    psxgte_lddp(p1);
    ps2_geom_gpl12();
    psxgte_stsv(out);
}
