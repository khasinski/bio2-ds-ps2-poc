/*
 *  PSY-Q <KERNEL.H> compatibility for the PS2 port: PS1 BIOS kernel types and constants.
 *
 *  Not to be confused with PS2SDK's <kernel.h>: this directory must never be on the include
 *  path of files that use PS2SDK headers (the mount is case-insensitive).
 */
#ifndef PSYQ_KERNEL_H
#define PSYQ_KERNEL_H

#include "psx_port.h"

/* thread control block register indices (PS1 BIOS TCB.reg[]) */
#define R_ZR 0
#define R_AT 1
#define R_V0 2
#define R_V1 3
#define R_A0 4
#define R_A1 5
#define R_A2 6
#define R_A3 7
#define R_T0 8
#define R_T1 9
#define R_T2 10
#define R_T3 11
#define R_T4 12
#define R_T5 13
#define R_T6 14
#define R_T7 15
#define R_S0 16
#define R_S1 17
#define R_S2 18
#define R_S3 19
#define R_S4 20
#define R_S5 21
#define R_S6 22
#define R_S7 23
#define R_T8 24
#define R_T9 25
#define R_K0 26
#define R_K1 27
#define R_GP 28
#define R_SP 29
#define R_FP 30
#define R_RA 31
#define R_EPC 32
#define R_MDHI 33
#define R_MDLO 34
#define R_SR 35
#define R_CAUSE 36
#define NREGS 40

/* event descriptors and specs */
#define DescMask 0xff000000
#define DescTH DescMask
#define DescHW 0xf0000000
#define DescEV 0xf1000000
#define DescRC 0xf2000000
#define DescUEV 0xf3000000
#define DescSW 0xf4000000

#define HwVBLANK (DescHW | 0x01)
#define HwGPU (DescHW | 0x02)
#define HwCdRom (DescHW | 0x03)
#define HwDMAC (DescHW | 0x04)
#define HwRTC0 (DescHW | 0x05)
#define HwRTC1 (DescHW | 0x06)
#define HwRTC2 (DescHW | 0x07)
#define HwCNTL (DescHW | 0x08)
#define HwSPU (DescHW | 0x09)
#define HwPIO (DescHW | 0x0a)
#define HwSIO (DescHW | 0x0b)
#define HwCPU (DescHW | 0x10)
#define HwCARD (DescHW | 0x11)
#define HwCARD_0 (DescHW | 0x12)
#define HwCARD_1 (DescHW | 0x13)
#define SwCARD (DescSW | 0x01)
#define SwMATH (DescSW | 0x02)

#define RCntCNT0 (DescRC | 0x00)
#define RCntCNT1 (DescRC | 0x01)
#define RCntCNT2 (DescRC | 0x02)
#define RCntCNT3 (DescRC | 0x03)

#define RCntMdINTR 0x1000
#define RCntMdNOINTR 0x2000
#define RCntMdSC 0x0001
#define RCntMdSP 0x0000
#define RCntMdFR 0x0000
#define RCntMdGATE 0x0010

#define EvSpCZ 0x0001
#define EvSpINT 0x0002
#define EvSpIOE 0x0004
#define EvSpCLOSE 0x0008
#define EvSpACK 0x0010
#define EvSpCOMP 0x0020
#define EvSpDR 0x0040
#define EvSpDE 0x0080
#define EvSpTIMOUT 0x0100
#define EvSpERROR 0x8000
#define EvSpNEW 0x2000
#define EvSpTRAP 0x1000
#define EvSpUNKNOWN 0x4000

#define EvMdINTR 0x1000
#define EvMdNOINTR 0x2000

#define EvStUNUSED 0x0000
#define EvStWAIT 0x1000
#define EvStACTIVE 0x2000
#define EvStALREADY 0x4000

#define TcbMdRT 0x1000
#define TcbMdPRI 0x2000
#define TcbStUNUSED 0x1000
#define TcbStACTIVE 0x4000

struct ToT {
    unsigned long *head;
    long size;
};

struct TCBH {
    struct TCB *entry;
    long flag;
};

struct TCB {
    long status;
    long mode;
    unsigned long reg[NREGS];
    long system[6];
};

struct EvCB {
    unsigned long desc;
    long status;
    long spec;
    long mode;
    long (*FHandler)(void);
    long system[2];
};

struct EXEC {
    unsigned long pc0;
    unsigned long gp0;
    unsigned long t_addr;
    unsigned long t_size;
    unsigned long d_addr;
    unsigned long d_size;
    unsigned long b_addr;
    unsigned long b_size;
    unsigned long s_addr;
    unsigned long s_size;
    unsigned long sp, fp, gp, ret, base;
};

struct XF_HDR {
    char key[8];
    unsigned long text;
    unsigned long data;
    struct EXEC exec;
    char title[60];
};

struct DIRENTRY {
    char name[20];
    long attr;
    long size;
    struct DIRENTRY *next;
    long head;
    char system[4];
};

/*
 *  PS1 BIOS file functions (memory card "bu00:"/"bu10:" devices). They have the same names as
 *  the newlib POSIX calls, so they are renamed to psx_* to keep them from binding to newlib at
 *  link time. Here rather than in LIBAPI.H because MEM_CARD.C only includes KERNEL.H and calls
 *  them without prototypes. Implemented in ps2/src/mock/libcard.c (card images kept on the
 *  PS2 memory card by ps2/src/native/ps2_mc.c).
 */
long  psx_open(char *devname, unsigned long flag);
long  psx_close(long fd);
long  psx_lseek(long fd, long offset, long flag);
long  psx_read(long fd, void *buf, long n);
long  psx_write(long fd, void *buf, long n);
long  psx_ioctl(long fd, long com, long arg);
struct DIRENTRY *psx_firstfile(char *name, struct DIRENTRY *dir);
struct DIRENTRY *psx_nextfile(struct DIRENTRY *dir);
long  psx_erase(char *name);
long  psx_undelete(char *name);
long  psx_format(char *fs);
long  psx_rename(char *src, char *dest);
long  psx_cd(char *path);

#define open(...)      psx_open(__VA_ARGS__)
#define close(...)     psx_close(__VA_ARGS__)
#define lseek(...)     psx_lseek(__VA_ARGS__)
#define read(...)      psx_read(__VA_ARGS__)
#define write(...)     psx_write(__VA_ARGS__)
#define ioctl(...)     psx_ioctl(__VA_ARGS__)
#define firstfile(...) psx_firstfile(__VA_ARGS__)
#define nextfile(...)  psx_nextfile(__VA_ARGS__)
#define erase(...)     psx_erase(__VA_ARGS__)
#define undelete(...)  psx_undelete(__VA_ARGS__)
#define format(...)    psx_format(__VA_ARGS__)
#define cd(...)        psx_cd(__VA_ARGS__)

#endif /* PSYQ_KERNEL_H */
