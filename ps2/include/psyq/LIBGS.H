/*
 *  PSY-Q <LIBGS.H> compatibility for the PS2 port.
 *
 *  The game only uses the LIBGS matrix globals (GsIDMATRIX, GsWSMATRIX, GsMWSMATRIX) and a
 *  few common types. ps2/src/mock/libgs.c defines them; GsIDMATRIX is the real identity.
 */
#ifndef PSYQ_LIBGS_H
#define PSYQ_LIBGS_H

#include "LIBGTE.H"
#include "LIBGPU.H"

typedef struct {
    unsigned p : 24;
    unsigned char num : 8;
} GsOT_TAG;

typedef struct {
    unsigned long length;
    GsOT_TAG     *org;
    unsigned long offset;
    unsigned long point;
    GsOT_TAG     *tag;
} GsOT;

typedef struct GsCOORDINATE2 {
    unsigned long          flg;
    MATRIX                 coord;
    MATRIX                 workm;
    struct GsCOORDINATE2  *super;
    struct GsCOORDINATE2  *sub;
} GsCOORDINATE2;

typedef struct {
    long           vpx, vpy, vpz;
    long           vrx, vry, vrz;
    long           rz;
    GsCOORDINATE2 *super;
} GsRVIEW2;

typedef struct {
    int  vx, vy, vz;
    unsigned char r, g, b;
} GsF_LIGHT;

extern MATRIX GsIDMATRIX;
extern MATRIX GsIDMATRIX2;
extern MATRIX GsWSMATRIX;
extern MATRIX GsMWSMATRIX;
extern MATRIX GsLIGHTWSMATRIX;

#endif /* PSYQ_LIBGS_H */
