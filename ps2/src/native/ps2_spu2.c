/* Core 0 plays the game's VAG banks. audsrv streams XA PCM on core 1. */
#include <stdio.h>
#include <kernel.h>
#include <loadfile.h>
#include <iopheap.h>
#include <libsdr.h>
#include "ps2_spu2.h"

extern unsigned char sdrdrv_irx[], psx_spu_ram[];
extern unsigned int size_sdrdrv_irx;
int psx_printf(const char *, ...);
#define BANK_BASE 0x5000
#define STAGING_SIZE 16384
static void *staging;
static SifRpcClientData_t client __attribute__((aligned(64)));
static int packet[16] __attribute__((aligned(64)));
static int command(int cmd, int a, int b, int c, int d, int e)
{
    packet[1] = a;
    packet[2] = b;
    packet[3] = c;
    packet[4] = d;
    packet[5] = e;
    if (SifCallRpc(&client, cmd, 0, packet, sizeof packet, packet, 16, NULL, NULL) < 0)
        return -1;
    return packet[0];
}
static int reg(int cmd, int entry, int value)
{
    return staging ? command(cmd, entry, value, 0, 0, 0) : 0;
}

int ps2_spu2_init(void)
{
    int status;
    if (SifExecModuleBuffer(sdrdrv_irx, size_sdrdrv_irx, 0, NULL, &status) < 0 || status < 0 ||
        SifInitIopHeap() < 0)
        return -1;
    do {
        if (SifBindRpc(&client, sce_SDR_DEV, 0) < 0) return -1;
    } while (!client.server);
    staging = SifAllocIopHeap(STAGING_SIZE);
    if (!staging) return -1;
    reg(rSdSetSwitch, SD_SWITCH_VMIXL, 0xffffff);
    reg(rSdSetSwitch, SD_SWITCH_VMIXR, 0xffffff);
    reg(rSdSetParam, SD_PARAM_MMIX, 0xc00);
    reg(rSdSetParam, SD_PARAM_MMIX | 1, reg(rSdGetParam, SD_PARAM_MMIX | 1, 0) | 0xcc);
    ps2_spu2_main(0x3fff, 0x3fff);
    return 0;
}

/* Transfer complete cache lines from the bank mirror so an unaligned partial
 * VAB write preserves the neighbouring ADPCM blocks. */
int ps2_spu2_upload(unsigned int addr, unsigned int size)
{
    unsigned int pos, end;
    if (!staging || addr > 0x80000 || size > 0x80000 - addr) return -1;
    end = (addr + size + 63) & ~63u;
    for (pos = addr & ~63u; size && pos < end;) {
        unsigned int n = end - pos;
        if (n > STAGING_SIZE) n = STAGING_SIZE;
        SyncDCache(psx_spu_ram + pos, psx_spu_ram + pos + n);
        if (sceSdTransToIOP(psx_spu_ram + pos, staging, n, 1) < 0 ||
            command(rSdVoiceTrans, 0, SD_TRANS_WRITE, (int)staging, BANK_BASE + pos, n) < 0 ||
            reg(rSdVoiceTransStatus, 0, 1) < 0) return -1;
        pos += n;
    }
    return 0;
}
void ps2_spu2_voice(int n, unsigned int addr, unsigned short a1, unsigned short a2)
{
    int v = SD_VOICE(0, n);
    reg(rSdSetAddr, SD_VADDR_SSA | v, BANK_BASE + addr);
    reg(rSdSetParam, SD_VPARAM_ADSR1 | v, a1);
    reg(rSdSetParam, SD_VPARAM_ADSR2 | v, a2);
}
/* Send one note atomically so chord timing does not depend on a series
 * of EE-to-IOP round trips. The server consumes the count in entry zero. */
