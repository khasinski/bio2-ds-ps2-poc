/*
 *  PS2 port: services implemented on the PS2SDK side (ps2/src/native) and called from the
 *  PSY-Q layer (ps2/src/mock). Plain C types only: this header is included from both sides,
 *  which must never see each other's headers.
 */
#ifndef PS2_BRIDGE_H
#define PS2_BRIDGE_H

/* PS1 VRAM is 1024 x 512 halfwords, PS1 15-bit BGR555 + mask bit (bit layout == GS PSMCT16). */
#define PSX_VRAM_W 1024
#define PSX_VRAM_H 512

extern unsigned short psx_vram[PSX_VRAM_W * PSX_VRAM_H];

/* Waits for the next vertical blank; returns the vblank counter. */
unsigned int ps2_vsync_wait(unsigned int v);
/* Vertical blanks since boot. */
unsigned int ps2_vblank_count(void);

/* Fills out[] with a PS1-format DualShock receive packet for port 0/1
 * (out[0] 0x00 ok / 0xFF none, out[1] 0x41 digital / 0x73 analog, out[2..3] buttons active-low,
 * out[4..7] sticks). Returns 1 when a pad is connected. */
int ps2_pad_poll(int port, unsigned char out[8]);

/* ---- hardware GPU on the GS (ps2/src/native/gs_gpu.c) ----
 * PS1 VRAM lives in GS memory; the EE copy (psx_vram) must be kept current by the caller for
 * CPU-side writes before ps2_gs_vram_upload. */
void ps2_gs_gpu_init(unsigned short *ee_vram);
void ps2_gs_gp0(const unsigned int *w, int n);          /* executes GP0 words on the GS */
void ps2_gs_vram_upload(int x, int y, int w, int h);    /* EE copy -> GS for that rect */
void ps2_gs_vram_fill(int x, int y, int w, int h, unsigned short c); /* both copies */
int ps2_gs_vram_read(int x, int y, int w, int h, unsigned short *dest);
void ps2_gs_vram_copy(int sx, int sy, int dx, int dy, int w, int h); /* both copies */
void ps2_gs_reset_state(void);
void ps2_gs_select_display(int x, int y, int w, int h, int rgb24);
void ps2_gs_display(int x, int y, int w, int h, int rgb24); /* scan-out (once per frame) */
void ps2_gs_flush(int wait);

/* ---- profiling (ps2/src/native/gs_prof.c) ----
 * EE cycle counter (COP0 Count, 294.912 MHz). Sections are accumulated per game frame; if
 * host:prof.txt holds "<start-vblank> <end-vblank>", a report (ms/frame per section and game
 * frames per vblank) is printed at <end-vblank>. */
enum { PROF_DRAWOTAG, PROF_LOADIMAGE, PROF_PRESENT, PROF_VSYNC_WAIT, PROF_N };
#ifdef PS2_DIAGNOSTICS
void ps2_trace_alive(void);
static inline unsigned int ps2_cycles(void)
{
    unsigned int c;
    __asm__ volatile("mfc0 %0, $9" : "=r"(c));
    return c;
}
void ps2_prof_add(int id, unsigned int cycles);
void ps2_prof_frame(void);           /* one game frame (called from VSync) */

#else
static inline unsigned int ps2_cycles(void) { return 0; }
static inline void ps2_prof_add(int id, unsigned int cycles) { (void)id; (void)cycles; }
static inline void ps2_prof_frame(void) {}
static inline void ps2_trace_alive(void) {}
#endif

/* CD-XA audio (ps2/src/native/ps2_audio.c): decode and play one raw 2352-byte XA sector;
 * reset the decoder state and stop output (start/end of a stream). */
void ps2_xa_sector(const unsigned char *raw);
void ps2_xa_reset(void);
void ps2_xa_new_stream(void);   /* in-game XA voice start: decoder state only */
/* feeds queued PCM to the IOP audio server; called every VSync */
void ps2_audio_pump(void);
int ps2_movie_frame(const unsigned long *buf, int x, int y, int w, int h, int rgb24);
void ps2_movie_surface_reset(void);
int ps2_disc_open(void);
int ps2_disc_read(unsigned int offset, void *dest, unsigned int bytes);

#endif /* PS2_BRIDGE_H */
