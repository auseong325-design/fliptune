/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 the 3DS Fliptune contributors. See ../LICENSE.fliptune.
 * Symphonie sample modules, format reference OpenMPT Load_symmod.cpp.
 * A position selects a span of rows, speed, repetition and transposition.
 */
#include "loader.h"
#include "../period.h"
#include "../../module_limits.h"

typedef struct { uint8 *ptr; unsigned size; } Data;

static int sym_test(HIO_HANDLE *f, char *name, const int start)
{
    uint8 h[16];
    return hio_read(h, 1, 16, f) == 16 && !memcmp(h,"SymM",4) && readmem32b(h+4) == 1 &&
           readmem32b(h+8) == 0xffffffff && readmem32b(h+12) && readmem32b(h+12) <= 64 ? 0 : -1;
}

/* The file directory can contain the samples before the instruments. Keep
 * their spans, so their data need never coexist with a second decoded copy. */
typedef struct {
    unsigned at, bytes, length, mode;
    int packed;
} Block;

static int block_header(HIO_HANDLE *f, Block *b, unsigned mode)
{
    unsigned n = hio_read32b(f);
    if (hio_error(f) || n > hio_size(f) - hio_tell(f)) return -1;
    *b = (Block){hio_tell(f), n, n, mode, 0};
    if (mode != 11 && n >= 10) {
        uint8 h[10];
        if (hio_read(h, 1, 10, f) != 10) return -1;
        if (!memcmp(h, "PACK\xff\xff", 6)) {
            b->at += 10;
            b->bytes -= 10;
            b->packed = 1;
            b->length = readmem32b(h + 6);
            if (!b->length || b->length > (uint64)b->bytes * 170) return -1;
        }
    }
    return 0;
}

/* A short prefix is enough to identify a sample before assigning its
 * format. No PACK command may overrun its input or declared output. */
static int unpack(HIO_HANDLE *f, const Block *b, uint8 *p, unsigned size, uint8 *swap)
{
    if (size > b->length || hio_seek(f, b->at, SEEK_SET)) return -1;
    if (!b->packed) {
        if (hio_read(p, 1, size, f) != size) return -1;
    } else {
        unsigned left = b->bytes, at = 0;
        while (at < size) {
            if (!left) return -1;
            unsigned cmd = hio_read8(f);
            left--;
            if (cmd > 3 || !left) return -1;
            unsigned n = 2;
            if (cmd != 2) {
                n = hio_read8(f);
                left--;
            }
            if (cmd == 1 || cmd == 2) n *= 4;
            if (n > b->length - at) return -1;
            unsigned take = MIN(n, size - at);
            if (cmd == 1 || cmd == 2) {
                uint8 word[4];
                if (left < 4 || hio_read(word, 1, 4, f) != 4) return -1;
                left -= 4;
                for (unsigned i = 0; i < take; i++) p[at+i] = word[i & 3];
            } else if (cmd == 0) {
                if (n > left || hio_read(p + at, 1, take, f) != take) return -1;
                left -= n;
            } else {
                memset(p + at, 0, take);
            }
            at += take;
        }
    }
    if (b->mode == 17) {
        for (unsigned j = 1; j < size; j++) p[j] += p[j-1];
    } else if (b->mode == 18) {
        /* A complete block contains low and high planes of 2048 samples.
         * The final incomplete block is already interleaved. */
        for (unsigned j = 0; j + 4096 <= size; j += 4096) {
            uint8 value = 0;
            for (unsigned k = 0; k < 4096; k++) {
                value += p[j+k];
                swap[2*(k&2047) + (k < 2048)] = value;
            }
            memcpy(p+j, swap, 4096);
        }
    }
    return hio_error(f) ? -1 : 0;
}

typedef struct {
    const Block *block;
    uint8 *swap;
    struct xmp_sample *s;
    int adjust_loop;
} Sample;

static int read_pcm(HIO_HANDLE *f, uint8 *p, unsigned bytes, void *state)
{
    Sample *source = state;
    struct xmp_sample *s = source->s;
    int wide = !!(s->flg & XMP_SAMPLE_16BIT);
    if (unpack(f, source->block, p, bytes, source->swap)) return -1;
    if (wide) memset(p, 0, 4);
    if ((s->flg & XMP_SAMPLE_LOOP) && source->adjust_loop) {
        int first = wide ? (int16)readmem16b(p + s->lps*2) : (int8)p[s->lps];
        while (s->lpe > s->lps) {
            int at = s->lpe == s->len ? s->len-1 : s->lpe;
            int end = wide ? (int16)readmem16b(p + at*2) : (int8)p[at];
            if (abs(end-first) < (wide ? 1536 : 6)) break;
            s->lpe--;
        }
        if (s->lpe == s->lps) s->flg &= ~XMP_SAMPLE_LOOP;
    }
    return 0;
}