void ps2_spu2_note(int n, unsigned int addr, unsigned short pitch, short left, short right,
                   unsigned short adsr1, unsigned short adsr2)
{
    int v = SD_VOICE(0, n);
    sceSdBatch note[] __attribute__((aligned(64))) = {
        {0, 7, 0},
        {SD_BATCH_SETADDR, SD_VADDR_SSA | v, BANK_BASE + addr},
        {SD_BATCH_SETPARAM, SD_VPARAM_ADSR1 | v, adsr1},
        {SD_BATCH_SETPARAM, SD_VPARAM_ADSR2 | v, adsr2},
        {SD_BATCH_SETPARAM, SD_VPARAM_PITCH | v, (pitch * 147u + 80) / 160},
        {SD_BATCH_SETPARAM, SD_VPARAM_VOLL | v, (unsigned short)left},
        {SD_BATCH_SETPARAM, SD_VPARAM_VOLR | v, (unsigned short)right},
        {SD_BATCH_SETSWITCH, SD_SWITCH_KON, 1u << n}
    };
    if (staging)
        SifCallRpc(&client, rSdProcBatch2, 0, note, sizeof note, packet, 16, NULL, NULL);
}
void ps2_spu2_noise_clock(int clock)
{
    reg(rSdSetCoreAttr, SD_CORE_NOISE_CLK, clock);
}
void ps2_spu2_loop(int n, unsigned int addr)
{
    reg(rSdSetAddr, SD_VADDR_LSAX | SD_VOICE(0, n), BANK_BASE + addr);
}
void ps2_spu2_pitch(int n, unsigned short pitch)
{
    reg(rSdSetParam, SD_VPARAM_PITCH | SD_VOICE(0, n), (pitch * 147u + 80) / 160);
}
void ps2_spu2_volume(int n, short left, short right)
{
    reg(rSdSetParam, SD_VPARAM_VOLL | SD_VOICE(0, n), left);
    reg(rSdSetParam, SD_VPARAM_VOLR | SD_VOICE(0, n), right);
}
static short master_l, master_r;
static int xa_l = 127, xa_r = 127;
void ps2_spu2_xa_volume(int left, int right)
{
    xa_l = left;
    xa_r = right;
    reg(rSdSetParam, SD_PARAM_BVOLL | 1, left * 0x7fff / 127);
    reg(rSdSetParam, SD_PARAM_BVOLR | 1, right * 0x7fff / 127);
}
void ps2_spu2_restore_volume(void)
{
    reg(rSdSetParam, SD_PARAM_MVOLL, master_l);
    reg(rSdSetParam, SD_PARAM_MVOLR, master_r);
    ps2_spu2_xa_volume(xa_l, xa_r);
}
void ps2_spu2_main(short left, short right)
{
    master_l = left;
    master_r = right;
    ps2_spu2_restore_volume();
}
void ps2_spu2_key(unsigned int voices, int on)
{
    reg(rSdSetSwitch, on ? SD_SWITCH_KON : SD_SWITCH_KOFF, voices);
}
int ps2_spu2_level(int n)
{
    return reg(rSdGetParam, SD_VPARAM_ENVX | SD_VOICE(0, n), 0);
}
void ps2_spu2_noise(unsigned int voices) { reg(rSdSetSwitch, SD_SWITCH_NON, voices); }
void ps2_spu2_wet(unsigned int voices)
{
    reg(rSdSetSwitch, SD_SWITCH_VMIXEL, voices);
    reg(rSdSetSwitch, SD_SWITCH_VMIXER, voices);
}
void ps2_spu2_effect(int on, int left, int right, int mode)
{
    static union { sceSdEffectAttr attr; char packet[64]; } effect __attribute__((aligned(64)));
    if (!staging) return;
    effect.attr.mode = mode & 15;
    effect.attr.depth_L = left;
    effect.attr.depth_R = right;
    SifCallRpc(&client, rSdSetEffectAttr, 0, &effect, sizeof effect, packet, 16, NULL, NULL);
    reg(rSdSetCoreAttr, SD_CORE_EFFECT_ENABLE, on);
    reg(rSdSetParam, SD_PARAM_MMIX, on ? 0xf00 : 0xc00);
}

/* A hardware tap after the core 0 master volume. It also exercises
 * the actual bank transfer, ADPCM decoder, envelope and mixing path. */
void ps2_spu2_probe(void)
{
    static int enabled = -1;
    static short samples[1024] __attribute__((aligned(64)));
    static SifRpcReceiveData_t receive __attribute__((aligned(64)));
    if (enabled < 0) {
        FILE *f = fopen("host:spu2probe.txt", "r");
        enabled = f != NULL;
        if (f) fclose(f);
    }
    if (!enabled) return;
    if (command(rSdVoiceTrans, 0, SD_TRANS_READ, (int)staging, 0x1000, sizeof samples) < 0 ||
        reg(rSdVoiceTransStatus, 0, 1) < 0 ||
        sceSifGetOtherData(&receive, staging, samples, sizeof samples, 0) < 0) return;
    int peak[2] = {0, 0};
    for (int i = 0; i < 1024; i++) {
        int amplitude = samples[i] < 0 ? -samples[i] : samples[i];
        if (amplitude > peak[i / 512]) peak[i / 512] = amplitude;
    }
    psx_printf("[spu2] core 0 stereo peak %d %d\n", peak[0], peak[1]);
}
