/*
 *  PS2 port: LIBAPI / BIOS layer (threads, events, critical sections, memory card, file I/O).
 *
 *  Threads are REAL: cooperative coroutines with the PS1 ChangeTh semantics the game's task
 *  monitor (MONITOR.C) relies on. ChangeTh(th) saves the running context and resumes th; the
 *  main thread is 0xFF000000. Each OpenTh'd thread gets its own 128 KB stack from a static pool:
 *  the stack pointer the game passes (its PS1 TASKn_STACK_TOP, 1.8 KB apart) is ignored because
 *  GCC 15 frames on the EE are far bigger than CCPSX's.
 *
 *  Events, card and file I/O are still mocks: no card, every file call fails.
 */
#include <LIBAPI.H>
#include <STRINGS.H>

/* --- coroutine context switch (EE, n32 ABI: callee-saved s0-s7, s8/fp, gp, sp, ra, f20-f31).
 * The EE GPRs are 128-bit and GCC/PS2SDK code may keep 128-bit values in saved registers, so
 * they are saved whole with sq/lq. --- */
typedef struct {
    unsigned int r[12][4] __attribute__((aligned(16))); /* s0-s7, s8, gp, sp, ra (128-bit each) */
    unsigned int f[12];                                 /* f20-f31 */
} PSX_CTX;

#define CTX_GP 9
#define CTX_SP 10
#define CTX_RA 11

void psx_ctx_switch(PSX_CTX *save, PSX_CTX *load);
__asm__(
    "    .text\n"
    "    .globl psx_ctx_switch\n"
    "    .type  psx_ctx_switch, @function\n"
    "    .set   push\n"
    "    .set   noreorder\n"
    "psx_ctx_switch:\n"
    "    sq   $16, 0($4)\n"
    "    sq   $17, 16($4)\n"
    "    sq   $18, 32($4)\n"
    "    sq   $19, 48($4)\n"
    "    sq   $20, 64($4)\n"
    "    sq   $21, 80($4)\n"
    "    sq   $22, 96($4)\n"
    "    sq   $23, 112($4)\n"
    "    sq   $30, 128($4)\n"
    "    sq   $28, 144($4)\n"
    "    sq   $29, 160($4)\n"
    "    sq   $31, 176($4)\n"
    "    swc1 $f20, 192($4)\n"
    "    swc1 $f21, 196($4)\n"
    "    swc1 $f22, 200($4)\n"
    "    swc1 $f23, 204($4)\n"
    "    swc1 $f24, 208($4)\n"
    "    swc1 $f25, 212($4)\n"
    "    swc1 $f26, 216($4)\n"
    "    swc1 $f27, 220($4)\n"
    "    swc1 $f28, 224($4)\n"
    "    swc1 $f29, 228($4)\n"
    "    swc1 $f30, 232($4)\n"
    "    swc1 $f31, 236($4)\n"
    "    lq   $16, 0($5)\n"
    "    lq   $17, 16($5)\n"
    "    lq   $18, 32($5)\n"
    "    lq   $19, 48($5)\n"
    "    lq   $20, 64($5)\n"
    "    lq   $21, 80($5)\n"
    "    lq   $22, 96($5)\n"
    "    lq   $23, 112($5)\n"
    "    lq   $30, 128($5)\n"
    "    lq   $28, 144($5)\n"
    "    lq   $29, 160($5)\n"
    "    lq   $31, 176($5)\n"
    "    lwc1 $f20, 192($5)\n"
    "    lwc1 $f21, 196($5)\n"
    "    lwc1 $f22, 200($5)\n"
    "    lwc1 $f23, 204($5)\n"
    "    lwc1 $f24, 208($5)\n"
    "    lwc1 $f25, 212($5)\n"
    "    lwc1 $f26, 216($5)\n"
    "    lwc1 $f27, 220($5)\n"
    "    lwc1 $f28, 224($5)\n"
    "    lwc1 $f29, 228($5)\n"
    "    lwc1 $f30, 232($5)\n"
    "    lwc1 $f31, 236($5)\n"
    "    jr   $31\n"
    "    nop\n"
    "    .set   pop\n"
    "    .size  psx_ctx_switch, .-psx_ctx_switch\n");

#define PSX_MAX_THREADS 8                 /* slot 0 = main thread */
#define PSX_THREAD_STACK (128 * 1024)
#define PSX_TH_MAIN 0xFF000000UL

typedef struct {
    int used;
    long (*func)(void);
    PSX_CTX ctx;
} PSX_THREAD;

static PSX_THREAD psx_threads[PSX_MAX_THREADS];
static unsigned char psx_thread_stacks[PSX_MAX_THREADS][PSX_THREAD_STACK] __attribute__((aligned(16)));
static int psx_cur_thread; /* index into psx_threads, 0 = main */

