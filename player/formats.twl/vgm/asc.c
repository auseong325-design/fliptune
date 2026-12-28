// ZX Spectrum Sound Tracker Pro and ASC Sound Master. See asc.md for
// format references, the supported data blocks, and register-level tests.
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "asc.h"
#include "tags.h"

enum { HEADER = 128, PADDING = 16, HZ = 50, CLOCK = 1750000,
       MAX_TICKS = HZ * 3600, MAX_ROWS = 64, ROW_OPS = 64, NO_SHAPE = 255 };

// Offsets are validated before forming pointers. A zero length denotes
// an absent or invalid entry. Unused table slots need not contain data.
typedef struct {
    const uint8_t *data;
    uint8_t length, loop, end;
} sequence_t;

typedef struct {
    const uint8_t *read, *end;
    uint8_t wait, skip, note, level;
    uint8_t sample, image, sample_at, image_at;
    bool playing, envelope, release;
    // ASC can queue a new instrument while holding the previous cursors.
    uint8_t next_sample, next_image, noise, noise_base;
    int8_t semitones, gain, gain_step;
    uint8_t gain_period, gain_left;
    int16_t tone;
    // STP glides in whole periods, ASC uses sixteenths.
    int16_t slide, step;
    uint8_t remaining;
} voice_t;

typedef struct {
    voice_t ch[3];
    uint8_t reg[14], old[13], speed;
    int transpose;
} player_t;

typedef struct {
    const uint8_t *file, *order, *tag, *tracks_end;
    unsigned count, loop, table, first;
    bool stp;
    sequence_t samples[32], images[32];
    player_t player;
} module_t;

typedef struct {
    uint8_t *data;
    uint32_t used, limit, ticks, pending, loop, intro;
    const char *error;
} log_t;

static int clamp(int n, int lo, int hi)
{
    return n < lo ? lo : n > hi ? hi : n;
}

// A record may share its address with another entry, but a missing end
// marker or a corrupt length must not extend into a different record.
static unsigned boundary(const uint8_t *directory, unsigned count, unsigned at, unsigned stop)
{
    for (unsigned i = 0; i < count; i++)
    {
        unsigned other = le16(directory + 2 * i);
        if (other > at && other < stop) stop = other;
    }
    return stop;
}

static bool stp_header(module_t *m, unsigned size)
{
    const uint8_t *f = m->file;
    if (size < 10) return false;
    unsigned order = le16(f + 1), table = le16(f + 3);
    unsigned images = le16(f + 5), samples = le16(f + 7);
    m->first = 10;
    if (size >= 63 && (!memcmp(f + 10, "KSA SOFTWARE COMPILATION OF ", 28) ||
                       !memcmp(f + 10, "KSA SOFTWARE COMPILER V2.0  ", 28)))
    {
        m->tag = f + 38;
        m->first = 63;
    }
    if (order <= m->first || order + 2 > table || table + 6 > images ||
        images + 2 > samples || samples + 2 > size ||
        (images - table) % 6 || (samples - images) % 2 || samples - images > 32)
        return false;
    m->count = f[order];
    m->loop = f[order + 1];
    if (m->loop >= m->count || order + 2 + 2 * m->count > table) return false;
    m->order = f + order + 2;
    m->table = table;
    m->tracks_end = f + order;
    for (unsigned i = 0; i < m->count; i++)
    {
        unsigned index = m->order[2 * i];
        if (index % 6 || table + index + 6 > images) return false;
    }

    // The relocation count covers consecutive words starting at the
    // pattern directory. Already initialized files need valid offsets too.
    unsigned last = f[9] ? table + 2 * f[9] : size;
    if (last < samples + 2 || last > size) return false;
    unsigned slots = (last - samples) / 2;
    if (slots > 15) slots = 15;
    unsigned entries = (samples - images) / 2 + slots;
    for (unsigned i = 0; i < entries; i++)
    {
        unsigned ptr = images + 2 * i, at = le16(f + ptr);
        bool sample = ptr >= samples;
        if (at < m->first || (at >= order && at < samples + 2 * slots)) continue;
        unsigned stop = boundary(f + images, entries, at, at < order ? order : size);
        if (at + 2 > stop) continue;
        unsigned length = f[at + 1], loop = f[at];
        if (!length || length > 32 || at + 2 + length * (sample ? 4 : 1) > stop) continue;
        sequence_t *s = sample ? &m->samples[(ptr - samples) / 2] : &m->images[i];
        *s = (sequence_t){f + at + 2, length, loop, length};
        if (at < order && f + at < m->tracks_end) m->tracks_end = f + at;
    }
    if (!le16(f + images))
    {
        static const uint8_t neutral;
        m->images[0] = (sequence_t){&neutral, 1, 0, 1};
    }
    return true;
}

