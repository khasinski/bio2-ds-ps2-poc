/*
 *  PS2 port: LIBGTE (geometry library), fixed point 4096 = 1.0.
 *
 *  Implemented the way PSY-Q's libgte does it: the matrix/vector helpers that use the GTE in
 *  the real library go through the software GTE (ps2/src/mock/gte_inline.c), including the
 *  side effect of overwriting the GTE rotation matrix (MulMatrix*, ApplyMatrix*, CompMatrix*
 *  load their matrix into RT as on the PS1). Trigonometry uses tables built from the same
 *  formulas as libgte's rsin/ratan tables.
 *
 *  Deviations: the sine and arctangent tables are generated (rounded) rather than copied from
 *  the SDK, so a few entries may differ by 1 from libgte; SquareRoot0/12 and VectorNormal*
 *  are exact integer computations instead of the GTE LZC + table method (results can differ in
 *  the last bit); DivideGT3 does not subdivide (see below).
 */
#include <math.h>
#include <LIBGTE.H>
#include <LIBGPU.H>

typedef long long s64;

#define FIXED(x) ((x) >> 12)

/* ---------------------------------------------------------------- tables --- */

static short sin_tbl[4096];
static short atan_tbl[1025];
static int tables_ready;

static void build_tables(void)
{
    int i;
    for (i = 0; i < 4096; i++) {
        double v = sin((double)i * (2.0 * 3.14159265358979323846) / 4096.0) * 4096.0;
        sin_tbl[i] = (short)(v < 0 ? -(long)(-v + 0.5) : (long)(v + 0.5));
    }
    for (i = 0; i <= 1024; i++) {
        double v = atan((double)i / 1024.0) * 4096.0 / (2.0 * 3.14159265358979323846);
        atan_tbl[i] = (short)(long)(v + 0.5);
    }
    tables_ready = 1;
}

int rsin(int a)
{
    if (!tables_ready)
        build_tables();
    if (a < 0)
        return -sin_tbl[(-a) & 0xFFF];
    return sin_tbl[a & 0xFFF];
}

int rcos(int a)
{
    if (!tables_ready)
        build_tables();
    if (a < 0)
        a = -a;
    return sin_tbl[(a + 0x400) & 0xFFF];
}

int csin(int a) { return rsin(a); }
int ccos(int a) { return rcos(a); }

long ratan2(long y, long x)
{
    long v;
    unsigned long ang;
    int xneg = x < 0, yneg = y < 0;
    if (!tables_ready)
        build_tables();
    if (x == 0 && y == 0)
        return 0;
    if (x < 0) x = -x;
    if (y < 0) y = -y;
    if (y < x) {
        if (((unsigned long)y & 0x7FE00000UL) == 0)
            ang = (unsigned long)((y * 1024) / x);
        else
            ang = (unsigned long)(y / (x >> 10));
        v = atan_tbl[ang > 1024 ? 1024 : ang];
    } else {
        if (((unsigned long)x & 0x7FE00000UL) == 0)
            ang = (unsigned long)((x * 1024) / y);
        else
            ang = (unsigned long)(x / (y >> 10));
        v = 1024 - atan_tbl[ang > 1024 ? 1024 : ang];
    }
    if (xneg)
        v = 2048 - v;
    if (yneg)
        v = -v;
    return v;
}

/* arctangent of a 4.12 tangent value, result in 4096-per-circle units (-1024..1024) */
long catan(long a) { return ratan2(a, 4096); }

/* ---------------------------------------------------------------- GTE setup --- */

void InitGeom(void)
{
    if (!tables_ready)
        build_tables();
    gte_SetGeomOffset(0, 0);
    gte_SetGeomScreen(1000);
    psx_gte.c[27] = -98;         /* DQA */
    psx_gte.c[28] = 0x1400000;   /* DQB */
    psx_gte.c[29] = 0x155;       /* ZSF3 = 1024/3 */
    psx_gte.c[30] = 0x100;       /* ZSF4 = 1024/4 */
}

