/*
 *  PS2 port: PCM audio output (audsrv on the IOP, SPU2) and the CD-XA ADPCM decoder used for the
 *  sound of STR movies.
 *
 *  Boot: the embedded libsd.irx + audsrv.irx (ps2sdk), output 48 kHz / 16-bit / stereo.
 *  ps2_xa_sector() takes one raw 2352-byte XA audio sector (Form 2: subheader at +16, 18 sound
 *  groups of 128 bytes at +24), decodes it (4-bit ADPCM, PSX-SPX "CDROM XA ADPCM" algorithm),
 *  resamples 37800/18900 Hz to 48000 Hz and appends it to an EE-side FIFO that ps2_audio_pump
 *  (every VSync) feeds to audsrv. It never blocks the game.
 *  Sequencer events drive SPU2 voices independently of the XA stream.
 */
#include <string.h>
#include <stdio.h>
#include <kernel.h>
#include <loadfile.h>
#include <audsrv.h>
#include <sbv_patches.h>
#include "ps2_bridge.h"
#include "ps2_spu2.h"
void psx_snd_tick(int samples);

int psx_printf(const char *fmt, ...);
extern unsigned char audsrv_irx[], libsd_irx[];
extern unsigned int size_libsd_irx;
extern unsigned int size_audsrv_irx;

#define OUT_RATE 48000

static int audio_ok;
static int stream_stopped;
static unsigned int dropped;

/* EE-side PCM FIFO: movie streams read their sectors in bursts (overdue video frames are read
 * back to back), so sound arrives faster than real time for a moment; audsrv's own buffer is
 * only 20 KB. The FIFO absorbs the bursts and ps2_audio_pump (every VSync) feeds audsrv. */
#define FIFO_BYTES (512 * 1024)
static unsigned char fifo[FIFO_BYTES] __attribute__((aligned(64)));
static unsigned int fifo_rd, fifo_len;
static unsigned int total_in, total_out;

static void fifo_put(const unsigned char *p, unsigned int n)
{
    unsigned int wr, k;
    if (n > FIFO_BYTES - fifo_len) {     /* overflow: drop the oldest data */
        unsigned int drop = n - (FIFO_BYTES - fifo_len);
        fifo_rd = (fifo_rd + drop) % FIFO_BYTES;
        fifo_len -= drop;
        dropped++;
    }
    wr = (fifo_rd + fifo_len) % FIFO_BYTES;
    k = FIFO_BYTES - wr < n ? FIFO_BYTES - wr : n;
    memcpy(&fifo[wr], p, k);
    memcpy(&fifo[0], p + k, n - k);
    fifo_len += n;
}

/* test aid: host:wavdump.txt holding "<start vblank> <seconds>" records the XA PCM stream
 * (48 kHz, 16-bit stereo, raw) to host:audio.raw */
static void wav_tap(const short *p, int bytes)
{
    static int state;                  /* 0 unknown, 1 waiting/recording, 2 off */
    static unsigned int start, limit, written;
    static FILE *out;
    static unsigned char buf[64 * 1024];
    static int fill;
    if (state == 2)
        return;
    if (state == 0) {
        FILE *f = fopen("host:wavdump.txt", "r");
        unsigned int secs = 0;
        state = 2;
        if (!f)
            return;
        if (fscanf(f, "%u %u", &start, &secs) == 2) {
            limit = secs * 48000 * 4;
            state = 1;
        }
        fclose(f);
        return;
    }
    if (ps2_vblank_count() < start)
        return;
    if (!out && !(out = fopen("host:audio.raw", "wb"))) {
        state = 2;
        return;
    }
    while (bytes > 0) {
        int k = (int)sizeof buf - fill < bytes ? (int)sizeof buf - fill : bytes;
        memcpy(buf + fill, p, (unsigned int)k);
        fill += k;
        p += k / 2;
        bytes -= k;
        if (fill == (int)sizeof buf) {
            fwrite(buf, 1, (unsigned int)fill, out);
            written += (unsigned int)fill;
            fill = 0;
        }
    }
    if (written >= limit) {
        fclose(out);
        psx_printf("[audio] wrote host:audio.raw (%u bytes)\n", written);
        state = 2;
    }
}

