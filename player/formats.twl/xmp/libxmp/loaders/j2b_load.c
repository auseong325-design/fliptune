/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 the 3DS Fliptune contributors. See ../LICENSE.fliptune.
 * Galaxy Sound System modules. Format reference: OpenMPT load_j2b.cpp.
 */
#include "loader.h"
#include "../period.h"
#include <stdbool.h>
#include "../../module_limits.h"

extern size_t music_inflate_work(void);
extern size_t music_inflate(void *, const uint8 *, size_t, uint8 *, size_t, bool);

typedef struct { const uint8 *p; unsigned size; } Block;
static const uint8 *consume(Block *b, unsigned n)
{
    if (n > b->size) return NULL;
    const uint8 *p = b->p;
    b->p += n;
    b->size -= n;
    return p;
}

static Block next(Block *b, bool pad)
{
    const uint8 *h = consume(b, 8);
    if (!h) return (Block){0};
    unsigned n = readmem32l(h + 4);
    const uint8 *p = consume(b, n);
    if (p && pad && (n & 1) && b->size) consume(b, 1);
    return (Block){p, n};
}

static int detect(const uint8 *p)
{
    if (!memcmp(p, "MUSE", 4) && (readmem32l(p+4) == 0xafbeadde || readmem32l(p+4) == 0xbebaadde)) return 1;
    if (!memcmp(p, "RIFF", 4) && (!memcmp(p+8, "AMFF", 4) || !memcmp(p+8, "AM  ", 4))) return 2;
    return 0;
}

static int j2b_test(HIO_HANDLE *f, char *name, const int start)
{
    uint8 h[24];
    long bytes = hio_size(f) - start;
    if (bytes > XMP_UNPACK_LIMIT || hio_read(h, 1, sizeof(h), f) != sizeof(h)) return -1;
    switch (detect(h)) {
    case 1:
        return readmem32l(h+8) == bytes && readmem32l(h+16) == bytes - 24 &&
               readmem32l(h+20) >= 12 && readmem32l(h+20) <= XMP_UNPACK_LIMIT ? 0 : -1;
    case 2:
        if (readmem32l(h+4) < 4 || readmem32l(h+4) > bytes - 8) return -1;
        if (name && !memcmp(h+12, h[10] == ' ' ? "INIT" : "MAIN", 4) &&
            readmem32l(h+16) >= 64 && bytes >= 84 && !hio_seek(f, start + 20, SEEK_SET))
            libxmp_read_title(f, name, 64);
        return 0;
    }
    return -1;
}

/* MUSE checks the packed payload, zlib checks the expanded bytes. A four-bit
 * CRC table fits in 64 bytes and needs no extra library in the DS overlay. */
static uint32 payload_crc(const uint8 *src, size_t length)
{
    static const uint32 table[16] = {
        0x00000000, 0x1db71064, 0x3b6e20c8, 0x26d930ac,
        0x76dc4190, 0x6b6b51f4, 0x4db26158, 0x5005713c,
        0xedb88320, 0xf00f9344, 0xd6d6a3e8, 0xcb61b38c,
        0x9b64c2b0, 0x86d3d2d4, 0xa00ae278, 0xbdbdf21c
    };
    uint32 crc = 0xffffffff;
    while (length--) {
        crc ^= *src++;
        crc = (crc >> 4) ^ table[crc & 15];
        crc = (crc >> 4) ^ table[crc & 15];
    }
    return ~crc;
}

/* Keep only the expanded RIFF while reading instruments. Borrow an existing
 * memory image when loading a gzip-wrapped module. */
static const uint8 *read_module(HIO_HANDLE *f, unsigned *size)
{
    uint8 h[24];
    if (*size > XMP_UNPACK_LIMIT || hio_read(h, 1, sizeof(h), f) != sizeof(h)) return NULL;
    if (detect(h) == 2) {
        if (f->mem) return f->mem;
        uint8 *raw = hio_scratch(f, *size);
        if (!raw || hio_seek(f, 0, SEEK_SET) || hio_read(raw, 1, *size, f) != *size) return NULL;
        return raw;
    }
    unsigned n = readmem32l(h+20), bytes = *size - 24;
    if (detect(h) != 1 || readmem32l(h+8) != *size || readmem32l(h+16) != bytes ||
        n < 12 || n > XMP_UNPACK_LIMIT || !bytes) return NULL;
    uint8 *copy = f->mem ? NULL : malloc(bytes);
    const uint8 *packed = f->mem ? f->mem + 24 : copy;
    uint8 *dst = NULL;
    if (packed && (!copy || hio_read(copy, 1, bytes, f) == bytes) &&
        payload_crc(packed, bytes) == readmem32l(h+12)) {
        dst = hio_scratch(f, n);
        void *work = dst ? calloc(1, music_inflate_work()) : NULL;
        if (!work || music_inflate(work, packed, bytes, dst, n, true) != n) dst = NULL;
        free(work);
    }
    free(copy);
    *size = n;
    return dst;
}

