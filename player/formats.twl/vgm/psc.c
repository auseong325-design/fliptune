// Compiled Pro Sound Creator, SQ-Tracker and Fast Tracker modules.
// Format notes, numeric conventions and references are in psc.md.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "psc.h"
#include "tags.h"

enum { PSC, SQT, FTC };
enum { HEADER = 128, HZ = 50, SAMPLES = 44100 / HZ, MAX_TICKS = 3600 * HZ, MAX_COMMANDS = 64 };

// All addresses are file offsets. Zero denotes a missing instrument.
// The cursor limit is exclusive, including for the last item in a 64 KiB file.
typedef struct {
    unsigned at, limit;
} stream_t;

typedef struct {
    uint16_t at, count;
    uint8_t loop, repeat;
} part_t;

typedef struct {
    stream_t row;
    uint16_t si, oi, pitch, slide, step;
    uint8_t note, sample, ornament, level, wait, noise;
    bool active, env;
    int8_t glide;
    union {
        struct {
            uint8_t next_sample, next_ornament, base_level, interval, counter;
            int8_t change;
            uint16_t back[2], tone;
            bool release[2], ornament_on, sliding;
        } psc;
        struct {
            stream_t replay;
            int8_t transpose;
            uint8_t sample_end, ornament_end;
            bool repeat, commands, ornament_on;
        } sqt;
        struct {
            uint16_t period, envelope_sum, tone_sum, addition;
            uint8_t note_sum, noise_sum, sample_noise;
            bool selected, ornament_set;
            int8_t level_slide;
        } ftc;
    };
} voice_t;

typedef struct {
    voice_t v[3];
    uint8_t reg[14], speed, shape, noise, last_sample, retrigger;
    int transpose;
} player_t;

typedef struct {
    const uint8_t *file;
    unsigned size, type, minor, order, after_order, positions, loop, speed;
    unsigned table, base, first_track;
    part_t samples[32], ornaments[33];
    uint16_t period[96];
    player_t player;
} module_t;

typedef struct {
    uint8_t *bytes;
    uint8_t last[13];
    unsigned limit, used, ticks, pending, loop, intro;
    const char *error;
} output_t;

static int bound(int x, int max)
{
    return x < 0 ? 0 : x > max ? max : x;
}

// The compiled tunings round individual notes differently. Each mask
// adds one to the divisors that a simple octave shift would round down.
static void tune(module_t *m)
{
    static const uint16_t octave[][12] = {
        {3804,3591,3390,3200,3020,2850,2690,2540,2396,2262,2136,2016},
        {3421,3228,3047,2876,2715,2562,2419,2283,2155,2034,1920,1812},
        {3832,3600,3424,3200,3032,2856,2696,2544,2400,2272,2136,2016},
        {3344,3160,2976,2816,2656,2504,2368,2232,2112,1984,1872,1776},
    };
    static const uint16_t round_up[][8] = {
        {0,0x002,0x242,0x307,0x195,0x785,0xfa5,0x001},
        {0,0x014,0x1f4,0x00f,0x19b,0xa5b,0x3cc,0x3c5},
    };
    unsigned table = m->type;
    if (table == FTC && m->minor >= 7 && m->file[50] == 2) table++;
    unsigned n = m->type == PSC ? 86 : 96;
    for (unsigned i = 0; i < n; i++)
    {
        unsigned k = i % 12, oct = i / 12;
        unsigned extra = table < FTC ? (round_up[table][oct] >> k) & 1 : 0;
        m->period[i] = (octave[table][k] >> oct) + extra;
    }
    if (m->type == SQT) m->period[16]++;
    if (m->type == FTC && m->minor < 7) m->period[23] += 13, m->period[46]--;
}

static const uint8_t *read_bytes(const module_t *m, stream_t *s, unsigned bytes)
{
    if (s->at > s->limit || bytes > s->limit - s->at) return NULL;
    const uint8_t *p = m->file + s->at;
    s->at += bytes;
    return p;
}

// Skip a missing entry while inspecting a table. Reject it if later used.
// A pattern may share a channel with another pattern, including a suffix.
static unsigned before(unsigned start, unsigned end, unsigned next)
{
    return next > start && next < end ? next : end;
}

static unsigned part_bytes(unsigned type, bool sample, unsigned count)
{
    if (type == SQT) return sample ? 98 : 34;
    if (type == FTC) return 3 + count * (sample ? 5 : 2);
    return count * (sample ? 6 : 2);
}

static unsigned next_section(const module_t *m, unsigned at, bool track)
{
    unsigned end = before(at, m->size, m->order);
    end = before(at, end, m->first_track);
    for (unsigned i = 0; i < 65; i++)
    {
        const part_t *part = i < 32 ? m->samples + i : m->ornaments + (i - 32);
        if (!part->at) continue;
        if (part->at > at) end = before(at, end, part->at);
        else if (track && at - part->at < part_bytes(m->type, i < 32, part->count)) return at;
    }
    return end;
}