void ps2_audio_pump(void)
{
    static unsigned int last_vblank;
    unsigned int now, n;
    int room;
    if (!audio_ok) return;
    now = ps2_vblank_count();
    if (last_vblank != now && now % 120 == 0) ps2_spu2_probe();
    while (last_vblank != now) {
        last_vblank++;
        psx_snd_tick(735);
    }
    if (!fifo_len) return;
    room = audsrv_available();
    while (room > 0 && fifo_len) {
        n = FIFO_BYTES - fifo_rd;
        if (n > fifo_len) n = fifo_len;
        if (n > (unsigned int)room) n = room;
        n &= ~3u;
        if (!n) break;
        int sent = audsrv_play_audio((const char *)fifo + fifo_rd, n);
        if (sent <= 0) break;
        if (stream_stopped) {
            ps2_spu2_restore_volume();
            stream_stopped = 0;
        }
        n = (unsigned int)sent;
        wav_tap((const short *)(fifo + fifo_rd), n);
        fifo_rd = (fifo_rd + n) % FIFO_BYTES;
        fifo_len -= n;
        total_out += n;
        room -= n;
    }
}

void ps2_audio_init(void)
{
    int ret = 0;
    struct audsrv_fmt_t fmt;
    /* the BIOS LOADFILE cannot load modules from EE memory until patched */
    sbv_patch_enable_lmb();
    /* PS2SDK's libsd: the BIOS rom0:LIBSD (1.04) never drains audsrv's buffer */
    if (SifExecModuleBuffer(libsd_irx, size_libsd_irx, 0, NULL, &ret) < 0) {
        psx_printf("[audio] libsd.irx failed\n");
        return;
    }
    if (SifExecModuleBuffer(audsrv_irx, size_audsrv_irx, 0, NULL, &ret) < 0) {
        psx_printf("[audio] audsrv.irx failed\n");
        return;
    }
    if (audsrv_init() != 0) {
        psx_printf("[audio] audsrv_init failed\n");
        return;
    }
    fmt.freq = OUT_RATE;
    fmt.bits = 16;
    fmt.channels = 2;
    if (audsrv_set_format(&fmt) != 0) {
        psx_printf("[audio] audsrv_set_format failed\n");
        return;
    }
    /* audsrv unmutes its PCM input on first play and resets core 0 volume
     * then. Start the stream before assigning core 0 to game voices. */
    static const short silence[32];
    audsrv_set_volume(MAX_VOLUME);
    if (audsrv_play_audio((const char *)silence, sizeof silence) != sizeof silence) return;
    if (ps2_spu2_init() < 0) {
        psx_printf("[audio] SPU2 voice driver failed\n");
        return;
    }
    psx_printf("[audio] SPU2 core 0 voices ready\n");
    audio_ok = 1;
    psx_printf("[audio] audsrv ready (48 kHz stereo)\n");
}

/* --- XA ADPCM --- */
static const int xa_pos[4] = { 0, 60, 115, 98 };
static const int xa_neg[4] = { 0, 0, -52, -55 };

static int xa_old[2], xa_older[2];
static unsigned int rs_pos;   /* resampler phase, 16.16 */
static short rs_last[2];

void ps2_xa_reset(void)
{
    xa_old[0] = xa_old[1] = xa_older[0] = xa_older[1] = 0;
    fifo_rd = fifo_len = 0;
    rs_pos = 0;
    rs_last[0] = rs_last[1] = 0;
    if (audio_ok && !stream_stopped) {
        audsrv_stop_audio();
        ps2_spu2_restore_volume();
        stream_stopped = 1;
    }
}

/* a new XA stream (in-game voice): fresh decoder history, the output keeps playing */
void ps2_xa_new_stream(void)
{
    xa_old[0] = xa_old[1] = xa_older[0] = xa_older[1] = 0;
    rs_pos = 0;
    rs_last[0] = rs_last[1] = 0;
}