static int pattern(struct module_data *m, int i, Block b, bool newer, unsigned *budget)
{
    struct xmp_module *mod = &m->mod;
    const uint8 *head = consume(&b, 6);
    if (!head || !readmem32l(head+1) || readmem32l(head+1) - 1 > b.size) return -1;
    b.size = readmem32l(head+1) - 1;
    unsigned rows = 1 + head[5];
    if (mod->chn * rows > *budget || libxmp_alloc_pattern_tracks(mod, i, rows) < 0) return -1;
    *budget -= mod->chn * rows;
    for (unsigned row = 0; row < rows && b.size;) {
        int flag = *consume(&b, 1), channel = flag & 31;
        if (!flag) { row++; continue; }
        if (channel >= mod->chn) return -1;
        struct xmp_event *e = &EVENT(i, channel, row);
        if (flag & 128) {
            const uint8 *fx = consume(&b, 2);
            if (!fx) return -1;
            static const uint8 extra[] = {FX_KEYOFF,21,FX_TRK_VOL,FX_TRK_VSLIDE,FX_PANSLIDE,
                FX_MULTI_RETRIG,FX_TREMOR,33};
            if (fx[1] < 26) {
                e->fxt = fx[1] < 18 ? fx[1] : extra[fx[1]-18];
                e->fxp = fx[0];
            }
        }
        if (flag & 64) {
            const uint8 *note = consume(&b, 2);
            if (!note) return -1;
            e->ins = note[0];
            e->note = note[1] <= 120 ? note[1] : note[1] == 128 ? XMP_KEY_OFF : XMP_KEY_FADE;
        }
        if (flag & 32) {
            const uint8 *vol = consume(&b, 1);
            if (!vol) return -1;
            int v = newer ? *vol * 64 / 127 : *vol;
            e->vol = v >= 64 ? 65 : v + 1;
        }
    }
    return 0;
}

static int instrument(struct module_data *m, HIO_HANDLE *f, Block b, int id, int *sid, bool newer)
{
    struct xmp_module *mod = &m->mod;
    struct xmp_instrument *ins = &mod->xxi[id];
    const uint8 *a = consume(&b, newer ? 326 : 225);
    if (!a) return -1;
    unsigned count = newer ? readmem16l(a+324) : a[30];
    if (!count) return 0;
    if (count > mod->smp - *sid || libxmp_alloc_subinstrument(mod, id, count) < 0) return -1;
    ins->nsm = count;
    memcpy(ins->name, a + (newer ? 6 : 2), newer ? 31 : 28);
    for (int k = 0; k < 120; k++) {
        unsigned key = a[(newer ? 38 : 31) + k];
        ins->map[k].ins = key < count ? key : 255;
    }
    for (unsigned j = 0; j < count; j++) {
        Block part = b;
        if (newer) {
            const uint8 *tag = b.p;
            Block outer = next(&b, true);
            if (!outer.p || memcmp(tag, "RIFF", 4) || outer.size < 12 || memcmp(outer.p, "AS  SAMP", 8))
                return -1;
            consume(&outer, 4);
            part = next(&outer, false);
            if (!part.p) return -1;
        }
        const uint8 *p = consume(&part, newer ? 60 : 64);
        if (!p || (!newer && memcmp(p, "SAMP", 4))) return -1;
        if (newer && (readmem32l(p) < 56 || !consume(&part, readmem32l(p) - 56))) return -1;
        unsigned pan = newer ? readmem16l(p+36) / 128 : p[36] * 4;
        unsigned vol = newer ? (readmem16l(p+38)+256) / 512 : p[37];
        unsigned flags = readmem16l(p+(newer ? 40 : 38));
        p += newer ? 44 : 40;
        unsigned len = readmem32l(p), start = readmem32l(p+4), end = readmem32l(p+8), hz = readmem32l(p+12);
        struct xmp_subinstrument *sub = &ins->sub[j];
        struct xmp_sample *s = &mod->xxs[*sid];
        sub->sid = (*sid)++;
        if (!len) { if (!newer) b = part; continue; }
        if (!hz || hz > 384000 || len > 4194304) return -1;
        libxmp_c2spd_to_note(hz, &sub->xpo, &sub->fin);
        sub->pan = flags & 32 ? (int)(pan > 255 ? 255 : pan) : XMP_INST_NO_DEFAULT_PAN;
        sub->vol = vol > 64 ? 64 : vol;
        s->len = len;
        if (flags & 4) s->flg = XMP_SAMPLE_16BIT;
        if ((flags & 8) && start < end && end <= len) {
            s->lps = start; s->lpe = end;
            s->flg |= XMP_SAMPLE_LOOP | (flags & 16 ? XMP_SAMPLE_LOOP_BIDIR : 0);
        }
        const uint8 *pcm = consume(&part, len << !!(flags & 4));
        if (!pcm || libxmp_load_sample(m, f, SAMPLE_FLAG_NOLOAD, s, pcm) < 0) return -1;
        if (!newer) b = part;
    }
    return 0;
}