static int voice(struct module_data *m, HIO_HANDLE *f, int i, uint8 *a, const Block *b, uint8 **workspace)
{
    struct xmp_module *mod = &m->mod;
    if (!b->length || a[128] == 248) return 0;
    if (b->length < 4 || b->length > 2 * XMP_DATA_LIMIT || a[132] || a[143] > 8 ||
        libxmp_alloc_subinstrument(mod, i, 1) < 0) return -1;
    unsigned size = b->length;
    uint8 header[4], *p = header;
    unsigned prefix = 4;
    if (b->mode == 18 && size >= 4096) {
        if (!*workspace) *workspace = hio_scratch(f, 8192);
        if (!*workspace) return -1;
        p = *workspace + 4096;
        prefix = 4096;
    }
    if (unpack(f, b, p, prefix, *workspace)) return -1;
    int wide = !memcmp(p, "16BT", 4);
    if ((wide && (size & 1)) || !memcmp(p, "FORM", 4) || !memcmp(p, "RIFF", 4) ||
        !memcmp(p, "MAES", 4) || (a[140] & 5)) return -1;
    struct xmp_instrument *ins = &mod->xxi[i];
    struct xmp_sample *s = &mod->xxs[i];
    libxmp_instrument_name(mod, i, a, 31);
    ins->nsm = 1;
    ins->sub->sid = i;
    ins->sub->pan = XMP_INST_NO_DEFAULT_PAN;
    ins->sub->vol = a[134] && a[134] < 100 ? a[134] * 64 / 100 : 64;
    libxmp_c2spd_to_note(40460, &ins->sub->xpo, &ins->sub->fin);
    ins->sub->fin += (int8)a[138];
    ins->sub->xpo += (int8)a[139] - a[143]*12;
    s->len = size >> wide;
    if (wide) s->flg |= XMP_SAMPLE_16BIT;
    if ((a[128] == 4 || a[128] == 8) && a[129] <= 100 && a[130] <= 100) {
        unsigned loop[2];
        for (int j = 0; j < 2; j++) {
            unsigned v = a[129+j];
            loop[j] = a[140] & 16 ? (uint64)(v*65536 + readmem16b(a+150+2*j)) * s->len / 6553600 :
                      (v * 128 / 100) * (s->len / 128);
        }
        if (loop[0] < s->len && loop[1]) {
            s->lps = loop[0]; s->lpe = loop[0] + loop[1];
            if (s->lpe > s->len) s->lpe = s->len;
            if (s->lpe > s->lps) s->flg |= XMP_SAMPLE_LOOP;
        }
    }
    Sample source = {b, *workspace, s, !(a[140] & 16)};
    struct sample_reader reader = {read_pcm, &source};
    return libxmp_load_sample(m, f, SAMPLE_FLAG_BIGEND | SAMPLE_FLAG_PACKED, s, &reader);
}

