/*
 *  Host unit tests for the software GTE (ps2/src/mock/gte_inline.c) and LIBGTE
 *  (ps2/src/mock/libgte.c). Must be built ILP32 (32-bit long, as on the EE): see run.sh.
 *  Expected values are hand-derived from the PS1 GTE rules (psx-spx) and PSY-Q semantics.
 */
#include <stdio.h>
#include <stdlib.h>
#include <LIBGTE.H>
#include <LIBGPU.H>

unsigned char psx_ram[PSX_RAM_SIZE];
unsigned char psx_scratchpad[PSX_SCRATCHPAD_SIZE];
static int mocks;
void psx_mock_hit(const char *f, const char *file, int line) { (void)file; (void)line; printf("  mock hit: %s\n", f); mocks++; }
void psx_trap(int c) { (void)c; }
#ifndef _EE
int psx_printf(const char *fmt, ...) { (void)fmt; return 0; }
#endif

static int fails, checks;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
#define EQ(a, b) CHECK((long)(a) == (long)(b), "%s = %ld, expected %ld", #a, (long)(a), (long)(b))

static MATRIX ident(void) { MATRIX m = { { { 4096, 0, 0 }, { 0, 4096, 0 }, { 0, 0, 4096 } }, { 0, 0, 0 } }; return m; }

static void test_trig(void)
{
    EQ(rsin(0), 0); EQ(rsin(1024), 4096); EQ(rsin(512), 2896); EQ(rsin(2048), 0);
    EQ(rsin(-1024), -4096); EQ(rsin(3072), -4096); EQ(rsin(4096 + 1024), 4096);
    EQ(rcos(0), 4096); EQ(rcos(2048), -4096); EQ(rcos(1024), 0); EQ(rcos(-512), 2896);
    EQ(rsin(341), 2046); /* 4096*sin(29.97 deg) = 2045.95 */
    EQ(ratan2(1, 1), 512); EQ(ratan2(1, 0), 1024); EQ(ratan2(-1, 0), -1024);
    EQ(ratan2(0, -1), 2048); EQ(ratan2(0, 1), 0); EQ(ratan2(-100, -100), -1536);
    EQ(catan(4096), 512); EQ(catan(0), 0); EQ(catan(-4096), -512);
    EQ(SquareRoot0(1000000), 1000); EQ(SquareRoot0(99), 9); EQ(SquareRoot12(4096), 4096);
    EQ(SquareRoot12(4 * 4096), 8192);
}

static void test_rotations(void)
{
    MATRIX m;
    SVECTOR r = { 1024, 0, 0, 0 };
    RotMatrix(&r, &m);                          /* Rx(90) */
    EQ(m.m[0][0], 4096); EQ(m.m[1][1], 0); EQ(m.m[1][2], -4096); EQ(m.m[2][1], 4096); EQ(m.m[2][2], 0);
    r.vx = 0; r.vy = 1024; RotMatrix(&r, &m);   /* Ry(90) */
    EQ(m.m[0][2], 4096); EQ(m.m[2][0], -4096); EQ(m.m[1][1], 4096); EQ(m.m[0][0], 0);
    r.vy = 0; r.vz = 1024; RotMatrix(&r, &m);   /* Rz(90) */
    EQ(m.m[0][1], -4096); EQ(m.m[1][0], 4096); EQ(m.m[2][2], 4096);
    /* RotMatrix = Rx*Ry*Rz: compare with RotMatrixX/Y/Z applied right-to-left on identity */
    {
        SVECTOR a = { 300, -700, 1234, 0 };
        MATRIX ref = ident();
        int i, j, maxd = 0;
        RotMatrixZ(a.vz, &ref); RotMatrixY(a.vy, &ref); RotMatrixX(a.vx, &ref);
        RotMatrix(&a, &m);
        for (i = 0; i < 3; i++) for (j = 0; j < 3; j++) { int d = abs(m.m[i][j] - ref.m[i][j]); if (d > maxd) maxd = d; }
        CHECK(maxd <= 3, "RotMatrix vs X*Y*Z max diff %d", maxd);
        ref = ident(); RotMatrixZ(a.vz, &ref); RotMatrixX(a.vx, &ref); RotMatrixY(a.vy, &ref);
        RotMatrixYXZ(&a, &m); maxd = 0;
        for (i = 0; i < 3; i++) for (j = 0; j < 3; j++) { int d = abs(m.m[i][j] - ref.m[i][j]); if (d > maxd) maxd = d; }
        CHECK(maxd <= 3, "RotMatrixYXZ vs Y*X*Z max diff %d", maxd);
        ref = ident(); RotMatrixX(a.vx, &ref); RotMatrixY(a.vy, &ref); RotMatrixZ(a.vz, &ref);
        RotMatrixZYX(&a, &m); maxd = 0;
        for (i = 0; i < 3; i++) for (j = 0; j < 3; j++) { int d = abs(m.m[i][j] - ref.m[i][j]); if (d > maxd) maxd = d; }
        CHECK(maxd <= 3, "RotMatrixZYX vs Z*Y*X max diff %d", maxd);
    }
}

