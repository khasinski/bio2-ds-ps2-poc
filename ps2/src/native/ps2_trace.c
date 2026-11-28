/*
 *  PS2 port: debug call trace (DEBUG=1 builds only: game units get -finstrument-functions).
 *  Every game function entry is recorded (function, call site) in a ring buffer. A watchdog in
 *  the vblank interrupt (ps2_trace_vblank) dumps the last entries when the game stops calling
 *  VSync for 120 vblanks: the last recorded call is usually the one that jumped into the void.
 *  Map the addresses with addr2line.
 */
#include <kernel.h>

int psx_printf(const char *fmt, ...);

#define TRACE_N 64
static volatile unsigned int trace_fn[TRACE_N], trace_site[TRACE_N];
static volatile unsigned int trace_pos;
static volatile unsigned int last_vsync_vbl, vbl_seen, dumped;

void __attribute__((no_instrument_function)) __cyg_profile_func_enter(void *fn, void *site)
{
    unsigned int p = trace_pos++ & (TRACE_N - 1);
    trace_fn[p] = (unsigned int)fn;
    trace_site[p] = (unsigned int)site;
}

void __attribute__((no_instrument_function)) __cyg_profile_func_exit(void *fn, void *site)
{
    (void)fn;
    (void)site;
}

/* called by VSync: the game loop is alive */
void __attribute__((no_instrument_function)) ps2_trace_alive(void)
{
    last_vsync_vbl = vbl_seen;
}

/* called from the vblank interrupt handler */
void __attribute__((no_instrument_function)) ps2_trace_vblank(void)
{
    unsigned int i, p;
    vbl_seen++;
    if (dumped || vbl_seen - last_vsync_vbl < 120 || last_vsync_vbl == 0)
        return;
    dumped = 1;
    psx_printf("\n[trace] game loop stalled; last %d function entries (oldest first): fn <- call site\n", TRACE_N);
    for (i = 0; i < TRACE_N; i++) {
        p = (trace_pos + i) & (TRACE_N - 1);
        psx_printf("[trace] %08x <- %08x\n", trace_fn[p], trace_site[p]);
    }
}

static int __attribute__((no_instrument_function)) trace_vblank_handler(int cause)
{
    (void)cause;
    ps2_trace_vblank();
    ExitHandler();
    return 0;
}

static void __attribute__((constructor(201), no_instrument_function)) ps2_trace_init(void)
{
    AddIntcHandler(INTC_VBLANK_S, trace_vblank_handler, 0);
    EnableIntc(INTC_VBLANK_S);
}
