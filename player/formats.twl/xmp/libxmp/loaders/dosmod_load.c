/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 the 3DS Fliptune contributors. See ../LICENSE.fliptune.
 * Fliptune PCM loaders for PLM, C67, DMF, AMS, and GT2.
 * Format references from OpenMPT are listed in ../../README.md.
 */
#include "loader.h"
#include "../period.h"

static int pcm(struct module_data *m, HIO_HANDLE *f, int i, unsigned len, unsigned loop,
               unsigned end, int flags, int hz, int pan, int volume)
{
    struct xmp_module *mod = &m->mod;
    if (!len) return 0;
    if (!hz || ((flags & 1) && (len & 1)) || len > 4194304 || len > hio_size(f) - hio_tell(f) || libxmp_alloc_subinstrument(mod, i, 1) < 0)
        return -1;
    struct xmp_sample *s = &mod->xxs[i];
    struct xmp_subinstrument *sub = mod->xxi[i].sub;
    mod->xxi[i].nsm = 1;
    sub->sid = i;
    sub->vol = volume > 64 ? 64 : volume;
    sub->pan = pan;
    libxmp_c2spd_to_note(hz, &sub->xpo, &sub->fin);
    int wide = flags & 1;
    s->len = len >> wide;
    if (wide) s->flg = XMP_SAMPLE_16BIT;
    if ((loop >> wide) < (end >> wide) && end <= len) {
        s->lps = loop >> wide;
        s->lpe = end >> wide;
        s->flg |= XMP_SAMPLE_LOOP | (flags & 2 ? XMP_SAMPLE_LOOP_BIDIR : 0);
    }
    return libxmp_load_sample(m, f, SAMPLE_FLAG_UNS, s, NULL);
}

static int plm_test(HIO_HANDLE *f, char *title, const int start)
{
    uint8 h[54];
    if (hio_read(h, 1, sizeof(h), f) != sizeof(h) || memcmp(h, "PLM\x1a", 4) || h[4] < 96 || h[5] != 16)
        return -1;
    if (title) libxmp_copy_adjust(title, h + 6, 48);
    return 0;
}

static void plm_fx(struct xmp_event *e, const uint8 *order, unsigned count, unsigned end, int cmd, int v)
{
    static const uint8 codes[] = {0,1,2,3,10,7,4,14,14,FX_S3M_BPM,FX_S3M_SPEED,11,11,9,8,
        FX_MULTI_RETRIG,14,14,14,FX_FINE_VIBRATO,6,5};
    if (!cmd || cmd >= sizeof(codes)) return;
    if (cmd == 7 || cmd == 8) v = (cmd == 7 ? 0x70 : 0x40) | (v & 3);
    if (cmd == 11 || cmd == 12) {
        if (cmd == 11 && v >= count) return;
        unsigned target = cmd == 11 ? readmem16l(order + v * 4) : end;
        e->f2t = FX_BREAK;
        e->f2p = (target % 64 / 10) * 16 + target % 64 % 10;
        v = target / 64;
    }
    if (cmd == 14) v = (v & 15) * 17;
    if (cmd >= 16 && cmd <= 18) v = (cmd == 16 ? 0xd0 : cmd == 17 ? 0xc0 : 0xe0) | (v > 15 ? 15 : v);
    e->fxt = codes[cmd];
    e->fxp = v;
}