void SetRotMatrix(MATRIX *m) { gte_SetRotMatrix(m); }
void SetTransMatrix(MATRIX *m) { gte_SetTransMatrix(m); }
void SetLightMatrix(MATRIX *m) { gte_SetLightMatrix(m); }
void SetColorMatrix(MATRIX *m) { gte_SetColorMatrix(m); }
void SetBackColor(long rbk, long gbk, long bbk) { gte_SetBackColor(rbk, gbk, bbk); }
void SetFarColor(long rfc, long gfc, long bfc) { gte_SetFarColor(rfc, gfc, bfc); }
void SetGeomOffset(long ofx, long ofy) { gte_SetGeomOffset(ofx, ofy); }
void SetGeomScreen(long h) { gte_SetGeomScreen(h); }
void ReadRotMatrix(MATRIX *m) { gte_ReadRotMatrix(m); }

/* ---------------------------------------------------------------- matrix products --- */

MATRIX *MulMatrix0(MATRIX *m0, MATRIX *m1, MATRIX *m2) { gte_MulMatrix0(m0, m1, m2); return m2; }
MATRIX *MulMatrix(MATRIX *m0, MATRIX *m1) { gte_MulMatrix0(m0, m1, m0); return m0; }
MATRIX *MulMatrix2(MATRIX *m0, MATRIX *m1) { gte_MulMatrix0(m0, m1, m1); return m1; }

VECTOR *ApplyMatrix(MATRIX *m, SVECTOR *v0, VECTOR *v1)
{
    gte_SetRotMatrix(m);
    gte_ldv0(v0);
    gte_rtv0();
    gte_stlvnl(v1);
    return v1;
}

SVECTOR *ApplyMatrixSV(MATRIX *m, SVECTOR *v0, SVECTOR *v1)
{
    gte_SetRotMatrix(m);
    gte_ldv0(v0);
    gte_rtv0();
    gte_stsv(v1);
    return v1;
}

VECTOR *ApplyRotMatrix(SVECTOR *v0, VECTOR *v1) { gte_ApplyRotMatrix(v0, v1); return v1; }

/* long vector through the current RT: split into 15-bit low part and high part, as libgte */
static void apply_rt_long(VECTOR *v0, VECTOR *v1)
{
    VECTOR hi, lo, rh, rl;
    hi.vx = v0->vx >> 15; hi.vy = v0->vy >> 15; hi.vz = v0->vz >> 15;
    lo.vx = v0->vx & 0x7FFF; lo.vy = v0->vy & 0x7FFF; lo.vz = v0->vz & 0x7FFF;
    gte_ldlvl(&hi);
    gte_rtir_sf0();
    gte_stlvnl(&rh);
    gte_ldlvl(&lo);
    gte_rtir();
    gte_stlvnl(&rl);
    v1->vx = (rh.vx << 3) + rl.vx;
    v1->vy = (rh.vy << 3) + rl.vy;
    v1->vz = (rh.vz << 3) + rl.vz;
}

VECTOR *ApplyMatrixLV(MATRIX *m, VECTOR *v0, VECTOR *v1)
{
    VECTOR in = *v0;
    gte_SetRotMatrix(m);
    apply_rt_long(&in, v1);
    return v1;
}

VECTOR *ApplyRotMatrixLV(VECTOR *v0, VECTOR *v1)
{
    VECTOR in = *v0;
    apply_rt_long(&in, v1);
    return v1;
}

/* m2 = m0 * m1 (rotation); t2 = m0 * t1 + t0 */
MATRIX *CompMatrix(MATRIX *m0, MATRIX *m1, MATRIX *m2)
{
    VECTOR t1, t;
    MATRIX a = *m0;
    t1.vx = m1->t[0]; t1.vy = m1->t[1]; t1.vz = m1->t[2];
    gte_MulMatrix0(&a, m1, m2);
    ApplyMatrixLV(&a, &t1, &t);
    m2->t[0] = t.vx + a.t[0];
    m2->t[1] = t.vy + a.t[1];
    m2->t[2] = t.vz + a.t[2];
    return m2;
}

MATRIX *CompMatrixLV(MATRIX *m0, MATRIX *m1, MATRIX *m2) { return CompMatrix(m0, m1, m2); }

/* ---------------------------------------------------------------- rotations --- */

