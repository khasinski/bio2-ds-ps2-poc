/*
 *  PS2 port: controller input through PS2SDK libpad (rom0:SIO2MAN + rom0:PADMAN), converted
 *  to the PS1 DualShock receive format the game parses.
 *
 *  Debug aid: if host:autopad.txt exists, each line "<vblank> <buttons-hex> <frames>" holds the
 *  given PS1 button bits down for <frames> vblanks starting at <vblank>, on port 0. Lets a test
 *  run walk through menus. Bits (active-high in the file): low byte SELECT 01, L3 02, R3 04,
 *  START 08, UP 10, RIGHT 20, DOWN 40, LEFT 80; high byte L2 0100, R2 0200, L1 0400, R1 0800,
 *  TRIANGLE 1000, CIRCLE 2000, CROSS 4000, SQUARE 8000.
 */
#include <stdio.h>
#include <string.h>
#include <kernel.h>
#include <loadfile.h>
#include <libpad.h>
#include "ps2_bridge.h"

int psx_printf(const char *fmt, ...);

static char pad_area[2][256] __attribute__((aligned(64)));

/* test aid: written by an external controller over PCSX2's PINE socket. Bit 31 set: the low
 * 16 bits are PS1 button bits held on port 0 (same encoding as autopad.txt). */
volatile unsigned int ps2_dbg_pad_override;
static int pad_open[2];
static int pad_ready;

#define MAX_AUTO 64
static struct { unsigned int at, len; unsigned short bits; } autopad[MAX_AUTO];
static int autopad_n;

void ps2_pad_init(void)
{
    FILE *f;
    int i;
    if (pad_ready)
        return;
    pad_ready = 1;
    if (SifLoadModule("rom0:SIO2MAN", 0, NULL) < 0 || SifLoadModule("rom0:PADMAN", 0, NULL) < 0) {
        psx_printf("[ps2] pad modules failed to load\n");
    } else if (padInit(0) == 1) {
        for (i = 0; i < 2; i++)
            pad_open[i] = padPortOpen(i, 0, pad_area[i]) != 0;
    }
    f = fopen("host:autopad.txt", "r");
    if (f) {
        unsigned int at, bits, len;
        while (autopad_n < MAX_AUTO && fscanf(f, "%u %x %u", &at, &bits, &len) == 3) {
            autopad[autopad_n].at = at;
            autopad[autopad_n].bits = (unsigned short)bits;
            autopad[autopad_n].len = len;
            autopad_n++;
        }
        fclose(f);
        psx_printf("[ps2] %d scripted pad presses\n", autopad_n);
    }
}

int ps2_pad_poll(int port, unsigned char out[8])
{
    struct padButtonStatus st;
    unsigned short btns = 0xFFFF;
    int connected = 0, i;
    unsigned int now = ps2_vblank_count();

    if (!pad_ready)
        ps2_pad_init();

    out[0] = 0xFF;
    out[1] = 0x41;
    out[2] = out[3] = 0xFF; /* no buttons (active-low) */
    out[4] = out[5] = out[6] = out[7] = 0x80;

    if (port >= 0 && port < 2 && pad_open[port]) {
        int state = padGetState(port, 0);
        /* only trust stable reads: during the connection handshake padRead returns junk
         * (e.g. 1E 00), which active-low means almost every button held */
        if (state == PAD_STATE_STABLE && padRead(port, 0, &st) != 0 && st.ok == 0) {
            btns = st.btns;
            out[1] = (st.mode >> 4) == 0x7 ? 0x73 : 0x41;
            out[4] = st.rjoy_h;
            out[5] = st.rjoy_v;
            out[6] = st.ljoy_h;
            out[7] = st.ljoy_v;
            connected = 1;
        }
    }
    if (port == 0 && (ps2_dbg_pad_override & 0x80000000u)) {
        btns &= (unsigned short)~(ps2_dbg_pad_override & 0xFFFF);
        connected = 1;
    }
    if (port == 0) {
        for (i = 0; i < autopad_n; i++) {
            if (now >= autopad[i].at && now < autopad[i].at + autopad[i].len) {
                btns &= (unsigned short)~autopad[i].bits;
                connected = 1;
            }
        }
    }
    if (connected) {
        out[0] = 0x00;
        out[2] = (unsigned char)(btns & 0xFF);
        out[3] = (unsigned char)(btns >> 8);
    }
    return connected;
}
