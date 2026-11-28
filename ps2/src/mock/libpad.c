/*
 *  PS2 port: LIBPAD. PadInitDirect keeps the game's receive buffers; psx_pad_update (called
 *  from VSync, as LIBPAD refreshes them from the vblank interrupt on the PS1) fills them from
 *  the real controllers via ps2_pad_poll (ps2/src/native/ps2_pad.c), in PS1 receive format.
 *  Actuators (PadSetAct...) are accepted and ignored.
 */
#include <LIBPAD.H>
#include "ps2_bridge.h"

static unsigned char *pad_buf[2];
static int pad_connected[2];
static int pad_started;

void psx_ram_guard_check(void);

void psx_pad_update(void)
{
    int i;
    unsigned char pkt[8];
    ps2_trace_alive();
    psx_ram_guard_check();
    if (!pad_started)
        return;
    for (i = 0; i < 2; i++) {
        pad_connected[i] = ps2_pad_poll(i, pkt);
        if (pad_buf[i]) {
            int k;
            for (k = 0; k < 8; k++)
                pad_buf[i][k] = pkt[k];
        }
    }
}

void PadInitDirect(unsigned char *pad1, unsigned char *pad2)
{
    pad_buf[0] = pad1;
    pad_buf[1] = pad2;
}
void PadInitMtap(unsigned char *pad1, unsigned char *pad2) { PadInitDirect(pad1, pad2); }
void PadInitGun(unsigned char *pad, int mode) { PSX_MOCK(); (void)pad; (void)mode; }
void PadStartCom(void) { pad_started = 1; psx_pad_update(); }
void PadStopCom(void) { pad_started = 0; }
int PadGetState(int port) { return pad_connected[(port >> 4) & 1] ? PadStateStable : PadStateDiscon; }
int PadInfoMode(int port, int term, int offs)
{
    (void)offs;
    if (term == InfoModeCurID)
        return pad_buf[(port >> 4) & 1] && pad_buf[(port >> 4) & 1][1] == 0x73 ? 7 : 4;
    if (term == InfoModeCurExID)
        return 0;
    return 0;
}
int PadInfoAct(int port, int acno, int term) { (void)port; (void)acno; (void)term; return 0; }
int PadInfoComb(int port, int listno, int offs) { (void)port; (void)listno; (void)offs; return 0; }
int PadSetActAlign(int port, unsigned char *data) { (void)port; (void)data; return 1; }
int PadSetMainMode(int socket, int offs, int lock) { (void)socket; (void)offs; (void)lock; return 1; }
void PadSetAct(int port, unsigned char *data, int len) { (void)port; (void)data; (void)len; }
unsigned PadEnableCom(unsigned mode) { return mode; }
