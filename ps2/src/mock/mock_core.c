/*
 *  PS2 port: core of the PSY-Q mock layer.
 *
 *  - psx_ram / psx_scratchpad: stand-ins for the PS1 main RAM and data-cache scratchpad that
 *    the game addresses by fixed PS1 address (remapped by PSX_ADDR, see psx_port.h).
 *  - psx_mock_hit: one log line the first time each mocked function runs.
 *  - psx_trap: PS1 "break" debugger traps.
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

void psx_mock_hit(const char *func, const char *file, int line)
{
    printf("[mock] %s (%s:%d) - not implemented on PS2 yet\n", func, file, line);
}

void psx_trap(int code)
{
    printf("[trap] PS1 break 0x%x\n", code);
}

extern char _ftext[], _etext[];

void psx_check_fn(void *fn, const char *what, int index)
{
    static int reported;
    if (fn && (char *)fn >= _ftext && (char *)fn < _etext)
        return;
    if (reported++ < 16)
        printf("[badfn] %s %d -> %p (caller %p)\n", what, index, fn, __builtin_return_address(0));
}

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