/* RotMatrix: m = Rx * Ry * Rz, built with the sum/difference-angle identities libgte uses */
MATRIX *RotMatrix(SVECTOR *r, MATRIX *m)
{
    int c0 = rcos(r->vx), c1 = rcos(r->vy), c2 = rcos(r->vz);
    int s0 = rsin(r->vx), s1 = rsin(r->vy), s2 = rsin(r->vz);
    int s2p0 = rsin(r->vz + r->vx), s2m0 = rsin(r->vz - r->vx);
    int c2p0 = rcos(r->vz + r->vx), c2m0 = rcos(r->vz - r->vx);
    int s2c0 = (s2p0 + s2m0) / 2;
    int c2s0 = (s2p0 - s2m0) / 2;
    int s2s0 = (c2m0 - c2p0) / 2;
    int c2c0 = (c2m0 + c2p0) / 2;

    m->m[0][0] = (short)FIXED(c2 * c1);
    m->m[1][0] = (short)(s2c0 + FIXED(c2s0 * s1));
    m->m[2][0] = (short)(s2s0 - FIXED(c2c0 * s1));
    m->m[0][1] = (short)-FIXED(s2 * c1);
    m->m[1][1] = (short)(c2c0 - FIXED(s2s0 * s1));
    m->m[2][1] = (short)(c2s0 + FIXED(s2c0 * s1));
    m->m[0][2] = (short)s1;
    m->m[1][2] = (short)-FIXED(c1 * s0);
    m->m[2][2] = (short)FIXED(c1 * c0);
    return m;
}

/* RotMatrixYXZ: m = Ry * Rx * Rz */
MATRIX *RotMatrixYXZ(SVECTOR *r, MATRIX *m)
{
    int cx = rcos(r->vx), cy = rcos(r->vy), cz = rcos(r->vz);
    int sx = rsin(r->vx), sy = rsin(r->vy), sz = rsin(r->vz);
    int sysx = FIXED(sy * sx), cysx = FIXED(cy * sx);

    m->m[0][0] = (short)(FIXED(cy * cz) + FIXED(sysx * sz));
    m->m[0][1] = (short)(FIXED(sysx * cz) - FIXED(cy * sz));
    m->m[0][2] = (short)FIXED(sy * cx);
    m->m[1][0] = (short)FIXED(cx * sz);
    m->m[1][1] = (short)FIXED(cx * cz);
    m->m[1][2] = (short)-sx;
    m->m[2][0] = (short)(FIXED(cysx * sz) - FIXED(sy * cz));
    m->m[2][1] = (short)(FIXED(sy * sz) + FIXED(cysx * cz));
    m->m[2][2] = (short)FIXED(cy * cx);
    return m;
}

/* RotMatrixZYX: m = Rz * Ry * Rx */
MATRIX *RotMatrixZYX(SVECTOR *r, MATRIX *m)
{
    int cx = rcos(r->vx), cy = rcos(r->vy), cz = rcos(r->vz);
    int sx = rsin(r->vx), sy = rsin(r->vy), sz = rsin(r->vz);
    int czsy = FIXED(cz * sy), szsy = FIXED(sz * sy);

    m->m[0][0] = (short)FIXED(cz * cy);
    m->m[0][1] = (short)(FIXED(czsy * sx) - FIXED(sz * cx));
    m->m[0][2] = (short)(FIXED(sz * sx) + FIXED(czsy * cx));
    m->m[1][0] = (short)FIXED(sz * cy);
    m->m[1][1] = (short)(FIXED(cz * cx) + FIXED(szsy * sx));
    m->m[1][2] = (short)(FIXED(szsy * cx) - FIXED(cz * sx));
    m->m[2][0] = (short)-sy;
    m->m[2][1] = (short)FIXED(cy * sx);
    m->m[2][2] = (short)FIXED(cy * cx);
    return m;
}

/* RotMatrixX/Y/Z: m = R(axis, r) * m */
MATRIX *RotMatrixX(long r, MATRIX *m)
{
    int s = rsin((int)r), c = rcos((int)r), i;
    for (i = 0; i < 3; i++) {
        int t1 = m->m[1][i], t2 = m->m[2][i];
        m->m[1][i] = (short)FIXED(t1 * c - t2 * s);
        m->m[2][i] = (short)FIXED(t1 * s + t2 * c);
    }
    return m;
}

MATRIX *RotMatrixY(long r, MATRIX *m)
{
    int s = rsin((int)r), c = rcos((int)r), i;
    for (i = 0; i < 3; i++) {
        int t0 = m->m[0][i], t2 = m->m[2][i];
        m->m[0][i] = (short)FIXED(t0 * c + t2 * s);
        m->m[2][i] = (short)FIXED(-t0 * s + t2 * c);
    }
    return m;
}

