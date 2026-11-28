/*
 *  PS2 port: PS1 memory cards (BIOS card functions, "bu00:"/"bu10:" file I/O) and the BIOS
 *  event calls the card code waits on.
 *
 *  Each card is a 128 KB image in EE memory with the PS1 card file system (PSX-SPX "Memory
 *  Card Data Format"): block 0 holds the "MC" header frame and 15 directory frames (state
 *  0x51 first / 0x52 middle / 0x53 last block in use, 0xA0 free, 0xA1..0xA3 deleted; file size,
 *  next block, 20-byte name; XOR checksum in byte 127); blocks 1..15 hold the file data.
 *  The image is loaded from and saved to the PS2 memory card by ps2_mc.c (after every write,
 *  erase and format). No PS2 memory card means no PS1 card.
 *
 *  Card commands finish at once and report through events: _card_info/_card_load raise the
 *  SwCARD events (IOE = done, TIMOUT for _card_load on an unformatted card, NEW for "no card"),
 *  _card_clear the HwCARD IOE event, the way MEM_CARD.C's Get_card_event reads them.
 */
#include <string.h>
#include <LIBAPI.H>
#include <KERNEL.H>

#undef open
#undef close
#undef lseek
#undef read
#undef write
#undef ioctl
#undef firstfile
#undef nextfile
#undef erase
#undef undelete
#undef format
#undef cd

int psx_printf(const char *fmt, ...);
int ps2_mc_load(int port, unsigned char *img, int size);
int ps2_mc_save(int port, const unsigned char *img, int size);

#define CARD_SIZE 0x20000
#define BLOCK 0x2000
#define FRAME 0x80

/* --- events --- */

#define EV_MAX 32
static struct { unsigned long desc; long spec; int used, pending; } ev[EV_MAX];

long OpenEvent(unsigned long desc, long spec, long mode, long (*func)(void))
{
    int i;
    (void)mode; (void)func;
    for (i = 0; i < EV_MAX; i++)
        if (!ev[i].used) {
            ev[i].used = 1;
            ev[i].desc = desc;
            ev[i].spec = spec;
            ev[i].pending = 0;
            return 0xF1000000 | i;
        }
    return -1;
}
long CloseEvent(long event) { ev[event & (EV_MAX - 1)].used = 0; return 1; }
long WaitEvent(long event) { ev[event & (EV_MAX - 1)].pending = 0; return 1; }
long TestEvent(long event)
{
    int i = event & (EV_MAX - 1);
    if (ev[i].used && ev[i].pending) {
        ev[i].pending = 0;
        return 1;
    }
    return 0;
}
long EnableEvent(long event) { (void)event; return 1; }
long DisableEvent(long event) { (void)event; return 1; }
void DeliverEvent(unsigned long desc, long spec)
{
    int i;
    for (i = 0; i < EV_MAX; i++)
        if (ev[i].used && ev[i].desc == desc && ev[i].spec == spec)
            ev[i].pending = 1;
}
void UnDeliverEvent(unsigned long desc, long spec)
{
    int i;
    for (i = 0; i < EV_MAX; i++)
        if (ev[i].used && ev[i].desc == desc && ev[i].spec == spec)
            ev[i].pending = 0;
}

#define SW_CARD 0xF4000001
#define HW_CARD 0xF0000011
#define SP_IOE 0x0004
#define SP_ERROR 0x0100
#define SP_TIMOUT 0x2000
#define SP_NEW 0x8000

/* --- card images --- */

static unsigned char card[2][CARD_SIZE] __attribute__((aligned(64)));
static int state[2];          /* 0 not loaded, 1 present, 2 absent */

static unsigned char *frame(int c, int blk, int fr) { return &card[c][blk * BLOCK + fr * FRAME]; }
static unsigned char *dirent(int c, int i) { return frame(c, 0, i); }