static void test_matrix_ops(void)
{
    MATRIX a, b, c, t;
    SVECTOR r1 = { 200, 400, 600, 0 }, r2 = { -900, 100, 50, 0 }, sv = { 1000, -2000, 3000, 0 }, so;
    VECTOR v, lv = { 100000, -200000, 300000, 0 }, lo;
    int i, j, k, maxd = 0;
    RotMatrix(&r1, &a); RotMatrix(&r2, &b);
    MulMatrix0(&a, &b, &c);
    for (i = 0; i < 3; i++) for (j = 0; j < 3; j++) {
        long s = 0; for (k = 0; k < 3; k++) s += a.m[i][k] * b.m[k][j];
        if (abs((int)(c.m[i][j] - (s >> 12))) > maxd) maxd = abs((int)(c.m[i][j] - (s >> 12)));
    }
    EQ(maxd, 0);
    /* MulMatrix0 leaves a in the GTE rotation registers */
    ReadRotMatrix(&t); EQ(t.m[1][2], a.m[1][2]);
    t = a; MulMatrix(&t, &b); EQ(t.m[2][0], c.m[2][0]);
    t = b; MulMatrix2(&a, &t); EQ(t.m[0][1], c.m[0][1]);

    ApplyMatrix(&a, &sv, &v);
    EQ(v.vx, (a.m[0][0] * 1000 + a.m[0][1] * -2000 + a.m[0][2] * 3000) >> 12);
    EQ(v.vz, (a.m[2][0] * 1000 + a.m[2][1] * -2000 + a.m[2][2] * 3000) >> 12);
    ApplyMatrixSV(&a, &sv, &so); EQ(so.vy, v.vy);
    ApplyMatrixLV(&a, &lv, &lo);
    {
        long long ex = ((long long)a.m[0][0] * 100000 + (long long)a.m[0][1] * -200000 + (long long)a.m[0][2] * 300000) >> 12;
        CHECK(llabs(lo.vx - ex) <= 2, "ApplyMatrixLV x %ld vs %lld", lo.vx, ex);
    }
    TransposeMatrix(&a, &t); EQ(t.m[0][2], a.m[2][0]);
    {
        VECTOR s = { 2048, 4096, 8192, 0 };
        t = ident(); ScaleMatrix(&t, &s); EQ(t.m[0][0], 2048); EQ(t.m[1][1], 4096); EQ(t.m[2][2], 8192);
    }
    {
        VECTOR x = { 4096, 0, 0, 0 }, y = { 0, 4096, 0, 0 }, z;
        OuterProduct12(&x, &y, &z); EQ(z.vz, 4096); EQ(z.vx, 0);
        OuterProduct0(&x, &y, &z); EQ(z.vz, 4096 * 4096);
        VectorNormal(&lv, &v);
        CHECK(abs((int)SquareRoot0(v.vx * v.vx + v.vy * v.vy + v.vz * v.vz) - 4096) <= 2, "VectorNormal length");
    }
    {
        MATRIX m = { { { 4000, 300, 0 }, { -310, 4100, 20 }, { 0, -15, 4090 } }, { 0, 0, 0 } }, n;
        MatrixNormal_0(&m, &n);
        CHECK(abs(n.m[0][0] * n.m[0][0] + n.m[0][1] * n.m[0][1] + n.m[0][2] * n.m[0][2] - 4096 * 4096) < 4096 * 8, "MatrixNormal_0 row 0 unit");
        CHECK(abs(n.m[0][0] * n.m[1][0] + n.m[0][1] * n.m[1][1] + n.m[0][2] * n.m[1][2]) < 4096 * 8, "MatrixNormal_0 rows orthogonal");
    }
    {
        MATRIX m0 = a, m1 = b, m2;
        m0.t[0] = 10; m0.t[1] = 20; m0.t[2] = 30; m1.t[0] = 1000; m1.t[1] = 0; m1.t[2] = 0;
        CompMatrix(&m0, &m1, &m2);
        EQ(m2.t[0], 10 + ((a.m[0][0] * 1000) >> 12));
        EQ(m2.m[1][1], c.m[1][1]);
    }
}