MATRIX *RotMatrixZ(long r, MATRIX *m)
{
    int s = rsin((int)r), c = rcos((int)r), i;
    for (i = 0; i < 3; i++) {
        int t0 = m->m[0][i], t1 = m->m[1][i];
        m->m[0][i] = (short)FIXED(t0 * c - t1 * s);
        m->m[1][i] = (short)FIXED(t0 * s + t1 * c);
    }
    return m;
}

MATRIX *TransMatrix(MATRIX *m, VECTOR *v)
{
    m->t[0] = v->vx;
    m->t[1] = v->vy;
    m->t[2] = v->vz;
    return m;
}

/* scales column j by v[j] */
MATRIX *ScaleMatrix(MATRIX *m, VECTOR *v)
{
    int i;
    for (i = 0; i < 3; i++) {
        m->m[i][0] = (short)FIXED(m->m[i][0] * v->vx);
        m->m[i][1] = (short)FIXED(m->m[i][1] * v->vy);
        m->m[i][2] = (short)FIXED(m->m[i][2] * v->vz);
    }
    return m;
}

/* scales row i by v[i] */
MATRIX *ScaleMatrixL(MATRIX *m, VECTOR *v)
{
    int j;
    for (j = 0; j < 3; j++) {
        m->m[0][j] = (short)FIXED(m->m[0][j] * v->vx);
        m->m[1][j] = (short)FIXED(m->m[1][j] * v->vy);
        m->m[2][j] = (short)FIXED(m->m[2][j] * v->vz);
    }
    return m;
}

MATRIX *TransposeMatrix(MATRIX *m0, MATRIX *m1)
{
    MATRIX t = *m0;
    int i, j;
    for (i = 0; i < 3; i++)
        for (j = 0; j < 3; j++)
            m1->m[i][j] = t.m[j][i];
    return m1;
}

/* ---------------------------------------------------------------- vectors --- */

static unsigned long long isqrt64(unsigned long long v)
{
    unsigned long long r = 0, bit = 1ULL << 62;
    while (bit > v)
        bit >>= 2;
    while (bit) {
        if (v >= r + bit) {
            v -= r + bit;
            r = (r >> 1) + bit;
        } else {
            r >>= 1;
        }
        bit >>= 2;
    }
    return r;
}

long SquareRoot0(long a) { return a <= 0 ? 0 : (long)isqrt64((unsigned long long)a); }
long SquareRoot12(long a) { return a <= 0 ? 0 : (long)isqrt64((unsigned long long)a << 12); }

static void normalize3(s64 x, s64 y, s64 z, long out[3])
{
    unsigned long long len = isqrt64((unsigned long long)(x * x + y * y + z * z));
    if (len == 0) {
        out[0] = out[1] = out[2] = 0;
        return;
    }
    out[0] = (long)((x << 12) / (s64)len);
    out[1] = (long)((y << 12) / (s64)len);
    out[2] = (long)((z << 12) / (s64)len);
}

void VectorNormal(VECTOR *v0, VECTOR *v1)
{
    long o[3];
    normalize3(v0->vx, v0->vy, v0->vz, o);
    v1->vx = o[0]; v1->vy = o[1]; v1->vz = o[2];
}

void VectorNormalS(VECTOR *v0, SVECTOR *v1)
{
    long o[3];
    normalize3(v0->vx, v0->vy, v0->vz, o);
    v1->vx = (short)o[0]; v1->vy = (short)o[1]; v1->vz = (short)o[2];
}

void VectorNormalSS(SVECTOR *v0, SVECTOR *v1)
{
    long o[3];
    normalize3(v0->vx, v0->vy, v0->vz, o);
    v1->vx = (short)o[0]; v1->vy = (short)o[1]; v1->vz = (short)o[2];
}

/* v2 = v0 x v1. libgte feeds the 16-bit parts through the GTE OP command (sf=0 / sf=1);
 * the result comes from MAC, so only the inputs are narrowed. RT is not disturbed here. */
