/*
 *  Resident Evil 2 DS -> PS2 native port
 *
 *  psx_port.h - shared definitions for the PSY-Q compatibility layer.
 *
 */
#ifndef PSX_PORT_H
#define PSX_PORT_H

#ifndef PLATFORM_PS2
#define PLATFORM_PS2 1
#endif

#ifdef __cplusplus
extern "C" {
#endif

/*
 *  PS1 memory emulation.
 *
 *  The game addresses fixed PS1 RAM locations (0x80000000-0x801FFFFF, KSEG0 of the 2 MB main RAM)
 *  and the 1 KB data-cache scratchpad (0x1F800000). Neither exists at those addresses on the EE:
 *  0x80000000 is kernel space and the EE scratchpad lives at 0x70000000 (16 KB).
 *  psx_ram/psx_scratchpad stand in for them; PSX_ADDR() remaps a PS1 address into psx_ram.
 *  TODO(ps2): see PORTING_TODO.md "Fixed PS1 addresses".
 */
#define PSX_RAM_SIZE        0x200000
#define PSX_SCRATCHPAD_SIZE 0x400

extern unsigned char psx_ram[]; /* PSX_RAM_SIZE + a guard area, see mock_core.c */
extern unsigned char psx_scratchpad[PSX_SCRATCHPAD_SIZE];

#define PSX_ADDR(a)     ((unsigned long)&psx_ram[(unsigned long)(a) & 0x1FFFFF])
#define PSX_SPAD_ADDR   ((unsigned long)&psx_scratchpad[0])

#ifdef __cplusplus
}
#endif

#endif /* PSX_PORT_H */
