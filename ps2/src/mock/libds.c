/*
 *  PS2 port: LIBDS as a virtual CD-ROM drive over the raw disc image.
 *
 *  The port reads raw 2352-byte Mode 2 sectors from the supplied track on disc or through
 *  host:disc.bin next to the ELF. LBA 0 corresponds to MSF 00:02:00.
 *  Commands complete immediately (the sync callback fires from inside DsCommand). While a
 *  read is active, sectors are delivered from psx_cd_pump(), which runs from DsSystemStatus,
 *  DsSync/DsReady and every VSync: each delivered sector raises the ready callback with
 *  DslDataReady, and DsGetSector copies out of that sector the way the PS1 sector buffer does
 *  (DslModeSize1: 2340 bytes from the header; otherwise the 2048 data bytes).
 *
 *  XA audio (DslModeRT): the read runs at the 2x drive's real speed (150 sectors/s, paced by
 *  vblanks); audio sectors that pass the DslSetfilter file/channel filter (DslModeSF) go to the
 *  XA decoder (ps2_audio.c) instead of the game, as the PS1 drive sends them to the SPU.
 *  Not emulated: CD-DA.
 */
#include <STDIO.H>
#include <STRINGS.H>
#include <LIBDS.H>
#include "ps2_bridge.h"

#define RAW_SECTOR 2352
/* Sectors handed to the game per pump. The pump runs from DsSystemStatus and from VSync, i.e.
 * at most twice between two passes of the ring-buffer reader (Cd_read_s), whose ring holds 12
 * sectors (CD.H CD_RING_BUFFERS): 2 x 4 never overflows it (overflow = Cd_rtn_no 5 = retry
 * forever). 8 sectors per frame is ~3x the speed of the PS1's 2x drive. */
#define SECTORS_PER_PUMP 4

static FILE *disc;
static int disc_tried, optical_dma;
static long disc_sectors;

static DslCB sync_cb;
static DslRCB ready_cb;
static void (*data_cb)(void);

static int mode = DslModeSpeed;
static int lba;              /* next sector to read */
static int reading;
static int cmd_id = 1;
static u_char last_result[8];

static unsigned char sector[RAW_SECTOR];
static int sector_valid;
static int sector_pos;       /* read cursor in bytes, relative to the delivered area */

static int in_pump;

/* XA real-time streaming */
static unsigned char filt_file, filt_chan;
static unsigned int rt_vbl0, xa_passed, xa_seen;
static int rt_lba0;

static void open_disc(void)
{
    if (disc_tried)
        return;
    disc_tried = 1;
    disc = fopen("cdrom0:\\DISC.BIN;1", "rb");
    if (disc) {
        optical_dma = ps2_disc_open();
        printf("[cd] data source: optical disc (%s)\n", optical_dma ? "CDVD DMA" : "file I/O");
    }
    else disc = fopen("host:disc.bin", "rb");
    if (disc)
        setvbuf(disc, NULL, _IONBF, 0);
    if (!disc) {
        printf("[cd] DISC.BIN not found on disc or host - no disc\n");
        return;
    }
    fseek(disc, 0, SEEK_END);
    disc_sectors = ftell(disc) / RAW_SECTOR;
    fseek(disc, 0, SEEK_SET);
    printf("[cd] disc image: %ld sectors\n", disc_sectors);
}

/* Sector cache: the image is read 16 sectors (37 KB) at a time with one unbuffered fread.
 * Reading sector by sector (fseek + buffered fread, several IOP RPCs each) loaded the IOP so much
 * during movies that audsrv could not keep the sound going. */
#define CACHE_SECTORS 32
static unsigned char cache[CACHE_SECTORS * RAW_SECTOR] __attribute__((aligned(64)));
static int cache_first = -1, cache_count;
static long file_pos = -1;

static int read_raw(int l, unsigned char *buf)
{
    if (!disc || l < 0 || l >= disc_sectors)
        return 0;
    if (cache_first < 0 || l < cache_first || l >= cache_first + cache_count) {
        int first = l - (l % CACHE_SECTORS);
        long want = (long)first * RAW_SECTOR;
        int n = CACHE_SECTORS;
        if (first + n > disc_sectors)
            n = (int)(disc_sectors - first);
        if (optical_dma && ps2_disc_read(want, cache, n * RAW_SECTOR)) {
            cache_first = first;
            cache_count = n;
            memcpy(buf, cache + (l - first) * RAW_SECTOR, RAW_SECTOR);
            return 1;
        }
        if (file_pos != want && fseek(disc, want, SEEK_SET) != 0) {
            cache_first = -1;
            file_pos = -1;
            return 0;
        }
        if ((int)fread(cache, RAW_SECTOR, n, disc) != n) {
            cache_first = -1;
            file_pos = -1;
            return 0;
        }
        file_pos = want + (long)n * RAW_SECTOR;
        cache_first = first;
        cache_count = n;
    }
    memcpy(buf, &cache[(l - cache_first) * RAW_SECTOR], RAW_SECTOR);
    return 1;
}

