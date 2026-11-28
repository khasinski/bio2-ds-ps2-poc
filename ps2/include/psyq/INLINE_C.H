/*
 *  PSY-Q <INLINE_C.H> / <GTEMAC.H> compatibility for the PS2 port.
 *
 *  On the PS1 these are inline-asm macros that move data in and out of the GTE registers and
 *  issue GTE commands. On the PS2 each macro calls a function in ps2/src/mock/gte_inline.c,
 *  which emulates the GTE in software on a copy of its register file (psx_gte): loads,
 *  stores and every command (RTPS/RTPT, NCLIP, AVSZ, MVMVA, NC*, DPC*, GPF/GPL, OP, SQR...),
 *  with the PS1 saturation, FLAG and FIFO behaviour.
 *
 *  Pointer arguments go through (void *) casts and value arguments through (long) casts, so
 *  every call site compiles the way it does with the PS1 macros, which do no type checking.
 */
#ifndef PSYQ_INLINE_C_H
#define PSYQ_INLINE_C_H

#include "psx_port.h"

/* software GTE register file: data registers 0-31, control registers 0-31 */
typedef struct {
    long d[32];
    long c[32];
} PSX_GTE_REGS;
extern PSX_GTE_REGS psx_gte;

/* --- load data registers --- */
void psxgte_ldv0(const void *v);
void psxgte_ldv1(const void *v);
void psxgte_ldv2(const void *v);
void psxgte_ldv3(const void *v0, const void *v1, const void *v2);
void psxgte_ldv3c(const void *v);
void psxgte_ldlv0(const void *v);
void psxgte_ldsv(const void *v);
void psxgte_ldclmv(const void *m);
void psxgte_ldrgb(const void *c);
void psxgte_ldrgb3(const void *c0, const void *c1, const void *c2);
void psxgte_ldlvl(const void *v);
void psxgte_lddp(long p);
void psxgte_ldIR0(long ir0);
void psxgte_ldsxy3(long s0, long s1, long s2);
void psxgte_ldsz3(long z0, long z1, long z2);
void psxgte_ldsz4(long z0, long z1, long z2, long z3);
void psxgte_ldotz(long otz);
void psxgte_ldsxy3c(const void *p);

/* --- store data registers --- */
void psxgte_stsxy(void *p);
void psxgte_stsxy3(void *p0, void *p1, void *p2);
void psxgte_stsxy3_ft3(void *prim);
void psxgte_stsxy3_gt3(void *prim);
void psxgte_stsxy3_ft4(void *prim);
void psxgte_stsxy3_gt4(void *prim);
void psxgte_stsz(void *p);
void psxgte_stotz(void *p);
void psxgte_stopz(void *p);
void psxgte_stszotz(void *p);
void psxgte_stsv(void *p);
void psxgte_stlvl(void *p);
void psxgte_stlvnl(void *p);
void psxgte_stclmv(void *m);
void psxgte_strgb(void *p);
void psxgte_strgb3(void *p0, void *p1, void *p2);
void psxgte_strgb3_gt3(void *prim);
void psxgte_strgb3_gt4(void *prim);
void psxgte_stflg(void *p);

/* --- control registers (matrices, vectors) --- */
void psxgte_SetRotMatrix(const void *m);
void psxgte_SetTransMatrix(const void *m);
void psxgte_SetLightMatrix(const void *m);
void psxgte_SetColorMatrix(const void *m);
void psxgte_SetBackColor(long r, long g, long b);
void psxgte_SetFarColor(long r, long g, long b);
void psxgte_SetGeomOffset(long x, long y);
void psxgte_SetGeomScreen(long h);
void psxgte_ReadRotMatrix(void *m);
void psxgte_ApplyRotMatrix(const void *v, void *out);
void psxgte_MulMatrix0(const void *m0, const void *m1, void *out);
void psxgte_LoadAverageShort12(const void *v0, const void *v1, long p0, long p1, void *out);

