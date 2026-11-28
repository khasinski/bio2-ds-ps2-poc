/*
 *  PSY-Q <LIBSPU.H> compatibility for the PS2 port.
 *
 *  The SPU is reached from the IOP on the PS2 (SPU2, through libsd/audsrv); the EE cannot touch
 *  its registers. All functions are mocks in ps2/src/mock/libspu.c.
 */
#ifndef PSYQ_LIBSPU_H
#define PSYQ_LIBSPU_H

#include "psx_port.h"

#define SPU_SUCCESS 0
#define SPU_INVALID_ARGS (-3)
#define SPU_DIAG (-2)
#define SPU_CHECK (-1)
#define SPU_OFF 0
#define SPU_ON 1
#define SPU_CLEAR 2
#define SPU_RESET 3
#define SPU_DONT_CARE 4
#define SPU_ALL 0
#define SPU_CDONLY 5
#define SPU_VOICEONLY 6
#define SPU_CONT 7
#define SPU_BIT 8
#define SPU_NULL 0

#define SPU_00CH (1 << 0)
#define SPU_ALLCH 0xFFFFFF
#define SPU_KEYCH(x) (1 << (x))
#define SPU_VOICECH(x) SPU_KEYCH(x)

#define SPU_TRANSFER_BY_DMA 0L
#define SPU_TRANSFER_BY_IO 1L
#define SPU_TRANSFER_WAIT 1
#define SPU_TRANSFER_PEEK 0
#define SPU_TRANSFER_GLANCE SPU_TRANSFER_PEEK

#define SPU_REV_MODE_OFF 0
#define SPU_REV_MODE_ROOM 1
#define SPU_REV_MODE_STUDIO_A 2
#define SPU_REV_MODE_STUDIO_B 3
#define SPU_REV_MODE_STUDIO_C 4
#define SPU_REV_MODE_HALL 5
#define SPU_REV_MODE_SPACE 6
#define SPU_REV_MODE_ECHO 7
#define SPU_REV_MODE_DELAY 8
#define SPU_REV_MODE_PIPE 9
#define SPU_REV_MODE_MAX 10
#define SPU_REV_MODE_CLEAR_WA 0x100

#define SPU_REV_MODE (1 << 0)
#define SPU_REV_DEPTHL (1 << 1)
#define SPU_REV_DEPTHR (1 << 2)
#define SPU_REV_DELAYTIME (1 << 3)
#define SPU_REV_FEEDBACK (1 << 4)

#define SPU_VOICE_DIRECT 0
#define SPU_VOICE_LINEARIncN 1
#define SPU_VOICE_LINEARIncR 2
#define SPU_VOICE_LINEARDecN 3
#define SPU_VOICE_LINEARDecR 4
#define SPU_VOICE_EXPIncN 5
#define SPU_VOICE_EXPIncR 6
#define SPU_VOICE_EXPDec 7
#define SPU_VOICE_EXPDecN 7
#define SPU_VOICE_EXPDecR 7

#define SPU_VOICE_VOLL (1 << 0)
#define SPU_VOICE_VOLR (1 << 1)
#define SPU_VOICE_VOLMODEL (1 << 2)
#define SPU_VOICE_VOLMODER (1 << 3)
#define SPU_VOICE_PITCH (1 << 4)
#define SPU_VOICE_NOTE (1 << 5)
#define SPU_VOICE_SAMPLE_NOTE (1 << 6)
#define SPU_VOICE_WDSA (1 << 7)
#define SPU_VOICE_ADSR_AMODE (1 << 8)
#define SPU_VOICE_ADSR_SMODE (1 << 9)
#define SPU_VOICE_ADSR_RMODE (1 << 10)
#define SPU_VOICE_ADSR_AR (1 << 11)
#define SPU_VOICE_ADSR_DR (1 << 12)
#define SPU_VOICE_ADSR_SR (1 << 13)
#define SPU_VOICE_ADSR_RR (1 << 14)
#define SPU_VOICE_ADSR_SL (1 << 15)
#define SPU_VOICE_LSAX (1 << 16)
#define SPU_VOICE_ADSR_ADSR1 (1 << 17)
#define SPU_VOICE_ADSR_ADSR2 (1 << 18)