static int plm_load(struct module_data *m, HIO_HANDLE *f, const int start)
{
    m->c4rate = C4_NTSC_RATE;
    struct xmp_module *mod = &m->mod;
    uint8 h[96];
    if (hio_read(h, 1, 96, f) != 96 || hio_seek(f, h[4], SEEK_SET)) return -1;
    unsigned count = readmem16l(h + 94), n = h[93];
    mod->chn = h[54];
    mod->ins = mod->smp = h[92];
    if (!count || count > 4096 || !n || !mod->ins || !mod->chn || mod->chn > 32) return -1;
    m->mvol = h[57];
    m->mvolbase = 64;
    mod->bpm = h[58] < 32 ? 125 : h[58];
    mod->spd = h[59] ? h[59] : 6;
    libxmp_copy_adjust(mod->name, h + 6, 48);
    libxmp_set_type(m, "Disorder Tracker 2");
    for (int c = 0; c < mod->chn; c++) mod->xxc[c].pan = (h[60+c] & 15) * 17;
    unsigned bytes = (count + n + mod->ins) * 4;
    uint8 *order = hio_scratch(f, bytes);
    if (!order || hio_read(order, 1, bytes, f) != bytes || libxmp_init_instrument(m) < 0) return -1;
    uint8 *pos = order + count * 4;
    for (int i = 0; i < mod->ins; i++) {
        uint8 a[71];
        unsigned off = readmem32l(pos + (i + n) * 4);
        if (!off) continue;
        if (off > hio_size(f) || hio_seek(f, off, SEEK_SET) || hio_read(a, 1, 71, f) != 71 ||
            memcmp(a, "PLS\x1a", 4) || a[4] < 71 || hio_seek(f, off + a[4], SEEK_SET)) return -1;
        libxmp_instrument_name(mod, i, a + 6, 31);
        if (pcm(m, f, i, readmem32l(a+67), readmem32l(a+59), readmem32l(a+63), a[52],
            readmem16l(a+53), a[50] < 16 ? a[50] * 17 : XMP_INST_NO_DEFAULT_PAN, a[51])) return -1;
    }
    /* Overlapping clips are applied in file order. Keep the index of the last
     * clip touching each pattern, so finished tracks can be packed at once. */
    uint16 *finish = hio_scratch(f, 256 * sizeof(*finish));
    if (!finish) return -1;
    unsigned last = 0, budget = 524288, next = 0;
    for (int pass = 0; pass < 2; pass++) {
        for (unsigned i = 0; i < count; i++) {
            const uint8 *clip = order + 4 * i;
            unsigned first = readmem16l(clip), ch = clip[2];
            if (clip[3] >= n || ch >= mod->chn) return -1;
            unsigned off = readmem32l(pos + 4 * clip[3]);
            if (off > hio_size(f) || hio_seek(f, off, SEEK_SET) || hio_read(h, 1, 32, f) != 32) return -1;
            unsigned rows = h[4], cols = h[5], end = first + rows;
            if (!rows || !cols || cols > mod->chn - ch || end > 16384 || 5 * rows * cols > hio_size(f) - hio_tell(f))
                return -1;
            if (!pass) {
                if (end > last) last = end;
                for (unsigned k = first / 64; k <= (end - 1) / 64; k++) finish[k] = i + 1;
                continue;
            }
            if (rows * cols > budget || end > last || first / 64 < next) return -1;
            budget -= rows * cols;
            for (unsigned k = first / 64; k <= (end - 1) / 64; k++) {
                if (!mod->xxp[k] && libxmp_alloc_pattern_tracks(mod, k, MIN(last - 64 * k, 64)) < 0) return -1;
            }
            uint8 notes[32] = {0};
            for (unsigned row = first; row < end; row++) {
                for (unsigned c = 0; c < cols; c++) {
                    uint8 a[5];
                    if (hio_read(a, 1, 5, f) != 5) return -1;
                    struct xmp_event *e = &EVENT(row / 64, ch + c, row % 64);
                    memset(e, 0, sizeof(*e));
                    if (a[0] && a[0] < 0x90 && (a[0] & 15) < 12)
                        e->note = notes[c] = 13 + 12 * (a[0] >> 4) + (a[0] & 15);
                    else if (a[3] == 13) e->note = notes[c];
                    e->ins = a[1];
                    if (a[2] <= 64) e->vol = a[2] + 1;
                    plm_fx(e, order, count, end, a[3], a[4]);
                }
            }
            while (next < mod->pat && finish[next] <= i + 1) {
                if (!mod->xxp[next] && libxmp_alloc_pattern_tracks(mod, next, MIN(last - 64 * next, 64)) < 0)
                    return -1;
                libxmp_pack_tracks(m, ++next);
            }
        }
        if (pass) break;
        mod->len = mod->pat = (last + 63) / 64;
        mod->trk = mod->pat * mod->chn;
        if (libxmp_init_pattern(mod) < 0) return -1;
        for (int i = 0; i < mod->pat; i++) mod->xxo[i] = i;
    }
    return 0;
}

const struct format_loader libxmp_loader_plm = {"Disorder Tracker", plm_test, plm_load};

static int c67_test(HIO_HANDLE *f, char *title, const int start)
{
    // No magic. Validate the reserved fields and all 128 pattern spans.
    if (hio_size(f) < 2981) return -1;
    uint8 *h = hio_scratch(f, 2978);
    if (!h || hio_read(h, 1, 2978, f) != 2978 || !h[0] || h[0] > 15) return -1;
    int sound = 0;
    for (int i = 0; i < 32; i++) {
        const uint8 *s = h + 418 + 16 * i, *op = h + 1346 + i * 11;
        if (h[14 + i * 13] || h[942 + i * 13] || readmem32l(s) || readmem32l(s + 4) > 0xfffff ||
            op[0] > 15 || op[5] > 3 || op[10] > 3) return -1;
        if (readmem32l(s + 4)) sound = 1;
    }
    for (int i = 0; i < 256; i++) if (h[1698+i] > 127 && h[1698+i] != 255) return -1;
    for (int i = 0; i < 128; i++) {
        unsigned at = readmem32l(h + 1954 + i * 4), n = readmem32l(h + 2466 + i * 4);
        if (at > 0xffffff || n < 3 || n > 4096 || 2978 + at + n > hio_size(f)) return -1;
    }
    return sound ? 0 : -1;
}