static void setup_cam(void)
{
    MATRIX m = ident();
    m.t[0] = 0; m.t[1] = 0; m.t[2] = 1000;
    InitGeom();
    SetRotMatrix(&m); SetTransMatrix(&m);
    SetGeomOffset(160, 120); SetGeomScreen(1000);
}

static void test_rtps(void)
{
    SVECTOR p = { 100, 50, 0, 0 }, q = { 100, 50, 1000, 0 }, r = { -200, 0, 3000, 0 };
    long sxy, sxy1, sxy2, pp, flag, otz;
    setup_cam();
    otz = RotTransPers(&p, &sxy, &pp, &flag);
    CHECK(abs((short)sxy - 260) <= 1 && abs((short)(sxy >> 16) - 170) <= 1, "RTPS z=1000 -> (%d,%d)", (short)sxy, (short)(sxy >> 16));
    EQ(otz, 250); EQ(flag, 0);
    otz = RotTransPers(&q, &sxy, &pp, &flag);
    CHECK(abs((short)sxy - 210) <= 1 && abs((short)(sxy >> 16) - 145) <= 1, "RTPS z=2000 -> (%d,%d)", (short)sxy, (short)(sxy >> 16));
    EQ(otz, 500);
    /* IR0 = (div * DQA + DQB) >> 12 = 4336 at z=2000 (div 0x8000): saturates to 0x1000 */
    EQ(pp, 0x1000); CHECK(flag & (1 << 12), "IR0 saturation flag %08lx", flag);
    {   /* far point: div = 0x1000 (z=16000) -> IR0 = (4096*-98 + 0x1400000) >> 12 = 5022 -> 0x1000;
         * the depth cue only drops below 0x1000 once div*98 > 0x400000 - i.e. near points */
        SVECTOR n = { 0, 0, -400, 0 };
        RotTransPers(&n, &sxy, &pp, &flag); /* z=600: div = 1000/600*65536 = 109226 */
        CHECK(abs((int)pp - (int)((109226LL * -98 + 0x1400000) >> 12)) <= 1, "IR0 near %ld", pp);
    }
    RotTransPers3(&p, &q, &r, &sxy, &sxy1, &sxy2, &pp, &flag);
    CHECK(abs((short)sxy2 - 110) <= 1, "RTPT third x %d", (short)sxy2);   /* 160 - 200*1000/4000 */
    EQ(psx_gte.d[16 + 1], 1000); EQ(psx_gte.d[16 + 2], 2000); EQ(psx_gte.d[16 + 3], 4000);
    /* behind the screen: SZ < H/2 -> divide overflow, FLAG bits 17 and 31 */
    {
        SVECTOR b = { 10, 10, -900, 0 };
        RotTransPers(&b, &sxy, &pp, &flag);
        CHECK((flag & (1 << 17)) && (flag & 0x80000000UL), "divide overflow flag %08lx", flag);
    }
    /* screen clamp: far off-screen x saturates to 0x3FF with flag bit 14 */
    {
        SVECTOR b = { 30000, 0, 0, 0 };
        RotTransPers(&b, &sxy, &pp, &flag);
        EQ((short)sxy, 0x3FF); CHECK(flag & (1 << 14), "SX2 saturation flag");
    }
}

