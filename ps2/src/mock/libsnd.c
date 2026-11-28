/*
 *  PS2 port: LIBSND (VAB sound banks, SEQ sequences, utility key-ons) on SPU2 core 0.
 *
 *  VAB: the header stays where the game loaded it (libsnd keeps a pointer too); the body is
 *  copied into SPU RAM at the "sticky" address (SsVabOpenHeadSticky) or an allocated one.
 *  Layout: VabHdr (32 bytes), ProgAtr[128], VagAtr[16 per program that has tones],
 *  then 256 u16 VAG sizes (>> 3); VAG k (1-based) follows VAGs 1..k-1 in the body.
 *  SEQ: "pQES", version, resolution (u16 BE), tempo (24-bit BE, us per quarter), rhythm (u16),
 *  then [delta] status data... with running status. Events as the game's libsnd member
 *  MIDIREAD (Bio2/lib/MIDIREAD.C): 0x9n note on (velocity 0 = off), 0xBn control, 0xCn program,
 *  0xEn pitch bend (2 bytes, MSB used), 0xFF meta (0x51 tempo: 3 bytes; 0x2F end, no delta).
 *  Loops: control 99 (NRPN) = 20 marks the loop start, data entry (control 6) the count
 *  (0 or 127: endless), 99 = 30 the loop end.
 *  Sequence deltas use 44100 Hz sample units, advanced from the video clock.
 *  Reverb: tones with VagAtr.mode bit 2 get the voice reverb flag (as VM_NO1.S); the reverb
 *  itself runs on the SPU2 effects unit. Not done: vibrato/portamento, SEP, mark callbacks.
 */
#include <string.h>
#include <LIBSND.H>
#include <LIBSPU.H>

#define NVOICE 24
#define NVAB 16
#define NSEQ 32
#define RATE 44100

void psx_spu_key_on(int n);
void psx_spu_key_off(int n);
void psx_spu_set_voice(int n, unsigned int addr, unsigned short pitch, short voll, short volr,
                       unsigned short adsr1, unsigned short adsr2);
void psx_spu_set_pitch(int n, unsigned short pitch);
void psx_spu_set_volume(int n, short l, short r);
void psx_spu_get_volume(int n, short *l, short *r);
int psx_spu_voice_active(int n);
int psx_spu_voice_released(int n);
void psx_spu_set_main(short l, short r);
void psx_spu_set_reverb(int on, int depth_l, int depth_r, int type);
#include "ps2_spu2.h"
extern unsigned char psx_spu_ram[];
int psx_printf(const char *fmt, ...);

typedef struct {
    int open;
    VabHdr *hdr;
    ProgAtr *prog;
    VagAtr *tone;
    unsigned short *vtab;
    unsigned int sbaddr, body_size, loaded;
    short tone_base[128];
    unsigned int vag_addr[256];
} Vab;

typedef struct {
    int used, playing, paused, ended;
    int vab;
    unsigned char *start, *pos, *loop_pos;
    int loop_count, loop_done, nrpn;
    int run;
    unsigned int res, tempo;
    long long spt;           /* samples per tick, 16.16 */
    long long acc;           /* 16.16 samples until the next event */
    int l_count, plays;
    int vol_l, vol_r;        /* 0..127 */
    int fade_from, fade_to, fade_len, fade_pos;   /* fade in samples, volume scale x256 */
    int fade;                /* current scale 0..256 */
    unsigned char ch_prog[16], ch_vol[16], ch_pan[16], ch_expr[16], ch_bend[16];
} Seq;

typedef struct {
    int kind;                /* 0 free, 1 utility (SsUtKeyOn*), 2 sequence */
    int seq, ch, note, vab, prog, tone;
    int prior;
    unsigned int age;
    short base_l, base_r;    /* volume before sequence volume/fade */
    unsigned short pitch;
} VoiceOwner;

static Vab vabs[NVAB];
static Seq seqs[NSEQ];
static VoiceOwner own[NVOICE];
static int reserved = NVOICE;
static unsigned int age_ctr;
static int mvol_l = 127, mvol_r = 127;

static unsigned int be(const unsigned char *p, int n)
{
    unsigned int v = 0;
    while (n--) v = (v << 8) | *p++;
    return v;
}

/* --- VAB --- */