// ASC stores the sustain and release boundaries on individual steps.
// The address base is the start of the respective pointer table.
static sequence_t asc_sequence(const uint8_t *base, unsigned bytes, unsigned i, unsigned stride)
{
    unsigned at = le16(base + 2 * i), start = 0, end = 0;
    if (at < 64 || at >= bytes) return (sequence_t){0};
    bytes = boundary(base, 32, at, bytes);
    for (unsigned n = 0; n < 150 && at + stride * (n + 1) <= bytes; n++)
    {
        uint8_t flags = base[at + stride * n];
        if (flags & 128) start = n;
        if (flags & 64) end = n + 1;
        if (flags & 32)
        {
            if (end && start >= end) break;
            return (sequence_t){base + at, n + 1, start, end};
        }
    }
    return (sequence_t){0};
}

static bool asc_header(module_t *m, unsigned size)
{
    const uint8_t *f = m->file;
    if (size < 9) return false;
    // Before ASM 1.0 the loop byte was absent. Neither header can have
    // a 256-byte gap between the position list and the pattern directory.
    unsigned header = f[2] ? 9 : 8;
    m->count = f[header - 1];
    m->loop = header == 9 ? f[1] : 0;
    m->order = f + header;
    unsigned table = le16(f + header - 7), samples = le16(f + header - 5);
    unsigned images = le16(f + header - 3), tags = header + m->count;
    if (m->count > 100 || m->loop >= m->count || table < tags ||
        table + 6 >= samples || samples + 64 >= images || images + 64 >= size) return false;
    if (table != tags)
    {
        if (table != tags + 63 || memcmp(f + tags, "ASM COMPILATION OF ", 19)) return false;
        m->tag = f + tags + 19;
    }
    m->table = table;
    m->tracks_end = f + samples;
    for (unsigned i = 0; i < m->count; i++)
    {
        unsigned index = m->order[i];
        if (index >= 32) return false;
        unsigned first = table + 6 * (index + 1);
        if (first >= samples) return false;
        if (first > m->first) m->first = first;
    }
    for (unsigned i = 0; i < 32; i++)
    {
        m->samples[i] = asc_sequence(f + samples, images - samples, i, 3);
        m->images[i] = asc_sequence(f + images, size - images, i, 2);
    }
    return true;
}

// A calibration run of all note numbers gives one base octave per format.
// ASC rounds up selected half periods instead of truncating every octave.
static int divisor(bool stp, int note)
{
    static const uint16_t base[][12] = {
        {3804,3591,3390,3200,3020,2850,2690,2540,2396,2262,2136,2016},
        {3832,3600,3424,3200,3032,2856,2696,2544,2400,2272,2136,2016},
    };
    static const uint16_t up[] = {0, 2, 0x242, 0x307, 0x195, 0x785, 0xfa5, 1};
    unsigned index = clamp(note, 0, stp ? 95 : 85);
    unsigned octave = index / 12, key = index % 12;
    return (base[stp][key] >> octave) + (!stp && (up[octave] & (1u << key)));
}