static void checksum(unsigned char *f)
{
    unsigned char x = 0;
    int i;
    for (i = 0; i < FRAME - 1; i++) x ^= f[i];
    f[FRAME - 1] = x;
}
static unsigned int rd32(const unsigned char *p) { return p[0] | p[1] << 8 | p[2] << 16 | (unsigned int)p[3] << 24; }
static void wr32(unsigned char *p, unsigned int v) { p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); p[2] = (unsigned char)(v >> 16); p[3] = (unsigned char)(v >> 24); }
static unsigned int rd16(const unsigned char *p) { return p[0] | p[1] << 8; }
static void wr16(unsigned char *p, unsigned int v) { p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); }

static void format_image(int c)
{
    int i;
    memset(card[c], 0, CARD_SIZE);
    for (i = 0; i < 64; i++) {
        unsigned char *f = frame(c, 0, i);
        if (i == 0 || i == 63) {
            f[0] = 'M'; f[1] = 'C';
        } else if (i <= 15) {
            wr32(f, 0xA0);
            wr16(f + 8, 0xFFFF);
        } else if (i <= 35) {      /* broken sector list: none */
            wr32(f, 0xFFFFFFFF);
            wr16(f + 8, 0xFFFF);
        }
        checksum(f);
    }
}

static int formatted(int c) { return card[c][0] == 'M' && card[c][1] == 'C'; }

static void card_load(int c)
{
    int r;
    if (state[c])
        return;
    psx_printf("[card] port %d: loading the card image\n", c + 1);
    r = ps2_mc_load(c, card[c], CARD_SIZE);
    if (r < 0) {
        state[c] = 2;
        psx_printf("[card] port %d: no PS2 memory card, no PS1 card\n", c + 1);
        return;
    }
    if (r == 0) {
        format_image(c);        /* a fresh, formatted card; written on the first save */
        psx_printf("[card] port %d: new card image\n", c + 1);
    }
    state[c] = 1;
}

static void card_store(int c)
{
    psx_printf("[card] port %d: storing the card image\n", c + 1);
    if (ps2_mc_save(c, card[c], CARD_SIZE) < 0)
        psx_printf("[card] port %d: saving the card image failed\n", c + 1);
}

/* --- BIOS card functions --- */

void InitCARD(long val) { (void)val; }
long StartCARD(void) { return 1; }
long StopCARD(void) { return 1; }
void _bu_init(void) {}
long _card_info(long chan)
{
    int c = (chan >> 4) & 1;
    card_load(c);
    DeliverEvent(SW_CARD, state[c] == 1 ? SP_IOE : SP_NEW);
    return 1;
}
long _card_load(long chan)
{
    int c = (chan >> 4) & 1;
    card_load(c);
    if (state[c] != 1) DeliverEvent(SW_CARD, SP_NEW);
    else DeliverEvent(SW_CARD, formatted(c) ? SP_IOE : SP_TIMOUT);
    return 1;
}
long _card_clear(long chan) { (void)chan; DeliverEvent(HW_CARD, SP_IOE); return 1; }
long _card_auto(long val) { (void)val; return 0; }
void _new_card(void) {}
long _card_status(long drv) { (void)drv; return 1; }
long _card_wait(long drv) { (void)drv; return 1; }
unsigned long _card_chan(void) { return 0; }
long _card_write(long chan, long block, unsigned char *buf)
{
    int c = (chan >> 4) & 1;
    card_load(c);
    if (state[c] != 1 || block < 0 || block >= CARD_SIZE / FRAME) return 0;
    memcpy(&card[c][block * FRAME], buf, FRAME);
    DeliverEvent(SW_CARD, SP_IOE);
    return 1;
}
long _card_read(long chan, long block, unsigned char *buf)
{
    int c = (chan >> 4) & 1;
    card_load(c);
    if (state[c] != 1 || block < 0 || block >= CARD_SIZE / FRAME) return 0;
    memcpy(buf, &card[c][block * FRAME], FRAME);
    DeliverEvent(SW_CARD, SP_IOE);
    return 1;
}
long _card_format(long chan)
{
    int c = (chan >> 4) & 1;
    card_load(c);
    if (state[c] != 1) return 0;
    format_image(c);
    card_store(c);
    return 1;
}