static int vab_parse(unsigned char *addr, short id, unsigned int sbaddr)
{
    Vab *b;
    int p, ord = 0, k;
    unsigned int a, total = 0;
    if (id < 0) {
        for (id = 0; id < NVAB && vabs[id].open; id++) {}
        if (id >= NVAB) return -1;
    }
    if (id >= NVAB || !addr) return -1;
    b = &vabs[id];
    memset(b, 0, sizeof(*b));
    b->hdr = (VabHdr *)addr;
    if (b->hdr->form != 0x56414270) {     /* "pBAV" */
        psx_printf("[snd] VAB %d: bad header %08X\n", id, (unsigned int)b->hdr->form);
        return -1;
    }
    b->prog = (ProgAtr *)(addr + 32);
    b->tone = (VagAtr *)(addr + 32 + 128 * 16);
    b->vtab = (unsigned short *)(addr + 32 + 128 * 16 + b->hdr->ps * 16 * 32);
    for (p = 0; p < 128; p++) {
        b->tone_base[p] = -1;
        if (b->prog[p].tones && ord < b->hdr->ps)
            b->tone_base[p] = (short)(16 * ord++);
    }
    a = sbaddr;
    for (k = 1; k <= b->hdr->vs && k < 256; k++) {
        b->vag_addr[k] = a;
        a += (unsigned int)b->vtab[k] << 3;
        total += (unsigned int)b->vtab[k] << 3;
    }
    b->sbaddr = sbaddr;
    b->body_size = total;
    b->open = 1;
    psx_printf("[snd] VAB %d: %d programs, %d tones, %d VAGs, body %u bytes at SPU %05X\n",
               id, b->hdr->ps, b->hdr->ts, b->hdr->vs, total, sbaddr);
    return id;
}

short SsVabOpenHeadSticky(unsigned char *addr, short vab_id, unsigned long sbaddr)
{ return (short)vab_parse(addr, vab_id, (unsigned int)sbaddr); }

short SsVabOpenHead(unsigned char *addr, short vab_id)
{
    int id = vab_parse(addr, vab_id, 0);
    long a;
    if (id < 0) return -1;
    a = SpuMalloc((long)vabs[id].body_size);
    if (a < 0) { vabs[id].open = 0; return -1; }
    return (short)vab_parse(addr, (short)id, (unsigned int)a);
}

short SsVabFakeHead(unsigned char *addr, short vab_id, unsigned long sbaddr)
{
    int id = vab_parse(addr, vab_id, (unsigned int)sbaddr);
    if (id >= 0) vabs[id].loaded = vabs[id].body_size;
    return (short)id;
}
short SsVabFakeBody(short vab_id) { return vab_id; }

short SsVabTransBody(unsigned char *addr, short vab_id)
{
    Vab *b;
    if (vab_id < 0 || vab_id >= NVAB || !vabs[vab_id].open) return -1;
    b = &vabs[vab_id];
    if (b->sbaddr + b->body_size > 0x80000) return -1;
    memcpy(&psx_spu_ram[b->sbaddr], addr, b->body_size);
    if (ps2_spu2_upload(b->sbaddr, b->body_size) < 0) return -1;
    b->loaded = b->body_size;
    return vab_id;
}

short SsVabTransBodyPartly(unsigned char *addr, unsigned long bufsize, short vab_id)
{
    Vab *b;
    unsigned int n;
    if (vab_id < 0 || vab_id >= NVAB || !vabs[vab_id].open) return -1;
    b = &vabs[vab_id];
    n = b->body_size - b->loaded;
    if (n > bufsize) n = (unsigned int)bufsize;
    if (b->sbaddr + b->loaded + n > 0x80000) return -1;
    memcpy(&psx_spu_ram[b->sbaddr + b->loaded], addr, n);
    if (ps2_spu2_upload(b->sbaddr + b->loaded, n) < 0) return -1;
    b->loaded += n;
    return b->loaded >= b->body_size ? vab_id : -2;
}

short SsVabTransCompleted(short immediate_flag) { (void)immediate_flag; return 1; }
short SsVabOpen(unsigned char *addr, VabHdr *vab_header)
{
    short id = SsVabOpenHead(addr, -1);
    if (id >= 0) {
        unsigned int hsize = 32 + 128 * 16 + vabs[id].hdr->ps * 16 * 32 + 512;
        if (vab_header) *vab_header = *vabs[id].hdr;
        SsVabTransBody(addr + hsize, id);
    }
    return id;
}
void SsVabClose(short vab_id)
{
    if (vab_id >= 0 && vab_id < NVAB) vabs[vab_id].open = 0;
}