static bool stp_row(module_t *m, voice_t *c)
{
    player_t *p = &m->player;
    for (unsigned i = 0; i < ROW_OPS && c->read < c->end; i++)
    {
        unsigned op = *c->read++;
        if (!op) return false;
        if (op <= 0x60)
        {
            c->note = op - 1;
            c->playing = true;
            c->slide = c->sample_at = c->image_at = 0;
            return true;
        }
        if (op < 0x70)
        {
            c->sample = op - 0x61;
            if (!m->samples[c->sample].length) return false;
            c->sample_at = 0;
        }
        else if (op < 0x80)
        {
            c->image = op & 15;
            if (!m->images[c->image].length) return false;
            c->envelope = false;
            c->step = 0;
        }
        else if (op < 0xc0) c->skip = op - 0x80;
        else if (op < 0xd0)
        {
            if (c->read == c->end) return false;
            uint8_t env = *c->read++;
            if (op != 0xc0)
            {
                p->reg[13] = op & 15;
                p->reg[11] = env;
            }
            c->envelope = true;
            c->step = 0;
        }
        else if (op < 0xf0)
        {
            if (op < 0xe0) c->playing = false;
            return true;
        }
        else if (op == 0xf0)
        {
            if (c->read == c->end) return false;
            c->step = (int8_t)*c->read++;
        }
        else c->level = 0x100 - op;
    }
    return false;
}

static bool asc_row(module_t *m, voice_t *c)
{
    player_t *p = &m->player;
    unsigned hold = 0, glide = 0;
    bool keep_slide = false;
    // Effects last until this stream supplies its next cell, including
    // skipped rows. The accumulated offsets survive a blank cell.
    c->step = c->remaining = c->gain_left = 0;
    for (unsigned i = 0; i < ROW_OPS && c->read < c->end; i++)
    {
        unsigned op = *c->read++;
        if (op < 0x60)
        {
            // A chained portamento starts from an integral AY period.
            if (glide) c->slide = (c->slide / 16) * 16;
            if (op == 0x5f) c->playing = false;
            else if (op == 0x5e) c->release = true;
            else if (op < 0x56)
            {
                if (c->envelope)
                {
                    if (c->read == c->end) return false;
                    p->reg[11] = *c->read++;
                }
                if (!(hold & 1))
                {
                    // Holding a sample also preserves its release or
                    // silence after the last step of a one-shot sound.
                    c->playing = true;
                    c->release = false;
                    c->sample = c->next_sample;
                    c->sample_at = 0;
                    c->tone = c->gain = 0;
                }
                if (!(hold & 2))
                {
                    c->image = c->next_image;
                    c->image_at = 0;
                    c->semitones = 0;
                }
                c->noise = c->noise_base;
                int from = keep_slide ? c->slide : 0;
                c->slide = glide ? from + 16 * (divisor(false, c->note) - divisor(false, op)) : 0;
                c->note = op;
            }
            if (glide)
            {
                // Work backwards from the destination so the final step
                // lands on the exact pitch even with integer division.
                c->step = -(c->slide / (int)glide);
                c->slide = -c->step * (int)glide;
                c->remaining = glide;
            }
            return true;
        }
        // Only a portamento directly preceding a cell sets its target.
        glide = 0;
        if (op < 0xa0) c->skip = op - 0x60;
        else if (op < 0xc0)
        {
            c->next_sample = op & 31;
            if (!m->samples[c->next_sample].length) return false;
        }
        else if (op < 0xe0)
        {
            c->next_image = op & 31;
            if (!m->images[c->next_image].length) return false;
        }
        else if (op < 0xf0)
        {
            c->envelope = op == 0xe0;
            c->level = c->envelope ? 15 : op & 15;
        }
        else if (op >= 0xf1 && op <= 0xf3) hold |= op & 3;
        else if (op >= 0xf8 && !(op & 1)) p->reg[13] = op & 15;
        else
        {
            if (op == 0xff || op == 0xfd || c->read == c->end) return false;
            unsigned arg = *c->read++;
            switch (op)
            {
            case 0xf0: c->noise_base = arg; break;
            case 0xf4:
                if (!arg) return false;
                p->speed = arg;
                break;
            case 0xf5:
            case 0xf6:
                c->step = (int8_t)arg * (op == 0xf5 ? -16 : 16);
                break;
            case 0xf7:
            case 0xf9:
                if (!arg || arg > 127) return false;
                glide = arg;
                keep_slide = op == 0xf7;
                if (keep_slide) hold |= 1;
                break;
            case 0xfb:
                // The low six bits encode a signed interval.
                c->gain_step = arg & 32 ? -1 : 1;
                c->gain_period = c->gain_left = (arg & 32 ? -arg : arg) & 31;
                if ((arg & 63) == 32) c->gain_period = c->gain_left = 1;
                break;
            default: return false;
            }
        }
    }
    return false;
}