void OuterProduct0(VECTOR *v0, VECTOR *v1, VECTOR *v2)
{
    s64 ax = (short)v0->vx, ay = (short)v0->vy, az = (short)v0->vz;
    s64 bx = (short)v1->vx, by = (short)v1->vy, bz = (short)v1->vz;
    long x = (long)(ay * bz - az * by);
    long y = (long)(az * bx - ax * bz);
    long z = (long)(ax * by - ay * bx);
    v2->vx = x; v2->vy = y; v2->vz = z;
}

void OuterProduct12(VECTOR *v0, VECTOR *v1, VECTOR *v2)
{
    s64 ax = (short)v0->vx, ay = (short)v0->vy, az = (short)v0->vz;
    s64 bx = (short)v1->vx, by = (short)v1->vy, bz = (short)v1->vz;
    long x = (long)((ay * bz - az * by) >> 12);
    long y = (long)((az * bx - ax * bz) >> 12);
    long z = (long)((ax * by - ay * bx) >> 12);
    v2->vx = x; v2->vy = y; v2->vz = z;
}

/* Orthonormalise a rotation matrix keeping one row's direction:
 * _0 keeps row 0, _2 keeps row 2; MatrixNormal behaves as _0. */
static void row(MATRIX *m, int r, long v[3]) { v[0] = m->m[r][0]; v[1] = m->m[r][1]; v[2] = m->m[r][2]; }
static void cross12(const long a[3], const long b[3], long o[3])
{
    s64 x = (s64)a[1] * b[2] - (s64)a[2] * b[1];
    s64 y = (s64)a[2] * b[0] - (s64)a[0] * b[2];
    s64 z = (s64)a[0] * b[1] - (s64)a[1] * b[0];
    o[0] = (long)(x >> 12); o[1] = (long)(y >> 12); o[2] = (long)(z >> 12);
}
static void setrow(MATRIX *m, int r, const long v[3]) { m->m[r][0] = (short)v[0]; m->m[r][1] = (short)v[1]; m->m[r][2] = (short)v[2]; }

MATRIX *MatrixNormal_0(MATRIX *m, MATRIX *n)
{
    long r0[3], r1[3], r2[3], t[3];
    row(m, 0, t); normalize3(t[0], t[1], t[2], r0);
    row(m, 1, r1);
    cross12(r0, r1, t); normalize3(t[0], t[1], t[2], r2);
    cross12(r2, r0, r1);
    setrow(n, 0, r0); setrow(n, 1, r1); setrow(n, 2, r2);
    return n;
}

MATRIX *MatrixNormal_2(MATRIX *m, MATRIX *n)
{
    long r0[3], r1[3], r2[3], t[3];
    row(m, 2, t); normalize3(t[0], t[1], t[2], r2);
    row(m, 1, r1);
    cross12(r1, r2, t); normalize3(t[0], t[1], t[2], r0);
    cross12(r2, r0, r1);
    setrow(n, 0, r0); setrow(n, 1, r1); setrow(n, 2, r2);
    return n;
}

MATRIX *MatrixNormal(MATRIX *m, MATRIX *n) { return MatrixNormal_0(m, n); }

/* ---------------------------------------------------------------- perspective --- */

long RotTransPers(SVECTOR *v0, long *sxy, long *p, long *flag)
{
    long otz;
    gte_ldv0(v0);
    gte_rtps();
    gte_stsxy(sxy);
    *p = psx_gte.d[8];
    gte_stflg(flag);
    gte_stszotz(&otz);
    return otz;
}

long RotTransPers3(SVECTOR *v0, SVECTOR *v1, SVECTOR *v2, long *sxy0, long *sxy1, long *sxy2,
                   long *p, long *flag)
{
    long otz;
    gte_ldv3(v0, v1, v2);
    gte_rtpt();
    gte_stsxy3(sxy0, sxy1, sxy2);
    *p = psx_gte.d[8];
    gte_stflg(flag);
    gte_stszotz(&otz);
    return otz;
}

long RotAverage3(SVECTOR *v0, SVECTOR *v1, SVECTOR *v2, long *sxy0, long *sxy1, long *sxy2,
                 long *p, long *flag)
{
    long otz;
    gte_ldv3(v0, v1, v2);
    gte_rtpt();
    gte_stsxy3(sxy0, sxy1, sxy2);
    *p = psx_gte.d[8];
    gte_stflg(flag);
    gte_avsz3();
    gte_stotz(&otz);
    return otz;
}