static void test_misc_cmds(void)
{
    long v;
    POLY_GT4 g;
    /* NCLIP */
    gte_ldsxy3(0, 10, 10 << 16);
    gte_nclip(); gte_stopz(&v); EQ(v, 100);
    /* AVSZ3 / AVSZ4 (InitGeom: ZSF3 = 0x155, ZSF4 = 0x100) */
    InitGeom();
    gte_ldsz3(100, 200, 300); gte_avsz3(); gte_stotz(&v); EQ(v, (0x155 * 600) >> 12);
    gte_ldsz4(100, 200, 300, 400); gte_avsz4(); gte_stotz(&v); EQ(v, (0x100 * 1000) >> 12);
    /* SQR saturation with lm: IR 0x7FFF^2, sf=0 */
    {
        SVECTOR s = { 0x7FFF, -3, 2, 0 }, o; long fl;
        gte_ldsv(&s); gte_sqr0(); gte_stsv(&o); gte_stflg(&fl);
        EQ(o.vx, 0x7FFF); EQ(o.vy, 9); CHECK(fl & (1 << 24), "IR1 saturation flag %08lx", fl);
    }
    /* MAC1 44-bit positive overflow (MVMVA rt with huge TRX) */
    {
        MATRIX m = ident(); long fl;
        SVECTOR s = { 0x7FFF, 0, 0, 0 };
        m.m[0][0] = 0x7FFF; m.t[0] = 0x7FFFFFFF; m.t[1] = 0; m.t[2] = 0;
        gte_SetRotMatrix(&m); gte_SetTransMatrix(&m); gte_ldv0(&s); gte_rt(); gte_stflg(&fl);
        CHECK(fl & (1L << 30), "MAC1 overflow flag %08lx", fl);
        CHECK(fl & 0x80000000UL, "FLAG summary bit");
    }
    /* LoadAverageShort12: (v0*p0 + v1*p1) >> 12 */
    {
        SVECTOR a = { 4096, 0, -4096, 0 }, b = { 0, 4096, 4096, 0 }, o;
        gte_LoadAverageShort12(&a, &b, 2048, 2048, &o);
        EQ(o.vx, 2048); EQ(o.vy, 2048); EQ(o.vz, 0);
        gte_LoadAverageShort12(&a, &b, 1024, 3072, &o);
        EQ(o.vx, 1024); EQ(o.vy, 3072); EQ(o.vz, 2048);
    }
    /* stores into primitives land on the PS1 packet offsets */
    gte_ldsxy3(0x00010002, 0x00030004, 0x00050006);
    gte_stsxy3_gt4(&g);
    EQ(((long *)&g)[2], 0x00010002); EQ(((long *)&g)[5], 0x00030004); EQ(((long *)&g)[8], 0x00050006);
    /* NCS with unit light: light matrix row 0 = (4096,0,0), colour matrix = identity, BK = 0 */
    {
        MATRIX l = { { { 4096, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 } }, { 0, 0, 0 } }, cm = ident();
        SVECTOR n = { 4096, 0, 0, 0 }; CVECTOR in = { 128, 128, 128, 0x3C }; long rgb;
        gte_SetLightMatrix(&l); gte_SetColorMatrix(&cm); gte_SetBackColor(0, 0, 0);
        gte_ldv0(&n); gte_ldrgb(&in); gte_nccs(); gte_strgb(&rgb);
        /* IR1 = 4096 after LLM, 4096 after LCM; NCC: R*IR1<<4 >> 12 = 128*16 -> /16 = 128 */
        EQ(rgb & 0xFF, 128); EQ((rgb >> 8) & 0xFF, 0); EQ(((unsigned long)rgb >> 24), 0x3C);
        gte_ncs(); gte_strgb(&rgb);
        EQ(rgb & 0xFF, 255); /* NCS: colour = MAC/16 = 4096/16 = 256 -> saturates to 255 */
    }
    /* DPCS: IR0 = 0x1000 -> fully far colour; IR0 = 0 -> input colour */
    {
        CVECTOR in = { 200, 100, 50, 0x30 }; long rgb;
        gte_SetFarColor(10, 20, 30); gte_ldrgb(&in);
        gte_lddp(0); gte_dpcs(); gte_strgb(&rgb);
        EQ(rgb & 0xFF, 200); EQ((rgb >> 16) & 0xFF, 50);
        gte_lddp(0x1000); gte_dpcs(); gte_strgb(&rgb);
        EQ(rgb & 0xFF, 10); EQ((rgb >> 16) & 0xFF, 30);
    }
    /* OP: cross product of RT diagonal (D1,D2,D3) with IR */
    {
        MATRIX m = ident(); SVECTOR s = { 0, 4096, 0, 0 }; VECTOR o;
        gte_SetRotMatrix(&m); gte_ldsv(&s); gte_op12(); gte_stlvnl(&o);
        /* (IR3*D2 - IR2*D3, IR1*D3 - IR3*D1, IR2*D1 - IR1*D2) >> 12 = (-4096, 0, 4096) */
        EQ(o.vx, -4096); EQ(o.vy, 0); EQ(o.vz, 4096);
    }
}

int main(void)
{
    test_trig();
    test_rotations();
    test_matrix_ops();
    test_rtps();
    test_misc_cmds();
    printf("%d checks, %d failed, %d mock hits\n", checks, fails, mocks);
    return fails != 0 || mocks != 0;
}