static void channel(player_t *p, unsigned k, int period, unsigned level, unsigned mask)
{
    p->reg[k * 2] = period;
    p->reg[k * 2 + 1] = (unsigned)period >> 8 & 15;
    p->reg[7] |= mask << k;
    p->reg[8 + k] = level;
}

static bool stp_step(module_t *m, unsigned k)
{
    player_t *p = &m->player;
    voice_t *c = p->ch + k;
    const sequence_t *s = m->samples + c->sample, *o = m->images + c->image;
    int note = c->note + p->transpose;
    if (!c->envelope && o->length)
    {
        // An ornament selected without a note keeps its current phase.
        if (c->image_at < o->length) note += (int8_t)o->data[c->image_at];
        // An out-of-range loop (including 0xff) leaves the base pitch.
        unsigned next = c->image_at + 1;
        c->image_at = next < o->length ? next : o->loop;
    }
    if (!c->playing)
    {
        p->reg[7] |= 9u << k;
        p->reg[8 + k] = 0;
        return true;
    }
    if ((!c->envelope && !o->length) || c->sample_at >= s->length) return false;
    const uint8_t *q = s->data + 4 * c->sample_at;
    c->slide += c->step;
    int period = divisor(true, note) + c->slide + le16(q + 2);
    unsigned level = clamp((q[0] & 15) + c->level - 15, 0, 15);
    if (c->envelope && (q[1] & 1)) level |= 16;
    if (!(q[0] & 128)) p->reg[6] = q[1] >> 1 & 31;
    channel(p, k, period, level, q[0] >> 4 & 9);
    if (++c->sample_at >= s->length)
    {
        c->sample_at = s->loop;
        if (s->loop >= s->length) c->playing = false;
    }
    return true;
}

static bool asc_step(module_t *m, unsigned k)
{
    player_t *p = &m->player;
    voice_t *c = p->ch + k;
    p->reg[8 + k] = 0;
    if (!c->playing) return true;
    const sequence_t *s = m->samples + c->sample, *o = m->images + c->image;
    if (c->sample_at >= s->length || !o->length) return false;
    const uint8_t *q = s->data + 3 * c->sample_at;
    unsigned mode = q[2] & 6;
    if (c->gain_left && !--c->gain_left)
    {
        c->gain = clamp(c->gain + c->gain_step, -15, 15);
        c->gain_left = c->gain_period;
    }
    if (mode & 4) c->gain = clamp(c->gain + (mode == 6 ? 1 : -1), -15, 15);
    unsigned level = clamp((q[2] >> 4) + c->gain, 0, 15) * (c->level + 1) >> 4;
    if (mode == 2 && c->envelope) level |= 16;

    // The same signed field moves either noise or the shared 8-bit
    // envelope period. Image offsets accumulate independently of the note.
    int delta = (q[0] & 15) - (q[0] & 16);
    if ((q[2] & 8) && mode == 2) p->reg[11] += delta;
    else c->noise += delta;
    if (c->image_at < o->length)
    {
        const uint8_t *a = o->data + 2 * c->image_at;
        c->noise += a[0] & 31;
        c->semitones += (int8_t)a[1];
        if (++c->image_at == o->end) c->image_at = o->loop;
    }
    if (!(q[2] & 8)) p->reg[6] = (c->noise + ((uint16_t)c->slide >> 8)) & 31;
    c->tone += (int8_t)q[1];
    int period = divisor(false, (int8_t)(c->note + c->semitones)) + c->tone + c->slide / 16;
    channel(p, k, period, level, q[2] & 9);

    c->slide += c->step;
    if (c->remaining && !--c->remaining) c->step = c->slide = 0;
    if (++c->sample_at == s->end && !c->release) c->sample_at = s->loop;
    if (c->sample_at >= s->length) c->playing = false;
    return true;
}