// A part must fit in its own area, even when more bytes follow in the file.
// PSC has no explicit length. Bound its cursors by whole steps instead.
static bool bound_parts(module_t *m)
{
    for (unsigned i = 0; i < 65; i++)
    {
        part_t *part = i < 32 ? m->samples + i : m->ornaments + (i - 32);
        if (!part->at) continue;
        unsigned available = next_section(m, part->at, false) - part->at;
        if (m->type == PSC)
        {
            if (part->at >= m->first_track) return false;
            part->count = available / (i < 32 ? 6 : 2);
        }
        else if (part_bytes(m->type, i < 32, part->count) > available) return false;
        if (i < 32)
            for (unsigned k = 0; k < 33; k++)
                if (part->at == m->ornaments[k].at) return false;
    }
    return true;
}

static bool psc_header(module_t *m)
{
    const uint8_t *f = m->file;
    if (m->size < 80 || memcmp(f, "PSC V1.0", 8) || f[8] < '0' || f[8] > '7') return false;
    m->minor = f[8] - '0';
    m->order = le16(f + 71);
    m->speed = f[73];
    unsigned orn = le16(f + 74);
    if (!m->speed || orn < 78 || orn > 140 || (orn & 1) || orn + 2 > m->order) return false;
    // The final record is only four bytes. Its address, not the editor's
    // position number, selects the loop.
    unsigned pos = m->order;
    m->first_track = m->size;
    while (pos + 4 <= m->size && f[pos + 1] != 255)
    {
        if (!f[pos + 1] || pos + 8 > m->size) return false;
        for (unsigned k = 2; k < 8; k += 2)
        {
            unsigned a = le16(f + pos + k);
            if (a < orn + 2 || a >= m->size) return false;
            if (a < m->first_track) m->first_track = a;
        }
        pos += 8;
    }
    if (pos + 4 > m->size) return false;
    unsigned loop = le16(f + pos + 2);
    if (loop < m->order || loop >= pos || (loop - m->order) % 8) return false;
    m->positions = (pos - m->order) / 8;
    m->after_order = pos + 4;
    m->loop = (loop - m->order) / 8;

    // A sample's optional editor ID precedes the pointer target. The
    // earliest sample bounds the variable-length ornament directory.
    unsigned first = m->order;
    for (unsigned i = 0; i < (orn - 76) / 2; i++)
    {
        unsigned a = le16(f + 76 + 2 * i) + (m->minor < 4 ? 0 : 76);
        if (a < orn + 2 || a + 6 > m->order) continue;
        m->samples[i].at = a;
        if (a < first) first = a;
    }
    if (first == m->order || first - orn > 65) return false;
    for (unsigned i = 0; i < (first - orn) / 2; i++)
    {
        unsigned a = le16(f + orn + 2 * i) + (m->minor < 4 ? 0 : orn);
        if (a >= first && a + 2 <= m->order) m->ornaments[i].at = a;
    }
    return true;
}

static bool sqt_header(module_t *m)
{
    const uint8_t *f = m->file;
    if (m->size < 12 || le16(f + 2) < 10) return false;
    // Tables are indexed from one. Index zero in each table belongs
    // to the preceding table (the loop word for the sample directory).
    m->base = le16(f + 2) - 10;
    unsigned orn = le16(f + 4) - m->base;
    m->table = le16(f + 6) - m->base;
    m->order = le16(f + 8) - m->base;
    unsigned loop = le16(f + 10) - m->base;
    if (orn < 12 || orn > 72 || m->table < orn || m->table > orn + 62 ||
        m->order < m->table + 4 || m->order > m->table + 256 ||
        ((orn | m->table | m->order) & 1) || m->order >= m->size) return false;
    unsigned pos = m->order;
    while (pos < m->size && f[pos])
    {
        if (pos + 7 > m->size || !f[pos + 6]) return false;
        pos += 7;
    }
    if (pos == m->size || loop < m->order || loop >= pos || (loop - m->order) % 7) return false;
    m->positions = (pos - m->order) / 7;
    m->loop = (loop - m->order) / 7;
    m->after_order = pos + 1;
    m->first_track = m->size;
    for (unsigned i = m->table + 2; i < m->order; i += 2)
    {
        unsigned a = le16(f + i) - m->base;
        if (a >= m->after_order && a < m->first_track) m->first_track = a;
    }
    for (unsigned i = 12; i <= m->table; i += 2)
    {
        bool sample = i <= orn;
        unsigned a = le16(f + i) - m->base;
        unsigned bytes = sample ? 98 : 34;
        if (a < m->after_order || a >= m->size || bytes > m->size - a) continue;
        unsigned start = f[a], length = f[a + 1];
        if (start > 32 || (start < 32 && (!length || start + length > 32))) continue;
        part_t *part = sample ? m->samples + (i - 10) / 2 : m->ornaments + (i - orn) / 2;
        *part = (part_t){a, 32, start, length};
    }
    return true;
}