static VagAtr *tone_of(int vab, int prog, int tone)
{
    Vab *b;
    if (vab < 0 || vab >= NVAB || !vabs[vab].open) return 0;
    b = &vabs[vab];
    if (prog < 0 || prog > 127 || b->tone_base[prog] < 0 || tone < 0 || tone >= b->prog[prog].tones) return 0;
    return &b->tone[b->tone_base[prog] + tone];
}

/* --- voices --- */

static unsigned short calc_pitch(VagAtr *t, int note, int fine, int bend)
{
    /* cents in 1/128 semitone: (note - center) * 128 + fine - shift + bend */
    int d = (note - t->center) * 128 + fine - t->shift + bend;
    static const float semi[12] = { 1.0f, 1.059463f, 1.122462f, 1.189207f, 1.259921f, 1.334840f,
                                    1.414214f, 1.498307f, 1.587401f, 1.681793f, 1.781797f, 1.887749f };
    float p = 4096.0f;
    while (d >= 128 * 12) { p *= 2.0f; d -= 128 * 12; }
    while (d < 0) { p *= 0.5f; d += 128 * 12; }
    p *= semi[d >> 7] * (1.0f + 0.059463f * (float)(d & 127) / 128.0f);
    return p > 0x3FFF ? 0x3FFF : (unsigned short)p;
}

/* vol 0..127 and pan 0..127 (64 centre) to SPU register volumes (0x3FFF ~ 1.0) */
static void pan_vol(int vol, int pan, short *l, short *r)
{
    int vl = vol, vr = vol;
    if (pan < 0) pan = 0;
    if (pan > 127) pan = 127;
    if (pan < 64) vr = vol * pan / 64;
    else vl = vol * (127 - pan) / 63;
    *l = (short)(vl * 0x3FFF / 127);
    *r = (short)(vr * 0x3FFF / 127);
}

static int alloc_voice(int prior)
{
    int k, best = -1;
    unsigned int best_age = 0xFFFFFFFF;
    for (k = 0; k < reserved; k++)
        if (!psx_spu_voice_active(k)) return k;
    for (k = 0; k < reserved; k++)
        if (psx_spu_voice_released(k) && own[k].age < best_age) { best = k; best_age = own[k].age; }
    if (best >= 0) return best;
    for (k = 0; k < reserved; k++)
        if (own[k].prior <= prior && own[k].age < best_age) { best = k; best_age = own[k].age; }
    return best;
}

static void start_voice(int v, int vab, int prog, int tone, int note, int fine, int bend,
                        int vol, int pan, int kind)
{
    VagAtr *t = tone_of(vab, prog, tone);
    Vab *b = &vabs[vab];
    short l, r;
    int tv, tp;
    if (!t || t->vag <= 0 || t->vag > 255) return;
    tv = vol * t->vol / 127 * b->prog[prog].mvol / 127 * b->hdr->mvol / 127;
    tp = pan + (t->pan - 64) + (b->prog[prog].mpan - 64);
    pan_vol(tv, tp, &l, &r);
    if (kind == 2) {   /* sequence notes: square-law volume, as _SsVmKeyOnNow (Bio2/lib/VM_NOWON.S) */
        l = (short)((int)l * l / 0x3FFF);
        r = (short)((int)r * r / 0x3FFF);
    }
    psx_spu_set_voice(v, b->vag_addr[t->vag], calc_pitch(t, note, fine, bend), l, r, t->adsr1, t->adsr2);
    SpuSetReverbVoice((t->mode & 4) ? 1 : 0, 1UL << v);
    own[v].kind = kind;
    own[v].vab = vab;
    own[v].prog = prog;
    own[v].tone = tone;
    own[v].note = note;
    own[v].prior = t->prior;
    own[v].age = ++age_ctr;
    own[v].base_l = l;
    own[v].base_r = r;
    psx_spu_key_on(v);
}

/* game volumes (voll, volr 0..127) to libsnd's vol/pan, as _SsVmSeKeyOn (Bio2/lib/VM_KEY.C) */
static void lr_to_vp(int voll, int volr, int *vol, int *pan)
{
    if (voll == volr) { *vol = voll; *pan = 64; }
    else if (volr < voll) { *vol = voll; *pan = volr * 64 / voll; }
    else { *vol = volr; *pan = 127 - voll * 64 / volr; }
}

