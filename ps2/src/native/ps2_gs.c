/*
 *  PS2 port: GS bring-up and vertical-blank timing.
 *
 *  The PS1 GPU runs on the GS (gs_gpu.c): ps2_gs_init brings it up with the EE copy of VRAM
 *  (psx_vram in libgpu.c). A vblank interrupt handler counts display fields.
 */
#include <stdio.h>
#include <kernel.h>
#include "ps2_bridge.h"

int psx_printf(const char *fmt, ...);

static volatile unsigned int vblank_count;
static int ready;

static int vblank_handler(int cause)
{
    (void)cause;
    vblank_count++;
    ExitHandler();
    return 0;
}

void ps2_gs_init(void)
{
    if (ready)
        return;
    ready = 1;
    ps2_gs_gpu_init(psx_vram);
    AddIntcHandler(INTC_VBLANK_S, vblank_handler, 0);
    EnableIntc(INTC_VBLANK_S);
}

unsigned int ps2_vsync_wait(unsigned int v)
{
    if (!ready)
        ps2_gs_init();
    /* the wait doubles as audio time: keep audsrv's small buffer topped up (every ~1 ms) */
    {
        unsigned int c0, c1;
        __asm__ volatile("mfc0 %0, $9" : "=r"(c0));
        while (vblank_count == v) {
            __asm__ volatile("mfc0 %0, $9" : "=r"(c1));
            if (c1 - c0 > 294912u) {
                ps2_audio_pump();
                c0 = c1;
            }
        }
    }
    return vblank_count;
}

unsigned int ps2_vblank_count(void)
{
    return vblank_count;
}