static bool ftc_header(module_t *m)
{
    const uint8_t *f = m->file;
    if (m->size < 215 || memcmp(f, "Module: ", 8) || memcmp(f + 51, "Fast Tracker v1.", 16) ||
        f[67] < '0' || f[67] > '9' || f[68] < '0' || f[68] > '9') return false;
    m->minor = 10 * (f[67] - '0') + f[68] - '0';
    m->speed = f[69];
    m->loop = f[70];
    m->table = le16(f + 75);
    m->order = 212;
    if (!m->speed || m->table >= m->size) return false;
    unsigned at = m->order, high = 0;
    while (at < m->table && f[at] != 255)
    {
        if (f[at] >= 128 || ++m->positions > 255) return false;
        if (f[at] > high) high = f[at];
        at += 2;
    }
    if (at >= m->table || m->loop >= m->positions) return false;
    unsigned after = m->table + 6 * (high + 1);
    if (after + 2 > m->size || le16(f + after) != 65535) return false;
    m->first_track = after + 2;
    // Some files contain addresses already relocated by the original
    // player. The pattern table itself is still a file-relative offset.
    if (f[83] >= 64)
    {
        unsigned low = 65535;
        for (unsigned pos = m->order; pos < at; pos += 2)
            for (unsigned k = 0; k < 6; k += 2)
            {
                unsigned a = le16(f + m->table + 6 * f[pos] + k);
                if (a < low) low = a;
            }
        if (low < m->first_track) return false;
        m->base = low - m->first_track;
    }
    for (unsigned i = 0; i < 65; i++)
    {
        unsigned a = le16(f + 82 + 2 * i) - m->base;
        if (a < m->first_track || a >= m->size || m->size - a < 3) continue;
        unsigned count = f[a + 2] + 1u, stride = i < 32 ? 5 : 2;
        if (f[a + 1] >= count || a + 3 + count * stride > m->size) continue;
        part_t *part = i < 32 ? m->samples + i : m->ornaments + (i - 32);
        *part = (part_t){a, count, f[a + 1], 0};
    }
    return true;
}

// Keep the unmasked period for the next glide. Only the low twelve bits
// reach the AY. Register 13 is an event, even for a repeated shape.
static void tone(player_t *p, unsigned ch, int period, unsigned level, unsigned mask)
{
    p->v[ch].pitch = period;
    p->reg[ch * 2] = period;
    p->reg[ch * 2 + 1] = ((unsigned)period >> 8) & 15;
    p->reg[7] |= mask << ch;
    p->reg[8 + ch] = level;
}

static void envelope(player_t *p, unsigned value)
{
    p->reg[11] = value;
    p->reg[12] = value >> 8;
}

static void glide(voice_t *c, int distance, unsigned speed)
{
    c->slide = distance;
    c->glide = distance < 0 ? -1 : 1;
    c->step = distance < 0 ? (int)speed : -(int)speed;
}

static int advance_slide(voice_t *c, bool overshoot)
{
    c->slide += c->step;
    int value = (int16_t)c->slide;
    if (c->glide && (c->glide < 0 ? value >= 0 : value < 0))
    {
        c->glide = 0;
        c->step = 0;
        if (overshoot)
        {
            // Newer PSC stops applying the offset, but the next slide
            // without a new note starts at the last value past zero.
            c->psc.sliding = false;
        }
        else
        {
            c->slide = 0;
            return 0;
        }
    }
    return value;
}

// Pro Sound Creator uses a byte offset into 86 two-byte periods.
static unsigned psc_period(const module_t *m, unsigned note)
{
    note &= 127;
    return note < 86 ? m->period[note] : 0;
}

// Sample and ornament changes are latched until the next note. Fields
// in the row can arrive before or after that note.
static bool psc_row(module_t *m, unsigned ch)
{
    player_t *p = &m->player;
    voice_t *c = p->v + ch;
    int note = -1, level = -1, portamento = -1, change = -1, step = 0;
    bool off = false, no_ornament = false, sliding = false;
    for (unsigned i = 0; ; i++)
    {
        const uint8_t *b = read_bytes(m, &c->row, 1);
        if (!b || i >= MAX_COMMANDS) return false;
        unsigned op = *b;
        if (op >= 0xc0)
        {
            c->wait = op - 0xc0;
            break;
        }
        if (op < 0x57) note = op;
        else if (op <= 0x66) level = op - 0x57;
        else if (op < 0x7c)
        {
            b = read_bytes(m, &c->row, ch == 1 && op == 0x7a ? 3 : 1);
            if (!b) return false;
            switch (op)
            {
            case 0x67: case 0x68: return false; // decompiler-only pointers
            case 0x6b: case 0x6c:
                sliding = true;
                step = op == 0x6b ? *b : -(int)*b;
                break;
            case 0x6d: portamento = *b; break;
            case 0x6e:
                if (!*b) return false;
                p->speed = *b;
                break;
            case 0x6f: no_ornament = true; break;
            case 0x70: change = *b; break;
            case 0x71: c->psc.release[1] = true; break;
            case 0x7a:
                if (ch == 1)
                {
                    p->reg[13] = p->shape = *b & 15;
                    envelope(p, le16(b + 1));
                }
                break;
            case 0x7b: if (ch == 1) p->noise = *b; break;
            }
        }
        else if (op == 0x7c)
        {
            off = true;
            level = change = portamento = note = -1;
            no_ornament = sliding = false;
        }
        else if (op == 0x7d) c->psc.release[0] = true;
        else if (op < 0x80) return false;
        else if (op < 0xa0)
        {
            if (!m->samples[op & 31].count) return false;
            c->psc.next_sample = op & 31;
        }
        else
        {
            if (!m->ornaments[op & 31].count) return false;
            c->psc.next_ornament = op & 31;
        }
    }
    if (note >= 0)
    {
        c->note = note;
        c->sample = c->psc.next_sample;
        c->ornament = c->psc.next_ornament;
        c->active = c->psc.ornament_on = true;
        c->psc.sliding = false;
        c->si = c->oi = c->psc.tone = c->noise = 0;
        c->psc.release[0] = c->psc.release[1] = false;
        c->psc.back[0] = c->psc.back[1] = 0;
        c->step = c->slide = c->glide = 0;
        c->psc.counter = m->minor < 4 ? 0x37 : 0;
    }
    if (level >= 0)
    {
        c->env = !level;
        c->psc.base_level = level ? level : 15;
    }
    if (note >= 0 || level >= 0)
    {
        c->level = c->psc.base_level;
        if (c->env && m->minor < 4) p->reg[13] = p->shape;
    }
    if (sliding || portamento >= 0) c->psc.sliding = true;
    if (sliding) c->step = step, c->glide = 0;
    if (portamento >= 0)
        glide(c, (int16_t)(c->pitch - psc_period(m, c->note)), portamento);
    if (change >= 0)
    {
        bool down = change & 64;
        c->psc.change = down ? -1 : 1;
        c->psc.counter = c->psc.interval = down ? 128 - (change & 127) : change;
    }
    if (off) c->active = false;
    if (no_ornament) c->psc.ornament_on = false;
    return true;
}