static u_char status_byte(void)
{
    u_char s = DslStatStandby;
    if (reading)
        s |= DslStatRead;
    return s;
}

static void fill_result(u_char *result)
{
    DslLOC pos;
    memset(last_result, 0, sizeof last_result);
    last_result[0] = status_byte();
    /* bytes 5..7: the current absolute position, as GetlocP reports it. Commands complete at once
     * here, so CD.C's Xa_play hands the results of Setfilter/Setmode/ReadS to Xa_ready_cb (on the
     * PS1 those arrive while the queue is still busy) and reads Current_sector from them. */
    DsIntToPos(lba, &pos);
    last_result[5] = pos.minute;
    last_result[6] = pos.second;
    last_result[7] = pos.sector;
    if (result)
        memcpy(result, last_result, 8);
}

/* deliver up to SECTORS_PER_PUMP sectors of the active read */
void psx_cd_pump(void)
{
    int n;
    int limit = SECTORS_PER_PUMP;
    if (in_pump || !reading)
        return;
    if (mode & DslModeRT) {
        /* real time: 2.5 sectors per vblank at double speed */
        unsigned int due = (ps2_vblank_count() - rt_vbl0) * ((mode & DslModeSpeed) ? 5 : 5 / 2) / 2;
        limit = (int)(rt_lba0 + (int)due - lba);
        if (limit <= 0)
            return;
        if (limit > 16)
            limit = 16;
    }
    in_pump = 1;
    for (n = 0; n < limit && reading && (ready_cb || (mode & DslModeRT)); n++) {
        if (!read_raw(lba, sector)) {
            u_char res[8];
            fill_result(res);
            reading = 0;
            ready_cb(DslDiskError, res);
            break;
        }
        lba++;
        /* XA real-time sectors (subheader submode bit 2 audio) go to the SPU on the PS1 */
        if ((mode & DslModeRT) && (sector[18] & 0x04)) {
            xa_seen++;
            if (!(mode & DslModeSF) || (sector[16] == filt_file && sector[17] == filt_chan)) {
                xa_passed++;
                ps2_xa_sector(sector);
            }
            continue;
        }
        if (!ready_cb)
            continue;
        sector_valid = 1;
        sector_pos = 0;
        {
            u_char res[8];
            fill_result(res);
            ready_cb(DslDataReady, res);
        }
        if (data_cb)
            data_cb();
    }
    in_pump = 0;
}

int DsInit(void)
{
    open_disc();
    reading = 0;
    return 1;
}

void DsClose(void)
{
    reading = 0;
}

static int do_command(u_char com, u_char *param, u_char *result)
{
    switch (com) {
    case DslSetmode:
        if (param)
            mode = param[0];
        break;
    case DslSetloc:
    case DslSeekL:
    case DslSeekP:
        if (param)
            lba = DsPosToInt((DslLOC *)param);
        reading = 0;
        break;
    case DslReadN:
    case DslReadS:
        if (param)
            lba = DsPosToInt((DslLOC *)param);
        reading = 1;
        if (mode & DslModeRT) {
            rt_vbl0 = ps2_vblank_count();
            rt_lba0 = lba;
            ps2_xa_new_stream();
            if (xa_seen)
                printf("[cd] previous XA stream: %u of %u audio sectors passed the filter\n", xa_passed, xa_seen);
            xa_passed = xa_seen = 0;
            printf("[cd] XA real-time read from sector %d, file %d channel %d, vbl %u\n", lba, filt_file, filt_chan, ps2_vblank_count());
        }

        break;
    case DslSetfilter:
        if (param) {
            filt_file = param[0];
            filt_chan = param[1];
        }
        break;
    case DslPause:
    case DslStop:
    case DslStandby:
        reading = 0;
        break;
    case DslGetlocP:
    case DslGetlocL:
        fill_result(result);
        if (result) {
            DslLOC pos;
            DsIntToPos(lba, &pos);
            /* GetlocP: track, index, relative mm ss sect, absolute mm ss sect */
            result[0] = 1;
            result[1] = 1;
            result[2] = pos.minute;
            result[3] = pos.second;
            result[4] = pos.sector;
            result[5] = pos.minute;
            result[6] = pos.second;
            result[7] = pos.sector;
            /* GetlocL: absolute position in bytes 0..2 */
            if (com == DslGetlocL) {
                result[0] = pos.minute;
                result[1] = pos.second;
                result[2] = pos.sector;
            }
        }
        return 1;
    default:
        break;
    }
    fill_result(result);
    return 1;
}