/* --- file I/O on bu00:/bu10: --- */

/* "buXY:name" -> card index (X), name; -1 if not a card path */
static int parse(const char *dev, const char **name)
{
    if (!dev || (dev[0] != 'b' && dev[0] != 'B') || (dev[1] != 'u' && dev[1] != 'U') || dev[4] != ':')
        return -1;
    *name = dev + 5;
    return dev[2] == '1';
}

static int find(int c, const char *name)
{
    int i;
    for (i = 1; i <= 15; i++) {
        unsigned char *d = dirent(c, i);
        if (rd32(d) == 0x51 && strncmp((const char *)d + 0x0A, name, 20) == 0)
            return i;
    }
    return -1;
}

static int file_block(int c, int first, int n)  /* n-th block of the chain starting at first */
{
    int b = first;
    while (n-- > 0 && b > 0) {
        unsigned int nx = rd16(dirent(c, b) + 8);
        b = nx == 0xFFFF ? -1 : (int)nx + 1;
    }
    return b;
}

#define NFD 4
static struct { int used, c, first, pos, size, wrote; } fds[NFD];

long psx_open(char *devname, unsigned long flag)
{
    const char *name;
    int c = parse(devname, &name), f, i;
    if (c < 0) return -1;
    card_load(c);
    if (state[c] != 1 || !formatted(c)) return -1;
    f = find(c, name);
    if (flag & 0x200) {                 /* O_CREAT with the block count in bits 16+ */
        int blocks = (int)(flag >> 16), free_n = 0, prev = -1, k;
        if (f >= 0 || blocks <= 0 || blocks > 15) return -1;
        for (i = 1; i <= 15; i++) {
            unsigned int st = rd32(dirent(c, i));
            free_n += st == 0xA0 || (st >= 0xA1 && st <= 0xA3);
        }
        if (free_n < blocks) return -1;
        for (i = 1, k = 0; i <= 15 && k < blocks; i++) {
            unsigned char *d = dirent(c, i);
            unsigned int st = rd32(d);
            if (!(st == 0xA0 || (st >= 0xA1 && st <= 0xA3))) continue;
            memset(d, 0, FRAME);
            wr32(d, k == 0 ? 0x51 : (k == blocks - 1 ? 0x53 : 0x52));
            if (k == 0) {
                wr32(d + 4, (unsigned int)blocks * BLOCK);
                strncpy((char *)d + 0x0A, name, 20);
                f = i;
            }
            wr16(d + 8, 0xFFFF);
            if (prev > 0) {
                wr16(dirent(c, prev) + 8, (unsigned int)(i - 1));
                checksum(dirent(c, prev));
            }
            if (blocks == 1) wr32(d, 0x51);
            checksum(d);
            memset(frame(c, i, 0), 0, BLOCK);
            prev = i;
            k++;
        }
        card_store(c);
    }
    if (f < 0) return -1;
    for (i = 0; i < NFD; i++)
        if (!fds[i].used) {
            fds[i].used = 1;
            fds[i].c = c;
            fds[i].first = f;
            fds[i].pos = 0;
            fds[i].size = (int)rd32(dirent(c, f) + 4);
            fds[i].wrote = 0;
            return i + 2;
        }
    return -1;
}

static int fd_ok(long fd) { return fd >= 2 && fd < 2 + NFD && fds[fd - 2].used; }

long psx_close(long fd)
{
    if (!fd_ok(fd)) return -1;
    if (fds[fd - 2].wrote) card_store(fds[fd - 2].c);
    fds[fd - 2].used = 0;
    return fd;
}

long psx_lseek(long fd, long offset, long flag)
{
    int p;
    if (!fd_ok(fd)) return -1;
    p = flag == 1 ? fds[fd - 2].pos + (int)offset : (int)offset;
    if (p < 0 || p > fds[fd - 2].size) return -1;
    fds[fd - 2].pos = p;
    return p;
}