short SsUtKeyOn(short vab_id, short prog, short tone, short note, short fine, short voll, short volr)
{
    VagAtr *t = tone_of(vab_id, prog, tone);
    int v, vol, pan;
    if (!t) return -1;
    v = alloc_voice(t->prior);
    if (v < 0) return -1;
    lr_to_vp(voll, volr, &vol, &pan);
    own[v].seq = -1;
    start_voice(v, vab_id, prog, tone, note, fine, 0, vol, pan, 1);
    return (short)v;
}

short SsUtKeyOnV(short voice, short vab_id, short prog, short tone, short note, short fine, short voll, short volr)
{
    int vol, pan;
    if (voice < 0 || voice >= NVOICE || !tone_of(vab_id, prog, tone)) return -1;
    lr_to_vp(voll, volr, &vol, &pan);
    own[voice].seq = -1;
    start_voice(voice, vab_id, prog, tone, note, fine, 0, vol, pan, 1);
    return voice;
}

short SsUtKeyOff(short voice, short vab_id, short prog, short tone, short note)
{
    if (voice < 0 || voice >= NVOICE) return -1;
    if (own[voice].vab == vab_id && own[voice].prog == prog && own[voice].tone == tone && own[voice].note == note)
        psx_spu_key_off(voice);
    return 0;
}
short SsUtKeyOffV(short voice)
{
    if (voice < 0 || voice >= NVOICE) return -1;
    psx_spu_key_off(voice);
    return 0;
}
void SsUtAllKeyOff(short mode)
{
    int k;
    (void)mode;
    for (k = 0; k < NVOICE; k++) psx_spu_key_off(k);
}

short SsUtSetVVol(short vc, short voll, short volr)
{
    if (vc < 0 || vc >= NVOICE) return -1;
    psx_spu_set_volume(vc, (short)(voll * 0x3FFF / 127), (short)(volr * 0x3FFF / 127));
    return 0;
}
short SsUtGetVVol(short vc, short *voll, short *volr)
{
    short l, r;
    if (vc < 0 || vc >= NVOICE) return -1;
    psx_spu_get_volume(vc, &l, &r);
    *voll = (short)(l * 127 / 0x3FFF);
    *volr = (short)(r * 127 / 0x3FFF);
    return 0;
}
short SsUtSetDetVVol(short vc, short detvoll, short detvolr)
{
    if (vc < 0 || vc >= NVOICE) return -1;
    psx_spu_set_volume(vc, detvoll, detvolr);
    return 0;
}
short SsUtGetDetVVol(short vc, short *detvoll, short *detvolr)
{
    if (vc < 0 || vc >= NVOICE) return -1;
    psx_spu_get_volume(vc, detvoll, detvolr);
    return 0;
}
short SsUtPitchBend(short voice, short vab_id, short prog, short note, short pbend)
{
    VagAtr *t = tone_of(vab_id, prog, own[voice % NVOICE].tone);
    int b;
    if (!t || voice < 0 || voice >= NVOICE) return -1;
    b = pbend >= 64 ? (pbend - 64) * t->pbmax * 128 / 63 : (pbend - 64) * t->pbmin * 128 / 64;
    psx_spu_set_pitch(voice, calc_pitch(t, note, 0, b));
    return 0;
}
short SsUtChangePitch(short voice, short vab_id, short prog, short old_note, short old_fine, short new_note, short new_fine)
{
    VagAtr *t = tone_of(vab_id, prog, own[voice % NVOICE].tone);
    (void)old_note; (void)old_fine;
    if (!t || voice < 0 || voice >= NVOICE) return -1;
    psx_spu_set_pitch(voice, calc_pitch(t, new_note, new_fine, 0));
    return 0;
}
short SsUtGetVagAtr(short vab_id, short prog, short tone, VagAtr *vagatr)
{ VagAtr *t = tone_of(vab_id, prog, tone); if (!t) return -1; *vagatr = *t; return 0; }
short SsUtSetVagAtr(short vab_id, short prog, short tone, VagAtr *vagatr)
{ VagAtr *t = tone_of(vab_id, prog, tone); if (!t) return -1; *t = *vagatr; return 0; }
short SsUtGetProgAtr(short vab_id, short prog, ProgAtr *progatr)
{
    if (vab_id < 0 || vab_id >= NVAB || !vabs[vab_id].open || prog < 0 || prog > 127) return -1;
    *progatr = vabs[vab_id].prog[prog];
    return 0;
}
short SsUtSetProgAtr(short vab_id, short prog, ProgAtr *progatr)
{
    if (vab_id < 0 || vab_id >= NVAB || !vabs[vab_id].open || prog < 0 || prog > 127) return -1;
    vabs[vab_id].prog[prog] = *progatr;
    return 0;
}

