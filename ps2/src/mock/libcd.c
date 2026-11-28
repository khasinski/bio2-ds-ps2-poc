/*
 *  PS2 port: LIBCD stream ring (STR movie streaming), PSY-Q semantics, read straight from the
 *  disc image.
 *
 *  MOVIE.C starts a stream with StSetRing/StSetStream and DsRead2(pos, DslModeStream | ...);
 *  libds.c hands the start sector to psx_st_start(). StGetNext then returns one whole video
 *  frame at a time: the payload of its sectors concatenated (STR video sectors: a 32-byte
 *  header at data+0 - id 0x0160, type 0x8001, secCount, nSectors, frameCount, frameSize,
 *  width, height... - followed by 2016 bytes of bitstream) plus the header of its first sector
 *  as the StHEADER. XA audio and other non-video sectors are skipped.
 *
 *  Pacing: a frame becomes available when the emulated 2x drive (150 sectors/s, 2.5 per NTSC
 *  vblank) would have read its last sector, so movies run at their native rate. If the game
 *  falls behind (slow decode), frames that are already overdue are dropped and the newest due
 *  frame is returned, as a PS1 ring that overran would.
 *
 *  Movie sound: the stream's XA audio sectors (first audio channel) go to ps2_xa_sector
 *  (ps2/src/native/ps2_audio.c, audsrv). TODO(ps2): StSetMask/StGetBackloc.
 */
#include <STDIO.H>
#include <STRINGS.H>
#include <LIBCD.H>
#include "ps2_bridge.h"

int psx_cd_read_raw(int l, unsigned char *buf);

#define RAW_SECTOR 2352
#define STR_HDR 32
#define STR_PAYLOAD 2016
#define MAX_FRAME_SECTORS 48
#define MAX_SKIP_SECTORS 400 /* non-video sectors in a row before the stream counts as ended */

typedef struct {
    unsigned char data[MAX_FRAME_SECTORS * STR_PAYLOAD] __attribute__((aligned(64)));
    StHEADER hdr;
    int last_lba;
    int valid;
} STR_FRAME;

static STR_FRAME frames[3];
static int deliver;         /* index of the frame pending delivery, -1 none */
static int ahead;           /* index of a read-ahead frame, -1 none */

static unsigned int frame_vbl, frame_number, delivered;
static int st_active;
static int st_lba;          /* next sector to read */
static int st_start_lba;
static unsigned int st_start_vbl;
static u_long st_end_frame = 0xFFFFFFF;
static unsigned char raw[RAW_SECTOR];
static int st_audio_chan = -1;

volatile int StCdIntrFlag;
int psx_st_debug = 0; /* 1: one [st] log line per second of playback, plus end-of-stream reasons */

static int free_slot(void)
{
    int i;
    for (i = 0; i < 3; i++)
        if (i != deliver && i != ahead)
            return i;
    return 0;
}

/* reads the next complete video frame into frames[idx]; 0 at end of stream */
static int read_frame(int idx)
{
    STR_FRAME *f = &frames[idx];
    int started = 0, misses = 0;
    f->valid = 0;
    while (st_active) {
        const unsigned char *d = raw + 24;
        unsigned short id, type, sec, nsec;
        if (!psx_cd_read_raw(st_lba, raw)) {
            if (psx_st_debug) printf("[st] read failed at %d\n", st_lba);
            st_active = 0;
            return 0;
        }
        st_lba++;
        id = (unsigned short)(d[0] | (d[1] << 8));
        type = (unsigned short)(d[2] | (d[3] << 8));
        /* XA audio sectors have submode bit 2 set; video sectors carry the 0x0160 header */
        if (raw[18] & 0x04) {
            /* XA audio sector: the movie's sound (first audio channel seen in this stream) */
            if (st_audio_chan < 0)
                st_audio_chan = raw[17];
            if (raw[17] == st_audio_chan)
                ps2_xa_sector(raw);
        }
        if ((raw[18] & 0x04) || id != 0x0160 || type != 0x8001) {
            if (++misses > MAX_SKIP_SECTORS) {
                if (psx_st_debug) printf("[st] stream ended at %d\n", st_lba);
                st_active = 0;
                return 0;
            }
            continue;
        }
        misses = 0;
        sec = (unsigned short)(d[4] | (d[5] << 8));
        nsec = (unsigned short)(d[6] | (d[7] << 8));
        if (nsec == 0 || nsec > MAX_FRAME_SECTORS || sec >= nsec)
            continue;
        if (sec == 0) {
            started = 1;
            memcpy(&f->hdr, d, sizeof f->hdr);
        } else if (!started) {
            continue; /* joined in the middle of a frame */
        }
        memcpy(f->data + sec * STR_PAYLOAD, d + STR_HDR, STR_PAYLOAD);
        if (sec == nsec - 1) {
            f->last_lba = st_lba - 1;
            f->valid = 1;
            return 1;
        }
    }
    return 0;
}