// Flags 7, 6 and 5 are active low. A release escapes just one loop,
// so another loop can follow it in the same instrument.
static void psc_advance(voice_t *c, unsigned which, unsigned flags)
{
    uint16_t *at = which ? &c->oi : &c->si;
    if (!(flags & 128)) c->psc.back[which] = *at;
    if (!(flags & 64))
    {
        if (!c->psc.release[which])
        {
            *at = c->psc.back[which];
            return;
        }
        c->psc.release[which] = false;
    }
    (*at)++;
    if (!(flags & 32))
    {
        if (which) c->psc.ornament_on = false;
        else c->active = false;
    }
}

static bool psc_tick(module_t *m, unsigned ch)
{
    player_t *p = &m->player;
    voice_t *c = p->v + ch;
    if (!c->active) return true;
    if (c->psc.ornament_on)
    {
        const part_t *orn = m->ornaments + c->ornament;
        if (c->oi >= orn->count) return false;
        const uint8_t *o = m->file + orn->at + 2 * c->oi;
        c->noise += o[0] & 31;
        // The addition wraps in a byte before the signed range test.
        // Large intervals can leave bit 7 set for the following step.
        c->note += o[1];
        if (c->note & 128) c->note += 86;
        if (c->note >= 86) c->note -= 86;
        psc_advance(c, 1, o[0]);
    }
    const part_t *sample = m->samples + c->sample;
    if (c->si >= sample->count) return false;
    const uint8_t *s = m->file + sample->at + 6 * c->si;
    unsigned flags = s[4];
    c->psc.tone += le16(s);
    int period = psc_period(m, c->note) + c->psc.tone;
    if (c->psc.sliding) period += advance_slide(c, m->minor >= 4);
    int change = !!(flags & 2) - !!(flags & 4);
    // A negative result of the byte decrement leaves the counter idle.
    if (c->psc.counter && c->psc.counter <= 128 && !--c->psc.counter)
    {
        change += c->psc.change;
        c->psc.counter = c->psc.interval;
    }
    c->level = bound(c->level + change, 15);
    unsigned level = ((s[3] & 15) * (c->level + 1)) >> 4;
    if (c->env && !(flags & 16)) level |= 16;
    if ((level & 16) && (flags & 8)) envelope(p, le16(p->reg + 11) + (int8_t)s[2]);
    else
    {
        c->noise += s[2];
        if (!(flags & 8)) p->reg[6] = c->noise & 31;
    }
    tone(p, ch, period, level, flags & 9);
    psc_advance(c, 0, flags);
    return true;
}

// SQ-Tracker. The channel order (C, B, A) matters for effects on all
// channels. The pattern number's top bit gates both level and speed.
static bool sqt_command(player_t *p, voice_t *c, unsigned cmd, unsigned value)
{
    if (cmd > 16) return false;
    if (!cmd || cmd >= 9)
    {
        p->reg[13] = (cmd - 1) & 15;
        envelope(p, value);
        c->env = true;
    }
    else if (cmd >= 7)
    {
        c->slide = 0;
        c->step = cmd == 7 ? -(int)(value ? value : 256) : (int)value;
    }
    else if (c->sqt.commands)
    {
        if (cmd <= 2) c->level = (value + (cmd == 2 ? c->level : 0)) & 15;
        else if (cmd <= 4)
        {
            for (unsigned k = 0; k < 3; k++)
                p->v[k].level = cmd == 3 ? value : (p->v[k].level + value) & 15;
        }
        else p->speed = ((value + (cmd == 6 ? p->speed : 0) + 31) & 31) + 1;
    }
    return true;
}