#define SPU_COMMON_MVOLL (1 << 0)
#define SPU_COMMON_MVOLR (1 << 1)
#define SPU_COMMON_MVOLMODEL (1 << 2)
#define SPU_COMMON_MVOLMODER (1 << 3)
#define SPU_COMMON_RVOLL (1 << 4)
#define SPU_COMMON_RVOLR (1 << 5)
#define SPU_COMMON_CDVOLL (1 << 6)
#define SPU_COMMON_CDVOLR (1 << 7)
#define SPU_COMMON_CDREV (1 << 8)
#define SPU_COMMON_CDMIX (1 << 9)
#define SPU_COMMON_EXTVOLL (1 << 10)
#define SPU_COMMON_EXTVOLR (1 << 11)
#define SPU_COMMON_EXTREV (1 << 12)
#define SPU_COMMON_EXTMIX (1 << 13)

typedef struct {
    short left;
    short right;
} SpuVolume;

typedef struct {
    unsigned long  voice;
    unsigned long  mask;
    SpuVolume      volume;
    SpuVolume      volmode;
    SpuVolume      volumex;
    unsigned short pitch;
    unsigned short note;
    unsigned short sample_note;
    short          envx;
    unsigned long  addr;
    unsigned long  loop_addr;
    long           a_mode;
    long           s_mode;
    long           r_mode;
    unsigned short ar;
    unsigned short dr;
    unsigned short sr;
    unsigned short rr;
    unsigned short sl;
    unsigned short adsr1;
    unsigned short adsr2;
} SpuVoiceAttr;

typedef struct {
    unsigned long mask;
    long          mode;
    SpuVolume     depth;
    long          delay;
    long          feedback;
} SpuReverbAttr;

typedef struct {
    SpuVolume volume;
    long      reverb;
    long      mix;
} SpuExtAttr;

typedef struct {
    unsigned long mask;
    SpuVolume     mvol;
    SpuVolume     mvolmode;
    SpuVolume     mvolx;
    SpuExtAttr    cd;
    SpuExtAttr    ext;
} SpuCommonAttr;

typedef void (*SpuIRQCallbackProc)(void);
typedef void (*SpuTransferCallbackProc)(void);

void          SpuInit(void);
void          SpuInitHot(void);
void          SpuStart(void);
void          SpuQuit(void);
long          SpuSetMute(long on_off);
long          SpuGetMute(void);
long          SpuSetNoiseClock(long n_clock);
long          SpuGetNoiseClock(void);
unsigned long SpuSetNoiseVoice(long on_off, unsigned long voice_bit);
unsigned long SpuGetNoiseVoice(void);
long          SpuSetReverb(long on_off);
long          SpuGetReverb(void);
long          SpuSetReverbModeParam(SpuReverbAttr *attr);
void          SpuGetReverbModeParam(SpuReverbAttr *attr);
long          SpuSetReverbDepth(SpuReverbAttr *attr);
long          SpuReserveReverbWorkArea(long on_off);
long          SpuIsReverbWorkAreaReserved(long on_off);
unsigned long SpuSetReverbVoice(long on_off, unsigned long voice_bit);
unsigned long SpuGetReverbVoice(void);
long          SpuClearReverbWorkArea(long mode);
unsigned long SpuWrite(unsigned char *addr, unsigned long size);
unsigned long SpuWrite0(unsigned long size);
unsigned long SpuRead(unsigned char *addr, unsigned long size);
long          SpuSetTransferMode(long mode);
long          SpuGetTransferMode(void);
unsigned long SpuSetTransferStartAddr(unsigned long addr);
unsigned long SpuGetTransferStartAddr(void);
long          SpuIsTransferCompleted(long flag);
SpuTransferCallbackProc SpuSetTransferCallback(SpuTransferCallbackProc func);
long          SpuInitMalloc(long num, char *top);
long          SpuMalloc(long size);
long          SpuMallocWithStartAddr(unsigned long addr, long size);
void          SpuFree(unsigned long addr);
unsigned long SpuSetKey(long on_off, unsigned long voice_bit);
long          SpuGetKeyStatus(unsigned long voice_bit);
void          SpuSetVoiceAttr(SpuVoiceAttr *arg);
void          SpuGetVoiceAttr(SpuVoiceAttr *arg);
void          SpuSetCommonAttr(SpuCommonAttr *attr);
void          SpuGetCommonAttr(SpuCommonAttr *attr);
void          SpuGetVoiceEnvelope(int v_num, short *envx);
void          SpuGetVoiceVolume(int v_num, short *voll, short *volr);
void          SpuSetVoiceVolume(int v_num, short voll, short volr);
void          SpuSetVoicePitch(int v_num, unsigned short pitch);
long          SpuSetIRQ(long on_off);
unsigned long SpuSetIRQAddr(unsigned long addr);
SpuIRQCallbackProc SpuSetIRQCallback(SpuIRQCallbackProc func);

#endif /* PSYQ_LIBSPU_H */
