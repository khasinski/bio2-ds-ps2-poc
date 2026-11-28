/*
 *  Host test for the software MDEC (ps2/src/mock/mdec_core.c).
 *  bs2ppm <file.BSS> <cut> <out.ppm> [w h]
 *  Decodes one BS frame (cut N sits at N * 0x10000 in a room's BSS file, 32 sectors per cut)
 *  through the same mdec_vlc / mdec_decode_mb path the game uses, and writes it as a PPM.
 *  Macroblocks come out column by column, like DecDCTout strips in Bg_draw.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../src/mock/mdec_core.c"

int main(int argc, char **argv)
{
    FILE *f;
    static unsigned char bs[0x20000];
    static unsigned int rl[0x10000];
    static unsigned char img[320 * 240 * 3];
    int cut, w = 320, h = 240, words, mx, my, mbs = 0;
    const unsigned short *p, *end;
    if (argc < 4) return 2;
    cut = atoi(argv[2]);
    if (argc > 5) { w = atoi(argv[4]); h = atoi(argv[5]); }
    f = fopen(argv[1], "rb");
    if (!f) return 1;
    fseek(f, (long)cut * 0x10000, SEEK_SET);
    fread(bs, 1, sizeof bs, f);
    fclose(f);
    mdec_reset_tables();
    words = mdec_vlc(bs, rl);
    printf("header: rl_words=%u q=%u ver=%u -> mdec_vlc=%d\n",
           ((unsigned short *)bs)[0], ((unsigned short *)bs)[2], ((unsigned short *)bs)[3], words);
    if (words < 0) return 1;
    p = (const unsigned short *)(rl + 1);
    end = (const unsigned short *)(rl + words);
    for (mx = 0; mx < w / 16; mx++)
        for (my = 0; my < (h + 15) / 16; my++) {
            unsigned char mb[768];
            int x, y;
            if (!mdec_decode_mb(&p, end, mb, 1, 0)) { printf("RL ran out at mb %d\n", mbs); goto out; }
            mbs++;
            for (y = 0; y < 16; y++)
                for (x = 0; x < 16; x++)
                    if (my * 16 + y < h)
                        memcpy(img + ((my * 16 + y) * w + mx * 16 + x) * 3, mb + (y * 16 + x) * 3, 3);
        }
out:
    printf("decoded %d macroblocks, %ld RL halfwords left\n", mbs, (long)(end - p));
    f = fopen(argv[3], "wb");
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    fwrite(img, 1, (size_t)w * h * 3, f);
    fclose(f);
    return 0;
}