// Replays reuse the parameters of the last note, leaving the pattern
// cursor and the (possibly moved) note alone. They never recurse.
static bool sqt_note(module_t *m, unsigned ch, stream_t *line)
{
    player_t *p = &m->player;
    voice_t *c = p->v + ch;
    const uint8_t *b = read_bytes(m, line, 1);
    if (!b) return false;
    unsigned sample, ornament = 0, cmd = 0;
    if (*b >= 0xc0)
    {
        sample = *b & 31;
        if (!sample) return false;
    }
    else
    {
        b = read_bytes(m, line, 1);
        if (!b) return false;
        if (*b < 128)
        {
            cmd = *b;
            b = read_bytes(m, line, 1);
            return b && sqt_command(p, c, cmd, *b);
        }
        sample = (*b >> 1) & 31;
        if (*b & 64)
        {
            ornament = (*b & 1) << 4;
            b = read_bytes(m, line, 1);
            if (!b) return false;
            ornament |= *b >> 4;
            cmd = *b & 15;
        }
    }
    if (sample)
    {
        if (!m->samples[sample].count) return false;
        p->last_sample = ch;
        c->sample = sample;
        c->si = c->step = c->slide = 0;
        c->sqt.sample_end = 32;
        c->active = true;
        c->env = c->sqt.ornament_on = false;
    }
    if (ornament)
    {
        // The compiler's player assigns the cursor to the voice most
        // recently given a sample. The enabling bit stays on this voice.
        if (!m->ornaments[ornament].count || p->last_sample >= 3) return false;
        voice_t *owner = p->v + p->last_sample;
        owner->ornament = ornament;
        owner->oi = 0;
        owner->sqt.ornament_end = 32;
        c->sqt.ornament_on = true;
    }
    if (!cmd) return true;
    b = read_bytes(m, line, 1);
    return b && sqt_command(p, c, cmd, *b);
}

static bool sqt_row(module_t *m, unsigned ch)
{
    player_t *p = &m->player;
    voice_t *c = p->v + ch;
    if (c->wait)
    {
        c->wait--;
        if (!c->sqt.repeat) return true;
    }
    else
    {
        if (c->row.at >= c->row.limit) return false;
        unsigned op = m->file[c->row.at];
        if (op < 0x60 || op >= 0xc0)
        {
            c->sqt.replay = c->row;
            if (op < 0x60) c->note = op;
            return sqt_note(m, ch, &c->row);
        }
        c->row.at++;
        if (op < 0x80)
        {
            if (op >= 0x6f) c->active = false;
            if (op == 0x6f) return true;
            const uint8_t *b = read_bytes(m, &c->row, 1);
            return b && sqt_command(p, c, op - (op < 0x6f ? 0x60 : 0x6f), *b);
        }
        if (op < 0xa0) c->note += (op & 16) ? -(int)(op & 15) : (int)(op & 15);
        else
        {
            c->wait = op & 15;
            c->sqt.repeat = op & 16;
            if (!c->sqt.repeat) return true;
        }
    }
    stream_t line = c->sqt.replay;
    return sqt_note(m, ch, &line);
}

static bool sqt_tick(module_t *m, unsigned ch)
{
    player_t *p = &m->player;
    voice_t *c = p->v + ch;
    if (!c->active)
    {
        p->reg[7] |= 9 << ch;
        return true;
    }
    const part_t *sample = m->samples + c->sample;
    if (c->si >= sample->count) return false;
    const uint8_t *s = m->file + sample->at + 2 + 3 * c->si;
    unsigned level = s[0] & 15;
    if (!level && c->env) level = 16;
    else level = bound((int)level - c->level, 15);
    if (s[1] & 32) p->reg[6] = ((s[0] >> 3) & 30) | (s[1] >> 7);
    unsigned mask = (s[1] & 64 ? 0 : 1) | (s[1] & 32 ? 0 : 8);
    int delta = ((s[1] & 15) << 8) + s[2];
    if (!(s[1] & 16)) delta = -delta;
    bool restart = ++c->si == c->sqt.sample_end;
    if (restart)
    {
        if (sample->loop == 32) c->active = c->sqt.ornament_on = false;
        else
        {
            c->si = sample->loop;
            c->sqt.sample_end = sample->loop + sample->repeat;
        }
    }
    int note = c->note + c->sqt.transpose;
    if (c->sqt.ornament_on)
    {
        const part_t *o = m->ornaments + c->ornament;
        if (c->oi >= o->count) return false;
        note += (int8_t)m->file[o->at + 2 + c->oi];
        if (++c->oi == c->sqt.ornament_end)
        {
            // 32 means follow the sample. An unsynchronised pair would
            // have read past the ornament on the original machine.
            if (o->loop == 32 && !restart) return false;
            const part_t *cycle = o->loop == 32 ? sample : o;
            c->oi = cycle->loop;
            c->sqt.ornament_end = cycle->loop + cycle->repeat;
        }
    }
    tone(p, ch, m->period[bound((uint8_t)note, 95)] + delta + c->slide, level, mask);
    c->slide += c->step;
    return true;
}