static int c67_load(struct module_data *m, HIO_HANDLE *f, const int start)
{
    m->c4rate = C4_NTSC_RATE;
    struct xmp_module *mod = &m->mod;
    uint8 *h = hio_scratch(f, 2978);
    if (!h || hio_read(h, 1, 2978, f) != 2978) return -1;
    mod->chn = 4;
    mod->spd = h[0];
    mod->bpm = 143;
    mod->ins = mod->smp = 32;
    mod->rst = h[1];
    mod->len = mod->pat = 0;
    uint8 list[128], ids[128] = {0};
    for (int i = 0; i < 256 && h[1698+i] != 255; i++) {
        int id = h[1698+i];
        if (id >= 128) return -1;
        if (!ids[id]) {
            list[mod->pat++] = id;
            ids[id] = mod->pat;
        }
        mod->xxo[mod->len++] = ids[id] - 1;
    }
    mod->trk = mod->pat * mod->chn;
    if (!mod->len || libxmp_init_instrument(m) < 0 || libxmp_init_pattern(mod) < 0) return -1;
    libxmp_set_type(m, "Composer 670 PCM");
    for (int c = 0; c < 4; c++) mod->xxc[c].pan = c & 1 ? 192 : 64;
    for (int i = 0; i < mod->pat; i++) {
        unsigned id = list[i], offset = readmem32l(h + 1954 + id * 4), left = readmem32l(h + 2466 + id * 4);
        if (offset > 0xffffff || left > 4096 || hio_seek(f, 2978 + offset, SEEK_SET) ||
            libxmp_alloc_pattern_tracks(mod, i, 64) < 0) return -1;
        for (int row = 0; row < 64 && left; ) {
            int cmd = hio_read8(f);
            left--;
            if (cmd == 0x60) {
                if (row) EVENT(i, 0, row - 1).fxt = FX_BREAK;
                break;
            }
            if (!left) return -1;
            left--;
            int v = hio_read8(f);
            if (cmd == 0x40) row += v;
            else if (cmd >= 32 && cmd <= 35) EVENT(i, cmd-32, row).vol = 5 + 4 * (v & 15);
            else if (cmd <= 3 && left) {
                int iv = hio_read8(f), note = 37 + ((v >> 4) & 7) * 12 + (v & 15);
                left--;
                if (note > 120) return -1;
                struct xmp_event *e = &EVENT(i, cmd, row);
                e->note = note;
                e->ins = 1 + (iv >> 4) + ((v & 128) >> 3);
                e->vol = 5 + 4 * (iv & 15);
            } else return -1; // FM channels cannot be represented by this PCM mixer.
        }
        if (hio_error(f)) return -1;
        libxmp_pack_tracks(m, i + 1);
    }
    unsigned off = readmem32l(h + 2462), len = readmem32l(h + 2974);
    if (off > 0xffffff || len > 4096 || hio_seek(f, 2978 + off + len, SEEK_SET)) return -1;
    for (int i = 0; i < 32; i++) {
        const uint8 *s = h + 418 + i * 16;
        libxmp_instrument_name(mod, i, h + 2 + i * 13, 12);
        if (pcm(m, f, i, readmem32l(s+4), readmem32l(s+8), readmem32l(s+12), 0,
                8290, XMP_INST_NO_DEFAULT_PAN, 64)) return -1;
    }
    return 0;
}

const struct format_loader libxmp_loader_c67 = {"Composer 670 PCM", c67_test, c67_load};

/* X-Tracker 5..10. Skip unknown chunks, reject external sample libraries.
 * Each Huffman node is a seven-bit delta and two child-presence bits.
 * Build in preorder with a bounded work list, never recursive calls. */
typedef struct { uint8 value; uint16 child[2]; } Node;
typedef struct {
    Node tree[256];
    uint16 pending[256];
    HIO_HANDLE *file;
    unsigned left, value, available;
} Stream;

static int bits(Stream *s, unsigned n)
{
    while (s->available < n) {
        if (!s->left) return -1;
        s->left--;
        s->value |= (unsigned)hio_read8(s->file) << s->available;
        s->available += 8;
    }
    unsigned v = s->value & ((1u << n) - 1);
    s->value >>= n;
    s->available -= n;
    return v;
}

static int unroll(HIO_HANDLE *f, uint8 *dest, unsigned len, void *state)
{
    Stream *stream = state;
    Node *tree = stream->tree;
    uint16 *pending = stream->pending;
    stream->file = f;
    stream->available = stream->value = 0;
    unsigned top = 0, used = 0;
    do {
        int code = bits(stream, 9);
        if (code < 0 || used == 256 || top > 253) return -1;
        if (top) {
            unsigned id = pending[--top];
            tree[id >> 1].child[id & 1] = used;
        }
        tree[used].value = code & 127;
        tree[used].child[0] = tree[used].child[1] = 0;
        if (code & 256) pending[top++] = used * 2 + 1;
        if (code & 128) pending[top++] = used * 2;
        used++;
    } while (top);
    if (!tree[0].child[0] || !tree[0].child[1]) return -1;
    unsigned value = 0;
    for (unsigned i = 0; i < len; i++) {
        int sign = bits(stream, 1);
        if (sign < 0) return -1;
        unsigned node = 0;
        while (tree[node].child[0] && tree[node].child[1]) {
            int edge = bits(stream, 1);
            if (edge < 0) return -1;
            node = tree[node].child[edge];
        }
        value += tree[node].value ^ (sign ? 255 : 0);
        dest[i] = value;
    }
    return hio_error(f) ? -1 : 0;
}

typedef struct { unsigned at, end; } Chunk;