static void psx_thread_entry(void)
{
    PSX_THREAD *t = &psx_threads[psx_cur_thread];
    t->func();
    /* a PS1 thread that returns has nowhere to go: park it and go back to main for good */
    t->used = 0;
    for (;;)
        ChangeTh((long)PSX_TH_MAIN);
}

static int psx_th_index(long th)
{
    unsigned long h = (unsigned long)th;
    if ((h & 0xFF000000UL) != PSX_TH_MAIN || (h & 0xFFFF) >= PSX_MAX_THREADS)
        return -1;
    return (int)(h & 0xFFFF);
}

long OpenTh(long (*func)(void), unsigned long sp, unsigned long gp)
{
    int i;
    unsigned long gpval;
    (void)sp; (void)gp;
    for (i = 1; i < PSX_MAX_THREADS; i++) {
        if (!psx_threads[i].used && i != psx_cur_thread)
            break;
    }
    if (i == PSX_MAX_THREADS)
        return -1;
    __asm__ volatile("move %0, $28" : "=r"(gpval));
    psx_threads[i].used = 1;
    psx_threads[i].func = func;
    memset(&psx_threads[i].ctx, 0, sizeof psx_threads[i].ctx);
    psx_threads[i].ctx.r[CTX_GP][0] = gpval;
    psx_threads[i].ctx.r[CTX_SP][0] = (unsigned int)&psx_thread_stacks[i][PSX_THREAD_STACK - 64];
    psx_threads[i].ctx.r[CTX_RA][0] = (unsigned int)psx_thread_entry;
    return (long)(PSX_TH_MAIN | i);
}

int CloseTh(long thread)
{
    int i = psx_th_index(thread);
    if (i <= 0)
        return 0;
    psx_threads[i].used = 0;
    return 1;
}

int ChangeTh(long thread)
{
    int to = psx_th_index(thread);
    int from = psx_cur_thread;
    if (to < 0 || to == from)
        return 0;
    if (to != 0 && !psx_threads[to].used)
        return 0;
    psx_cur_thread = to;
    psx_ctx_switch(&psx_threads[from].ctx, &psx_threads[to].ctx);
    return 1;
}

/* events: libcard.c */

long OpenRCnt(unsigned long spec, unsigned short target, long mode) { PSX_MOCK(); (void)spec; (void)target; (void)mode; return 1; }
long GetRCnt(unsigned long spec) { PSX_MOCK(); (void)spec; return 0; }
long ResetRCnt(unsigned long spec) { PSX_MOCK(); (void)spec; return 1; }
long StartRCnt(unsigned long spec) { PSX_MOCK(); (void)spec; return 1; }
long StopRCnt(unsigned long spec) { PSX_MOCK(); (void)spec; return 1; }
long SetRCnt(unsigned long spec, unsigned short target, long mode) { PSX_MOCK(); (void)spec; (void)target; (void)mode; return 1; }

/* cooperative threads: nothing can preempt, so critical sections need no locking */
void EnterCriticalSection(void) { }
void ExitCriticalSection(void) { }
long SetSp(long new_sp) { PSX_MOCK(); (void)new_sp; return 0; }
long GetSp(void) { PSX_MOCK(); return 0; }
long GetGp(void) { long gp; __asm__ volatile("move %0, $28" : "=r"(gp)); return gp; }
long GetCr(void) { PSX_MOCK(); return 0; }
long GetSr(void) { PSX_MOCK(); return 0; }
long GetSysSp(void) { PSX_MOCK(); return 0; }
void ChangeClearPAD(long val) { PSX_MOCK(); (void)val; }
void ChangeClearRCnt(long t, long m) { PSX_MOCK(); (void)t; (void)m; }

static int psx_errno;
void *_get_errno(void) { return &psx_errno; }

/* memory card and bu00:/bu10: file I/O: libcard.c */

/* --- LIBSN host-PC file server (development kits only; mocks) --- */
long PCinit(void) { PSX_MOCK(); return -1; }
long PCopen(char *name, long flags, long perms) { PSX_MOCK(); (void)name; (void)flags; (void)perms; return -1; }
long PCcreat(char *name, long perms) { PSX_MOCK(); (void)name; (void)perms; return -1; }
long PClseek(long fd, long offset, long mode) { PSX_MOCK(); (void)fd; (void)offset; (void)mode; return -1; }
long PCread(long fd, char *buff, long len) { PSX_MOCK(); (void)fd; (void)buff; (void)len; return -1; }
long PCwrite(long fd, char *buff, long len) { PSX_MOCK(); (void)fd; (void)buff; (void)len; return -1; }
long PCclose(long fd) { PSX_MOCK(); (void)fd; return -1; }