static unsigned ftc_level(unsigned level, unsigned value)
{
    return ((level * 17 + (level > 7)) * value + 128) >> 8;
}

// The original octave lookup uses an eight-bit byte offset. A large
// ornament can land on twelve zero words or the start of the volume
// table. Compute those words explicitly, without indexing past period[].
static int ftc_period(const module_t *m, int note)
{
    unsigned index = note & 127;
    if (index < 96) return m->period[index];
    if (index < 108) return 0;
    unsigned v = (index - 108) * 2;
    return ftc_level(v >> 4, v & 15) | (ftc_level(v >> 4, (v & 15) + 1) << 8);
}

static bool ftc_row(module_t *m, unsigned ch)
{
    player_t *p = &m->player;
    voice_t *c = p->v + ch;
    int effect = 0;
    unsigned arg = 0;
    for (unsigned n = 0; n < MAX_COMMANDS; n++)
    {
        const uint8_t *b = read_bytes(m, &c->row, 1);
        if (!b) return false;
        unsigned op = *b;
        if (op < 0x20)
        {
            if (!m->samples[op].count) return false;
            c->sample = op;
            c->ftc.selected = true;
        }
        else if (op < 0x30) c->level = op & 15;
        else if (op == 0x30 || (op >= 0x60 && op < 0xcc))
        {
            unsigned old = c->note;
            c->active = op != 0x30;
            if (c->active)
            {
                if (!c->ftc.selected) return false;
                c->note = (int)op - 0x60 + p->transpose;
            }
            c->si = c->oi = c->ftc.level_slide = 0;
            c->ftc.tone_sum = c->ftc.envelope_sum = 0;
            c->ftc.note_sum = c->ftc.noise_sum = c->ftc.sample_noise = 0;
            c->glide = c->slide = 0;
            c->step = effect == 0xed ? arg : 0;
            if (effect == 0xee) glide(c, ftc_period(m, old) - ftc_period(m, c->note), arg);
            return true;
        }
        else if (op < 0x3f)
        {
            b = read_bytes(m, &c->row, 2);
            if (!b) return false;
            p->reg[13] = p->shape = op - 0x30;
            c->ftc.period = le16(b);
            c->env = true;
        }
        else if (op == 0x3f) c->env = false;
        else if (op < 0x60)
        {
            c->wait = op - 0x40;
            return true;
        }
        else if (op < 0xed)
        {
            c->ornament = op - 0xcc;
            if (!m->ornaments[c->ornament].count) return false;
            c->ftc.ornament_set = true;
            c->oi = c->ftc.note_sum = c->ftc.noise_sum = 0;
        }
        else
        {
            b = read_bytes(m, &c->row, op == 0xed ? 2 : 1);
            if (!b) return false;
            if (op == 0xed || op == 0xee)
            {
                effect = op;
                arg = op == 0xed ? le16(b) : *b;
                if (op == 0xed) c->step = arg;
            }
            else if (op == 0xef)
            {
                if (*b == 0xfe)
                {
                    p->reg[13] = p->shape;
                    p->retrigger = ch + 1;
                }
                else c->noise = *b;
            }
            else
            {
                if (!*b) return false;
                p->speed = *b;
            }
        }
    }
    return false;
}

static bool ftc_tick(module_t *m, unsigned ch)
{
    player_t *p = &m->player;
    voice_t *c = p->v + ch;
    const part_t *orn = m->ornaments + c->ornament;
    unsigned noise = 0, note = 0;
    if (orn->count)
    {
        // The default ornament is one tick from ornament zero's header.
        unsigned at = orn->at;
        if (c->ftc.ornament_set)
        {
            if (c->oi >= orn->count) c->oi = orn->loop;
            at += 3 + 2 * c->oi++;
        }
        const uint8_t *o = m->file + at;
        note = (uint8_t)(o[1] + c->ftc.note_sum);
        noise = o[0] + c->ftc.noise_sum;
        if (o[0] & 64) c->ftc.note_sum = note;
        if (o[0] & 128) c->ftc.noise_sum = noise;
    }
    unsigned mask = 9, level = 0;
    if (c->active)
    {
        const part_t *sample = m->samples + c->sample;
        if (c->si >= sample->count) c->si = sample->loop;
        const uint8_t *s = m->file + sample->at + 3 + 5 * c->si++;
        unsigned delta = s[0] + c->ftc.sample_noise;
        if (s[0] & 128) c->ftc.sample_noise = delta;
        if (!(s[0] & 64)) p->reg[6] = (c->noise + noise + delta) & 31;
        mask = (s[0] & 64 ? 8 : 0) | (s[2] & 64 ? 1 : 0);
        c->ftc.addition = le16(s + 1) + c->ftc.tone_sum;
        if (s[2] & 128) c->ftc.tone_sum = c->ftc.addition;
        unsigned flags = s[3];
        if (flags & 32)
        {
            int offset = c->ftc.level_slide + (flags & 16 ? -1 : 1);
            c->ftc.level_slide = bound(offset + 15, 30) - 15;
        }
        unsigned v = bound((int)(flags & 15) + c->ftc.level_slide, 15);
        level = ftc_level(c->level, v);
        int add = (int8_t)s[4] + c->ftc.envelope_sum;
        if (flags & 128) c->ftc.envelope_sum = add;
        if (c->env && (flags & 64))
        {
            level |= 16;
            envelope(p, c->ftc.period - add);
        }
    }
    int period = ftc_period(m, c->note + note) + c->ftc.addition + advance_slide(c, false);
    tone(p, ch, period, level, mask);
    return true;
}