static int due_lba(void)
{
    unsigned int elapsed = ps2_vblank_count() - st_start_vbl;
    return st_start_lba + (int)(elapsed * 5 / 2);
}

/* test aid: a file host:nofmv.txt (next to the ELF) makes every movie end at once */
static int fmv_disabled(void)
{
    static int checked, off;
    if (!checked) {
        FILE *f = fopen("host:nofmv.txt", "r");
        checked = 1;
        if (f) {
            off = 1;
            fclose(f);
            printf("[st] movies disabled (nofmv.txt)\n");
        }
    }
    return off;
}

void psx_st_start(int lba)
{
    if (fmv_disabled()) {
        st_active = 0;
        deliver = ahead = -1;
        return;
    }
    st_active = 1;
    st_audio_chan = -1;
    ps2_xa_reset();
    st_lba = st_start_lba = lba;
    st_start_vbl = frame_vbl = ps2_vblank_count();
    frame_number = delivered = 0;
    deliver = ahead = -1;
}

void StSetRing(u_long *ring_addr, u_long ring_size)
{
    (void)ring_addr;
    (void)ring_size;
    deliver = ahead = -1;
}

void StClearRing(void)
{
    deliver = ahead = -1;
}

void StUnSetRing(void)
{
    if (st_active)
        ps2_xa_reset();
    st_active = 0;
    deliver = ahead = -1;
}

void StSetStream(u_long mode, u_long start_frame, u_long end_frame, void (*func1)(void), void (*func2)(void))
{
    (void)mode; (void)start_frame; (void)func1; (void)func2;
    st_end_frame = end_frame;
    deliver = ahead = -1;
}

void StSetEmulate(u_long *addr, u_long mode, u_long start_frame, u_long end_frame, void (*func1)(void), void (*func2)(void))
{
    PSX_MOCK();
    (void)addr; (void)mode; (void)start_frame; (void)end_frame; (void)func1; (void)func2;
}

/* 0: *addr = frame bitstream, *header = its StHEADER; 1: no frame ready yet */
u_long StGetNext(u_long **addr, u_long **header)
{
    int due;
    if (deliver < 0) {
        if (ahead >= 0) {
            deliver = ahead;
            ahead = -1;
        } else {
            int i = free_slot();
            if (!read_frame(i))
                return 1;
            deliver = i;
        }
    }
    due = due_lba();
    if (frames[deliver].last_lba > due)
        return 1;
    /* drop overdue frames: while the following frame is due as well, skip to it */
    for (;;) {
        int i = free_slot();
        if (!read_frame(i))
            break;
        /* Absorb a drive-sector or vblank of jitter before discarding a
         * completed frame. Sustained backlog still catches up with XA. */
        if (frames[i].last_lba + 5 <= due) {
            deliver = i;
            continue;
        }
        ahead = i;
        break;
    }
    if (frames[deliver].hdr.frameCount > st_end_frame) {
        st_active = 0;
        return 1;
    }
    if (psx_st_debug) {
        static unsigned int last_vbl;
        unsigned int now = ps2_vblank_count();
        if (now - last_vbl >= 60) {
            last_vbl = now;
            printf("[st] vbl %u frame %u lba %d (due %d) %ux%u\n", now, (unsigned)frames[deliver].hdr.frameCount,
                   frames[deliver].last_lba, due, frames[deliver].hdr.width, frames[deliver].hdr.height);
        }
    }
    delivered++;
    if (ps2_vblank_count() - frame_vbl >= 300) {
        unsigned int now = ps2_vblank_count(), no = frames[deliver].hdr.frameCount;
        printf("[fmv] %u delivered, %u source frames in %u vblanks\n",
               delivered, no - frame_number, now - frame_vbl);
        delivered = 0;
        frame_number = no;
        frame_vbl = now;
    }
    *addr = (u_long *)frames[deliver].data;
    *header = (u_long *)&frames[deliver].hdr;
    return 0;
}

/* the frame handed out by StGetNext is released */
u_long StFreeRing(u_long *base)
{
    if (deliver >= 0 && base == (u_long *)frames[deliver].data)
        deliver = -1;
    return 0;
}

u_long StSetMask(u_long mask, u_long start, u_long end) { PSX_MOCK(); (void)mask; (void)start; (void)end; return 0; }
void StCdInterrupt(void) { }
int StGetBackloc(CdlLOC *loc) { PSX_MOCK(); (void)loc; return 0; }
void StSetChannel(u_long channel) { (void)channel; }
