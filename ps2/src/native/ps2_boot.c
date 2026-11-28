/*
 *  PS2 port: native EE start-up glue (PS2SDK side; never sees the PSY-Q headers).
 *
 *  The game's own main() (Bio2/prog/MAIN.C) is the program entry point, called by the PS2SDK
 *  crt0. This constructor runs before it: SIF RPC is needed for printf (routed to the IOP
 *  console) and for host:/cdrom0: file access.
 *  It also brings up the GS (ps2_gs.c) and the pads (ps2_pad.c).
 */
#include <stdio.h>
#include <kernel.h>
#include <sifrpc.h>

int psx_printf(const char *fmt, ...);
void ps2_gs_init(void);
void ps2_pad_init(void);
void ps2_audio_init(void);

static void __attribute__((constructor)) ps2_boot(void)
{
    SifInitRpc(0);
    psx_printf("Resident Evil 2 DS - PS2 native port\n");
    ps2_gs_init();
    ps2_pad_init();
    ps2_audio_init();
}