int DsCommand(u_char com, u_char *param, DslCB cbsync, int count)
{
    u_char res[8];
    (void)count;
    open_disc();
    do_command(com, param, res);
    if (cbsync)
        cbsync(DslComplete, res);
    if (sync_cb)
        sync_cb(DslComplete, res);
    return cmd_id++;
}

int DsPacket(u_char m, DslLOC *pos, u_char com, DslCB func, int count)
{
    u_char p = m;
    DsCommand(DslSetmode, &p, NULL, count);
    if (pos)
        DsCommand(DslSetloc, (u_char *)pos, NULL, count);
    return DsCommand(com, (u_char *)pos, func, count);
}

u_char DsControlB(u_char com, u_char *param, u_char *result)
{
    open_disc();
    do_command(com, param, result);
    return 1;
}

u_char DsControlF(u_char com, u_char *param)
{
    open_disc();
    do_command(com, param, NULL);
    return 1;
}

int DsControl(u_char com, u_char *param, u_char *result)
{
    open_disc();
    do_command(com, param, result);
    return 1;
}

DslCB DsSyncCallback(DslCB func) { DslCB old = sync_cb; sync_cb = func; return old; }
DslRCB DsReadyCallback(DslRCB func) { DslRCB old = ready_cb; ready_cb = func; return old; }
void (*DsDataCallback(void (*func)(void)))(void) { void (*old)(void) = data_cb; data_cb = func; return old; }

int DsSync(int id, u_char *result)
{
    (void)id;
    psx_cd_pump();
    if (result)
        memcpy(result, last_result, 8);
    return DslComplete;
}

int DsReady(u_char *result)
{
    psx_cd_pump();
    if (result)
        memcpy(result, last_result, 8);
    return DslNoIntr;
}

/* copies size words out of the last delivered sector, continuing where the last call stopped */
int DsGetSector(void *madr, int size)
{
    int start, avail, bytes = size * 4;
    if (!sector_valid)
        return 0;
    start = (mode & DslModeSize1) ? 12 : 24;
    avail = ((mode & DslModeSize1) ? 2340 : 2048) - sector_pos;
    if (bytes > avail)
        bytes = avail < 0 ? 0 : avail;
    memcpy(madr, sector + start + sector_pos, bytes);
    sector_pos += bytes;
    return 1;
}

int DsQueueLen(void) { return 0; }
u_char DsStatus(void) { return status_byte(); }
int DsSystemStatus(void) { psx_cd_pump(); return disc ? DslReady : DslNoCD; }
void DsFlush(void) { }
int DsMix(DslATV *vol) { (void)vol; return 1; }
int DsSetDebug(int level) { (void)level; return 0; }
DslFILE *DsSearchFile(DslFILE *fp, char *name) { PSX_MOCK(); (void)fp; (void)name; return 0; }
int DsRead(DslLOC *pos, int sectors, u_long *buf, int m)
{
    int i;
    (void)m;
    open_disc();
    for (i = 0; i < sectors; i++) {
        if (!read_raw(DsPosToInt(pos) + i, sector))
            return 0;
        memcpy((unsigned char *)buf + i * 2048, sector + 24, 2048);
    }
    return sectors;
}
/* STR streaming (libcd.c): DsRead2 in stream mode hands the start sector to the stream ring,
 * which reads the disc itself; the normal sector pump stays idle. */
void psx_st_start(int lba) __attribute__((weak));

int psx_cd_read_raw(int l, unsigned char *buf)
{
    open_disc();
    return read_raw(l, buf);
}

int DsRead2(DslLOC *pos, int m)
{
    u_char p = (u_char)m;
    DsCommand(DslSetmode, &p, NULL, -1);
    if ((m & DslModeStream) && psx_st_start) {
        DsCommand(DslSeekL, (u_char *)pos, NULL, -1);
        psx_st_start(DsPosToInt(pos));
        return 1;
    }
    return DsCommand(DslReadN, (u_char *)pos, NULL, -1);
}
int DsReadSync(u_char *result) { if (result) memcpy(result, last_result, 8); return 0; }

/* sector number <-> BCD minute/second/sector (75 sectors per second, 150-sector lead-in) */
static u_char to_bcd(int v) { return (u_char)(((v / 10) << 4) | (v % 10)); }
static int from_bcd(u_char v) { return (v >> 4) * 10 + (v & 0x0F); }

DslLOC *DsIntToPos(int i, DslLOC *p)
{
    i += 150;
    p->sector = to_bcd(i % 75);
    p->second = to_bcd((i / 75) % 60);
    p->minute = to_bcd(i / 75 / 60);
    return p;
}

int DsPosToInt(DslLOC *p)
{
    return (from_bcd(p->minute) * 60 + from_bcd(p->second)) * 75 + from_bcd(p->sector) - 150;
}
