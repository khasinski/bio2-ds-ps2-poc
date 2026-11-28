/* PSY-Q voice controls mapped to SPU2 core 0. The bank mirror permits
 * reads and preserves adjacent data during aligned hardware DMA. */
#include <string.h>
#include <LIBSPU.H>
#include "ps2_spu2.h"
#define SPU_RAM_SIZE 0x80000
#define NVOICE 24
unsigned char psx_spu_ram[SPU_RAM_SIZE] __attribute__((aligned(64)));
enum { PH_OFF, PH_ATTACK, PH_RELEASE };
typedef struct {
    unsigned int start, loop;
    int loop_by_user, phase;
    unsigned short pitch, adsr1, adsr2;
    short voll, volr;
} Voice;
static Voice vc[NVOICE];
static unsigned int noise_mask, reverb_mask, xfer_addr;
static int muted, noise_clock;
static short main_l = 0x3fff, main_r = 0x3fff;

void psx_spu_key_on(int n)
{
    Voice *v = &vc[n];
    ps2_spu2_note(n, v->start, v->pitch, v->voll, v->volr, v->adsr1, v->adsr2);
    if (v->loop_by_user) ps2_spu2_loop(n, v->loop);
    v->phase = PH_ATTACK;
}
void psx_spu_key_off(int n)
{
    if (vc[n].phase == PH_OFF) return;
    ps2_spu2_key(1u << n, 0);
    vc[n].phase = PH_RELEASE;
}
void psx_spu_set_voice(int n, unsigned int addr, unsigned short pitch, short voll, short volr,
                       unsigned short adsr1, unsigned short adsr2)
{
    Voice *v = &vc[n];
    v->start = addr & ~15u;
    v->loop_by_user = 0;
    v->pitch = pitch;
    v->voll = voll;
    v->volr = volr;
    v->adsr1 = adsr1;
    v->adsr2 = adsr2;
}

void psx_spu_set_pitch(int n, unsigned short pitch) { vc[n].pitch = pitch; ps2_spu2_pitch(n, pitch); }
void psx_spu_set_volume(int n, short l, short r) { vc[n].voll = l; vc[n].volr = r; ps2_spu2_volume(n, l, r); }
void psx_spu_get_volume(int n, short *l, short *r) { *l = vc[n].voll; *r = vc[n].volr; }
int psx_spu_voice_active(int n)
{
    if (vc[n].phase != PH_OFF && !ps2_spu2_level(n)) vc[n].phase = PH_OFF;
    return vc[n].phase != PH_OFF;
}
int psx_spu_voice_released(int n) { return vc[n].phase != PH_ATTACK; }
void psx_spu_set_reverb(int on, int left, int right, int type)
{
    ps2_spu2_effect(on, left, right, type);
}
/* --- LIBSPU API --- */

void SpuInit(void)
{
    ps2_spu2_key(0xffffff, 0);
    memset(vc, 0, sizeof(vc));
    noise_mask = reverb_mask = 0;
    muted = noise_clock = 0;
    ps2_spu2_noise(0);
    ps2_spu2_wet(0);
    main_l = main_r = 0x3FFF;
    if (!muted) ps2_spu2_main(main_l, main_r);
}
void SpuInitHot(void) { SpuInit(); }
void SpuStart(void) {}
void SpuQuit(void) { ps2_spu2_key(0xffffff, 0); memset(vc, 0, sizeof(vc)); }
long SpuSetMute(long on_off)
{
    muted = on_off != 0;
    ps2_spu2_main(muted ? 0 : main_l, muted ? 0 : main_r);
    return muted;
}
long SpuGetMute(void) { return muted; }
long SpuSetNoiseClock(long n_clock) { noise_clock = n_clock & 63; ps2_spu2_noise_clock(noise_clock); return noise_clock; }
long SpuGetNoiseClock(void) { return noise_clock; }

