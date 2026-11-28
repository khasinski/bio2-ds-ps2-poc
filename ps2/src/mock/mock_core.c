/*
 *  PS2 port: core of the PSY-Q mock layer.
 *
 *  - psx_ram / psx_scratchpad: stand-ins for the PS1 main RAM and data-cache scratchpad that
 *    the game addresses by fixed PS1 address (remapped by PSX_ADDR, see psx_port.h).
 */
#include <stdio.h>
#include "psx_port.h"

/* psx_ram must stay below 16 MB: PS1 ordering-table links are 24-bit (see LIBGPU.H) */
/* +1 MB guard: on the PS1 RAM is mirrored, so a transfer that runs past 0x80200000 wraps around;
 * here it would run into psx_scratchpad and the heap. The guard absorbs it and
 * psx_ram_guard_check() reports the first time it happens. */
#define PSX_RAM_GUARD 0x100000
unsigned char psx_ram[PSX_RAM_SIZE + PSX_RAM_GUARD] __attribute__((aligned(64)));
unsigned char psx_scratchpad[PSX_SCRATCHPAD_SIZE] __attribute__((aligned(64)));

/* called every VSync: samples the guard area behind psx_ram */
void psx_ram_guard_check(void)
{
    static int reported;
    unsigned int i;
    if (reported)
        return;
    for (i = 0; i < PSX_RAM_GUARD; i += 0x1000) {
        if (*(unsigned int *)&psx_ram[PSX_RAM_SIZE + i] != 0) {
            reported = 1;
            printf("[guard] write past the end of PS1 RAM: psx_ram+0x%x = %08x (caller of check %p)\n",
                   PSX_RAM_SIZE + i, *(unsigned int *)&psx_ram[PSX_RAM_SIZE + i], __builtin_return_address(0));
            return;
        }
    }
}