static uint8 *chunk(HIO_HANDLE *f, Chunk *c, unsigned len)
{
    if (c->end - c->at < len || hio_seek(f, c->at, SEEK_SET)) return NULL;
    uint8 *p = hio_scratch(f, len);
    if (!p || hio_read(p, 1, len, f) != len) return NULL;
    c->at += len;
    return p;
}

static void tempo(struct xmp_event *e, unsigned ticks)
{
    unsigned speed = 255, bpm = 0;
    while (speed > 1 && ticks * speed / 48 > 255) speed--;
    bpm = ticks * speed / 48;
    e->fxt = FX_S3M_SPEED;
    e->fxp = speed;
    e->f2t = FX_S3M_BPM;
    e->f2p = bpm > 255 ? 255 : bpm < 32 ? 32 : bpm;
}

static int dmf_pattern(struct module_data *m, int i, unsigned channels, unsigned beat,
                       unsigned rows, uint8 *p, unsigned length)
{
    struct xmp_module *mod = &m->mod;
    if (libxmp_alloc_pattern_tracks(mod, i, rows) < 0) return -1;
    uint8 skip[33] = {0}, last[33] = {0};
    const uint8 *end = p + length;
    for (unsigned row = 0; row < rows; row++) {
        for (unsigned c = 0; c <= channels; c++) {
            if (skip[c]) { skip[c]--; continue; }
            if (p == end) return -1;
            int mask = *p++;
            if (mask & 128) {
                if (p == end) return -1;
                skip[c] = *p++;
            }
            struct xmp_event *e = &EVENT(i, c, row);
            if (!c) {
                if (!(mask & 63)) continue;
                if (p == end) return -1;
                unsigned v = *p++;
                switch (mask & 63) {
                case 1: tempo(e, (v + 1) * 30); break;
                case 2: if (beat && v) tempo(e, v * beat * 2); break;
                case 3: beat = v >> 4; break;
                }
                continue;
            }
            unsigned need = !!(mask & 64) + !!(mask & 32) + !!(mask & 16) +
                            2 * (!!(mask & 8) + !!(mask & 4) + !!(mask & 2));
            if (need > end - p) return -1;
            if (mask & 64) e->ins = *p++;
            if (mask & 32) {
                unsigned note = *p++;
                if (note && note <= 96) e->note = last[c] = note + 24;
                else if (!(note & 128)) e->note = XMP_KEY_CUT;
            } else if (e->ins) e->note = last[c];
            if (mask & 16) e->vol = 1 + (*p++ + 2) / 4;
            for (int type = 8; type >= 2; type >>= 1) {
                if (!(mask & type)) continue;
                int cmd = p[0], v = p[1], fx = -1;
                p += 2;
                if (type == 8) {
                    if (cmd == 1) e->note = XMP_KEY_CUT;
                    if (cmd == 2) e->note = XMP_KEY_OFF;
                    if (cmd == 6) fx = FX_OFFSET;
                } else if (type == 4) {
                    if (cmd >= 3 && cmd <= 6) fx = cmd - 3;
                    if (cmd >= 8 && cmd <= 10) fx = 4;
                } else {
                    if (cmd == 1 || cmd == 2) { fx = 10; v = (v >> 4) << (cmd == 1 ? 4 : 0); }
                    if (cmd == 3) fx = FX_TREMOR;
                    if (cmd >= 4 && cmd <= 6) fx = 7;
                    if (cmd == 7) fx = 8;
                }
                if (fx >= 0) {
                    e->f2t = e->fxt; e->f2p = e->fxp;
                    e->fxt = fx; e->fxp = v;
                }
            }
        }
    }
    return 0;
}

static int dmf_test(HIO_HANDLE *f, char *title, const int start)
{
    uint8 h[66];
    if (hio_read(h, 1, 66, f) != 66 || memcmp(h, "DDMF", 4) || h[4] < 5 || h[4] > 10) return -1;
    if (title) libxmp_copy_adjust(title, h + 13, 30);
    return 0;
}

