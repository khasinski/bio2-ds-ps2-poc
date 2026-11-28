/*
 *  PSY-Q <LIBCD.H> compatibility for the PS2 port.
 *
 *  The game drives the drive through LIBDS; from LIBCD it only uses the movie-stream ring
 *  buffer functions (St*) and the CdlLOC/StHEADER types. Mocks in ps2/src/mock/libcd.c.
 */
#ifndef PSYQ_LIBCD_H
#define PSYQ_LIBCD_H

#include <SYS/TYPES.H>
#include "psx_port.h"

#define CdlModeStream  0x100
#define CdlModeStream2 0x120
#define CdlModeSpeed   0x80
#define CdlModeRT      0x40
#define CdlModeSize1   0x20
#define CdlModeSize0   0x10
#define CdlModeSF      0x08
#define CdlModeRept    0x04
#define CdlModeAP      0x02
#define CdlModeDA      0x01

typedef struct {
    u_char minute;
    u_char second;
    u_char sector;
    u_char track;
} CdlLOC;

typedef struct {
    CdlLOC pos;
    u_long size;
    char   name[16];
} CdlFILE;

typedef struct {
    u_char  file;
    u_char  chan;
    u_short pad;
} CdlFILTER;

typedef struct {
    u_char val0;
    u_char val1;
    u_char val2;
    u_char val3;
} CdlATV;

/* STR movie sector header */
typedef struct {
    u_short id;
    u_short type;
    u_short secCount;
    u_short nSectors;
    u_long  frameCount;
    u_long  frameSize;
    u_short width;
    u_short height;
    u_long  dummy1;
    u_long  dummy2;
    CdlLOC  loc;
} StHEADER;

#define StFREE     0x0000
#define StREWIND   0x0001
#define StCOMPLETE 0x0002
#define StBUSY     0x0003
#define StLOCK     0x0004

void   StSetRing(u_long *ring_addr, u_long ring_size);
void   StClearRing(void);
void   StUnSetRing(void);
void   StSetStream(u_long mode, u_long start_frame, u_long end_frame, void (*func1)(void),
                   void (*func2)(void));
void   StSetEmulate(u_long *addr, u_long mode, u_long start_frame, u_long end_frame,
                    void (*func1)(void), void (*func2)(void));
u_long StFreeRing(u_long *base);
u_long StGetNext(u_long **addr, u_long **header);
u_long StSetMask(u_long mask, u_long start, u_long end);
void   StCdInterrupt(void);
int    StGetBackloc(CdlLOC *loc);
void   StSetChannel(u_long channel);

#endif /* PSYQ_LIBCD_H */