// Each pass uses the same bounded writer. Identical ticks can share
// a wait, but never across a loop boundary or a shape retrigger.
static bool put(output_t *out, unsigned n, uint8_t op, uint8_t a, uint8_t b)
{
    if (n > out->limit - out->used)
    {
        out->error = "File too large";
        return false;
    }
    if (out->bytes)
    {
        uint8_t *dst = out->bytes + out->used;
        dst[0] = op;
        if (n == 3) dst[1] = a, dst[2] = b;
    }
    out->used += n;
    return true;
}

static bool flush_wait(output_t *out)
{
    unsigned n = out->pending;
    out->pending = 0;
    if (n < 3)
    {
        for (unsigned i = 0; i < n; i++)
            if (!put(out, 1, 0x63, 0, 0)) return false;
        return true;
    }
    return put(out, 3, 0x61, n * SAMPLES, (n * SAMPLES) >> 8);
}

static bool emit(output_t *out, player_t *p)
{
    if (out->ticks >= MAX_TICKS)
    {
        out->error = "File too large";
        return false;
    }
    if (!(out->ticks & 63) && !decoder_continue())
    {
        out->error = "Canceled";
        return false;
    }
    bool snapshot = !out->ticks || out->ticks == out->intro;
    unsigned zero = p->retrigger ? 2 * (p->retrigger - 1) : 14;
    for (unsigned i = 0; i < 14; i++)
    {
        uint8_t value = p->reg[i];
        if (i == 13)
        {
            if (value == 255) continue;
        }
        else
        {
            if (i == zero || i == zero + 1) value = 0;
            if (!snapshot && out->last[i] == value) continue;
            out->last[i] = value;
        }
        if (!flush_wait(out) || !put(out, 3, 0xa0, i, value)) return false;
    }
    if (p->retrigger)
    {
        for (unsigned i = zero; i <= zero + 1; i++)
        {
            out->last[i] = p->reg[i];
            if (!put(out, 3, 0xa0, i, p->reg[i])) return false;
        }
        p->retrigger = 0;
    }
    p->reg[13] = 255;
    out->ticks++;
    return ++out->pending < 65535 / SAMPLES || flush_wait(out);
}

static bool position(module_t *m, unsigned index, unsigned *rows)
{
    const uint8_t *f = m->file;
    player_t *p = &m->player;
    unsigned at[3];
    if (m->type == SQT)
    {
        const uint8_t *pos = f + m->order + 7 * index;
        p->speed = pos[6];
        for (unsigned k = 0; k < 3; k++)
        {
            voice_t *c = p->v + (2 - k);
            unsigned number = pos[2 * k] & 127, flags = pos[2 * k + 1];
            unsigned entry = m->table + 2 * number;
            if (!number || entry >= m->order) return false;
            unsigned a = le16(f + entry) - m->base;
            if (a < m->after_order || a >= m->size || !f[a]) return false;
            if (!k) *rows = f[a];
            if (f[a] < *rows) return false;
            at[2 - k] = a + 1;
            c->sqt.commands = pos[2 * k] & 128;
            c->level = flags & 15;
            int shift = flags >> 4;
            c->sqt.transpose = shift > 8 ? 8 - shift : shift;
        }
    }
    else
    {
        unsigned desc;
        if (m->type == FTC)
        {
            const uint8_t *pos = f + m->order + 2 * index;
            p->transpose = (int8_t)pos[1];
            desc = m->table + pos[0] * 6;
            *rows = MAX_TICKS + 1; // Channel A's FF ends the pattern.
        }
        else
        {
            desc = m->order + 8 * index + 2;
            *rows = f[desc - 1];
        }
        for (unsigned k = 0; k < 3; k++)
        {
            at[k] = le16(f + desc + 2 * k) - m->base;
            if (at[k] < m->first_track || at[k] >= m->size) return false;
            if (m->type == PSC && at[k] >= m->order && at[k] < m->after_order) return false;
        }
    }
    for (unsigned k = 0; k < 3; k++)
    {
        unsigned end = next_section(m, at[k] - (m->type == SQT), true);
        for (unsigned i = 0; i < 3; i++)
            end = before(at[k], end, at[i] - (m->type == SQT));
        if (at[k] >= end) return false;
        p->v[k].row = (stream_t){at[k], end};
        if (m->type != FTC) p->v[k].wait = 0;
    }
    return true;
}