static int dmf_load(struct module_data *m, HIO_HANDLE *f, const int start)
{
    m->c4rate = C4_NTSC_RATE;
    struct xmp_module *mod = &m->mod;
    uint8 h[66];
    if (hio_read(h, 1, 66, f) != 66) return -1;
    libxmp_copy_adjust(mod->name, h + 13, 30);
    libxmp_set_type(m, "X-Tracker %d", h[4]);
    unsigned version = h[4], size = hio_size(f);
    Chunk c[4] = {{0}};
    for (unsigned at = 66, i = 0; i < 1024 && at + 8 <= size; i++) {
        if (hio_seek(f, at, SEEK_SET) || hio_read(h, 1, 8, f) != 8) return -1;
        at += 8;
        unsigned len = readmem32l(h+4);
        if (len > size - at) return -1;
        for (int k = 0; k < 4; k++)
            if (!memcmp(h, "SEQUPATTSMPISMPD" + 4 * k, 4)) c[k] = (Chunk){at, at + len};
        at += len;
    }
    unsigned bytes = c[0].end - c[0].at;
    if (bytes < 6 || bytes > 516 || (bytes & 1)) return -1;
    uint8 *order = chunk(f, c, bytes), *pat = chunk(f, c+1, 3), *smp = chunk(f, c+2, 1);
    if (!order || !pat || !smp || !*smp || !pat[2] || pat[2] > 32) return -1;
    mod->len = (bytes - 4) / 2;
    mod->rst = readmem16l(order);
    mod->pat = readmem16l(pat);
    if (!mod->pat || mod->pat > 256) return -1;
    mod->chn = 1 + pat[2];
    mod->trk = mod->chn * mod->pat;
    mod->ins = mod->smp = *smp;
    mod->spd = 12;
    mod->bpm = 240; /* 32 ticks per second, four ticks per row. */
    for (int i = 0; i < mod->len; i++) {
        unsigned v = readmem16l(order + 4 + 2*i);
        if (v >= mod->pat) return -1;
        mod->xxo[i] = v;
    }
    unsigned loopend = readmem16l(order + 2);
    if (loopend >= mod->rst && loopend < mod->len) mod->len = loopend + 1;
    if (mod->rst >= mod->len) mod->rst = 0;
    for (int i = 0; i < mod->chn; i++) mod->xxc[i].pan = 128;
    if (libxmp_init_instrument(m) < 0 || libxmp_init_pattern(mod) < 0) return -1;
    unsigned budget = 524288;
    for (int i = 0; i < mod->pat; i++) {
        uint8 *header = chunk(f, c+1, 8);
        if (!header || !header[0] || header[0] >= mod->chn) return -1;
        unsigned rows = readmem16l(header+2), len = readmem32l(header+4);
        if (!rows || rows > 256 || rows * mod->chn > budget || !len || len > rows * 512) return -1;
        budget -= rows * mod->chn;
        if (len > c[1].end - c[1].at) return -1;
        uint8 *data = malloc(len);
        if (!data) return -1;
        int fail = hio_read(data, 1, len, f) != len ||
                   dmf_pattern(m, i, header[0], header[1] >> 4, rows, data, len);
        free(data);
        if (fail) return -1;
        c[1].at += len;
        libxmp_pack_tracks(m, i + 1);
    }
    Stream *stream = NULL;
    for (int i = 0; i < mod->smp; i++) {
        uint8 *n = chunk(f, c+2, 1);
        if (!n) return -1;
        uint8 *name = chunk(f, c+2, *n + (version >= 8 ? 30 : 22)), *b = chunk(f, c+3, 4);
        if (!name || !b) return -1;
        libxmp_instrument_name(mod, i, name, *n < 31 ? *n : 31);
        uint8 *p = name + *n;
        unsigned len = readmem32l(p), packed = readmem32l(b), flags = p[15];
        if (packed > c[3].end - c[3].at || packed > 4194304 || len > 4194304 || (flags & 0x88)) return -1;
        c[3].at += packed;
        if (!len) continue;
        if (!packed || ((flags & 2) && (len & 1)) || (!(flags & 4) && packed < len)) return -1;
        unsigned hz = readmem16l(p+12);
        if (!hz || libxmp_alloc_subinstrument(mod, i, 1) < 0) return -1;
        mod->xxi[i].nsm = 1;
        struct xmp_subinstrument *sub = mod->xxi[i].sub;
        sub->sid = i;
        sub->vol = p[14] ? (p[14]+1)/4 : 64;
        sub->pan = 128;
        libxmp_c2spd_to_note(hz, &sub->xpo, &sub->fin);
        struct xmp_sample *s = &mod->xxs[i];
        int wide = !!(flags & 2);
        s->len = len >> wide;
        if (wide) s->flg = XMP_SAMPLE_16BIT;
        unsigned a = readmem32l(p + 4) >> wide, e = readmem32l(p + 8) >> wide;
        if ((flags & 1) && a < e && e <= s->len) {
            s->lps = a; s->lpe = e; s->flg |= XMP_SAMPLE_LOOP;
        }
        if (flags & 4) {
            if (len > packed * 4) return -1;
            if (!stream) stream = hio_scratch(f, sizeof(*stream));
            if (!stream) return -1;
            stream->left = packed;
            struct sample_reader reader = {unroll, stream};
            if (libxmp_load_sample(m, f, SAMPLE_FLAG_PACKED, s, &reader) < 0) return -1;
        } else if (libxmp_load_sample(m, f, 0, s, NULL) < 0) return -1;
    }
    return 0;
}

const struct format_loader libxmp_loader_dmf = {"X-Tracker", dmf_test, dmf_load};

static int ams_test(HIO_HANDLE *f, char *title, const int start)
{
    uint8 h[18];
    if (hio_read(h, 1, 18, f) != 18 || memcmp(h, "Extreme", 7) || h[8] != 1 || !h[10]) return -1;
    unsigned pos = readmem16l(h+16) + 17 * h[10];
    if (pos >= hio_size(f) - hio_tell(f) || hio_seek(f, pos, SEEK_CUR)) return -1;
    unsigned n = hio_read8(f);
    if (n > hio_size(f) - hio_tell(f)) return -1;
    libxmp_read_title(f, title, n);
    return 0;
}