static unsigned int apply_bits(unsigned int cur, long on_off, unsigned long bits)
{
    if (on_off == 0) return cur & ~(unsigned int)bits;
    if (on_off == 8) return (unsigned int)bits;      /* SPU_BIT: set exactly */
    return cur | (unsigned int)bits;
}
unsigned long SpuSetNoiseVoice(long on_off, unsigned long voice_bit)
{ noise_mask = apply_bits(noise_mask, on_off, voice_bit & 0xFFFFFF); ps2_spu2_noise(noise_mask); return noise_mask; }
unsigned long SpuGetNoiseVoice(void) { return noise_mask; }

/* reverb: state only */
long SpuSetReverb(long on_off) { return on_off; }
long SpuGetReverb(void) { return 0; }
long SpuSetReverbModeParam(SpuReverbAttr *attr) { (void)attr; return 0; }
void SpuGetReverbModeParam(SpuReverbAttr *attr) { (void)attr; }
long SpuSetReverbDepth(SpuReverbAttr *attr) { (void)attr; return 0; }
long SpuReserveReverbWorkArea(long on_off) { return on_off; }
long SpuIsReverbWorkAreaReserved(long on_off) { (void)on_off; return 0; }
unsigned long SpuSetReverbVoice(long on_off, unsigned long voice_bit)
{ reverb_mask = apply_bits(reverb_mask, on_off, voice_bit & 0xFFFFFF); ps2_spu2_wet(reverb_mask); return reverb_mask; }
unsigned long SpuGetReverbVoice(void) { return reverb_mask; }
long SpuClearReverbWorkArea(long mode) { (void)mode; return 0; }

unsigned long SpuSetTransferStartAddr(unsigned long addr)
{
    if (addr >= SPU_RAM_SIZE) return 0;
    xfer_addr = (unsigned int)addr & ~7u;
    return xfer_addr;
}
unsigned long SpuGetTransferStartAddr(void) { return xfer_addr; }
unsigned long SpuWrite(unsigned char *addr, unsigned long size)
{
    if (xfer_addr + size > SPU_RAM_SIZE) size = SPU_RAM_SIZE - xfer_addr;
    memcpy(&psx_spu_ram[xfer_addr], addr, size);
    return ps2_spu2_upload(xfer_addr, size) == 0 ? size : 0;
}
unsigned long SpuWrite0(unsigned long size)
{
    if (xfer_addr + size > SPU_RAM_SIZE) size = SPU_RAM_SIZE - xfer_addr;
    memset(&psx_spu_ram[xfer_addr], 0, size);
    return ps2_spu2_upload(xfer_addr, size) == 0 ? size : 0;
}
unsigned long SpuRead(unsigned char *addr, unsigned long size)
{
    if (xfer_addr + size > SPU_RAM_SIZE) size = SPU_RAM_SIZE - xfer_addr;
    memcpy(addr, &psx_spu_ram[xfer_addr], size);
    return size;
}
long SpuSetTransferMode(long mode) { (void)mode; return 0; }
long SpuGetTransferMode(void) { return 0; }
long SpuIsTransferCompleted(long flag) { (void)flag; return 1; }

/* SPU RAM allocator (simple bump allocator above the 0x1010-byte system area) */
static unsigned int malloc_top = 0x1010;
long SpuInitMalloc(long num, char *top) { (void)top; malloc_top = 0x1010; return num; }
long SpuMalloc(long size)
{
    unsigned int a = (malloc_top + 15) & ~15u;
    if (a + (unsigned long)size > SPU_RAM_SIZE) return -1;
    malloc_top = a + (unsigned int)size;
    return (long)a;
}
long SpuMallocWithStartAddr(unsigned long addr, long size)
{
    if (addr + (unsigned long)size > SPU_RAM_SIZE) return -1;
    if (addr + size > malloc_top) malloc_top = (unsigned int)(addr + size);
    return (long)addr;
}
void SpuFree(unsigned long addr) { (void)addr; }