/* --- reverb --- */
static int rv_on, rv_type = 3, rv_l, rv_r, rvol_l = 127, rvol_r = 127;
/* wet level = depth (SsUtSetReverbDepth) x reverb volume (SsSetRVol), both 0..127 */
static void rv_apply(void)
{ psx_spu_set_reverb(rv_on, rv_l * rvol_l * 0x7FFF / (127 * 127), rv_r * rvol_r * 0x7FFF / (127 * 127), rv_type); }
void SsUtReverbOn(void) { rv_on = 1; rv_apply(); }
void SsUtReverbOff(void) { rv_on = 0; rv_apply(); }
short SsUtSetReverbType(short type) { rv_type = type; rv_apply(); return type; }
short SsUtGetReverbType(void) { return (short)rv_type; }
void SsUtSetReverbDepth(short ldepth, short rdepth) { rv_l = ldepth & 127; rv_r = rdepth & 127; rv_apply(); }
void SsUtSetReverbFeedback(short feedback) { (void)feedback; }
void SsUtSetReverbDelay(short delay) { (void)delay; }

void SsInit(void)
{
    SpuInit();
    memset(vabs, 0, sizeof(vabs));
    memset(seqs, 0, sizeof(seqs));
    memset(own, 0, sizeof(own));
    reserved = NVOICE;
}
void SsInitHot(void) { SsInit(); }
void SsSetTableSize(char *table, short s_max, short t_max) { (void)table; (void)s_max; (void)t_max; }
void SsSetTickMode(long tick_mode) { (void)tick_mode; }
void SsStart(void) {}
void SsStart2(void) {}
void SsEnd(void) {}
void SsQuit(void) { SsUtAllKeyOff(0); }
void SsSeqCalledTbyT(void) {}
void SsSetMVol(short voll, short volr)
{
    mvol_l = voll; mvol_r = volr;
    psx_spu_set_main((short)(voll * 0x3FFF / 127), (short)(volr * 0x3FFF / 127));
}
void SsGetMVol(SndVolume *m_vol) { m_vol->left = (unsigned short)mvol_l; m_vol->right = (unsigned short)mvol_r; }
void SsSetRVol(short voll, short volr) { rvol_l = voll & 127; rvol_r = volr & 127; rv_apply(); }
static SndVolume serial_volume[2] = {{127, 127}, {127, 127}};
static char serial_attr[2][2] = {{1, 0}, {1, 0}};
static void set_xa_volume(void)
{
    int enabled = serial_attr[SS_SERIAL_A][SS_MIX];
    ps2_spu2_xa_volume(enabled ? serial_volume[0].left : 0,
                       enabled ? serial_volume[0].right : 0);
}
void SsSetSerialAttr(char port, char attr, char mode)
{
    if ((unsigned char)port > 1 || (unsigned char)attr > 1) return;
    serial_attr[(int)port][(int)attr] = mode;
    if (port == SS_SERIAL_A && attr == SS_MIX) set_xa_volume();
}
char SsGetSerialAttr(char port, char attr)
{
    if ((unsigned char)port > 1 || (unsigned char)attr > 1) return 0;
    return serial_attr[(int)port][(int)attr];
}
void SsSetSerialVol(char port, short left, short right)
{
    if ((unsigned char)port > 1) return;
    serial_volume[(int)port].left = left & 127;
    serial_volume[(int)port].right = right & 127;
    if (port == SS_SERIAL_A) set_xa_volume();
}
void SsGetSerialVol(char port, SndVolume *volume)
{
    if ((unsigned char)port <= 1) *volume = serial_volume[(int)port];
}
void SsSetMono(void) {}
void SsSetStereo(void) {}
char SsSetReservedVoice(char voices) { if (voices > 0 && voices <= NVOICE) reserved = voices; return voices; }
void SsSetNck(short n_clock) { (void)n_clock; }
short SsGetNck(void) { return 0; }
void SsSetNoiseOn(short voll, short volr) { (void)voll; (void)volr; }
void SsSetNoiseOff(void) {}

