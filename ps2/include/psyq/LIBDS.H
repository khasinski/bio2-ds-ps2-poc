/*
 *  PSY-Q <LIBDS.H> compatibility for the PS2 port (CD-ROM command/data streaming library).
 *
 *  The PS1 CD controller does not exist on the EE: disc access is the CDVD drive through
 *  libcdvd (sceCdRead...) on the IOP. All functions are mocks in ps2/src/mock/libds.c.
 */
#ifndef PSYQ_LIBDS_H
#define PSYQ_LIBDS_H

#include <SYS/TYPES.H>
#include "psx_port.h"

/* commands */
#define DslNop       0x01
#define DslSetloc    0x02
#define DslPlay      0x03
#define DslForward   0x04
#define DslBackward  0x05
#define DslReadN     0x06
#define DslStandby   0x07
#define DslStop      0x08
#define DslPause     0x09
#define DslMute      0x0b
#define DslDemute    0x0c
#define DslSetfilter 0x0d
#define DslSetmode   0x0e
#define DslGetparam  0x0f
#define DslGetlocL   0x10
#define DslGetlocP   0x11
#define DslGetTN     0x13
#define DslGetTD     0x14
#define DslSeekL     0x15
#define DslSeekP     0x16
#define DslReadS     0x1B

/* status bits */
#define DslStatPlay      0x80
#define DslStatSeek      0x40
#define DslStatRead      0x20
#define DslStatShellOpen 0x10
#define DslStatSeekError 0x04
#define DslStatStandby   0x02
#define DslStatError     0x01

/* mode bits */
#define DslModeStream  0x100
#define DslModeStream2 0x120
#define DslModeSpeed   0x80
#define DslModeRT      0x40
#define DslModeSize1   0x20
#define DslModeSize0   0x10
#define DslModeSF      0x08
#define DslModeRept    0x04
#define DslModeAP      0x02
#define DslModeDA      0x01

/* interrupt / sync results */
#define DslNoIntr      0x00
#define DslDataReady   0x01
#define DslComplete    0x02
#define DslAcknowledge 0x03
#define DslDataEnd     0x04
#define DslDiskError   0x05

/* DsSystemStatus */
#define DslReady 1
#define DslBusy  2
#define DslNoCD  3

typedef struct {
    u_char minute;
    u_char second;
    u_char sector;
    u_char track;
} DslLOC;

typedef struct {
    DslLOC pos;
    u_long size;
    char   name[16];
} DslFILE;

typedef struct {
    u_char  file;
    u_char  chan;
    u_short pad;
} DslFILTER;

typedef struct {
    u_char val0;
    u_char val1;
    u_char val2;
    u_char val3;
} DslATV;

typedef void (*DslCB)(u_char intr, u_char *result);
typedef void (*DslRCB)(u_char intr, u_char *result);

int      DsInit(void);
void     DsClose(void);
int      DsCommand(u_char com, u_char *param, DslCB cbsync, int count);
int      DsPacket(u_char mode, DslLOC *pos, u_char com, DslCB func, int count);
u_char   DsControlB(u_char com, u_char *param, u_char *result);
u_char   DsControlF(u_char com, u_char *param);
int      DsControl(u_char com, u_char *param, u_char *result);
DslCB    DsSyncCallback(DslCB func);
DslRCB   DsReadyCallback(DslRCB func);
int      DsSync(int id, u_char *result);
int      DsReady(u_char *result);
void   (*DsDataCallback(void (*func)(void)))(void);
int      DsGetSector(void *madr, int size);
int      DsQueueLen(void);
u_char   DsStatus(void);
int      DsSystemStatus(void);
void     DsFlush(void);
int      DsMix(DslATV *vol);
DslLOC  *DsIntToPos(int i, DslLOC *p);
int      DsPosToInt(DslLOC *p);
int      DsSetDebug(int level);
DslFILE *DsSearchFile(DslFILE *fp, char *name);
int      DsRead(DslLOC *pos, int sectors, u_long *buf, int mode);
int      DsRead2(DslLOC *pos, int mode);
int      DsReadSync(u_char *result);

#endif /* PSYQ_LIBDS_H */
