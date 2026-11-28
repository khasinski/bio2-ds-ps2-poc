/*
 *  PSY-Q <LIBETC.H> compatibility for the PS2 port (VSync, callbacks, video mode).
 *  Mocks in ps2/src/mock/libetc.c.
 */
#ifndef PSYQ_LIBETC_H
#define PSYQ_LIBETC_H

#include "psx_port.h"

extern int PadIdentifier;

#define PADLup     (1 << 12)
#define PADLdown   (1 << 14)
#define PADLleft   (1 << 15)
#define PADLright  (1 << 13)
#define PADRup     (1 << 4)
#define PADRdown   (1 << 6)
#define PADRleft   (1 << 7)
#define PADRright  (1 << 5)
#define PADi       (1 << 9)
#define PADj       (1 << 10)
#define PADk       (1 << 8)
#define PADl       (1 << 3)
#define PADm       (1 << 1)
#define PADn       (1 << 2)
#define PADo       (1 << 0)
#define PADh       (1 << 11)
#define PADL1      PADn
#define PADL2      PADo
#define PADR1      PADl
#define PADR2      PADm
#define PADstart   PADh
#define PADselect  PADk

#define MOUSEleft  (1 << 3)
#define MOUSEright (1 << 2)

#define MODE_NTSC 0
#define MODE_PAL  1

int  CheckCallback(void);
void PadInit(int mode);
int  ResetCallback(void);
int  RestartCallback(void);
int  StopCallback(void);
int  VSync(int mode);
int  VSyncCallback(void (*f)(void));
int  VSyncCallbacks(int ch, void (*f)(void));
long GetVideoMode(void);
long SetVideoMode(long mode);
unsigned long PadRead(int id);
void PadStop(void);

#endif /* PSYQ_LIBETC_H */