// A null destination runs the same conversion as a sizing pass.
static bool command(log_t *out, unsigned op, unsigned value)
{
    unsigned n = op == 0x61 || op == 0xa0 ? 3 : 1;
    if (n > out->limit - out->used)
    {
        out->error = "File too large";
        return false;
    }
    if (out->data)
    {
        uint8_t *p = out->data + out->used;
        *p = op;
        if (n == 3)
        {
            p[1] = value;
            p[2] = value >> 8;
        }
    }
    out->used += n;
    return true;
}

static bool waits(log_t *out)
{
    while (out->pending)
    {
        // A single 16-bit VGM wait holds up to 74 complete AY ticks.
        unsigned n = out->pending > 74 ? 74 : out->pending;
        if (n < 3) n = 1;
        if (!command(out, n == 1 ? 0x63 : 0x61, n * (44100 / HZ))) return false;
        out->pending -= n;
    }
    return true;
}

static bool tick(module_t *m, log_t *out)
{
    if (out->ticks == MAX_TICKS)
    {
        out->error = "File too large";
        return false;
    }
    if (!(out->ticks & 31) && !decoder_continue())
    {
        out->error = "Canceled";
        return false;
    }
    player_t *p = &m->player;
    p->reg[7] = 0;
    for (unsigned k = 0; k < 3; k++)
        if (!(m->stp ? stp_step(m, k) : asc_step(m, k))) return false;

    // Restore every persistent register at the loop point. Register 13
    // is a trigger, and must be sent on every event, even if unchanged.
    bool full = !out->ticks || out->ticks == out->intro;
    for (unsigned i = 0; i < 14; i++)
    {
        unsigned value = p->reg[i];
        if (i == 13)
        {
            if (value == NO_SHAPE) continue;
            p->reg[13] = NO_SHAPE;
        }
        else
        {
            if (!full && p->old[i] == value) continue;
            p->old[i] = value;
        }
        if (!waits(out) || !command(out, 0xa0, i | value << 8)) return false;
    }
    out->pending++;
    out->ticks++;
    return true;
}

static bool convert(module_t *m, log_t *out)
{
    player_t *p = &m->player;
    memset(p, 0, sizeof(*p));
    p->speed = m->file[0];
    p->reg[13] = NO_SHAPE;
    for (unsigned k = 0; k < 3; k++) p->ch[k].level = 15;
    out->used = HEADER;
    unsigned stop = m->stp ? 0 : 255;
    for (unsigned pos = 0; pos < m->count; pos++)
    {
        if (pos == m->loop)
        {
            if (!waits(out)) return false;
            out->loop = out->used;
            out->intro = out->ticks;
        }
        unsigned index = m->stp ? m->order[2 * pos] : 6 * m->order[pos];
        if (m->stp) p->transpose = (int8_t)m->order[2 * pos + 1];
        for (unsigned k = 0; k < 3; k++)
        {
            unsigned at = le16(m->file + m->table + index + 2 * k);
            if (!m->stp) at += m->table;
            if (at < m->first || at >= (unsigned)(m->tracks_end - m->file)) return false;
            voice_t *c = p->ch + k;
            c->read = m->file + at;
            c->end = m->tracks_end;
            // ASC keeps the row spacing, including outstanding waits in
            // B/C when A ends the pattern. STP begins each stream afresh.
            if (m->stp) c->skip = c->wait = 0;
            c->noise_base = 0;
            // Reject a truncated command before it can consume the next
            // channel. Identical stream pointers are legal.
            for (voice_t *other = p->ch; other < c; other++)
            {
                if (c->read < other->read && other->read < c->end) c->end = other->read;
                if (other->read < c->read && c->read < other->end) other->end = c->read;
            }
        }

        // Only channel A delimits a pattern. A stream that has already
        // ended does not cut off the other channels or retrigger its note.
        for (unsigned row = 0; ; row++)
        {
            voice_t *a = p->ch;
            if (!a->wait && a->read < a->end && *a->read == stop)
            {
                if (!row) return false;
                break;
            }
            if (row == MAX_ROWS) return false;
            for (unsigned k = 0; k < 3; k++)
            {
                voice_t *c = p->ch + k;
                if (c->wait) { c->wait--; continue; }
                if (c->read == c->end) return false;
                if (*c->read == stop) continue;
                if (!(m->stp ? stp_row(m, c) : asc_row(m, c))) return false;
                c->wait = c->skip;
            }
            for (unsigned i = 0; i < p->speed; i++)
                if (!tick(m, out)) return false;
        }
    }
    return waits(out) && command(out, 0x66, 0);
}