/* --- SEQ --- */

static unsigned int read_var(Seq *s)
{
    unsigned int v = 0;
    int i;
    for (i = 0; i < 4; i++) {
        unsigned char c = *s->pos++;
        v = (v << 7) | (c & 0x7F);
        if (!(c & 0x80)) break;
    }
    return v;
}

static void seq_set_tempo(Seq *s, unsigned int tempo)
{
    if (!tempo) tempo = 500000;
    s->tempo = tempo;
    /* samples per tick = tempo(us) / res * RATE / 1e6, kept as 16.16 */
    s->spt = ((long long)tempo * RATE * 65536LL) / ((long long)(s->res ? s->res : 480) * 1000000LL);
}

static void seq_voice_volume(Seq *s, int k)
{
    int scale = s->fade;   /* x256 */
    short l = (short)(own[k].base_l * s->vol_l / 127 * scale / 256);
    short r = (short)(own[k].base_r * s->vol_r / 127 * scale / 256);
    psx_spu_set_volume(k, l, r);
}

static void seq_note_on(Seq *s, int id, int ch, int note, int vel)
{
    Vab *b;
    int prog = s->ch_prog[ch], t, k;
    if (s->vab < 0 || s->vab >= NVAB || !vabs[s->vab].open) return;
    b = &vabs[s->vab];
    if (b->tone_base[prog] < 0) return;
    for (k = 0; k < NVOICE; k++)      /* retrigger: release the same note first */
        if (own[k].kind == 2 && own[k].seq == id && own[k].ch == ch && own[k].note == note)
            psx_spu_key_off(k);
    if (vel == 0) return;
    for (t = 0; t < b->prog[prog].tones; t++) {
        VagAtr *a = &b->tone[b->tone_base[prog] + t];
        int v, vol, bend;
        if (note < a->min || note > a->max) continue;
        v = alloc_voice(a->prior);
        if (v < 0) return;
        vol = vel * s->ch_vol[ch] / 127 * s->ch_expr[ch] / 127;
        bend = s->ch_bend[ch] >= 64 ? (s->ch_bend[ch] - 64) * a->pbmax * 128 / 63
                                    : (s->ch_bend[ch] - 64) * a->pbmin * 128 / 64;
        own[v].seq = id;
        own[v].ch = ch;
        start_voice(v, s->vab, prog, t, note, 0, bend, vol, s->ch_pan[ch], 2);
        seq_voice_volume(s, v);
    }
}

static void seq_keyoff_all(int id)
{
    int k;
    for (k = 0; k < NVOICE; k++)
        if (own[k].kind == 2 && own[k].seq == id) {
            psx_spu_key_off(k);
            own[k].kind = 0;
        }
}

static void seq_rewind(Seq *s)
{
    s->pos = s->start;
    s->acc = 0;
    s->run = 0;
    s->loop_pos = 0;
    s->loop_done = 0;
    memset(s->ch_prog, 0, 16);
    memset(s->ch_vol, 127, 16);
    memset(s->ch_pan, 64, 16);
    memset(s->ch_expr, 127, 16);
    memset(s->ch_bend, 64, 16);
}