static long rw(long fd, void *buf, long n, int wr)
{
    long done = 0;
    if (!fd_ok(fd) || n < 0) return -1;
    while (done < n) {
        int pos = fds[fd - 2].pos, b, k;
        if (pos >= fds[fd - 2].size) break;
        b = file_block(fds[fd - 2].c, fds[fd - 2].first, pos / BLOCK);
        if (b <= 0) break;
        k = BLOCK - pos % BLOCK;
        if (k > n - done) k = (int)(n - done);
        if (wr) memcpy(frame(fds[fd - 2].c, b, 0) + pos % BLOCK, (unsigned char *)buf + done, (unsigned int)k);
        else memcpy((unsigned char *)buf + done, frame(fds[fd - 2].c, b, 0) + pos % BLOCK, (unsigned int)k);
        fds[fd - 2].pos += k;
        done += k;
    }
    if (wr && done) fds[fd - 2].wrote = 1;
    return done;
}
long psx_read(long fd, void *buf, long n) { return rw(fd, buf, n, 0); }
long psx_write(long fd, void *buf, long n) { return rw(fd, buf, n, 1); }
long psx_ioctl(long fd, long com, long arg) { (void)fd; (void)com; (void)arg; return -1; }

/* wildcard match: '?' one character, '*' the rest */
static int match(const char *pat, const char *s)
{
    int i;
    if (!*pat) return 1;
    for (i = 0; i < 20; i++) {
        if (pat[i] == '*') return 1;
        if (!pat[i]) return !s[i];
        if (pat[i] != '?' && pat[i] != s[i]) return 0;
    }
    return 1;
}

static struct { int c, next; char pat[24]; } dirscan;

static struct DIRENTRY *scan(struct DIRENTRY *dir)
{
    for (; dirscan.next <= 15; dirscan.next++) {
        unsigned char *d = dirent(dirscan.c, dirscan.next);
        if (rd32(d) != 0x51 || !match(dirscan.pat, (const char *)d + 0x0A)) continue;
        memset(dir, 0, sizeof(*dir));
        memcpy(dir->name, d + 0x0A, 20);
        dir->attr = 0x51;
        dir->size = (long)rd32(d + 4);
        dir->head = dirscan.next;
        dirscan.next++;
        return dir;
    }
    return 0;
}

struct DIRENTRY *psx_firstfile(char *name, struct DIRENTRY *dir)
{
    const char *n;
    int c = parse(name, &n);
    if (c < 0) return 0;
    card_load(c);
    if (state[c] != 1 || !formatted(c)) return 0;
    dirscan.c = c;
    dirscan.next = 1;
    strncpy(dirscan.pat, n, sizeof dirscan.pat - 1);
    dirscan.pat[sizeof dirscan.pat - 1] = 0;
    return scan(dir);
}
struct DIRENTRY *psx_nextfile(struct DIRENTRY *dir) { return scan(dir); }

long psx_erase(char *name)
{
    const char *n;
    int c = parse(name, &n), b;
    if (c < 0 || state[c] != 1) return 0;
    b = find(c, n);
    if (b < 0) return 0;
    while (b > 0) {
        unsigned char *d = dirent(c, b);
        unsigned int nx = rd16(d + 8);
        wr32(d, 0xA0 + (rd32(d) & 0xF));   /* 0x51/52/53 -> 0xA1/A2/A3 */
        checksum(d);
        b = nx == 0xFFFF ? -1 : (int)nx + 1;
    }
    card_store(c);
    return 1;
}
long psx_undelete(char *name) { (void)name; return 0; }
long psx_format(char *fs)
{
    const char *n;
    int c = parse(fs, &n);
    if (c < 0) return 0;
    card_load(c);
    if (state[c] != 1) return 0;
    format_image(c);
    card_store(c);
    return 1;
}
long psx_rename(char *src, char *dest) { (void)src; (void)dest; return 0; }
long psx_cd(char *path) { (void)path; return 0; }
