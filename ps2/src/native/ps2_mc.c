/*
 *  PS2 port: storage of the emulated PS1 memory cards on the PS2 memory card (PS2SDK libmc,
 *  rom0:MCMAN + embedded mcserv-old, matching the rom0:SIO2MAN that ps2_pad.c loads).
 *
 *  Each PS1 card is one 128 KB raw image (the usual .mcr layout, so saves can be moved to and
 *  from PS1 emulators) in mc0:/BIO2/: BU00.MCR for PS1 port 1, BU10.MCR for port 2.
 *  TODO(ps2): icon.sys for the PS2 browser.
 */
#include <string.h>
#include <stdio.h>
#include <kernel.h>
#include <loadfile.h>
#include <libmc.h>
#include "ps2_bridge.h"

int psx_printf(const char *fmt, ...);

#define DIR "/BIO2"
static int mc_ok = -1;    /* -1 untried, 0 unavailable, 1 ready */
static char mc_buf[0x20000] __attribute__((aligned(64)));

extern unsigned char mcserv_irx[];
extern unsigned int size_mcserv_irx;
static int mc_init(void)
{
    if (mc_ok >= 0)
        return mc_ok;
    mc_ok = 0;
    int status;
    if (SifLoadModule("rom0:MCMAN", 0, NULL) < 0 ||
        SifExecModuleBuffer(mcserv_irx, size_mcserv_irx, 0, NULL, &status) < 0 || status != 0) {
        psx_printf("[mc] MCMAN/mcserv-old failed\n");
        return 0;
    }
    if (mcInit(MC_TYPE_MC) < 0) {
        psx_printf("[mc] mcInit failed\n");
        return 0;
    }
    mc_ok = 1;
    return 1;
}

static int card_present(void)
{
    int type, fr, fmt, ret;
    if (!mc_init())
        return 0;
    mcGetInfo(0, 0, &type, &fr, &fmt);
    mcSync(0, NULL, &ret);
    {
        static int logged;
        if (!logged++)
            psx_printf("[mc] mc0: info %d, type %d, free %d KB, formatted %d\n", ret, type, fr, fmt);
    }
    /* 0/-1: same card or new formatted card; -2 unformatted; lower: no card */
    if (ret < -2 || type != MC_TYPE_PS2)
        return 0;
    if (ret == -2 || !fmt) {
        /* never format the player's card unasked; test aid: host:mcformat.txt allows it */
        FILE *f = fopen("host:mcformat.txt", "r");
        if (!f) {
            psx_printf("[mc] mc0: unformatted PS2 memory card - saving disabled\n");
            return 0;
        }
        fclose(f);
        mcFormat(0, 0);
        mcSync(0, NULL, &ret);
        psx_printf("[mc] mc0: formatted (test aid host:mcformat.txt) -> %d\n", ret);
        if (ret < 0)
            return 0;
    }
    return 1;
}

static void path(char *dst, int port)
{
    strcpy(dst, DIR "/BU00.MCR");
    dst[sizeof(DIR "/BU") - 1] = (char)('0' + port);
}

/* 1: image loaded, 0: no image yet (card present), -1: no PS2 memory card */
int ps2_mc_load(int port, unsigned char *img, int size)
{
    char p[32];
    int fd, ret, dummy;
    if (!card_present())
        return -1;
    path(p, port);
    mcOpen(0, 0, p, 1 /* O_RDONLY */);
    mcSync(0, NULL, &fd);
    if (fd < 0)
        return 0;
    mcRead(fd, mc_buf, size);
    mcSync(0, NULL, &ret);
    mcClose(fd);
    mcSync(0, NULL, &dummy);
    if (ret != size) {
        psx_printf("[mc] %s: short read (%d)\n", p, ret);
        return 0;
    }
    memcpy(img, mc_buf, (unsigned int)size);
    psx_printf("[mc] loaded mc0:%s\n", p);
    return 1;
}

int ps2_mc_save(int port, const unsigned char *img, int size)
{
    char p[32];
    int fd, ret, dummy;
    if (!card_present())
        return -1;
    mcMkDir(0, 0, DIR);
    mcSync(0, NULL, &ret);           /* -4: exists */
    if (ret < 0 && ret != -4)
        psx_printf("[mc] mkdir mc0:%s -> %d\n", DIR, ret);
    path(p, port);
    mcOpen(0, 0, p, 0x0200 | 2 /* O_CREAT | O_WRONLY */);
    mcSync(0, NULL, &fd);
    if (fd < 0) {
        psx_printf("[mc] cannot create mc0:%s (%d)\n", p, fd);
        return -1;
    }
    memcpy(mc_buf, img, (unsigned int)size);
    mcWrite(fd, mc_buf, size);
    mcSync(0, NULL, &ret);
    mcClose(fd);
    mcSync(0, NULL, &dummy);
    psx_printf("[mc] saved mc0:%s (%d bytes)\n", p, ret);
    return ret == size ? 0 : -1;
}
