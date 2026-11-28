/*
 * PSY-Q <ASM.H> compatibility for the PS2 port. The PS1 header only carries MIPS register
 * aliases and COP0 constants for assembler sources; the C files that include it need nothing
 * from it. Kept as a forwarder so the includes compile unchanged.
 */
#ifndef PSYQ_ASM_H
#define PSYQ_ASM_H
#include "psx_port.h"
#endif
