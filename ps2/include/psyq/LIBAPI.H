/*
 *  PSY-Q <LIBAPI.H> compatibility for the PS2 port: PS1 BIOS calls (threads, events,
 *  critical sections, memory card, file I/O). Mocks in ps2/src/mock/libapi.c.
 *
 */
#ifndef PSYQ_LIBAPI_H
#define PSYQ_LIBAPI_H

#include "KERNEL.H"

long  OpenTh(long (*func)(void), unsigned long sp, unsigned long gp);
int   CloseTh(long thread);
int   ChangeTh(long thread);
long  OpenEvent(unsigned long desc, long spec, long mode, long (*func)(void));
long  CloseEvent(long event);
long  WaitEvent(long event);
long  TestEvent(long event);
long  EnableEvent(long event);
long  DisableEvent(long event);
void  DeliverEvent(unsigned long ev1, long ev2);
void  UnDeliverEvent(unsigned long ev1, long ev2);
long  OpenRCnt(unsigned long spec, unsigned short target, long mode);
long  GetRCnt(unsigned long spec);
long  ResetRCnt(unsigned long spec);
long  StartRCnt(unsigned long spec);
long  StopRCnt(unsigned long spec);
long  SetRCnt(unsigned long spec, unsigned short target, long mode);
void  EnterCriticalSection(void);
void  ExitCriticalSection(void);
long  SetSp(long new_sp);
long  GetSp(void);
long  GetGp(void);
long  GetCr(void);
long  GetSr(void);
long  GetSysSp(void);
void  ChangeClearPAD(long val);
void  ChangeClearRCnt(long t, long m);
void *_get_errno(void);

void  InitCARD(long val);
long  StartCARD(void);
long  StopCARD(void);
void  _bu_init(void);
long  _card_info(long chan);
long  _card_clear(long chan);
long  _card_load(long chan);
long  _card_auto(long val);
void  _new_card(void);
long  _card_status(long drv);
long  _card_wait(long drv);
unsigned long _card_chan(void);
long  _card_write(long chan, long block, unsigned char *buf);
long  _card_read(long chan, long block, unsigned char *buf);
long  _card_format(long chan);

/* BIOS file functions (open/read/lseek/... renamed to psx_*) are in KERNEL.H */

/* PSY-Q LIBSN host-PC file server (development kits only) */
long  PCinit(void);
long  PCopen(char *name, long flags, long perms);
long  PCcreat(char *name, long perms);
long  PClseek(long fd, long offset, long mode);
long  PCread(long fd, char *buff, long len);
long  PCwrite(long fd, char *buff, long len);
long  PCclose(long fd);

#endif /* PSYQ_LIBAPI_H */