static bool convert(module_t *m, output_t *out)
{
    player_t *p = &m->player;
    memset(p, 0, sizeof(*p));
    out->used = HEADER;
    p->speed = m->speed;
    p->last_sample = 3;
    p->reg[13] = 255;
    if (m->type == PSC)
        for (unsigned k = 0; k < 3; k++) p->v[k].psc.change = -1;
    if (m->type == FTC)
        for (unsigned k = 0; k < 3; k++) p->v[k].level = 15;
    // PSC's initial three-count is decremented before every frame.
    // The first two silent frames are outside the loop.
    if (m->type == PSC && (!emit(out, p) || !emit(out, p))) return false;
    for (unsigned i = 0; i < m->positions; i++)
    {
        if (i == m->loop)
        {
            if (!flush_wait(out)) return false;
            out->intro = out->ticks;
            out->loop = out->used;
        }
        unsigned rows = 0;
        if (!position(m, i, &rows)) return false;
        for (unsigned row = 0; row < rows; row++)
        {
            voice_t *a = p->v;
            if (m->type == FTC && !a->wait && a->row.at < a->row.limit && m->file[a->row.at] == 255)
            {
                if (!row) return false;
                break;
            }
            for (unsigned k = 0; k < 3; k++)
            {
                voice_t *c = p->v + k;
                if (m->type == SQT)
                {
                    if (!sqt_row(m, 2 - k)) return false;
                }
                else if (c->wait) c->wait--;
                else if (m->type == PSC ? !psc_row(m, k) : !ftc_row(m, k)) return false;
            }
            if (m->type == PSC)
                for (unsigned k = 0; k < 3; k++) p->v[k].noise += p->noise;
            for (unsigned t = 0; t < p->speed; t++)
            {
                p->reg[7] = 0;
                for (unsigned k = 0; k < 3; k++)
                {
                    unsigned ch = m->type == SQT ? 2 - k : k;
                    p->reg[8 + ch] = 0;
                    bool ok = m->type == PSC ? psc_tick(m, ch) :
                              m->type == SQT ? sqt_tick(m, ch) : ftc_tick(m, ch);
                    if (!ok) return false;
                }
                if (!emit(out, p)) return false;
            }
        }
    }
    return flush_wait(out) && put(out, 1, 0x66, 0, 0);
}

static void put32(uint8_t *at, uint32_t value)
{
    for (unsigned i = 0; i < 4; i++) at[i] = value >> (i * 8);
}

bool psc_load(decoder_t *d, track_info_t *info, uint8_t **file, uint32_t *size, uint32_t cap)
{
    const char *ext = strrchr(d->path, '.');
    const char *error = "Invalid AY module";
    output_t out = {0};
    module_t *m = NULL;
    if (!ext || !*file || *size < 12 || *size > 65536) goto fail;
    if (cap < HEADER + 17) { error = "File too large"; goto fail; }
    m = calloc(1, sizeof(*m));
    if (!m) goto memory;
    m->file = *file;
    m->size = *size;
    if (!strcasecmp(ext, ".psc")) m->type = PSC;
    else if (!strcasecmp(ext, ".sqt")) m->type = SQT;
    else if (!strcasecmp(ext, ".ftc")) m->type = FTC;
    else goto fail;
    if (!memcmp(m->file + m->size - 4, "02TS", 4)) goto fail;
    if (m->type == PSC ? !psc_header(m) : m->type == SQT ? !sqt_header(m) : !ftc_header(m)) goto fail;
    if (!bound_parts(m)) goto fail;
    tune(m);

    // One exact allocation avoids a second nearly full VGM on a 4 MiB DS.
    out.limit = cap - 16;
    if (!convert(m, &out)) goto fail;
    unsigned bytes = out.used;
    out = (output_t){.limit = bytes, .bytes = malloc(bytes + 16)};
    if (!out.bytes) goto memory;
    if (!convert(m, &out) || out.used != bytes) goto fail;
    uint8_t *v = out.bytes;
    memset(v, 0, HEADER);
    memset(v + bytes, 0, 16);
    memcpy(v, "Vgm ", 4);
    put32(v + 4, bytes - 4);
    put32(v + 8, 0x151);
    put32(v + 0x18, out.ticks * SAMPLES);
    put32(v + 0x1c, out.loop - 0x1c);
    put32(v + 0x20, (out.ticks - out.intro) * SAMPLES);
    put32(v + 0x24, HZ);
    put32(v + 0x34, HEADER - 0x34);
    put32(v + 0x74, 1750000);
    if (m->type == PSC)
    {
        format_tag(info, "TITLE", TEXT_LEGACY, m->file + 25, 20);
        format_tag(info, "ARTIST", TEXT_LEGACY, m->file + 49, 20);
    }
    else if (m->type == FTC) format_tag(info, "TITLE", TEXT_LEGACY, m->file + 8, 42);
    static const char names[][4] = {"PSC", "SQT", "FTC"};
    memcpy(info->codec, names[m->type], 4);
    free(m);
    free(*file);
    *file = v;
    *size = bytes;
    return true;
memory:
    error = "Out of memory";
fail:
    free(out.bytes);
    free(m);
    snprintf(d->error, sizeof(d->error), "%s", out.error ? out.error : error);
    return false;
}