/* one event; returns 0 at the end of the sequence */
static int seq_event(Seq *s, int id)
{
    unsigned char st = *s->pos, d1;
    int ch;
    if (st & 0x80) { s->pos++; s->run = st; }
    else st = (unsigned char)s->run;
    ch = st & 0x0F;
    switch (st & 0xF0) {
    case 0x80:
        d1 = *s->pos++; s->pos++;
        seq_note_on(s, id, ch, d1, 0);
        break;
    case 0x90: {
        int vel;
        d1 = *s->pos++; vel = *s->pos++;
        seq_note_on(s, id, ch, d1, vel);
        break;
    }
    case 0xB0: {
        int c = *s->pos++, val = *s->pos++;
        switch (c) {
        case 7: s->ch_vol[ch] = (unsigned char)val; break;
        case 10: s->ch_pan[ch] = (unsigned char)val; break;
        case 11: s->ch_expr[ch] = (unsigned char)val; break;
        case 99:
            s->nrpn = val;
            if (val == 20) {         /* loop start: from the delta that follows this event */
                s->loop_pos = s->pos;
                s->loop_count = 0;
                s->loop_done = 0;
            } else if (val == 30 && s->loop_pos) {
                if (s->loop_count == 0 || s->loop_count == 127 || ++s->loop_done < s->loop_count)
                    s->pos = s->loop_pos;
            }
            break;
        case 6:
            if (s->nrpn == 20) s->loop_count = val;
            break;
        }
        break;
    }
    case 0xC0:
        s->ch_prog[ch] = *s->pos++;
        break;
    case 0xD0:
        s->pos++;
        break;
    case 0xE0: {
        int k;
        s->pos++;
        s->ch_bend[ch] = *s->pos++;
        for (k = 0; k < NVOICE; k++)
            if (own[k].kind == 2 && own[k].seq == id && own[k].ch == ch && psx_spu_voice_active(k)) {
                VagAtr *a = tone_of(own[k].vab, own[k].prog, own[k].tone);
                int b = s->ch_bend[ch];
                if (!a) continue;
                b = b >= 64 ? (b - 64) * a->pbmax * 128 / 63 : (b - 64) * a->pbmin * 128 / 64;
                psx_spu_set_pitch(k, calc_pitch(a, own[k].note, 0, b));
            }
        break;
    }
    case 0xF0: {
        unsigned char meta = *s->pos++;
        if (meta == 0x2F)
            return 0;
        if (meta == 0x51) {
            seq_set_tempo(s, be(s->pos, 3));
            s->pos += 3;
        }
        break;
    }
    }
    return 1;
}

static void seq_advance(Seq *s, int id, int samples)
{
    int guard = 0;
    s->acc -= (long long)samples << 16;
    while (s->playing && !s->paused && s->acc <= 0 && guard++ < 4096) {
        if (!seq_event(s, id)) {
            if (s->l_count == 0 || ++s->plays < s->l_count) {
                seq_rewind(s);
                s->acc = (long long)read_var(s) * s->spt;
                continue;
            }
            s->playing = 0;
            s->ended = 1;
            seq_keyoff_all(id);
            break;
        }
        s->acc += (long long)read_var(s) * s->spt;
    }
}

static void seq_update_fade(Seq *s, int id, int samples)
{
    int k;
    if (s->fade_len <= 0) return;
    s->fade_pos += samples;
    if (s->fade_pos >= s->fade_len) {
        s->fade = s->fade_to;
        s->fade_len = 0;
    } else {
        s->fade = s->fade_from + (s->fade_to - s->fade_from) * s->fade_pos / s->fade_len;
    }
    for (k = 0; k < NVOICE; k++)
        if (own[k].kind == 2 && own[k].seq == id && psx_spu_voice_active(k))
            seq_voice_volume(s, k);
}

void psx_snd_tick(int samples)
{
    int i;
    for (i = 0; i < NSEQ; i++) {
        Seq *s = &seqs[i];
        if (!s->used || !s->playing || s->paused) continue;
        seq_update_fade(s, i, samples);
        seq_advance(s, i, samples);
    }
}

short SsSeqOpen(unsigned long *addr, short vab_id)
{
    unsigned char *p = (unsigned char *)addr;
    int i;
    Seq *s;
    if (!p || be(p, 4) != 0x70514553) {      /* "pQES" */
        psx_printf("[snd] SsSeqOpen: bad SEQ header\n");
        return -1;
    }
    for (i = 0; i < NSEQ && seqs[i].used; i++) {}
    if (i >= NSEQ) return -1;
    s = &seqs[i];
    memset(s, 0, sizeof(*s));
    s->used = 1;
    s->vab = vab_id;
    s->res = be(p + 8, 2);
    seq_set_tempo(s, be(p + 10, 3));
    s->start = p + 15;
    s->vol_l = s->vol_r = 127;
    s->fade = 256;
    seq_rewind(s);
    psx_printf("[snd] SEQ %d: vab %d, resolution %u, tempo %u us\n", i, vab_id, s->res, s->tempo);
    return (short)i;
}

void SsSeqClose(short n)
{
    if (n < 0 || n >= NSEQ) return;
    seq_keyoff_all(n);
    seqs[n].used = 0;
    seqs[n].playing = 0;
}