static int ams_unpack(HIO_HANDLE *f, uint8 *dst, unsigned bytes, void *state)
{
    unsigned expected = hio_read32l(f), packed = hio_read32l(f), marker = hio_read8(f);
    if (expected != bytes || !packed || packed > hio_size(f) - hio_tell(f) || packed > 4194304) return -1;
    memset(dst, 0, bytes);
    unsigned at = 0, plane = 0;
    for (unsigned i = 0; i < bytes;) {
        if (!packed) return -1;
        unsigned b = hio_read8(f), count = 1;
        packed--;
        if (b == marker && packed) {
            count = hio_read8(f);
            packed--;
            if (!count) count = 1;
            else {
                if (!packed) return -1;
                b = hio_read8(f);
                packed--;
            }
        }
        if (count > bytes - i) return -1;
        i += count;
        while (count--) {
            unsigned first = plane;
            for (unsigned k = 0; k < 8; k++) {
                if (b & (128u >> ((first + k) & 7))) dst[at] |= 128u >> plane;
                if (++at == bytes) { at = 0; plane++; }
            }
        }
    }
    if (hio_error(f) || hio_seek(f, packed, SEEK_CUR)) return -1;
    unsigned accum = 0;
    for (unsigned i = 0; i < bytes; i++) {
        accum += dst[i] > 128 ? (dst[i] & 127) : -dst[i];
        dst[i] = accum;
    }
    return 0;
}

static int ams_load(struct module_data *m, HIO_HANDLE *f, const int start)
{
    m->c4rate = C4_NTSC_RATE;
    struct xmp_module *mod = &m->mod;
    uint8 h[18];
    if (hio_read(h, 1, 18, f) != 18 || hio_seek(f, readmem16l(h+16), SEEK_CUR)) return -1;
    mod->chn = (h[9] & 31) + 1;
    mod->ins = mod->smp = h[10];
    mod->pat = readmem16l(h+11);
    mod->len = readmem16l(h+13);
    mod->trk = mod->pat * mod->chn;
    if (!mod->ins || !mod->pat || mod->pat > 256 || !mod->len || mod->len > 256 ||
        libxmp_init_instrument(m) < 0 || libxmp_init_pattern(mod) < 0) return -1;
    libxmp_set_type(m, "Extreme's Tracker 1.%d", h[7]);
    unsigned bytes = mod->ins * 17;
    uint8 *headers = hio_scratch(f, bytes);
    if (!headers || hio_read(headers, 1, bytes, f) != bytes) return -1;
    for (int i = 0; i <= mod->ins + mod->chn + mod->pat; i++) {
        unsigned n = hio_read8(f);
        if (i <= mod->ins) {
            unsigned room = i ? 31 : 63;
            char *p = i ? mod->xxi[i-1].name : mod->name;
            unsigned len = n > room ? room : n;
            if (hio_read(p, 1, len, f) != len) return -1;
            p[len] = 0;
            n -= len;
        }
        if (hio_seek(f, n, SEEK_CUR)) return -1;
    }
    unsigned comment = hio_read16l(f);
    if (hio_seek(f, comment, SEEK_CUR)) return -1;
    for (int i = 0; i < mod->len; i++) {
        unsigned v = hio_read16l(f);
        if (v >= mod->pat) return -1;
        mod->xxo[i] = v;
    }
    unsigned budget = 4194304;
    for (int i = 0; i < mod->pat; i++) {
        unsigned left = hio_read32l(f);
        if (left > budget || left > hio_size(f) - hio_tell(f) || libxmp_alloc_pattern_tracks(mod, i, 64) < 0)
            return -1;
        budget -= left;
        for (int row = 0; row < 64 && left;) {
            unsigned flags = hio_read8(f), ch = flags & 31;
            left--;
            if (flags == 255) { row++; continue; }
            if (ch >= mod->chn) return -1;
            struct xmp_event *e = &EVENT(i, ch, row);
            int more = 1;
            if (!(flags & 64)) {
                if (left < 2) return -1;
                left -= 2;
                int note = hio_read8(f);
                more = note & 128;
                note &= 127;
                if (note == 1) e->note = XMP_KEY_OFF;
                if (note >= 12 && note < 108) e->note = note + 13;
                e->ins = hio_read8(f);
            }
            while (more) {
                if (!left) return -1;
                left--;
                int cmd = hio_read8(f), fx = cmd & 63;
                more = cmd & 128;
                if (cmd & 64) e->vol = fx + 1;
                else {
                    if (!left) return -1;
                    left--;
                    int v = hio_read8(f);
                    if (fx < 16) {
                        e->f2t = e->fxt; e->f2p = e->fxp;
                        e->fxt = fx; e->fxp = fx == 12 ? v / 2 : v;
                    }
                }
            }
            if (flags & 128) row++;
        }
        if (hio_error(f) || hio_seek(f, left, SEEK_CUR)) return -1;
        libxmp_pack_tracks(m, i + 1);
    }
    for (int i = 0; i < mod->ins; i++) {
        const uint8 *p = headers + 17 * i;
        unsigned len = readmem32l(p), wide = !!(p[16] & 0x84);
        if (!len) continue;
        if (len > 2097152 || libxmp_alloc_subinstrument(mod, i, 1) < 0) return -1;
        struct xmp_instrument *ins = &mod->xxi[i];
        ins->nsm = 1;
        ins->sub->sid = i;
        int hz = readmem16l(p+13);
        libxmp_c2spd_to_note((hz ? hz : 8363) * 2, &ins->sub->xpo, &ins->sub->fin);
        ins->sub->fin += (int8)(p[12] << 4);
        ins->sub->vol = p[15] >= 127 ? 64 : (p[15]+1)/2;
        ins->sub->pan = p[12] & 240 ? p[12] & 240 : XMP_INST_NO_DEFAULT_PAN;
        struct xmp_sample *s = &mod->xxs[i];
        s->len = len;
        if (wide) s->flg = XMP_SAMPLE_16BIT;
        unsigned a = readmem32l(p+4), b = readmem32l(p+8);
        if (a < b && b <= len) { s->lps = a; s->lpe = b; s->flg |= XMP_SAMPLE_LOOP; }
        if (p[16] & 3) {
            struct sample_reader reader = {ams_unpack, NULL};
            if (libxmp_load_sample(m, f, SAMPLE_FLAG_PACKED, s, &reader)) return -1;
        } else if ((len << wide) > hio_size(f) - hio_tell(f) || libxmp_load_sample(m, f, 0, s, NULL)) return -1;
    }
    return 0;
}

