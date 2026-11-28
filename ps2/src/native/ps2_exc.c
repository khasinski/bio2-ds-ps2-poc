/*
 *  PS2 port: crash reporter. On the first TLB / address / bus error / reserved-instruction
 *  exception it prints EPC, the faulting address, $ra, $sp and every word on the stack that
 *  looks like a code address (a poor man's backtrace; map them with addr2line), then stops.
 *  Opt-in: only installed when host:crash.txt exists (it halts the machine with interrupts off).
 */
#include <tamtypes.h>
#include <kernel.h>
#include <ee_debug.h>
#include <stdio.h>

int psx_printf(const char *fmt, ...);
extern char _ftext[], _etext[];

static int in_code(u32 a) { return a >= (u32)_ftext && a < (u32)_etext; }

static int crash_handler(EE_RegFrame *f)
{
    u32 *sp = (u32 *)f->sp[0];
    int i, n = 0;
    psx_printf("\n[crash] cause %u epc %08x badvaddr %08x ra %08x sp %08x\n",
               (f->cause >> 2) & 0x1F, f->epc, f->badvaddr, f->ra[0], f->sp[0]);
    psx_printf("[crash] a0 %08x a1 %08x v0 %08x s0 %08x s1 %08x\n", f->a0[0], f->a1[0], f->v0[0],
               f->s0[0], f->s1[0]);
    if ((u32)sp >= 0x00100000 && (u32)sp < 0x02000000) {
        for (i = 0; i < 1024 && n < 16; i++) {
            if (in_code(sp[i])) {
                psx_printf("[crash] stack+%03x: %08x\n", i * 4, sp[i]);
                n++;
            }
        }
    }
    for (;;)
        ;
    return 0;
}

static void __attribute__((constructor(200))) ps2_exc_init(void)
{
    static const int causes[] = { 1, 2, 3, 4, 5, 6, 7, 10 };
    unsigned i;
    FILE *f = fopen("host:crash.txt", "r"); /* opt-in: the handler stops the machine */
    if (!f)
        return;
    fclose(f);
    ee_dbg_install(1);
    for (i = 0; i < sizeof causes / sizeof causes[0]; i++)
        ee_dbg_set_level1_handler(causes[i], crash_handler);
}