unsigned long SpuSetKey(long on_off, unsigned long voice_bit)
{
    int k;
    for (k = 0; k < NVOICE; k++) {
        if (!((voice_bit >> k) & 1)) continue;
        if (on_off) psx_spu_key_on(k);
        else psx_spu_key_off(k);
    }
    return voice_bit;
}

/* libspu: SPU_ON 1, SPU_OFF 0, SPU_OFF_ENV_ON 2 (keyed off, still releasing), SPU_ON_ENV_OFF 3 */
long SpuGetKeyStatus(unsigned long voice_bit)
{
    int k;
    for (k = 0; k < NVOICE; k++)
        if ((voice_bit >> k) & 1) {
            if (!psx_spu_voice_active(k)) return 0;
            if (vc[k].phase == PH_RELEASE) return 2;
            return 1;
        }
    return -1;
}

static unsigned short adsr1_from(SpuVoiceAttr *a, unsigned long m, unsigned short cur)
{
    if (m & SPU_VOICE_ADSR_AMODE) cur = (cur & 0x7FFF) | (a->a_mode == SPU_VOICE_EXPIncN ? 0x8000 : 0);
    if (m & SPU_VOICE_ADSR_AR) cur = (cur & ~0x7F00) | ((a->ar & 0x7F) << 8);
    if (m & SPU_VOICE_ADSR_DR) cur = (cur & ~0x00F0) | ((a->dr & 0xF) << 4);
    if (m & SPU_VOICE_ADSR_SL) cur = (cur & ~0x000F) | (a->sl & 0xF);
    return cur;
}
static unsigned short adsr2_from(SpuVoiceAttr *a, unsigned long m, unsigned short cur)
{
    if (m & SPU_VOICE_ADSR_SMODE) {
        long sm = a->s_mode;
        cur &= 0x3FFF;
        if (sm == SPU_VOICE_EXPIncN || sm == SPU_VOICE_EXPDec) cur |= 0x8000;
        if (sm == SPU_VOICE_LINEARDecN || sm == SPU_VOICE_LINEARDecR || sm == SPU_VOICE_EXPDec) cur |= 0x4000;
    }
    if (m & SPU_VOICE_ADSR_SR) cur = (cur & ~0x1FC0) | ((a->sr & 0x7F) << 6);
    if (m & SPU_VOICE_ADSR_RMODE) cur = (cur & ~0x20) | (a->r_mode == SPU_VOICE_EXPDec ? 0x20 : 0);
    if (m & SPU_VOICE_ADSR_RR) cur = (cur & ~0x1F) | (a->rr & 0x1F);
    return cur;
}

static unsigned short note_pitch(unsigned short note, unsigned short sample_note)
{
    /* notes are 8.8 (semitone.fraction); pitch 0x1000 plays the sample at its own rate */
    int d = (int)note - (int)sample_note;   /* 1/256 semitone */
    float p = 4096.0f;
    while (d >= 256 * 12) { p *= 2.0f; d -= 256 * 12; }
    while (d < 0) { p *= 0.5f; d += 256 * 12; }
    {
        /* 2^(d/3072) for 0 <= d < 3072, by semitones and a linear remainder */
        static const float semi[12] = { 1.0f, 1.059463f, 1.122462f, 1.189207f, 1.259921f, 1.334840f,
                                        1.414214f, 1.498307f, 1.587401f, 1.681793f, 1.781797f, 1.887749f };
        int s = d >> 8;
        p *= semi[s] * (1.0f + 0.059463f * (float)(d & 255) / 256.0f);
    }
    return p > 0x3FFF ? 0x3FFF : (unsigned short)p;
}