const struct format_loader libxmp_loader_ams = {"Extreme's Tracker", ams_test, ams_load};

/* Graoumf Tracker, sample mode. Sizes in the chunk directory include
 * the eight-byte tag and size. SAMP counts bytes, SAM2 counts frames. */
static int gt_test(HIO_HANDLE *f, char *title, const int start)
{
    uint8 h[40];
    if (hio_read(h, 1, 40, f) != 40 || memcmp(h, "GT2", 3) || h[3] > 9 || readmem32b(h+4) < 236)
        return -1;
    if (title) libxmp_copy_adjust(title, h+8, 32);
    return 0;
}

static int gt_sample(struct module_data *m, HIO_HANDLE *f, Chunk *c, int newer, int i)
{
    uint8 *p = chunk(f, c, newer ? 78 : 56);
    if (!p) return -1;
    unsigned flags = readmem16b(p+30), bits = readmem16b(p+(newer ? 32 : 34));
    if ((bits != 8 && bits != 16) || readmem16b(p+(newer ? 48 : 54))) return -1;
    unsigned wide = bits == 16, stereo = flags & 1, big = 1;
    unsigned shift = newer ? 0 : wide;
    unsigned hz = newer ? readmem32b(p+54) : readmem16b(p+36);
    unsigned len = readmem32b(p+(newer ? 58 : 38)) >> shift;
    unsigned start = readmem32b(p+(newer ? 62 : 42)) >> shift;
    unsigned loop = readmem32b(p+(newer ? 66 : 46)) >> shift;
    unsigned type = start || loop > 2 ? (flags & 2 ? 2 : 1) : 0;
    if (newer) {
        unsigned at = readmem32b(p+74), channels = readmem16b(p+36);
        if (flags || at < 86 || at-86 > c->end - c->at || !channels || channels > 2) return -1;
        c->at += at - 86;
        type = readmem16b(p+44);
        stereo = channels - 1;
        big = !readmem16b(p+34);
    }
    if (!len) return 0;
    if (!hz || hz > 384000 || len > 2097152 || (len << (wide + stereo)) > c->end - c->at ||
        hio_seek(f, c->at, SEEK_SET) || libxmp_alloc_subinstrument(&m->mod, i, 1) < 0) return -1;
    struct xmp_instrument *ins = &m->mod.xxi[i];
    struct xmp_sample *s = &m->mod.xxs[i];
    libxmp_instrument_name(&m->mod, i, p + 2, 28);
    ins->nsm = 1;
    ins->sub->sid = i;
    libxmp_c2spd_to_note(hz * 2, &ins->sub->xpo, &ins->sub->fin);
    int fine = (int16)readmem16b(p+(newer ? 42 : 52));
    if (fine >= -8 && fine <= 7) ins->sub->fin += fine * 16;
    unsigned pan = readmem16b(p+(newer ? 38 : 32)), vol = readmem16b(p+(newer ? 40 : 50));
    ins->sub->pan = pan && pan <= 4095 ? (int)(pan >> 4) : XMP_INST_NO_DEFAULT_PAN;
    ins->sub->vol = vol >= 256 ? 64 : vol / 4;
    s->len = len;
    if (wide) s->flg |= XMP_SAMPLE_16BIT;
    if (stereo) s->flg |= XMP_SAMPLE_STEREO;
    if (type && start < len && loop && loop <= len - start) {
        s->lps = start; s->lpe = start + loop;
        s->flg |= XMP_SAMPLE_LOOP | (type & 2 ? XMP_SAMPLE_LOOP_BIDIR : 0);
    }
    return libxmp_load_sample(m, f, (big ? SAMPLE_FLAG_BIGEND : 0) |
        (stereo ? SAMPLE_FLAG_INTERLEAVED : 0), s, NULL);
}

