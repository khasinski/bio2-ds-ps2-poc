/*
 *  PSY-Q <LIBSND.H> compatibility for the PS2 port (sequenced music / sound effects).
 *
 *  All functions are mocks in ps2/src/mock/libsnd.c. Bio2/lib holds the author's partial C
 *  reconstruction of LIBSND (the members the SDK patches for byte matching); it is left out
 *  of the PS2 build because it drives SPU registers directly.
 */
#ifndef PSYQ_LIBSND_H
#define PSYQ_LIBSND_H

#include "psx_port.h"

#define SS_SEQ_TABSIZ 176

#define SS_SERIAL_A 0
#define SS_SERIAL_B 1
#define SS_MIX 0
#define SS_REV 1
#define SS_SOFF 0
#define SS_SON 1
#define SS_IMEDIATE 0
#define SS_IMMEDIATE 0
#define SS_WAIT_COMPLETED 1

#define SS_NOTICK 0x1000
#define SS_NOTICK0 0
#define SS_TICK60 1
#define SS_TICK240 2
#define SS_TICK120 3
#define SS_TICK50 4
#define SS_TICKVSYNC 5
#define SS_TICKMODE_MAX 6

#define SSPLAY_PAUSE 0
#define SSPLAY_PLAY 1
#define SSPLAY_INFINITY 0

#define SS_REV_TYPE_OFF 0
#define SS_REV_TYPE_ROOM 1
#define SS_REV_TYPE_STUDIO_A 2
#define SS_REV_TYPE_STUDIO_B 3
#define SS_REV_TYPE_STUDIO_C 4
#define SS_REV_TYPE_HALL 5
#define SS_REV_TYPE_SPACE 6
#define SS_REV_TYPE_ECHO 7
#define SS_REV_TYPE_DELAY 8
#define SS_REV_TYPE_PIPE 9

typedef struct VabHdr {
    long           form;
    long           ver;
    long           id;
    unsigned long  fsize;
    unsigned short reserved0;
    unsigned short ps;
    unsigned short ts;
    unsigned short vs;
    unsigned char  mvol;
    unsigned char  pan;
    unsigned char  attr1;
    unsigned char  attr2;
    unsigned long  reserved1;
} VabHdr;

typedef struct ProgAtr {
    unsigned char tones;
    unsigned char mvol;
    unsigned char prior;
    unsigned char mode;
    unsigned char mpan;
    char          reserved0;
    short         attr;
    unsigned long reserved1;
    unsigned long reserved2;
} ProgAtr;

typedef struct VagAtr {
    unsigned char  prior;
    unsigned char  mode;
    unsigned char  vol;
    unsigned char  pan;
    unsigned char  center;
    unsigned char  shift;
    unsigned char  min;
    unsigned char  max;
    unsigned char  vibW;
    unsigned char  vibT;
    unsigned char  porW;
    unsigned char  porT;
    unsigned char  pbmin;
    unsigned char  pbmax;
    unsigned char  reserved1;
    unsigned char  reserved2;
    unsigned short adsr1;
    unsigned short adsr2;
    short          prog;
    short          vag;
    short          reserved[4];
} VagAtr;

typedef struct SndVolume {
    unsigned short left;
    unsigned short right;
} SndVolume;

typedef struct SndVolume2 {
    short left;
    short right;
} SndVolume2;

typedef void (*SsMarkCallbackProc)(short seq_no, short sep_no, short data);

void  SsInit(void);
void  SsInitHot(void);
void  SsSetTableSize(char *table, short s_max, short t_max);
void  SsSetTickMode(long tick_mode);
void  SsStart(void);
void  SsStart2(void);
void  SsEnd(void);
void  SsQuit(void);
void  SsSeqCalledTbyT(void);
void  SsSetMVol(short voll, short volr);
void  SsGetMVol(SndVolume *m_vol);
void  SsSetRVol(short voll, short volr);
void  SsSetSerialAttr(char s_num, char attr, char mode);
char  SsGetSerialAttr(char s_num, char attr);
void  SsSetSerialVol(char s_num, short voll, short volr);
void  SsGetSerialVol(char s_num, SndVolume *s_vol);
void  SsSetMono(void);
void  SsSetStereo(void);
char  SsSetReservedVoice(char voices);
void  SsSetNck(short n_clock);
short SsGetNck(void);
void  SsSetNoiseOn(short voll, short volr);
void  SsSetNoiseOff(void);