static void put32(uint8_t *dst, uint32_t value)
{
    for (unsigned i = 0; i < 4; i++) dst[i] = value >> (8 * i);
}

static void metadata(track_info_t *info, const module_t *m)
{
    memcpy(info->codec, m->stp ? "STP" : "ASC", 4);
    if (!m->tag) return;
    if (m->stp) format_tag(info, "TITLE", TEXT_LEGACY, m->tag, 25);
    else if (!memcmp(m->tag + 20, " BY ", 4))
    {
        format_tag(info, "TITLE", TEXT_LEGACY, m->tag, 20);
        format_tag(info, "ARTIST", TEXT_LEGACY, m->tag + 24, 20);
    }
    else format_tag(info, "TITLE", TEXT_LEGACY, m->tag, 44);
}

bool asc_load(decoder_t *d, track_info_t *info, uint8_t **file, uint32_t *size, uint32_t cap)
{
    const char *ext = d->path ? strrchr(d->path, '.') : NULL;
    const char *error = "Invalid AY module";
    module_t *m = NULL;
    log_t out = {0};
    if (!ext || !*file || !*size || *size > 65536 || !**file || cap < HEADER + PADDING + 1) goto fail;
    bool stp = !strcasecmp(ext, ".stp");
    if (!stp && strcasecmp(ext, ".asc")) goto fail;
    m = calloc(1, sizeof(*m));
    if (!m) goto memory;
    m->file = *file;
    m->stp = stp;
    if (!(stp ? stp_header(m, *size) : asc_header(m, *size))) goto fail;

    out.limit = cap - PADDING;
    if (!convert(m, &out)) goto fail;
    uint32_t bytes = out.used;
    out = (log_t){.limit = bytes, .data = malloc(bytes + PADDING)};
    if (!out.data) goto memory;
    if (!convert(m, &out) || out.used != bytes) goto fail;

    uint8_t *v = out.data;
    memset(v, 0, HEADER);
    memset(v + bytes, 0, PADDING);
    memcpy(v, "Vgm ", 4);
    put32(v + 4, bytes - 4);
    put32(v + 8, 0x151);
    put32(v + 0x18, out.ticks * (44100 / HZ));
    put32(v + 0x1c, out.loop - 0x1c);
    put32(v + 0x20, (out.ticks - out.intro) * (44100 / HZ));
    put32(v + 0x24, HZ);
    put32(v + 0x34, HEADER - 0x34);
    put32(v + 0x74, CLOCK);
    metadata(info, m);
    free(m);
    free(*file);
    *file = v;
    *size = bytes;
    return true;

memory:
    error = "Out of memory";
fail:
    free(out.data);
    free(m);
    snprintf(d->error, sizeof(d->error), "%s", out.error ? out.error : error);
    return false;
}
