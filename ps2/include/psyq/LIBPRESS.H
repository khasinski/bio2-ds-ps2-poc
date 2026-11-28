/*
 *  PSY-Q <LIBPRESS.H> compatibility for the PS2 port (MDEC: movie and background decoding).
 *
 *  The PS1 MDEC decodes the game's backgrounds (BS images) and STR movies. The PS2 IPU
 *  decodes MPEG-2 intra macroblocks, which is not the MDEC format. Mocks in
 *  ps2/src/mock/libpress.c.
 */
#ifndef PSYQ_LIBPRESS_H
#define PSYQ_LIBPRESS_H

#include <SYS/TYPES.H>
#include "psx_port.h"

typedef struct {
    u_char iq_y[64];
    u_char iq_c[64];
    short  dct[64];
} DECDCTENV;

typedef u_short DECDCTTAB[34816];

void       DecDCTReset(int mode);
DECDCTENV *DecDCTGetEnv(DECDCTENV *env);
DECDCTENV *DecDCTPutEnv(DECDCTENV *env);
int        DecDCTBufSize(u_long *bs);
int        DecDCTvlc(u_long *bs, u_long *buf);
int        DecDCTvlc2(u_long *bs, u_long *buf, DECDCTTAB table);
int        DecDCTvlcSize(int size);
int        DecDCTvlcSize2(int size);
void       DecDCTvlcBuild(u_short *table);
void       DecDCTin(u_long *buf, int mode);
void       DecDCTout(u_long *buf, int size);
int        DecDCTinSync(int mode);
int        DecDCToutSync(int mode);
int        DecDCTinCallback(void (*func)(void));
int        DecDCToutCallback(void (*func)(void));

#endif /* PSYQ_LIBPRESS_H */