short SsVabOpenHead(unsigned char *addr, short vab_id);
short SsVabOpenHeadSticky(unsigned char *addr, short vab_id, unsigned long sbaddr);
short SsVabTransBody(unsigned char *addr, short vab_id);
short SsVabTransBodyPartly(unsigned char *addr, unsigned long bufsize, short vab_id);
short SsVabTransCompleted(short immediate_flag);
short SsVabOpen(unsigned char *addr, VabHdr *vab_header);
void  SsVabClose(short vab_id);
short SsVabFakeHead(unsigned char *addr, short vab_id, unsigned long sbaddr);
short SsVabFakeBody(short vab_id);

short SsSeqOpen(unsigned long *addr, short vab_id);
void  SsSeqClose(short seq_access_num);
void  SsSeqPlay(short seq_access_num, char play_mode, short l_count);
void  SsSeqPause(short seq_access_num);
void  SsSeqReplay(short seq_access_num);
void  SsSeqStop(short seq_access_num);
void  SsSeqSetVol(short seq_access_num, short voll, short volr);
void  SsSeqGetVol(short seq_access_num, short seq_num, short *voll, short *volr);
void  SsSeqSetNext(short seq_access_num1, short seq_access_num2);
void  SsSeqSetCrescendo(short seq_access_num, short vol, long v_time);
void  SsSeqSetDecrescendo(short seq_access_num, short vol, long v_time);
void  SsSeqSetAccelerando(short seq_access_num, long tempo, long v_time);
void  SsSeqSetRitardando(short seq_access_num, long tempo, long v_time);
short SsIsEos(short access_num, short seq_num);

short SsSepOpen(unsigned long *addr, short vab_id, short seq_num);
void  SsSepClose(short sep_access_num);
void  SsSepPlay(short sep_access_num, short seq_num, char play_mode, short l_count);
void  SsSepPause(short sep_access_num, short seq_num);
void  SsSepReplay(short sep_access_num, short seq_num);
void  SsSepStop(short sep_access_num, short seq_num);
void  SsSepSetVol(short sep_access_num, short seq_num, short voll, short volr);
void  SsSepSetDecrescendo(short sep_access_num, short seq_num, short vol, long v_time);

void  SsUtReverbOn(void);
void  SsUtReverbOff(void);
short SsUtSetReverbType(short type);
short SsUtGetReverbType(void);
void  SsUtSetReverbDepth(short ldepth, short rdepth);
void  SsUtSetReverbFeedback(short feedback);
void  SsUtSetReverbDelay(short delay);
short SsUtKeyOn(short vab_id, short prog, short tone, short note, short fine, short voll, short volr);
short SsUtKeyOff(short voice, short vab_id, short prog, short tone, short note);
short SsUtKeyOnV(short voice, short vab_id, short prog, short tone, short note, short fine,
                 short voll, short volr);
short SsUtKeyOffV(short voice);
void  SsUtAllKeyOff(short mode);
short SsUtSetVVol(short vc, short voll, short volr);
short SsUtGetVVol(short vc, short *voll, short *volr);
short SsUtSetDetVVol(short vc, short detvoll, short detvolr);
short SsUtGetDetVVol(short vc, short *detvoll, short *detvolr);
short SsUtPitchBend(short voice, short vab_id, short prog, short note, short pbend);
short SsUtChangePitch(short voice, short vab_id, short prog, short old_note, short old_fine,
                      short new_note, short new_fine);
short SsUtGetVagAtr(short vab_id, short prog, short tone, VagAtr *vagatr);
short SsUtSetVagAtr(short vab_id, short prog, short tone, VagAtr *vagatr);
short SsUtGetProgAtr(short vab_id, short prog, ProgAtr *progatr);
short SsUtSetProgAtr(short vab_id, short prog, ProgAtr *progatr);
void  SsSetMarkCallback(short access_num, short seq_num, SsMarkCallbackProc proc);

#endif /* PSYQ_LIBSND_H */