static int sym_load(struct module_data *m, HIO_HANDLE *f, const int start)
{
    struct xmp_module *mod = &m->mod;
    if (hio_seek(f, 12, SEEK_SET)) return -1;
    unsigned channels = hio_read32b(f), lines = 0, count = 0, room = XMP_UNPACK_LIMIT;
    if (!channels || channels > 64) return -1;
    Block *smp = hio_scratch(f, 255 * sizeof(Block));
    Data chunks[16] = {{0}};
    if (!smp) return -1;
    for (unsigned k = 0; k < 2048 && hio_size(f) - hio_tell(f) >= 4; k++) {
        unsigned id = 0u - hio_read32b(f);
        if (id == 12 || id == 11 || id == 17 || id == 18) {
            if (count == 255) return -1;
            Block *b = &smp[count++];
            if (id == 12) continue;
            if (block_header(f, b, id) || b->bytes > 2 * XMP_DATA_LIMIT ||
                hio_seek(f, b->at + b->bytes, SEEK_SET)) return -1;
        } else if (id == 10 || id == 13 || id == 14 || id == 15) {
            Block b;
            if (chunks[id].ptr || block_header(f, &b, id) || b.length > room ||
                b.bytes > 2 * XMP_UNPACK_LIMIT) return -1;
            uint8 *ptr = hio_scratch(f, b.length);
            if (!ptr || unpack(f, &b, ptr, b.length, NULL) || hio_seek(f, b.at + b.bytes, SEEK_SET)) return -1;
            chunks[id] = (Data){ptr, b.length};
            room -= b.length;
        } else if (id == 16 || id == 19 || id == 20 || id == 21) {
            unsigned bytes = hio_read32b(f);
            if (bytes > hio_size(f) - hio_tell(f) || hio_seek(f, bytes, SEEK_CUR)) return -1;
        } else {
            unsigned v = hio_read32b(f);
            if (hio_error(f) || id == 7 || (id == 5 && (v & 65535) != 4)) return -1;
            if (id == 2) lines = v;
            if (id == 6 && v >= 26 && v <= 205) mod->bpm = (124*v + 50)/100;
        }
    }
    if (!count || !lines || lines > 1024 || !chunks[13].ptr || !chunks[14].ptr ||
        chunks[10].size % 32 || chunks[14].size % 256 || chunks[15].size % 16 ||
        chunks[14].size / 256 > 255 || chunks[14].size / 256 < count) return -1;
    mod->smp = mod->ins = count;
    mod->chn = channels;
    mod->len = mod->pat = 0;
    m->period_type = PERIOD_LINEAR;
    m->c4rate = C4_NTSC_RATE;
    libxmp_set_type(m, "Symphonie");
    const uint8 **positions = hio_scratch(f, 256 * sizeof(*positions));
    int *trans = hio_scratch(f, 256 * sizeof(*trans));
    if (!positions || !trans) return -1;
    for (unsigned i = 0; i + 16 <= chunks[15].size; i += 16) {
        uint8 *seq = chunks[15].ptr + i;
        if (readmem16b(seq+6) == 65535) break;
        if (readmem16b(seq+6) == 1) continue;
        unsigned at = readmem16b(seq), length = readmem16b(seq+2);
        if (at + length > chunks[10].size / 32) return -1;
        for (unsigned j = 0; j < length; j++) {
            const uint8 *pos = chunks[10].ptr + 32 * (at+j);
            unsigned repeat = readmem16b(pos+4);
            if (!repeat) repeat = 1;
            if (repeat > 256 - mod->len) return -1;
            positions[mod->pat] = pos;
            trans[mod->pat] = (int16)readmem16b(pos+16) + (int16)readmem16b(seq+8);
            while (repeat--) mod->xxo[mod->len++] = mod->pat;
            mod->pat++;
        }
    }
    mod->trk = mod->pat * channels;
    if (!mod->len || libxmp_init_instrument(m) < 0 || libxmp_init_pattern(mod) < 0) return -1;
    unsigned budget = 524288;
    for (int i = 0; i < mod->pat; i++) {
        const uint8 *pos = positions[i];
        unsigned pat = readmem16b(pos+8), first = readmem16b(pos+10), rows = readmem16b(pos+12);
        unsigned speed = readmem16b(pos+14);
        if (!rows || rows > 256 || first+rows > lines || rows * channels > budget ||
            pat >= chunks[13].size / (4 * lines * channels) || libxmp_alloc_pattern_tracks(mod, i, rows) < 0)
            return -1;
        budget -= rows * channels;
        const uint8 *p = chunks[13].ptr + 4 * channels * (pat * lines + first);
        for (unsigned r = 0; r < rows; r++) {
            for (unsigned c = 0; c < channels; c++, p += 4) {
                struct xmp_event *e = &EVENT(i, c, r);
                if (!p[0]) {
                    int note = p[1] + 25;
                    if (p[3] < count && !(chunks[14].ptr[p[3]*256+142] & 1)) note += trans[i];
                    if (p[1] <= 84 && note >= 1 && note <= 120 && p[3] < count) {
                        e->note = note; e->ins = p[3] + 1;
                    }
                    if (p[2] && p[2] <= 100) e->vol = 1 + p[2] * 64 / 100;
                    if (p[2] == 251 || p[2] == 254) e->note = p[2] == 251 ? XMP_KEY_OFF : XMP_KEY_CUT;
                } else if (p[0] == 9) {
                    e->fxt = FX_S3M_SPEED; e->fxp = p[3];
                } else if (p[0] >= 1 && p[0] <= 4) {
                    e->fxt = p[0] <= 2 ? 10 : p[0]-2;
                    e->fxp = p[0] == 1 ? p[2] << 4 : p[2];
                } else if (p[0] == 12 || p[0] == 13 || p[0] == 16) {
                    e->fxt = p[0] == 12 ? 7 : p[0] == 13 ? 4 : FX_MULTI_RETRIG;
                    e->fxp = p[3];
                }
                if (!r && !c && speed && speed < 256 && e->fxt != FX_S3M_SPEED) {
                    e->f2t = FX_S3M_SPEED;
                    e->f2p = speed;
                }
            }
        }
        libxmp_pack_tracks(m, i + 1);
    }
    uint8 *workspace = NULL;
    for (unsigned i = 0; i < count; i++)
        if (voice(m, f, i, chunks[14].ptr + i * 256, smp+i, &workspace) < 0) return -1;
    return 0;
}

const struct format_loader libxmp_loader_symmod = {"Symphonie", sym_test, sym_load};
