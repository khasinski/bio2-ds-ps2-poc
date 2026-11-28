/* Read the raw game track embedded in the PS2 ISO with CDVD DMA. The EE
 * can keep the XA stream fed while the optical drive fetches sectors. */
#include <libcdvd.h>
#include <string.h>
#include "ps2_bridge.h"

static sceCdlFILE track;

int ps2_disc_open(void)
{
    return sceCdInit(SCECdINIT) && sceCdSearchFile(&track, "\\DISC.BIN;1");
}

int ps2_disc_read(unsigned int offset, void *dest, unsigned int bytes)
{
    static unsigned char block[40 * 2048] __attribute__((aligned(64)));
    sceCdRMode mode = {3, SCECdSpinMax, SCECdSecS2048, 0};
    unsigned int skip = offset % 2048;
    unsigned int sectors = (skip + bytes + 2047) / 2048;
    if (offset > track.size || bytes > track.size - offset || sectors > sizeof block / 2048)
        return 0;
    if (!sceCdRead(track.lsn + offset / 2048, sectors, block, &mode)) return 0;
    while (sceCdSync(1)) ps2_audio_pump();
    if (sceCdGetError() != SCECdErNO) return 0;
    memcpy(dest, block + skip, bytes);
    return 1;
}