long RotAverage4(SVECTOR *v0, SVECTOR *v1, SVECTOR *v2, SVECTOR *v3, long *sxy0, long *sxy1,
                 long *sxy2, long *sxy3, long *p, long *flag)
{
    long otz, f;
    gte_ldv3(v0, v1, v2);
    gte_rtpt();
    gte_stsxy3(sxy0, sxy1, sxy2);
    gte_stflg(&f);
    gte_ldv0(v3);
    gte_rtps();
    gte_stsxy(sxy3);
    *p = psx_gte.d[8];
    gte_stflg(flag);
    *flag |= f;
    gte_avsz4();
    gte_stotz(&otz);
    return otz;
}

long RotAverageNclip3(SVECTOR *v0, SVECTOR *v1, SVECTOR *v2, long *sxy0, long *sxy1, long *sxy2,
                      long *p, long *otz, long *flag)
{
    long opz;
    gte_ldv3(v0, v1, v2);
    gte_rtpt();
    gte_stflg(flag);
    gte_nclip();
    gte_stopz(&opz);
    gte_stsxy3(sxy0, sxy1, sxy2);
    *p = psx_gte.d[8];
    gte_avsz3();
    gte_stotz(otz);
    return opz;
}

long RotAverageNclip4(SVECTOR *v0, SVECTOR *v1, SVECTOR *v2, SVECTOR *v3, long *sxy0, long *sxy1,
                      long *sxy2, long *sxy3, long *p, long *otz, long *flag)
{
    long opz, f;
    gte_ldv3(v0, v1, v2);
    gte_rtpt();
    gte_stflg(&f);
    gte_nclip();
    gte_stopz(&opz);
    gte_stsxy3(sxy0, sxy1, sxy2);
    gte_ldv0(v3);
    gte_rtps();
    gte_stsxy(sxy3);
    *p = psx_gte.d[8];
    gte_stflg(flag);
    *flag |= f;
    gte_avsz4();
    gte_stotz(otz);
    return opz;
}

long NormalClip(long sxy0, long sxy1, long sxy2)
{
    long opz;
    gte_ldsxy3(sxy0, sxy1, sxy2);
    gte_nclip();
    gte_stopz(&opz);
    return opz;
}

/* Declared by the game (DOOR.H). Simplified: projects the triangle once and adds a single
 * POLY_GT3 to ot (no subdivision, divp->ndiv is ignored). The uv words hold u | v << 8; the
 * clut and tpage come from divp; the colours keep the given code byte. Returns the next free
 * primitive, as the real function does after its last sub-polygon.
 * TODO(ps2): real subdivision. */
u_long *DivideGT3(SVECTOR *v0, SVECTOR *v1, SVECTOR *v2, u_long *uv0, u_long *uv1, u_long *uv2,
                  CVECTOR *rgb0, CVECTOR *rgb1, CVECTOR *rgb2, POLY_GT3 *s, u_long *ot,
                  DIVPOLYGON3 *divp)
{
    long opz;
    gte_ldv3(v0, v1, v2);
    gte_rtpt();
    gte_nclip();
    gte_stopz(&opz);
    if (opz <= 0)
        return (u_long *)s;
    setPolyGT3(s);
    gte_stsxy3_gt3(s);
    s->r0 = rgb0->r; s->g0 = rgb0->g; s->b0 = rgb0->b;
    s->r1 = rgb1->r; s->g1 = rgb1->g; s->b1 = rgb1->b;
    s->r2 = rgb2->r; s->g2 = rgb2->g; s->b2 = rgb2->b;
    s->u0 = (u_char)*uv0; s->v0 = (u_char)(*uv0 >> 8);
    s->u1 = (u_char)*uv1; s->v1 = (u_char)(*uv1 >> 8);
    s->u2 = (u_char)*uv2; s->v2 = (u_char)(*uv2 >> 8);
    /* as in libgte: uv0/uv1 point at whole GT3 packet words, u0 v0 clut and u1 v1 tpage, so the
     * CLUT and texture page come from their high halves (DOOR.C never fills divp->clut/tpage) */
    s->clut = (u_short)(*uv0 >> 16);
    s->tpage = (u_short)(*uv1 >> 16);
    addPrim(ot, s);
    return (u_long *)(s + 1);
}
