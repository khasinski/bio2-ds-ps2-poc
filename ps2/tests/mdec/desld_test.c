/*
 *  Host test for the C Desld (ps2/src/mock/asm_s.c).
 *  desld_test <file.BSS> <cut> <cut_size> <out.bin>
 *  Runs the decoder the way Bg_draw (MAIN.C) does: the compressed TIM offset is the word at
 *  cut_size - 8, and 0x400-byte windows are copied into the scratchpad until Desld_proc != 0.
 *  Compare out.bin with "sld -d" (tools/sld.c) on the same stream.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "psx_port.h"

unsigned char psx_ram[PSX_RAM_SIZE];
unsigned char psx_scratchpad[PSX_SCRATCHPAD_SIZE];
void psx_mock_hit(const char *f, const char *file, int line) { (void)f; (void)file; (void)line; }
void psx_trap(int code) { (void)code; }
void Desld_init(unsigned long *pBuf);
int Desld_proc(void);

int main(int argc, char **argv)
{
    static unsigned char cut[0x10000 + 0x800], out[0x40000];
    unsigned int size, off, flag, pos;
    int r, windows = 0;
    FILE *f;
    if (argc < 5) return 2;
    f = fopen(argv[1], "rb");
    fseek(f, atol(argv[2]) * 0x10000L, SEEK_SET);
    fread(cut, 1, 0x10000, f);
    fclose(f);
    size = (unsigned)strtoul(argv[3], 0, 0);
    memcpy(&flag, cut + size - 4, 4);
    memcpy(&off, cut + size - 8, 4);
    printf("cut size 0x%x: tim flag %u, stream at 0x%x, header size %u\n", size, flag, off,
           cut[off] | cut[off + 1] << 8 | cut[off + 2] << 16 | (unsigned)cut[off + 3] << 24);
    if (!flag) return 1;
    {   /* also dump the raw stream for tools/sld.c */
        FILE *s = fopen("stream.sld", "wb");
        fwrite(cut + off, 1, size - off, s);
        fclose(s);
    }
    Desld_init((unsigned long *)out);
    pos = off;
    do {
        memcpy(psx_scratchpad, cut + pos, 0x400);
        pos += 0x400;
        windows++;
        r = Desld_proc();
    } while (!r);
    f = fopen(argv[4], "wb");
    /* output length = header-declared size */
    fwrite(out, 1, cut[off] | cut[off + 1] << 8 | cut[off + 2] << 16, f);
    fclose(f);
    printf("Desld_proc returned 0x%x after %d windows\n", r, windows);
    return 0;
}
