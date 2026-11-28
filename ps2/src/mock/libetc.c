/*
 *  PS2 port: LIBETC (VSync, interrupt callbacks, video mode).
 *
 *  VSync is real: on the PS2 there are no PS1 interrupts driving the GPU, pads and CD in the
 *  background, so every VSync(0)/VSync(n) is also the point where the port shows the frame
 *  (psx_gpu_present), refreshes the pad buffers and lets the virtual CD drive deliver sectors.
 *  VSyncCallback(s) run from VSync for the same reason (they are not interrupt-driven).
 */
#include <LIBETC.H>
#include "ps2_bridge.h"

int PadIdentifier;

void psx_gpu_present(void) __attribute__((weak));
void psx_pad_update(void);
void psx_cd_pump(void);

static long video_mode = MODE_NTSC;
static void (*vsync_cb)(void);
static void (*vsync_cbs[8])(void);
static unsigned int last_vsync;

static void service_vblank(void)
{
    int i;
    psx_pad_update();
    psx_cd_pump();
    ps2_audio_pump();
    if (vsync_cb)
        vsync_cb();
    for (i = 0; i < 8; i++)
        if (vsync_cbs[i])
            vsync_cbs[i]();
}

/* EE cycle counter (294.912 MHz); one NTSC line (15734 Hz) is about 18744 cycles */
static unsigned int last_vsync_cyc;
static inline unsigned int ee_cycles(void) { unsigned int c; __asm__ volatile("mfc0 %0, $9" : "=r"(c)); return c; }

int VSync(int mode)
{
    unsigned int now, elapsed;
    unsigned int target, t0, t1;
    if (mode < 0)
        return (int)ps2_vblank_count();
    if (mode == 1) {
        /* horizontal lines since the last VSync() (MEM_CARD.C waits for 300 of them) */
        return (int)((ee_cycles() - last_vsync_cyc) / 18744);
    }
    ps2_prof_frame();
    t0 = ps2_cycles();
    if (psx_gpu_present)
        psx_gpu_present();
    t1 = ps2_cycles();
    ps2_prof_add(PROF_PRESENT, t1 - t0);

    /* A positive interval includes the fields spent drawing since the last sync. */
    now = ps2_vblank_count();
    target = mode == 0 ? now + 1 : last_vsync + (unsigned int)mode;
    while ((int)(target - now) > 0) {
        now = ps2_vsync_wait(now);
        if ((int)(target - now) > 0)
            service_vblank();
        now = ps2_vblank_count();
    }
    ps2_prof_add(PROF_VSYNC_WAIT, ps2_cycles() - t1);
    elapsed = now - last_vsync;
    last_vsync = now;
    service_vblank();
    last_vsync_cyc = ee_cycles();
    return (int)(elapsed * 262); /* approximate hsync count */
}

int VSyncCallback(void (*f)(void)) { vsync_cb = f; return 0; }
int VSyncCallbacks(int ch, void (*f)(void)) { if (ch >= 0 && ch < 8) vsync_cbs[ch] = f; return 0; }
int CheckCallback(void) { return 0; }
int ResetCallback(void) { return 0; }
int RestartCallback(void) { return 0; }
int StopCallback(void) { return 0; }
long GetVideoMode(void) { return video_mode; }
long SetVideoMode(long mode) { long old = video_mode; video_mode = mode; return old; }
void PadInit(int mode) { PSX_MOCK(); (void)mode; }
unsigned long PadRead(int id) { PSX_MOCK(); (void)id; return 0; }
void PadStop(void) { PSX_MOCK(); }
