/*
 *  PS2 port: enemy overlay dispatch (generated from tools/enemy_overlays.txt).
 *
 *  On the PS1, Em_move_tbl_set (EM_SET.C) fills the enemy move table with addresses at fixed
 *  offsets inside the two enemy overlay banks (Em_ov_bank, 0x80100000 / 0x8010D000), and the
 *  game jumps there after loading an EMxxxx.BIN into the bank. On the PS2 all overlays are
 *  linked into the ELF and the bank only holds the PS1 file data. The first word of every
 *  EMxxxx.BIN is its overlay id (Makefile.link: section .id_EMxxxx first), so a bank address
 *  is resolved to the EM_MAIN function of the overlay currently loaded in that bank:
 *  EMxx01 (bank 0 build) -> Em1xx, EMxx00 (bank 1 build, -DOVL_..) -> Em2xx.
 *  Pointers outside the banks (e.g. Spl) are returned unchanged.
 */
#include <STDIO.H>
#include "psx_port.h"

typedef void (*EM_FN)(void *pEm);
void Em110(void *pEm);
void Em120(void *pEm);
void Em121(void *pEm);
void Em122(void *pEm);
void Em123(void *pEm);
void Em124(void *pEm);
void Em125(void *pEm);
void Em126(void *pEm);
void Em127(void *pEm);
void Em128(void *pEm);
void Em129(void *pEm);
void Em12a(void *pEm);
void Em12b(void *pEm);
void Em12c(void *pEm);
void Em12d(void *pEm);
void Em12e(void *pEm);
void Em12f(void *pEm);
void Em130(void *pEm);
void Em131(void *pEm);
void Em133(void *pEm);
void Em134(void *pEm);
void Em136(void *pEm);
void Em137(void *pEm);
void Em13a(void *pEm);
void Em13b(void *pEm);
void Em13e(void *pEm);
void Em13f(void *pEm);
void Em210(void *pEm);
void Em220(void *pEm);
void Em221(void *pEm);
void Em222(void *pEm);
void Em223(void *pEm);
void Em224(void *pEm);
void Em225(void *pEm);
void Em226(void *pEm);
void Em227(void *pEm);
void Em228(void *pEm);
void Em229(void *pEm);
void Em22a(void *pEm);
void Em22b(void *pEm);
void Em22c(void *pEm);
void Em22d(void *pEm);
void Em22e(void *pEm);
void Em22f(void *pEm);
void Em230(void *pEm);
void Em231(void *pEm);
void Em233(void *pEm);
void Em234(void *pEm);
void Em236(void *pEm);
void Em237(void *pEm);
void Em23a(void *pEm);
void Em23b(void *pEm);
void Em23e(void *pEm);
void Em23f(void *pEm);

static const struct { unsigned int id; EM_FN fn; } em_ovl_tbl[] = {
    { 0x05, Em110 }, /* EM1001 */
    { 0x24, Em210 }, /* EM1000 */
    { 0x06, Em120 }, /* EM2001 */
    { 0x25, Em220 }, /* EM2000 */
    { 0x07, Em121 }, /* EM2101 */
    { 0x26, Em221 }, /* EM2100 */
    { 0x08, Em122 }, /* EM2201 */
    { 0x27, Em222 }, /* EM2200 */
    { 0x09, Em123 }, /* EM2301 */
    { 0x28, Em223 }, /* EM2300 */
    { 0x0A, Em124 }, /* EM2401 */
    { 0x29, Em224 }, /* EM2400 */
    { 0x0B, Em125 }, /* EM2501 */
    { 0x2A, Em225 }, /* EM2500 */
    { 0x0C, Em126 }, /* EM2601 */
    { 0x2B, Em226 }, /* EM2600 */
    { 0x0D, Em127 }, /* EM2701 */
    { 0x2C, Em227 }, /* EM2700 */
    { 0x0E, Em128 }, /* EM2801 */
    { 0x2D, Em228 }, /* EM2800 */
    { 0x0F, Em129 }, /* EM2901 */
    { 0x2E, Em229 }, /* EM2900 */
    { 0x10, Em12a }, /* EM2A01 */
    { 0x2F, Em22a }, /* EM2A00 */
    { 0x11, Em12b }, /* EM2B01 */
    { 0x30, Em22b }, /* EM2B00 */
    { 0x12, Em12c }, /* EM2C01 */
    { 0x31, Em22c }, /* EM2C00 */
    { 0x13, Em12d }, /* EM2D01 */
    { 0x32, Em22d }, /* EM2D00 */
    { 0x1D, Em12e }, /* EM2E01 */
    { 0x3C, Em22e }, /* EM2E00 */
    { 0x15, Em12f }, /* EM2F01 */
    { 0x34, Em22f }, /* EM2F00 */
    { 0x16, Em130 }, /* EM3001 */
    { 0x35, Em230 }, /* EM3000 */
    { 0x17, Em131 }, /* EM3101 */
    { 0x36, Em231 }, /* EM3100 */
    { 0x18, Em133 }, /* EM3301 */
    { 0x37, Em233 }, /* EM3300 */
    { 0x19, Em134 }, /* EM3401 */
    { 0x38, Em234 }, /* EM3400 */
    { 0x1A, Em136 }, /* EM3601 */
    { 0x39, Em236 }, /* EM3600 */
    { 0x1B, Em137 }, /* EM3701 */
    { 0x3A, Em237 }, /* EM3700 */
    { 0x1E, Em13a }, /* EM3A01 */
    { 0x3D, Em23a }, /* EM3A00 */
    { 0x1F, Em13b }, /* EM3B01 */
    { 0x3E, Em23b }, /* EM3B00 */
    { 0x20, Em13e }, /* EM3E01 */
    { 0x3F, Em23e }, /* EM3E00 */
    { 0x21, Em13f }, /* EM3F01 */
    { 0x40, Em23f }, /* EM3F00 */
};

#define EM_BANK_OFS  0x100000
#define EM_BANK_SIZE 0xD000

void *psx_em_resolve(void *p)
{
    unsigned char *bank0 = &psx_ram[EM_BANK_OFS];
    unsigned char *q = (unsigned char *)p;
    unsigned int b, id, i;
    if (q < bank0 || q >= bank0 + 2 * EM_BANK_SIZE)
        return p;
    b = (unsigned int)(q - bank0) / EM_BANK_SIZE;
    id = *(unsigned int *)(bank0 + b * EM_BANK_SIZE);
    for (i = 0; i < sizeof em_ovl_tbl / sizeof em_ovl_tbl[0]; i++)
        if (em_ovl_tbl[i].id == id)
            return (void *)em_ovl_tbl[i].fn;
    {
        static int warned;
        if (warned++ < 8)
            printf("[em] no overlay for id 0x%x in bank %u (call to bank offset 0x%x)\n", id, b,
                   (unsigned int)(q - bank0) % EM_BANK_SIZE);
    }
    return 0;
}
