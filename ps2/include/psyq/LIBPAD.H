/*
 *  PSY-Q <LIBPAD.H> compatibility for the PS2 port (DualShock controller library).
 *
 *  Mocks in ps2/src/mock/libpad.c: PadInitDirect keeps the game's receive buffers and the
 *  mock fills them with "no buttons pressed" DualShock packets.
 */
#ifndef PSYQ_LIBPAD_H
#define PSYQ_LIBPAD_H

#include "psx_port.h"

#define PadStateDiscon   0
#define PadStateFindPad  1
#define PadStateFindCTP1 2
#define PadStateFindCTP2 3
#define PadStateReqInfo  4
#define PadStateExecCmd  5
#define PadStateStable   6

#define InfoModeCurID     1
#define InfoModeCurExID   2
#define InfoModeCurExOffs 3
#define InfoModeIdTable   4

#define InfoActFunc 1
#define InfoActSub  2
#define InfoActSize 3
#define InfoActCurr 4
#define InfoActSign 5

#define PadMaxCurr 60
#define PadCurrCTP1 10

void PadInitDirect(unsigned char *pad1, unsigned char *pad2);
void PadInitMtap(unsigned char *pad1, unsigned char *pad2);
void PadInitGun(unsigned char *pad, int mode);
void PadStartCom(void);
void PadStopCom(void);
int  PadGetState(int port);
int  PadInfoMode(int port, int term, int offs);
int  PadInfoAct(int port, int acno, int term);
int  PadInfoComb(int port, int listno, int offs);
int  PadSetActAlign(int port, unsigned char *data);
int  PadSetMainMode(int socket, int offs, int lock);
void PadSetAct(int port, unsigned char *data, int len);
unsigned PadEnableCom(unsigned mode);

#endif /* PSYQ_LIBPAD_H */