static void decode_unit(const unsigned char *grp, int unit, int ch, short *dst, int stride)
{
    int param = grp[4 + unit];
    int shift = 12 - (param & 0x0F);
    int filter = (param >> 4) & 3;
    int f0 = xa_pos[filter], f1 = xa_neg[filter];
    int j;
    for (j = 0; j < 28; j++) {
        int t = (grp[16 + (unit >> 1) + j * 4] >> ((unit & 1) * 4)) & 0x0F;
        int s;
        if (t & 8)
            t -= 16;
        s = (shift >= 0 ? (t << shift) : (t >> -shift)) + ((xa_old[ch] * f0 + xa_older[ch] * f1 + 32) >> 6);
        if (s > 32767) s = 32767;
        if (s < -32768) s = -32768;
        dst[j * stride] = (short)s;
        xa_older[ch] = xa_old[ch];
        xa_old[ch] = s;
    }
}

void ps2_xa_sector(const unsigned char *raw)
{
    static short pcm[2016 * 2 * 2];           /* decoded, interleaved L/R (mono duplicated) */
    static short out[(2016 * 2 * 48000 / 18900 + 8) * 2];
    const unsigned char *data = raw + 24;
    int coding = raw[19];
    int stereo = (coding & 3) == 1;
    int rate = (coding & 0x0C) ? 18900 : 37800;
    int frames = 0, g, u, n, i;
    unsigned int step;

    if (!audio_ok || (coding & 0x30)) /* 8-bit XA not handled */
        return;
    for (g = 0; g < 18; g++) {
        const unsigned char *grp = data + g * 128;
        if (stereo) {
            for (u = 0; u < 8; u += 2) {
                decode_unit(grp, u, 0, &pcm[(frames + (u / 2) * 28) * 2], 2);
                decode_unit(grp, u + 1, 1, &pcm[(frames + (u / 2) * 28) * 2 + 1], 2);
            }
            frames += 112;
        } else {
            for (u = 0; u < 8; u++) {
                decode_unit(grp, u, 0, &pcm[(frames + u * 28) * 2], 2);
                for (i = 0; i < 28; i++)
                    pcm[(frames + u * 28 + i) * 2 + 1] = pcm[(frames + u * 28 + i) * 2];
            }
            frames += 224;
        }
    }

    /* linear resample to 48 kHz */
    step = (unsigned int)(((unsigned long long)rate << 16) / OUT_RATE);
    n = 0;
    while ((rs_pos >> 16) < (unsigned int)frames) {
        unsigned int k = rs_pos >> 16, f = rs_pos & 0xFFFF;
        int c;
        for (c = 0; c < 2; c++) {
            int a = k == 0 ? rs_last[c] : pcm[(k - 1) * 2 + c];
            int b = pcm[k * 2 + c];
            out[n * 2 + c] = (short)(a + (((b - a) * (int)f) >> 16));
        }
        n++;
        rs_pos += step;
    }
    rs_pos -= (unsigned int)frames << 16;
    rs_last[0] = pcm[(frames - 1) * 2];
    rs_last[1] = pcm[(frames - 1) * 2 + 1];

    {
        static unsigned int sectors, peak;
        for (i = 0; i < frames * 2; i += 7) {
            int a = pcm[i] < 0 ? -pcm[i] : pcm[i];
            if ((unsigned int)a > peak)
                peak = (unsigned int)a;
        }
        if (++sectors % 150 == 1)
            psx_printf("[audio] xa sectors %u, %d Hz %s, peak %u, fifo %u, in %u, out %u bytes, vbl %u, overflows %u\n",
                       sectors, rate, stereo ? "stereo" : "mono", peak, fifo_len, total_in, total_out,
                       ps2_vblank_count(), dropped);
    }
    total_in += (unsigned int)n * 4;
    fifo_put((const unsigned char *)out, (unsigned int)n * 4);
    ps2_audio_pump();
}