/* Geometry operations compiled for the EE. */
void ps2_geom_rtps(void);
void ps2_geom_rtpt(void);
void ps2_geom_nclip(void);
void ps2_geom_avsz3(void);
void ps2_geom_avsz4(void);
void ps2_geom_op0(void);
void ps2_geom_op12(void);
void ps2_geom_sqr0(void);
void ps2_geom_sqr12(void);
void ps2_geom_dpcs(void);
void ps2_geom_dpct(void);
void ps2_geom_intpl(void);
void ps2_geom_dcpl(void);
void ps2_geom_ncs(void);
void ps2_geom_nct(void);
void ps2_geom_ncds(void);
void ps2_geom_ncdt(void);
void ps2_geom_nccs(void);
void ps2_geom_ncct(void);
void ps2_geom_cc(void);
void ps2_geom_cdp(void);
void ps2_geom_gpf0(void);
void ps2_geom_gpf12(void);
void ps2_geom_gpl0(void);
void ps2_geom_gpl12(void);
void ps2_geom_rt(void);
void ps2_geom_rtv0tr(void);
void ps2_geom_rtv0(void);
void ps2_geom_rtv1(void);
void ps2_geom_rtv2(void);
void ps2_geom_rtir(void);
void ps2_geom_rtir0(void);
void ps2_geom_llv0(void);
void ps2_geom_llir(void);
void ps2_geom_lcv0(void);
void ps2_geom_lcir(void);
void ps2_geom_lcv0bk(void);


#define gte_ldv0(r0)            psxgte_ldv0((const void *)(r0))
#define gte_ldv1(r0)            psxgte_ldv1((const void *)(r0))
#define gte_ldv2(r0)            psxgte_ldv2((const void *)(r0))
#define gte_ldv3(r0, r1, r2)    psxgte_ldv3((const void *)(r0), (const void *)(r1), (const void *)(r2))
#define gte_ldv3c(r0)           psxgte_ldv3c((const void *)(r0))
#define gte_ldlv0(r0)           psxgte_ldlv0((const void *)(r0))
#define gte_ldsv(r0)            psxgte_ldsv((const void *)(r0))
#define gte_ldclmv(r0)          psxgte_ldclmv((const void *)(r0))
#define gte_ldrgb(r0)           psxgte_ldrgb((const void *)(r0))
#define gte_ldrgb3(r0, r1, r2)  psxgte_ldrgb3((const void *)(r0), (const void *)(r1), (const void *)(r2))
#define gte_ldlvl(r0)           psxgte_ldlvl((const void *)(r0))
#define gte_lddp(r0)            psxgte_lddp((long)(r0))
#define gte_ldsxy3(r0, r1, r2)  psxgte_ldsxy3((long)(r0), (long)(r1), (long)(r2))
#define gte_ldsz3(r0, r1, r2)   psxgte_ldsz3((long)(r0), (long)(r1), (long)(r2))
#define gte_ldsz4(r0, r1, r2, r3) psxgte_ldsz4((long)(r0), (long)(r1), (long)(r2), (long)(r3))
#define gte_ldotz(r0)           psxgte_ldotz((long)(r0))

#define gte_stsxy(r0)           psxgte_stsxy((void *)(r0))
#define gte_stsxy3(r0, r1, r2)  psxgte_stsxy3((void *)(r0), (void *)(r1), (void *)(r2))
#define gte_stsxy3_ft3(r0)      psxgte_stsxy3_ft3((void *)(r0))
#define gte_stsxy3_gt3(r0)      psxgte_stsxy3_gt3((void *)(r0))
#define gte_stsxy3_ft4(r0)      psxgte_stsxy3_ft4((void *)(r0))
#define gte_stsxy3_gt4(r0)      psxgte_stsxy3_gt4((void *)(r0))
#define gte_stsz(r0)            psxgte_stsz((void *)(r0))
#define gte_stotz(r0)           psxgte_stotz((void *)(r0))
#define gte_stopz(r0)           psxgte_stopz((void *)(r0))
#define gte_stszotz(r0)         psxgte_stszotz((void *)(r0))
#define gte_stsv(r0)            psxgte_stsv((void *)(r0))
#define gte_stlvl(r0)           psxgte_stlvl((void *)(r0))
#define gte_stlvnl(r0)          psxgte_stlvnl((void *)(r0))
#define gte_stclmv(r0)          psxgte_stclmv((void *)(r0))
#define gte_strgb(r0)           psxgte_strgb((void *)(r0))
#define gte_strgb3(r0, r1, r2)  psxgte_strgb3((void *)(r0), (void *)(r1), (void *)(r2))
#define gte_strgb3_gt3(r0)      psxgte_strgb3_gt3((void *)(r0))
#define gte_strgb3_gt4(r0)      psxgte_strgb3_gt4((void *)(r0))
#define gte_stflg(r0)           psxgte_stflg((void *)(r0))

