/*
 *  Resident Evil 2 DS -> PS2 native port
 *
 *  psx_port.h - shared definitions for the PSY-Q compatibility layer.
 *
 *  Every PSY-Q function the game calls is provided by the files in ps2/src/mock. Functions that are
 *  only mocks (no real PS2 implementation yet) call PSX_MOCK() on entry: it prints the
 *  function name once, the first time it runs, so a boot log shows exactly which mocks
 *  the game is reaching.
 */
#ifndef PSX_PORT_H
#define PSX_PORT_H

#ifndef PLATFORM_PS2
#define PLATFORM_PS2 1
#endif

#ifdef __cplusplus
extern "C" {
#endif

void psx_mock_hit(const char *func, const char *file, int line);

/* printf to the EE serial port (PCSX2 EE console); printf is #defined to it for game code */
int psx_printf(const char *fmt, ...);

/* enemy overlay dispatch: PS1 overlay-bank address -> function (ps2/src/mock/em_ovl.c) */
void *psx_em_resolve(void *p);

/* debug: reports a function pointer outside the ELF code before it is called */
void psx_check_fn(void *fn, const char *what, int index);

/* PS1 "break <code>" debugger trap (MAIN.H trap()) */
void psx_trap(int code);

/* call at the top of every mocked function */
#define PSX_MOCK()                                              \
    do {                                                        \
        static int psx_mock_seen_;                              \
        if (!psx_mock_seen_) {                                  \
            psx_mock_seen_ = 1;                                 \
            psx_mock_hit(__func__, __FILE__, __LINE__);         \
        }                                                       \
    } while (0)

/*
 *  PS1 memory emulation.
 *
 *  The game addresses fixed PS1 RAM locations (0x80000000-0x801FFFFF, KSEG0 of the 2 MB main RAM)
 *  and the 1 KB data-cache scratchpad (0x1F800000). Neither exists at those addresses on the EE:
 *  0x80000000 is kernel space and the EE scratchpad lives at 0x70000000 (16 KB).
 *  psx_ram/psx_scratchpad stand in for them; PSX_ADDR() remaps a PS1 address into psx_ram.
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