void SsSeqPlay(short n, char play_mode, short l_count)
{
    Seq *s;
    if (n < 0 || n >= NSEQ || !seqs[n].used) return;
    s = &seqs[n];
    seq_keyoff_all(n);
    seq_rewind(s);
    s->acc = (long long)read_var(s) * s->spt;
    s->l_count = l_count;
    s->plays = 0;
    s->playing = 1;
    s->ended = 0;
    s->fade = 256;
    s->fade_len = 0;
    s->paused = play_mode == SSPLAY_PAUSE;
}
void SsSeqPause(short n)
{
    int k;
    if (n < 0 || n >= NSEQ) return;
    seqs[n].paused = 1;
    for (k = 0; k < NVOICE; k++)
        if (own[k].kind == 2 && own[k].seq == n) psx_spu_key_off(k);
}
void SsSeqReplay(short n) { if (n >= 0 && n < NSEQ) seqs[n].paused = 0; }
void SsSeqStop(short n)
{
    if (n < 0 || n >= NSEQ) return;
    seqs[n].playing = 0;
    seq_keyoff_all(n);
}
void SsSeqSetVol(short n, short voll, short volr)
{
    int k;
    if (n < 0 || n >= NSEQ) return;
    seqs[n].vol_l = voll > 127 ? 127 : voll;
    seqs[n].vol_r = volr > 127 ? 127 : volr;
    for (k = 0; k < NVOICE; k++)
        if (own[k].kind == 2 && own[k].seq == n && psx_spu_voice_active(k)) seq_voice_volume(&seqs[n], k);
}
void SsSeqGetVol(short n, short seq_num, short *voll, short *volr)
{
    (void)seq_num;
    if (n < 0 || n >= NSEQ) { *voll = *volr = 0; return; }
    *voll = (short)seqs[n].vol_l;
    *volr = (short)seqs[n].vol_r;
}
void SsSeqSetNext(short a, short b) { (void)a; (void)b; }
/* v_time is in ticks of the 60 Hz tick mode the game sets (SsSetTickMode(SS_TICK60)) */
static void seq_fade(short n, int delta, long v_time)
{
    Seq *s;
    int to;
    if (n < 0 || n >= NSEQ) return;
    s = &seqs[n];
    to = s->fade + delta * 256 / 127;
    if (to < 0) to = 0;
    if (to > 256) to = 256;
    s->fade_from = s->fade;
    s->fade_to = to;
    s->fade_pos = 0;
    s->fade_len = (int)(v_time > 0 ? v_time * RATE / 60 : 1);
}
void SsSeqSetCrescendo(short n, short vol, long v_time) { seq_fade(n, vol, v_time); }
void SsSeqSetDecrescendo(short n, short vol, long v_time) { seq_fade(n, -vol, v_time); }
void SsSeqSetAccelerando(short n, long tempo, long v_time) { (void)n; (void)tempo; (void)v_time; }
void SsSeqSetRitardando(short n, long tempo, long v_time) { (void)n; (void)tempo; (void)v_time; }
/* 1 while the sequence is still being played (or paused), 0 once it ended or was stopped */
short SsIsEos(short n, short seq_num)
{
    (void)seq_num;
    if (n < 0 || n >= NSEQ || !seqs[n].used) return 0;
    return (short)(seqs[n].playing && !seqs[n].ended);
}

short SsSepOpen(unsigned long *addr, short vab_id, short seq_num) { (void)addr; (void)vab_id; (void)seq_num; return -1; }
void SsSepClose(short n) { (void)n; }
void SsSepPlay(short n, short seq_num, char play_mode, short l_count) { (void)n; (void)seq_num; (void)play_mode; (void)l_count; }
void SsSepPause(short n, short seq_num) { (void)n; (void)seq_num; }
void SsSepReplay(short n, short seq_num) { (void)n; (void)seq_num; }
void SsSepStop(short n, short seq_num) { (void)n; (void)seq_num; }
void SsSepSetVol(short n, short seq_num, short voll, short volr) { (void)n; (void)seq_num; (void)voll; (void)volr; }
void SsSepSetDecrescendo(short n, short seq_num, short vol, long v_time) { (void)n; (void)seq_num; (void)vol; (void)v_time; }
void SsSetMarkCallback(short access_num, short seq_num, SsMarkCallbackProc proc) { (void)access_num; (void)seq_num; (void)proc; }