#define gte_SetRotMatrix(r0)    psxgte_SetRotMatrix((const void *)(r0))
#define gte_SetTransMatrix(r0)  psxgte_SetTransMatrix((const void *)(r0))
#define gte_SetLightMatrix(r0)  psxgte_SetLightMatrix((const void *)(r0))
#define gte_SetColorMatrix(r0)  psxgte_SetColorMatrix((const void *)(r0))
#define gte_SetBackColor(r0, r1, r2) psxgte_SetBackColor((long)(r0), (long)(r1), (long)(r2))
#define gte_SetFarColor(r0, r1, r2)  psxgte_SetFarColor((long)(r0), (long)(r1), (long)(r2))
#define gte_SetGeomOffset(r0, r1)    psxgte_SetGeomOffset((long)(r0), (long)(r1))
#define gte_SetGeomScreen(r0)        psxgte_SetGeomScreen((long)(r0))
#define gte_ReadRotMatrix(r0)   psxgte_ReadRotMatrix((void *)(r0))
#define gte_ApplyRotMatrix(r0, r1) psxgte_ApplyRotMatrix((const void *)(r0), (void *)(r1))
#define gte_MulMatrix0(r0, r1, r2) psxgte_MulMatrix0((const void *)(r0), (const void *)(r1), (void *)(r2))
#define gte_LoadAverageShort12(r0, r1, r2, r3, r4) \
    psxgte_LoadAverageShort12((const void *)(r0), (const void *)(r1), (long)(r2), (long)(r3), (void *)(r4))

/* commands; the _b variants are the PS1 "no wait" forms, identical here */
#define gte_rtps()      ps2_geom_rtps()
#define gte_rtps_b()    ps2_geom_rtps()
#define gte_rtpt()      ps2_geom_rtpt()
#define gte_rtpt_b()    ps2_geom_rtpt()
#define gte_nclip()     ps2_geom_nclip()
#define gte_nclip_b()   ps2_geom_nclip()
#define gte_avsz3()     ps2_geom_avsz3()
#define gte_avsz3_b()   ps2_geom_avsz3()
#define gte_avsz4()     ps2_geom_avsz4()
#define gte_avsz4_b()   ps2_geom_avsz4()
#define gte_nccs()      ps2_geom_nccs()
#define gte_nccs_b()    ps2_geom_nccs()
#define gte_ncct()      ps2_geom_ncct()
#define gte_ncct_b()    ps2_geom_ncct()
#define gte_ncs()       ps2_geom_ncs()
#define gte_ncs_b()     ps2_geom_ncs()
#define gte_nct()       ps2_geom_nct()
#define gte_nct_b()     ps2_geom_nct()
#define gte_ncds()      ps2_geom_ncds()
#define gte_ncdt()      ps2_geom_ncdt()
#define gte_cc()        ps2_geom_cc()
#define gte_cdp()       ps2_geom_cdp()
#define gte_op0()       ps2_geom_op0()
#define gte_op0_b()     ps2_geom_op0()
#define gte_op12()      ps2_geom_op12()
#define gte_op12_b()    ps2_geom_op12()
#define gte_sqr0()      ps2_geom_sqr0()
#define gte_sqr12()     ps2_geom_sqr12()
#define gte_dpcs()      ps2_geom_dpcs()
#define gte_dpct()      ps2_geom_dpct()
#define gte_dcpl()      ps2_geom_dcpl()
#define gte_intpl()     ps2_geom_intpl()
#define gte_gpf0()      ps2_geom_gpf0()
#define gte_gpf0_b()    ps2_geom_gpf0()
#define gte_gpf12()     ps2_geom_gpf12()
#define gte_gpf12_b()   ps2_geom_gpf12()
#define gte_gpl0()      ps2_geom_gpl0()
#define gte_gpl0_b()    ps2_geom_gpl0()
#define gte_gpl12()     ps2_geom_gpl12()
#define gte_gpl12_b()   ps2_geom_gpl12()
#define gte_rt()        ps2_geom_rt()
#define gte_rt_b()      ps2_geom_rt()
#define gte_rtv0()      ps2_geom_rtv0()
#define gte_rtv0_b()    ps2_geom_rtv0()
#define gte_rtv1()      ps2_geom_rtv1()
#define gte_rtv2()      ps2_geom_rtv2()
#define gte_rtv0tr()    ps2_geom_rtv0tr()
#define gte_rtv0tr_b()  ps2_geom_rtv0tr()
#define gte_rtir()      ps2_geom_rtir()
#define gte_rtir_b()    ps2_geom_rtir()
#define gte_rtir_sf0()  ps2_geom_rtir0()
#define gte_llv0()      ps2_geom_llv0()
#define gte_llir()      ps2_geom_llir()
#define gte_lcv0()      ps2_geom_lcv0()
#define gte_lcir()      ps2_geom_lcir()
#define gte_lcv0tr()    ps2_geom_lcv0bk()

#endif /* PSYQ_INLINE_C_H */
