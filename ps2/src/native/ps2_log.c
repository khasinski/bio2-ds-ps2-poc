/*
 *  PS2 port: logging through the EE serial port (SIO). PCSX2 shows SIO output as its EE
 *  console (and in its log file); real hardware needs a SIO cable or ps2link.
 *  Game and mock code reach this through -Dprintf=psx_printf (ps2/Makefile).
 */
#include <stdarg.h>
#include <stdio.h>
#include <sio.h>

int psx_printf(const char *fmt, ...)
{
    char buf[512];
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    sio_putsn(buf);
    return n;
}