static int j2b_load(struct module_data *m, HIO_HANDLE *f, const int start)
{
    struct xmp_module *mod = &m->mod;
    if (hio_size(f) < 24 || hio_size(f) > XMP_UNPACK_LIMIT) return -1;
    unsigned size = hio_size(f);
    const uint8 *raw = read_module(f, &size);
    if (!raw || detect(raw) != 2 || readmem32l(raw+4) > size - 8 || readmem32l(raw+4) < 4) return -1;
    bool newer = raw[10] == ' ';
    Block body = {raw+12, readmem32l(raw+4)-4}, main = {0}, order = {0};
    Block *pat = hio_scratch(f, 512 * sizeof(Block));
    if (!pat) return -1;
    Block *inst = pat + 256;
    mod->ins = mod->smp = mod->pat = 0;
    for (int k = 0; body.size && k < 4096; k++) {
        const uint8 *tag = body.p;
        Block item = next(&body, newer);
        if (!item.p) return -1;
        if (!memcmp(tag, newer ? "INIT" : "MAIN", 4)) main = item;
        else if (!memcmp(tag, "ORDR", 4)) order = item;
        else if (!memcmp(tag, "PATT", 4) && item.size >= 6) {
            unsigned id = item.p[0];
            if (pat[id].p) return -1;
            pat[id] = item;
            if (mod->pat <= id) mod->pat = id + 1;
        } else if (!memcmp(tag, newer ? "RIFF" : "INST", 4)) {
            if (newer) {
                if (item.size < 338 || memcmp(item.p, "AI  INST", 8)) continue;
                consume(&item, 12);
            } else if (item.size < 225) return -1;
            unsigned id = item.p[newer ? 5 : 1];
            if (id == 255 || inst[id].p) return -1;
            inst[id] = item;
            if (mod->ins <= id) mod->ins = id + 1;
            mod->smp += newer ? readmem16l(item.p+324) : item.p[30];
            if (mod->smp > 255) return -1;
        }
    }
    if (body.size || !mod->pat || !mod->smp || main.size < 73 || !order.size || order.size < 2u + order.p[0]) return -1;
    const uint8 *p = main.p;
    mod->chn = p[65];
    if (!mod->chn || mod->chn > 32 || main.size < 73 + mod->chn) return -1;
    mod->len = order.p[0] + 1;
    memcpy(mod->xxo, order.p + 1, mod->len);
    libxmp_copy_adjust(mod->name, (uint8 *)p, sizeof(mod->name)-1);
    mod->spd = p[66] ? p[66] : 6;
    mod->bpm = p[67] >= 32 ? p[67] : 125;
    mod->trk = mod->pat * mod->chn;
    m->c4rate = C4_NTSC_RATE;
    if (!(p[64] & 1)) m->period_type = PERIOD_LINEAR;
    for (int i = 0; i < mod->chn; i++) {
        int pan = p[73+i] * (newer ? 2 : 4);
        mod->xxc[i].pan = pan >= 256 ? 255 : pan;
        if (p[73+i] >= (newer ? 129 : 128)) mod->xxc[i].vol = 0;
    }
    libxmp_set_type(m, newer ? "Galaxy AM" : "Galaxy AMFF");
    if (libxmp_init_instrument(m) < 0 || libxmp_init_pattern(mod) < 0) return -1;
    unsigned budget = 524288;
    for (int i = 0; i < mod->pat; i++) {
        if (pat[i].p) {
            if (pattern(m, i, pat[i], newer, &budget)) return -1;
        } else if (libxmp_alloc_pattern_tracks(mod, i, 64) < 0) return -1;
        libxmp_pack_tracks(m, i + 1);
    }
    int sid = 0;
    for (int i = 0; i < mod->ins; i++)
        if (inst[i].p && instrument(m, f, inst[i], i, &sid, newer)) return -1;
    return 0;
}

const struct format_loader libxmp_loader_j2b = {"Galaxy Sound System", j2b_test, j2b_load};
