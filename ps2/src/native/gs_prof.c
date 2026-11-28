/*
 *  PS2 port: lightweight profiler. Section timers use the EE cycle counter. Enabled by host:prof.txt
 *  ("<start-vblank> <end-vblank>"); the report goes to the serial log at <end-vblank>.
 */
#include <stdio.h>
#include "ps2_bridge.h"

int psx_printf(const char *fmt, ...);

static const char *names[PROF_N] = { "DrawOTag", "LoadImage", "present", "vsync-wait" };
static unsigned long long acc[PROF_N];
static unsigned int frames, start_vbl, end_vbl;
static int state; /* 0 off/not loaded, 1 waiting, 2 running, 3 done */


static void load(void)
{
    FILE *f = fopen("host:prof.txt", "r");
    state = 3;
    if (!f)
        return;
    if (fscanf(f, "%u %u", &start_vbl, &end_vbl) == 2 && end_vbl > start_vbl)
        state = 1;
    fclose(f);
}

void ps2_prof_add(int id, unsigned int cycles)
{
    if (state == 2)
        acc[id] += cycles;
}

void ps2_prof_frame(void)
{
    unsigned int v = ps2_vblank_count();
    int i;
    if (state == 0)
        load();
    if (state == 1 && v >= start_vbl) {
        state = 2;
        for (i = 0; i < PROF_N; i++)
            acc[i] = 0;
        frames = 0;
        start_vbl = v;
    }
    if (state != 2)
        return;
    frames++;
    if (v >= end_vbl) {
        unsigned int vb = v - start_vbl;
        state = 3;
        psx_printf("[prof] %u game frames in %u vblanks (%.2f vblanks/frame)\n", frames, vb,
                   frames ? (double)vb / frames : 0.0);
        for (i = 0; i < PROF_N; i++)
            psx_printf("[prof] %-10s %7.2f ms/frame\n", names[i],
                       frames ? (double)acc[i] / 294912.0 / frames : 0.0);
        psx_printf("[prof] end\n");
    }
}
