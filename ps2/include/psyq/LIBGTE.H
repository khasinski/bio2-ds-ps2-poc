/*
 *  PSY-Q <LIBGTE.H> compatibility for the PS2 port.
 *
 *  Types keep the PS1 layout exactly (long is 32-bit on the EE toolchain, as on the R3000):
 *  game data files and hand-built structures depend on it.
 *
 *  The GTE (COP2) does not exist on the EE. Its COP2 slot is VU0 macro mode, with different
 *  registers and instructions. All functions below are mocks in ps2/src/mock/libgte.c.
 */
#ifndef PSYQ_LIBGTE_H
#define PSYQ_LIBGTE_H

#include "psx_port.h"

typedef struct {
    short m[3][3];
    long  t[3];
} MATRIX;

typedef struct {
    long vx, vy, vz;
    long pad;
} VECTOR;

typedef struct {
    short vx, vy, vz;
    short pad;
} SVECTOR;

typedef struct {
    unsigned char r, g, b, cd;
} CVECTOR;

typedef struct {
    short vx, vy;
} DVECTOR;

#define ONE 4096

/* polygon subdivision work areas (DivideGT3 / DivideGT4 ...) */
typedef struct {
    short          vx, vy;
    short          vz;
    unsigned char  uv[2];
    unsigned short pad;
    CVECTOR        c;
    DVECTOR        sxy;
    unsigned long  sz;
} RVECTOR;

typedef struct {
    RVECTOR        r01, r12, r20;
    RVECTOR       *r0, *r1, *r2;
    unsigned long *rtn;
} CRVECTOR3;

typedef struct {
    RVECTOR        r01, r02, r31, r32, rc;
    RVECTOR       *r0, *r1, *r2, *r3;
    unsigned long *rtn;
} CRVECTOR4;

typedef struct {
    unsigned long  ndiv;
    unsigned long  pih, piv;
    unsigned short clut, tpage;
    CVECTOR        rgbc;
    unsigned long *ot;
    RVECTOR        r0, r1, r2;
    CRVECTOR3      cr[5];
} DIVPOLYGON3;

typedef struct {
    unsigned long  ndiv;
    unsigned long  pih, piv;
    unsigned short clut, tpage;
    CVECTOR        rgbc;
    unsigned long *ot;
    RVECTOR        r0, r1, r2, r3;
    CRVECTOR4      cr[5];
} DIVPOLYGON4;

/* PSY-Q TMD/TOD-era integer vector forms */
typedef struct {
    long vx, vy, vz;
} LVECTOR;

/* DivideF3/DivideGT3/... are declared by the game itself (DOOR.H) */

void     InitGeom(void);

MATRIX  *MulMatrix0(MATRIX *m0, MATRIX *m1, MATRIX *m2);
MATRIX  *MulMatrix(MATRIX *m0, MATRIX *m1);
MATRIX  *MulMatrix2(MATRIX *m0, MATRIX *m1);
MATRIX  *CompMatrix(MATRIX *m0, MATRIX *m1, MATRIX *m2);
MATRIX  *CompMatrixLV(MATRIX *m0, MATRIX *m1, MATRIX *m2);
VECTOR  *ApplyMatrix(MATRIX *m, SVECTOR *v0, VECTOR *v1);
VECTOR  *ApplyMatrixLV(MATRIX *m, VECTOR *v0, VECTOR *v1);
SVECTOR *ApplyMatrixSV(MATRIX *m, SVECTOR *v0, SVECTOR *v1);
VECTOR  *ApplyRotMatrix(SVECTOR *v0, VECTOR *v1);
VECTOR  *ApplyRotMatrixLV(VECTOR *v0, VECTOR *v1);
MATRIX  *RotMatrix(SVECTOR *r, MATRIX *m);
MATRIX  *RotMatrixYXZ(SVECTOR *r, MATRIX *m);
MATRIX  *RotMatrixZYX(SVECTOR *r, MATRIX *m);
MATRIX  *RotMatrixX(long r, MATRIX *m);
MATRIX  *RotMatrixY(long r, MATRIX *m);
MATRIX  *RotMatrixZ(long r, MATRIX *m);
MATRIX  *TransMatrix(MATRIX *m, VECTOR *v);
MATRIX  *ScaleMatrix(MATRIX *m, VECTOR *v);
MATRIX  *ScaleMatrixL(MATRIX *m, VECTOR *v);
MATRIX  *TransposeMatrix(MATRIX *m0, MATRIX *m1);
MATRIX  *MatrixNormal(MATRIX *m, MATRIX *n);
MATRIX  *MatrixNormal_0(MATRIX *m, MATRIX *n);
MATRIX  *MatrixNormal_2(MATRIX *m, MATRIX *n);

void     SetRotMatrix(MATRIX *m);
void     SetTransMatrix(MATRIX *m);
void     SetLightMatrix(MATRIX *m);
void     SetColorMatrix(MATRIX *m);
void     SetBackColor(long rbk, long gbk, long bbk);
void     SetFarColor(long rfc, long gfc, long bfc);
void     SetGeomOffset(long ofx, long ofy);
void     SetGeomScreen(long h);
void     ReadRotMatrix(MATRIX *m);

long     RotTransPers(SVECTOR *v0, long *sxy, long *p, long *flag);
long     RotTransPers3(SVECTOR *v0, SVECTOR *v1, SVECTOR *v2, long *sxy0, long *sxy1, long *sxy2,
                       long *p, long *flag);
long     RotAverage3(SVECTOR *v0, SVECTOR *v1, SVECTOR *v2, long *sxy0, long *sxy1, long *sxy2,
                     long *p, long *flag);
long     RotAverage4(SVECTOR *v0, SVECTOR *v1, SVECTOR *v2, SVECTOR *v3, long *sxy0, long *sxy1,
                     long *sxy2, long *sxy3, long *p, long *flag);
long     RotAverageNclip3(SVECTOR *v0, SVECTOR *v1, SVECTOR *v2, long *sxy0, long *sxy1, long *sxy2,
                          long *p, long *otz, long *flag);
long     RotAverageNclip4(SVECTOR *v0, SVECTOR *v1, SVECTOR *v2, SVECTOR *v3, long *sxy0,
                          long *sxy1, long *sxy2, long *sxy3, long *p, long *otz, long *flag);
long     NormalClip(long sxy0, long sxy1, long sxy2);

void     VectorNormal(VECTOR *v0, VECTOR *v1);
void     VectorNormalS(VECTOR *v0, SVECTOR *v1);
void     VectorNormalSS(SVECTOR *v0, SVECTOR *v1);
void     OuterProduct0(VECTOR *v0, VECTOR *v1, VECTOR *v2);
void     OuterProduct12(VECTOR *v0, VECTOR *v1, VECTOR *v2);
long     SquareRoot0(long a);
long     SquareRoot12(long a);

int      rsin(int a);
int      rcos(int a);
int      csin(int a);
int      ccos(int a);
long     ratan2(long y, long x);
long     catan(long a);

#include "INLINE_C.H"

#endif /* PSYQ_LIBGTE_H */