void SpuSetVoiceAttr(SpuVoiceAttr *a)
{
    unsigned long m = a->mask ? a->mask : 0xFFFFFFFF;
    int k;
    for (k = 0; k < NVOICE; k++) {
        Voice *v = &vc[k];
        if (!((a->voice >> k) & 1)) continue;
        if (m & SPU_VOICE_VOLL) v->voll = a->volume.left;
        if (m & SPU_VOICE_VOLR) v->volr = a->volume.right;
        if (m & SPU_VOICE_PITCH) v->pitch = a->pitch;
        if (m & SPU_VOICE_NOTE) v->pitch = note_pitch(a->note, a->sample_note);
        if (m & SPU_VOICE_WDSA) v->start = a->addr & ~15u;
        if (m & SPU_VOICE_LSAX) { v->loop = a->loop_addr & ~15u; v->loop_by_user = 1; }
        if (m & SPU_VOICE_ADSR_ADSR1) v->adsr1 = a->adsr1;
        if (m & SPU_VOICE_ADSR_ADSR2) v->adsr2 = a->adsr2;
        v->adsr1 = adsr1_from(a, m, v->adsr1);
        v->adsr2 = adsr2_from(a, m, v->adsr2);
        if (v->phase != PH_OFF) {
            ps2_spu2_voice(k, v->start, v->adsr1, v->adsr2);
            ps2_spu2_volume(k, v->voll, v->volr);
            ps2_spu2_pitch(k, v->pitch);
            if (m & SPU_VOICE_LSAX) ps2_spu2_loop(k, v->loop);
        }
    }
}

void SpuGetVoiceAttr(SpuVoiceAttr *a)
{
    int k;
    for (k = 0; k < NVOICE; k++)
        if ((a->voice >> k) & 1) {
            Voice *v = &vc[k];
            int level = ps2_spu2_level(k);
            a->volume.left = v->voll;
            a->volume.right = v->volr;
            a->volumex.left = (short)((v->voll * level) >> 15);
            a->volumex.right = (short)((v->volr * level) >> 15);
            a->pitch = v->pitch;
            a->envx = (short)level;
            a->addr = v->start;
            a->loop_addr = v->loop;
            a->adsr1 = v->adsr1;
            a->adsr2 = v->adsr2;
            a->ar = (v->adsr1 >> 8) & 0x7F;
            a->dr = (v->adsr1 >> 4) & 0xF;
            a->sl = v->adsr1 & 0xF;
            a->sr = (v->adsr2 >> 6) & 0x7F;
            a->rr = v->adsr2 & 0x1F;
            return;
        }
}

void SpuSetCommonAttr(SpuCommonAttr *attr)
{
    unsigned long m = attr->mask ? attr->mask : 3;
    if (m & 1) main_l = attr->mvol.left;     /* SPU_COMMON_MVOLL */
    if (m & 2) main_r = attr->mvol.right;    /* SPU_COMMON_MVOLR */
    if (!muted) ps2_spu2_main(main_l, main_r);
}
void SpuGetCommonAttr(SpuCommonAttr *attr)
{
    memset(attr, 0, sizeof(*attr));
    attr->mvol.left = main_l;
    attr->mvol.right = main_r;
}
void psx_spu_set_main(short l, short r) { main_l = l; main_r = r; if (!muted) ps2_spu2_main(l, r); }

void SpuGetVoiceEnvelope(int v_num, short *envx) { if (envx) *envx = (short)ps2_spu2_level(v_num % NVOICE); }
void SpuGetVoiceVolume(int v_num, short *voll, short *volr)
{
    if (voll) *voll = vc[v_num % NVOICE].voll;
    if (volr) *volr = vc[v_num % NVOICE].volr;
}
void SpuSetVoiceVolume(int v_num, short voll, short volr) { psx_spu_set_volume(v_num % NVOICE, voll, volr); }
void SpuSetVoicePitch(int v_num, unsigned short pitch) { psx_spu_set_pitch(v_num % NVOICE, pitch); }
long SpuSetIRQ(long on_off) { (void)on_off; return 0; }
unsigned long SpuSetIRQAddr(unsigned long addr) { return addr; }