static int gt_load(struct module_data *m, HIO_HANDLE *f, const int start)
{
    m->c4rate = C4_NTSC_RATE;
    struct xmp_module *mod = &m->mod;
    uint8 h[236];
    if (hio_read(h, 1, 236, f) != 236 || readmem16b(h+202) < 1980 || readmem16b(h+202) > 9999) return -1;
    libxmp_copy_adjust(mod->name, h+8, 32);
    libxmp_set_type(m, "Graoumf Tracker %d", h[3]);
    if (h[3] <= 5) {
        mod->spd = readmem16b(h+228);
        mod->bpm = readmem16b(h+230);
        m->mvol = readmem16b(h+232);
        m->mvolbase = 1024;
        if (!mod->spd || mod->spd > 255 || mod->bpm < 32 || mod->bpm > 255 || m->mvol >= 4096) return -1;
    }
    Chunk *pat = hio_scratch(f, 512 * sizeof(Chunk));
    uint8 *v2 = hio_scratch(f, 256);
    if (!pat || !v2) return -1;
    Chunk *smp = pat + 256;
    mod->len = mod->chn = mod->pat = mod->smp = 0;
    unsigned size = hio_size(f);
    for (unsigned at = readmem32b(h+4), i = 0; at <= size && size - at >= 8 && i < 4096; i++) {
        if (hio_seek(f, at, SEEK_SET) || hio_read(h, 1, 8, f) != 8) return -1;
        unsigned n = readmem32b(h+4);
        if (!memcmp(h, "ENDC", 4)) break;
        if (n < 8 || n > size - at || !memcmp(h, "INST", 4)) return -1;
        Chunk item = {at + 8, at + n};
        at += n;
        if (n < 10) continue;
        unsigned id = hio_read16b(f);
        if (!memcmp(h, "PATS", 4)) mod->chn = id;
        if (!memcmp(h, "SONG", 4)) {
            if (!id || id > 256 || n < 12 + 2 * id) return -1;
            mod->len = id;
            mod->rst = hio_read16b(f);
            for (unsigned j = 0; j < id; j++) {
                unsigned p = hio_read16b(f);
                if (p > 255) return -1;
                mod->xxo[j] = p;
                if (mod->pat <= p) mod->pat = p + 1;
            }
        }
        if (!memcmp(h, "PATD", 4) && id < 256) pat[id] = item;
        if ((!memcmp(h, "SAMP", 4) || !memcmp(h, "SAM2", 4)) && id && id <= 255) {
            smp[id-1] = item;
            v2[id-1] = h[3] == '2';
            if (mod->smp < id) mod->smp = id;
        }
    }
    if (!mod->chn || mod->chn > 64 || !mod->len || !mod->smp) return -1;
    mod->ins = mod->smp;
    mod->trk = mod->pat * mod->chn;
    if (libxmp_init_instrument(m) < 0 || libxmp_init_pattern(mod) < 0) return -1;
    unsigned budget = 524288;
    for (int i = 0; i < mod->pat; i++) {
        uint8 *p = chunk(f, pat+i, 24);
        if (!p) return -1;
        unsigned code = readmem16b(p+18), rows = readmem16b(p+20), ch = readmem16b(p+22);
        if (code > 1 || !rows || rows > 256 || ch > mod->chn || rows * mod->chn > budget ||
            rows * ch * 5 > pat[i].end - pat[i].at || libxmp_alloc_pattern_tracks(mod, i, rows) < 0) return -1;
        budget -= rows * mod->chn;
        for (unsigned row = 0; row < rows; row++) {
            for (unsigned k = 0; k < ch; k++) {
                if (hio_read(h, 1, 5, f) != 5) return -1;
                struct xmp_event *e = &EVENT(i,k,row);
                if (h[0] && h[0] < 120) e->note = h[0]+1;
                e->ins = h[1];
                if (h[4] && !code) e->vol = h[4]/4 + 1;
                if (code && h[4] >= 16 && h[4] <= 80) e->vol = h[4] - 15;
                int fx = h[2], v = h[3];
                if (fx == 16) fx = 0;
                else if (fx == 9 || fx == 10) { v = (fx == 9 ? 208 : 192) | (v & 15); fx = 14; }
                else if (fx >= 32 && fx < 48) { v = ((fx & 15)*256 + v) >> 6; fx = 12; }
                else if (fx >= 64 && fx < 80) { v = ((fx & 15)*256 + v) >> 4; fx = 8; }
                else if (!fx || fx > 15 || fx == 8 || fx == 12 || fx == 14) continue;
                e->fxt = fx; e->fxp = v;
            }
        }
        libxmp_pack_tracks(m, i + 1);
    }
    for (int i = 0; i < mod->smp; i++)
        if (smp[i].at && gt_sample(m, f, smp+i, v2[i], i)) return -1;
    return 0;
}

const struct format_loader libxmp_loader_gt2 = {"Graoumf Tracker", gt_test, gt_load};
