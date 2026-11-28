/*
 *  PS2 port: C versions of Bio2/prog/ASM.S (R3000 assembler, not built for the EE).
 *
 *  memcpy16: 16-bytes-per-pass word copy, at least one pass (as ASM.S).
 *
 *  Desld: the streamed LZ decompressor Bg_draw (MAIN.C) uses for the compressed TIM that follows
 *  a room background. Same protocol as the assembler version:
 *    - Desld_init(dst): the first 0x400-byte window starts with a 6-byte header (decompressed
 *      size, FF FF), so decoding starts at ScratchPad + 6;
 *    - the caller copies the next 0x400 bytes of the stream to the scratchpad window
 *      (psx_scratchpad on the PS2) and calls Desld_proc;
 *    - Desld_proc returns 0 when it has consumed the whole window (later windows are read from
 *      ScratchPad + 0) and 0xFFFF at the 0xFF end-of-stream token.
 *  Tokens (c = control byte):
 *    bit 4 clear: back-reference, off = ((c & 0xE0) << 3) | next byte, source = dst + off - 2048,
 *                 length = (c & 0x0F) + 3, or 18 + one more byte when the nibble is 15;
 *    bit 4 set, c != 0xFF: literal run of 16 - (c & 0x0F) bytes, or 16 + one more byte when 0;
 *    0xFF: end of stream.
 *  A token may straddle two windows; the decoder parks its state exactly like the assembler's
 *  resume states (DESLD_ST_*). Copies are forward, byte by byte (overlapping references repeat).
 *  Verified against tools/sld.c on the retail backgrounds (ps2/tests/mdec/desld_test.c).
 */
#include <STDIO.H>
#include "psx_port.h"

typedef unsigned long ULONG;

void memcpy16(ULONG *dest, ULONG *source, int size)
{
    if ((unsigned long)source < 0x100000 || (unsigned long)dest < 0x100000) {
        static int n;
        if (n++ < 8)
            printf("[dbg] memcpy16(%p, %p, %d) from %p\n", (void *)dest, (void *)source, size,
                   __builtin_return_address(0));
        return;
    }
    ULONG *end = (ULONG *)((unsigned char *)source + size);
    do {
        dest[0] = source[0];
        dest[1] = source[1];
        dest[2] = source[2];
        dest[3] = source[3];
        dest += 4;
        source += 4;
    } while (source < end);
}

enum { DESLD_CTRL, DESLD_MATCH_OFF, DESLD_MATCH_LEN, DESLD_LIT_LEN, DESLD_LIT_COPY };

static struct {
    unsigned char *dst;  /* output cursor */
    unsigned char *src;  /* input cursor inside the scratchpad window */
    int state;
    unsigned int ctrl;   /* parked control byte (match) */
    unsigned char *msrc; /* parked match source */
    unsigned int count;  /* remaining literal bytes */
} desld;

static unsigned char *desld_copy(unsigned char *dst, const unsigned char *src, unsigned int n)
{
    while (n--)
        *dst++ = *src++;
    return dst;
}

void Desld_init(ULONG *pBuf)
{
    desld.dst = (unsigned char *)pBuf;
    desld.src = psx_scratchpad + 6;
    desld.state = DESLD_CTRL;
}

/* second entry point of the assembler version; no caller in the game */
void pre_desld(void)
{
}

int Desld_proc(void)
{
    unsigned char *const end = psx_scratchpad + 0x400;
    unsigned char *src = desld.src;
    unsigned char *dst = desld.dst;
    unsigned int c, n;

    for (;;) {
        if (src >= end) {
            desld.dst = dst;
            desld.src = psx_scratchpad;
            return 0;
        }
        switch (desld.state) {
        case DESLD_CTRL:
            c = *src++;
            if (c & 0x10) {
                if (c == 0xFF) {
                    desld.dst = dst;
                    desld.src = src;
                    return 0xFFFF;
                }
                n = c & 0x0F;
                if (n == 0) {
                    desld.state = DESLD_LIT_LEN;
                } else {
                    desld.count = 16 - n;
                    desld.state = DESLD_LIT_COPY;
                }
            } else {
                desld.ctrl = c;
                desld.state = DESLD_MATCH_OFF;
            }
            break;
        case DESLD_MATCH_OFF:
            c = desld.ctrl;
            desld.msrc = dst + ((int)(((c & 0xE0) << 3) | *src++) - 2048);
            if ((c & 0x0F) == 0x0F) {
                desld.state = DESLD_MATCH_LEN;
            } else {
                dst = desld_copy(dst, desld.msrc, (c & 0x0F) + 3);
                desld.state = DESLD_CTRL;
            }
            break;
        case DESLD_MATCH_LEN:
            dst = desld_copy(dst, desld.msrc, 18 + *src++);
            desld.state = DESLD_CTRL;
            break;
        case DESLD_LIT_LEN:
            desld.count = 16 + *src++;
            desld.state = DESLD_LIT_COPY;
            break;
        case DESLD_LIT_COPY:
            n = desld.count;
            if (n > (unsigned int)(end - src))
                n = (unsigned int)(end - src);
            dst = desld_copy(dst, src, n);
            src += n;
            desld.count -= n;
            if (desld.count == 0)
                desld.state = DESLD_CTRL;
            break;
        }
    }
}

void setexmask(void) { psx_trap(0x406); }
