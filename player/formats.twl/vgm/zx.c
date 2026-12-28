// ZX Spectrum AY trackers. See zx.md for format references and limits.
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "zx.h"
#include "tags.h"

enum { PT3, PT2, PT1, STC };
enum { HZ = 50, CLOCK = 1750000, VGM_HEADER = 128, FRAME_LIMIT = 60 * 60 * HZ,
       MAX_PATTERNS = 85, MIRROR_PATTERNS = 48, ROW_OPS = 64, EFFECTS = 16 };

typedef struct {
    const uint8_t *data;
    uint8_t length, loop;
} sequence_t;

typedef struct {
    const uint8_t *read;
    uint8_t skip, wait, note, sample, ornament, level;
    bool playing, envelope, repeating;
    // PT1 stages these changes until the next note or rest.
    uint8_t next_sample, next_ornament, next_level;
    bool next_envelope;
    uint8_t sample_at, ornament_at;
    int8_t volume_slide;
    int16_t envelope_add;
    uint8_t noise_add, noise_base;
    uint16_t tone_add;
    // Divisor offset at this tick, and the change to make after it.
    int slide, step, goal;
    uint8_t interval, counter, target, gate, on, off;
    bool glide;
} channel_t;

typedef struct {
    channel_t ch[3];
    unsigned position, hold;
    uint8_t speed, noise, noise_add, shape, env_interval, env_counter;
    int transpose;
    uint16_t envelope, env_shift, env_step;
    uint8_t reg[13], previous[13];
} player_t;

typedef struct {
    const uint8_t *file, *end, *order, *patterns[MAX_PATTERNS];
    unsigned type, version, count, loop, speed, first_track;
    sequence_t sample[32], ornament[16];
    uint16_t divisor[96];
    player_t player;
} module_t;

typedef struct {
    uint8_t *data;
    uint32_t limit, used, ticks, loop, intro;
    const char *error;
} output_t;

static int clamp(int x, int low, int high)
{
    return x < low ? low : x > high ? high : x;
}

// One octave in half-period units. Some versions truncate instead of
// rounding, and a few notes in the original tunings break octave symmetry.
static void tuning(module_t *m, unsigned table)
{
    static const uint16_t octave[][12] = {
        {6211,5862,5533,5222,4929,4653,4391,4145,3912,3693,3485,3290},
        {7664,7200,6848,6400,6064,5712,5392,5088,4800,4544,4272,4032},
        {6688,6313,5959,5624,5309,5011,4729,4464,4213,3977,3754,3543},
        {6580,6211,5862,5533,5222,4929,4653,4391,4145,3912,3693,3485},
        {6779,6399,6039,5699,5380,5079,4792,4524,4271,4032,3804,3591},
    };
    bool early = m->type == PT3 && m->version < 4;
    if (table == 2 && early) table = 4;
    bool round = table != 1 && (table || !early);
    for (unsigned o = 0; o < 8; o++)
        for (unsigned k = 0; k < 12; k++)
            m->divisor[12 * o + k] = (octave[table][k] + (round ? 1u << o : 0)) >> (o + 1);
    uint16_t *d = m->divisor;
    if (table == 0 && !early) d[94]--, d[95]--;
    if (table == 1 && m->type != STC) d[23] += 13;
    if (table == 1 && (m->type == PT3 || m->type == PT2)) d[46]--;
    if (table == 2) d[93]--, d[94]--, d[95]--;
    if (table == 3)
    {
        if (early) d[43]++;
        d[95]--;
    }
    if (table == 4)
    {
        d[65]++, d[70]++;
        for (unsigned i = 78; i < 88; i++) if (i < 81 || i >= 83) d[i]++;
        d[87]++;
    }
}

// An absent sequence stays unavailable. Only entries actually selected by
// the music have to be present. A missing ornament zero means no detuning.
static bool pro_header(module_t *m, unsigned size)
{
    const uint8_t *f = m->file;
    bool pt3 = m->type == PT3, pt1 = m->type == PT1;
    unsigned start = pt3 ? 201 : pt1 ? 99 : 131;
    if (size < start + 2) return false;
    if (pt3)
    {
        if (f[99] > 3 || (f[98] != ' ' && f[98] != 0 && f[98] != MIRROR_PATTERNS)) return false;
        m->version = !memcmp(f, "ProTracker 3.", 13) && f[13] >= '0' && f[13] <= '9' ? f[13] - '0' : 6;
        m->speed = f[100];
        m->loop = f[102];
    }
    else
    {
        m->speed = f[0];
        m->loop = f[2];
    }
    tuning(m, pt3 ? f[99] : 1);
    unsigned table = le16(f + (pt3 ? 103 : start - 32));
    if (!m->speed || table <= start || table >= size) return false;
    m->order = f + start;
    // The FF terminator is authoritative even when the count byte wrapped.
    bool mirrored = pt3 && f[98] == MIRROR_PATTERNS;
    unsigned highest = mirrored ? MIRROR_PATTERNS - 1 : 0;
    while (start + m->count < table && m->order[m->count] != 255)
    {
        unsigned index = m->order[m->count++];
        if (m->count > 256 || (pt3 && index % 3)) return false;
        if (pt3) index /= 3;
        if (index >= MAX_PATTERNS || (mirrored && index >= MIRROR_PATTERNS)) return false;
        if (index > highest) highest = index;
    }
    if (start + m->count >= table || m->loop >= m->count) return false;
    unsigned first = table + 6 * (highest + 1);
    if (first >= size) return false;
    m->first_track = first;
    for (unsigned i = 0; i <= highest; i++) m->patterns[i] = f + table + 6 * i;
    unsigned samples = pt1 ? 16 : 32;
    for (unsigned i = 0; i < samples + 16; i++)
    {
        unsigned a = le16(f + (pt3 ? 105 : 3) + i * 2);
        if (a < first || a >= size) continue;
        if (pt1 && i >= samples)
        {
            // Raw signed offsets follow the sample cursor in this version.
            unsigned n = size - a;
            m->ornament[i - samples] = (sequence_t){f + a, n > 255 ? 255 : n, 0};
            continue;
        }
        unsigned stride = i >= samples ? 1 : pt3 ? 4 : 3;
        if (a + 2 > size) continue;
        unsigned length = f[a + pt3], loop = f[a + !pt3];
        if (loop >= length || a + 2 + stride * length > size) continue;
        sequence_t *seq = i < samples ? m->sample + i : m->ornament + i - samples;
        *seq = (sequence_t){f + a + 2, length, loop};
    }
    if (!m->ornament[0].data)
    {
        static const uint8_t zero = 0;
        if (le16(f + (pt3 ? 169 : pt1 ? 35 : 67))) return false;
        m->ornament[0] = (sequence_t){&zero, 1, 0};
    }
    return true;
}

static const uint8_t *take(const module_t *m, channel_t *c, unsigned n)
{
    const uint8_t *at = c->read;
    if ((unsigned)(m->end - at) < n) return NULL;
    c->read += n;
    return at;
}

static bool instrument(const module_t *m, channel_t *c, unsigned index)
{
    if (index >= 32 || !m->sample[index].data) return false;
    c->sample = index;
    return true;
}

static bool ornament(const module_t *m, channel_t *c, unsigned index)
{
    if (!m->ornament[index].data) return false;
    c->ornament = index;
    c->ornament_at = 0;
    return true;
}

static void trigger(channel_t *c, int note)
{
    c->playing = note >= 0;
    c->repeating = false;
    if (c->playing) c->note = note;
    c->sample_at = c->ornament_at = 0;
    c->tone_add = c->noise_add = c->envelope_add = c->volume_slide = 0;
    c->slide = c->counter = c->gate = 0;
}

static void envelope(player_t *p, channel_t *c, unsigned shape, unsigned period)
{
    c->envelope = true;
    c->ornament_at = 0;
    p->shape = shape;
    p->envelope = period;
    p->env_shift = p->env_counter = 0;
}

static void portamento(const module_t *m, channel_t *c, unsigned prior, int shift, int step, unsigned delay)
{
    c->target = c->note;
    c->note = prior;
    c->glide = true;
    c->goal = (int)m->divisor[c->target] - m->divisor[prior];
    c->slide = shift;
    // PT2 encodes a signed increment. PT3 derives its sign from the target.
    c->step = m->type == PT2 ? step : c->goal < shift ? -abs(step) : abs(step);
    c->interval = c->counter = delay;
    c->gate = 0;
}

static bool pt3_row(module_t *m, channel_t *c)
{
    player_t *p = &m->player;
    unsigned prior = c->note, count = 0;
    int shift = c->slide;
    uint8_t fx[EFFECTS];
    for (unsigned i = 0; ; i++)
    {
        const uint8_t *arg = take(m, c, 1);
        if (!arg || i >= ROW_OPS) return false;
        unsigned op = *arg;
        if (op < 0x10)
        {
            if (count == EFFECTS || !op || op == 6 || op == 7 || op > 9) return false;
            fx[count++] = op;
        }
        else if (op < 0x20 || op >= 0xf0)
        {
            c->envelope = false;
            c->ornament_at = 0;
            if (op >= 0xf0)
            {
                if (!ornament(m, c, op & 15)) return false;
            }
            else if (op > 0x10)
            {
                arg = take(m, c, 2);
                if (!arg) return false;
                envelope(p, c, op & 15, be16(arg));
            }
            arg = take(m, c, 1);
            if (!arg || (*arg & 1) || !instrument(m, c, *arg / 2)) return false;
        }
        else if (op < 0x40) p->noise = op & 31;
        else if (op < 0x50)
        {
            if (!ornament(m, c, op & 15)) return false;
        }
        else if (op < 0xb0)
        {
            trigger(c, op - 0x50);
            break;
        }
        else if (op == 0xb0) c->envelope = false, c->ornament_at = 0;
        else if (op == 0xb1)
        {
            arg = take(m, c, 1);
            if (!arg || !*arg) return false;
            c->skip = *arg - 1;
        }
        else if (op < 0xc0)
        {
            arg = take(m, c, 2);
            if (!arg) return false;
            envelope(p, c, op - 0xb1, be16(arg));
        }
        else if (op == 0xc0)
        {
            trigger(c, -1);
            break;
        }
        else if (op < 0xd0) c->level = op & 15;
        else if (op == 0xd0) break;
        else if (!instrument(m, c, op - 0xd0)) return false;
    }

    // Effect operands follow the row terminator, last effect first.
    static const uint8_t width[] = {0, 3, 5, 1, 1, 2, 0, 0, 3, 1};
    while (count)
    {
        unsigned op = fx[--count];
        const uint8_t *a = take(m, c, width[op]);
        if (!a) return false;
        switch (op)
        {
        case 1:
            c->glide = false;
            c->interval = c->counter = a[0];
            if (!a[0] && m->version >= 7) c->counter = 1;
            c->step = (int16_t)le16(a + 1);
            c->gate = 0;
            break;
        case 2:
            // Old compilers can store a stale distance at pattern boundaries.
            portamento(m, c, prior, m->version >= 6 ? shift : 0, (int16_t)le16(a + 3), a[0]);
            break;
        case 3:
            if (*a >= m->sample[c->sample].length) return false;
            c->sample_at = *a;
            break;
        case 4:
            if (*a >= m->ornament[c->ornament].length) return false;
            c->ornament_at = *a;
            break;
        case 5:
            c->gate = c->on = a[0];
            c->off = a[1];
            c->slide = c->counter = 0;
            break;
        case 8:
            p->env_interval = p->env_counter = a[0];
            p->env_step = le16(a + 1);
            break;
        case 9:
            if (!*a) return false;
            p->speed = *a;
            break;
        }
    }
    return true;
}

static bool pt2_row(module_t *m, channel_t *c)
{
    player_t *p = &m->player;
    unsigned effect = 0, prior = c->note;
    int step = 0;
    for (unsigned i = 0; i < ROW_OPS; i++)
    {
        const uint8_t *a = take(m, c, 1);
        if (!a || !*a) return false;
        unsigned op = *a;
        if (op > 0xe0)
        {
            if (!instrument(m, c, op & 31)) return false;
        }
        else if (op >= 0x80 || op == 0x70)
        {
            if (op != 0x70) trigger(c, op == 0xe0 ? -1 : (int)op - 0x80);
            if (effect == 0x0d) portamento(m, c, prior, 0, step, 1);
            else if (effect == 0x0e)
            {
                c->glide = false;
                c->step = step;
                c->interval = c->counter = 1;
            }
            return true;
        }
        else if (op == 0x7f) c->envelope = false;
        else if (op > 0x70)
        {
            a = take(m, c, 2);
            if (!a) return false;
            envelope(p, c, op & 15, le16(a));
        }
        else if (op >= 0x60)
        {
            if (!ornament(m, c, op & 15)) return false;
        }
        else if (op >= 0x20) c->skip = op - 0x20;
        else if (op >= 0x10) c->level = op & 15;
        else if (op == 0x0c)
        {
            effect = 0;
            c->counter = 0;
        }
        else
        {
            a = take(m, c, op == 0x0d ? 3 : 1);
            if (!a) return false;
            if (op == 0x0f)
            {
                if (!*a) return false;
                p->speed = *a;
            }
            else if (op >= 0x0d) effect = op, step = (int8_t)*a;
            else c->noise_base = *a;
        }
    }
    return false;
}

static bool pt1_row(module_t *m, channel_t *c)
{
    player_t *p = &m->player;
    for (unsigned i = 0; i < ROW_OPS; i++)
    {
        const uint8_t *a = take(m, c, 1);
        if (!a || *a == 255) return false;
        unsigned op = *a;
        if (op < 0x60 || op == 0x80)
        {
            c->sample = c->next_sample;
            c->ornament = c->next_ornament;
            c->level = c->next_level;
            c->envelope = c->next_envelope && op != 0x80;
            if (op == 0x80) c->next_envelope = false;
            trigger(c, op == 0x80 ? -1 : (int)op);
            return true;
        }
        if (op < 0x70)
        {
            if (!m->sample[op & 15].data) return false;
            c->next_sample = op & 15;
        }
        else if (op < 0x80)
        {
            if (!m->ornament[op & 15].data) return false;
            c->next_ornament = op & 15;
        }
        else if (op == 0x81) c->next_envelope = false;
        else if (op < 0x90)
        {
            a = take(m, c, 2);
            if (!a) return false;
            p->shape = op - 0x81;
            p->envelope = le16(a);
            c->next_envelope = true;
        }
        else if (op == 0x90) return true;
        else if (op <= 0xa0)
        {
            if (op != 0x91) p->speed = op - 0x91;
        }
        else if (op <= 0xb0) c->next_level = op - 0xa1;
        else c->skip = op - 0xb1;
    }
    return false;
}

static bool stc_header(module_t *m, unsigned size)
{
    const uint8_t *f = m->file;
    if (size < 27 || !f[0]) return false;
    unsigned pos = le16(f + 1), orn = le16(f + 3), table = le16(f + 5);
    if (pos < 126 || pos >= orn || orn > table || table >= size ||
        (pos - 27) % 99 || pos > 27 + 16 * 99 || (table - orn) % 33 || table > orn + 16 * 33)
        return false;
    m->speed = f[0];
    m->order = f + pos + 1;
    m->count = f[pos] + 1u;
    if (pos + 1 + 2 * m->count != orn) return false;
    for (unsigned at = 27; at < pos; at += 99)
    {
        unsigned id = f[at];
        if (id > 15 || m->sample[id].data) return false;
        m->sample[id] = (sequence_t){f + at + 1, 32, f[at + 97]};
    }
    for (unsigned at = orn; at < table; at += 33)
    {
        unsigned id = f[at];
        if (id > 15 || m->ornament[id].data) return false;
        m->ornament[id] = (sequence_t){f + at + 1, 32, 0};
    }
    // Pattern records are numbered and need not be in numeric order.
    unsigned first = size;
    unsigned at = table;
    for (; at < first && f[at] != 255; at += 7)
    {
        unsigned id = f[at];
        if (!id || id > 32 || m->patterns[id] || at + 7 > first) return false;
        m->patterns[id] = f + at + 1;
        for (unsigned k = 0; k < 3; k++)
        {
            unsigned a = le16(f + at + 1 + k * 2);
            if (a < at + 7 || a >= size) return false;
            if (a < first) first = a;
        }
    }
    m->first_track = at + (at < first);
    tuning(m, 1);
    return true;
}

static bool stc_row(module_t *m, channel_t *c)
{
    for (unsigned i = 0; i < ROW_OPS; i++)
    {
        const uint8_t *a = take(m, c, 1);
        if (!a) return false;
        unsigned op = *a;
        if (op < 0x60 || op == 0x80 || op == 0x81)
        {
            if (op != 0x81) trigger(c, op == 0x80 ? -1 : (int)op);
            return true;
        }
        if (op < 0x70)
        {
            if (!instrument(m, c, op & 15)) return false;
        }
        else if (op < 0x80 || op == 0x82)
        {
            c->ornament = op == 0x82 ? 0 : op & 15;
            if (c->ornament && !m->ornament[c->ornament].data) return false;
            c->envelope = false;
        }
        else if (op <= 0x8e)
        {
            a = take(m, c, 1);
            if (!a) return false;
            c->ornament = 0;
            envelope(&m->player, c, op & 15, *a);
        }
        else if (op >= 0xa1 && op < 0xff) c->skip = op - 0xa1;
        else return false;
    }
    return false;
}

static void next_pitch(channel_t *c)
{
    if (!c->counter || --c->counter) return;
    c->counter = c->interval;
    int next = c->slide + c->step;
    if (c->glide && (c->step < 0 ? next <= c->goal : next >= c->goal))
    {
        c->note = c->target;
        c->slide = c->counter = 0;
    }
    else c->slide = (int16_t)next;
}

static void tone(player_t *p, unsigned channel, int period, unsigned volume, unsigned mask)
{
    p->reg[2 * channel] = period;
    p->reg[2 * channel + 1] = (unsigned)period >> 8 & 15;
    p->reg[7] |= mask << channel;
    p->reg[8 + channel] = volume;
}

// PT3 shares the noise and envelope adder field. Noise has one writer
// (last active channel wins), while the envelope collects all three deltas.
static void pt3_step(module_t *m, unsigned ch, const uint8_t *s, int period, int *env)
{
    player_t *p = &m->player;
    channel_t *c = &p->ch[ch];
    unsigned a = s[0], b = s[1], delta = (a >> 1) & 31;
    unsigned offset = c->tone_add + le16(s + 2);
    if (b & 64) c->tone_add = offset;
    if (b & 128)
    {
        int add = (int)delta - (delta & 16 ? 32 : 0) + c->envelope_add;
        if (b & 32) c->envelope_add = add;
        *env += add;
    }
    else
    {
        p->noise_add = delta + c->noise_add;
        if (b & 32) c->noise_add = p->noise_add;
    }
    if (a & 128) c->volume_slide = clamp(c->volume_slide + (a & 64 ? 1 : -1), -15, 15);
    unsigned level = clamp((int)(b & 15) + c->volume_slide, 0, 15);
    unsigned vol = m->version >= 5 ? (level * c->level + 7) / 15 : (level * (c->level + 1)) >> 4;
    if (c->envelope && !(a & 1)) vol |= 16;
    tone(p, ch, period + (int)offset, vol, (b >> 4) & 9);
}

static void legacy_step(module_t *m, unsigned ch, const uint8_t *s, int period)
{
    player_t *p = &m->player;
    channel_t *c = &p->ch[ch];
    unsigned volume, mask, noise;
    if (m->type == PT2)
    {
        int delta = ((s[1] & 15) << 8) + s[2];
        period += s[0] & 4 ? delta : -delta;
        mask = (s[0] >> 1 & 1) | ((s[0] & 1) << 3);
        noise = (s[0] >> 3) + c->noise_base;
        unsigned n = (s[1] >> 4) * c->level;
        volume = (n - (n && c->level < 8)) / 15;
    }
    else
    {
        int delta = ((s[0] & 0xf0) << 4) + s[2];
        period += s[1] & 32 ? delta : -delta;
        mask = (s[1] >> 6 & 1) | (s[1] >> 4 & 8);
        noise = s[1] & 31;
        volume = s[0] & 15;
        if (m->type == PT1) volume = (c->level * volume + 7) / 15;
    }
    if (!(mask & 8)) p->noise_add = noise;
    tone(p, ch, period, volume | (c->envelope ? 16 : 0), mask);
}

static bool render(module_t *m)
{
    player_t *p = &m->player;
    p->reg[7] = 0;
    int env = 0;
    for (unsigned ch = 0; ch < 3; ch++)
    {
        channel_t *c = p->ch + ch;
        p->reg[8 + ch] = 0;
        if (c->playing)
        {
            const sequence_t *sample = m->sample + c->sample;
            const sequence_t *orn = m->ornament + c->ornament;
            if (!sample->data) return false;
            // An instrument change without a new note can shorten the cycle.
            if (c->sample_at >= sample->length) c->sample_at = 0;
            int note = c->note + p->transpose;
            if (m->type == STC || m->type == PT1)
            {
                if (c->ornament && c->sample_at >= orn->length) return false;
                if (c->ornament) note += (int8_t)orn->data[c->sample_at];
            }
            else
            {
                note += (int8_t)orn->data[c->ornament_at];
                if (++c->ornament_at >= orn->length) c->ornament_at = orn->loop;
            }
            int period = m->divisor[clamp(note, 0, 95)] + c->slide;
            if (m->type == PT3) pt3_step(m, ch, sample->data + c->sample_at * 4, period, &env);
            else legacy_step(m, ch, sample->data + c->sample_at * 3, period);
            next_pitch(c);
            if (m->type == STC)
            {
                // The loop position is one-based and the repeat length
                // stores the last tick. The original counter starts at 31.
                unsigned end = c->repeating ? sample->loop + sample->data[97] : 31;
                if (++c->sample_at >= 32 || c->sample_at >= end)
                {
                    if (!sample->loop || sample->loop > 32) c->playing = false;
                    else c->sample_at = sample->loop - 1, c->repeating = true;
                }
            }
            else if (++c->sample_at >= sample->length) c->sample_at = sample->loop;
        }
        if (c->gate && !--c->gate)
        {
            c->playing = !c->playing;
            c->gate = c->playing ? c->on : c->off;
        }
    }
    p->reg[6] = (p->noise + p->noise_add) & 31;
    uint16_t period = p->envelope + p->env_shift + env;
    p->reg[11] = period;
    p->reg[12] = period >> 8;
    if (p->env_counter && !--p->env_counter)
    {
        p->env_counter = p->env_interval;
        p->env_shift += p->env_step;
    }
    return true;
}

static bool emit(output_t *o, player_t *p, unsigned chip)
{
    // Reassert the mixer and divisors on loop entry even if the intro
    // left the same values. Writing 13 always restarts the envelope.
    bool snapshot = !o->ticks || o->ticks == o->intro;
    for (unsigned i = 0; i < 14; i++)
    {
        unsigned value;
        if (i == 13)
        {
            if (p->shape == 255) continue;
            value = p->shape;
            p->shape = 255;
        }
        else
        {
            value = p->reg[i];
            if (!snapshot && p->previous[i] == value) continue;
            p->previous[i] = value;
        }
        if (o->limit - o->used < 3) return false;
        if (o->data)
        {
            o->data[o->used] = 0xa0;
            o->data[o->used + 1] = i | chip << 7;
            o->data[o->used + 2] = value;
        }
        o->used += 3;
    }
    return true;
}

enum { BAD, DONE, FRAME, LOOP };

// Row clocks are independent in a two-module TurboSound file. The two
// register streams must agree on the one VGM loop point and end time.
static int advance(module_t *m)
{
    player_t *p = &m->player;
    if (p->hold)
    {
        p->hold--;
        return FRAME;
    }
    unsigned stop = m->type == STC || m->type == PT1 ? 255 : 0;
    int event = FRAME;
    // Channel A delimits a pattern. Other channels can finish early.
    channel_t *a = p->ch;
    if (!a->read || (!a->wait && a->read < m->end && *a->read == stop))
    {
        if (p->position == m->count) return DONE;
        unsigned pos = p->position++;
        if (pos == m->loop) event = LOOP;
        unsigned index = m->order[m->type == STC ? pos * 2 : pos];
        if (m->type == PT3) index /= 3;
        if (m->type == STC) p->transpose = (int8_t)m->order[pos * 2 + 1];
        if (index >= MAX_PATTERNS || !m->patterns[index]) return BAD;
        p->noise = 0;
        for (unsigned k = 0; k < 3; k++)
        {
            unsigned at = le16(m->patterns[index] + k * 2);
            if (at >= (unsigned)(m->end - m->file) || at < m->first_track) return BAD;
            p->ch[k].read = m->file + at;
            // PT3 keeps both the spacing and any unfinished B/C pause.
            if (m->type != PT3) p->ch[k].wait = p->ch[k].skip = 0;
        }
        if (*a->read == stop) return BAD;
    }
    for (unsigned k = 0; k < 3; k++)
    {
        channel_t *c = p->ch + k;
        if (c->wait) { c->wait--; continue; }
        if (c->read >= m->end) return BAD;
        if (*c->read == stop) continue;
        bool good = m->type == PT3 ? pt3_row(m, c) : m->type == PT2 ? pt2_row(m, c) :
                    m->type == PT1 ? pt1_row(m, c) : stc_row(m, c);
        if (!good) return BAD;
        c->wait = c->skip;
    }
    p->hold = p->speed - 1;
    return event;
}

static bool convert(module_t *m, unsigned chips, output_t *o)
{
    for (unsigned i = 0; i < chips; i++)
    {
        player_t *p = &m[i].player;
        *p = (player_t){.speed = m[i].speed, .shape = 255};
        for (unsigned ch = 0; ch < 3; ch++)
        {
            p->ch[ch].level = p->ch[ch].next_level = 15;
            p->ch[ch].sample = 1;
        }
    }
    o->used = VGM_HEADER;
    for (;;)
    {
        int event = advance(m);
        if (event == BAD || (chips == 2 && advance(m + 1) != event)) return false;
        if (event == DONE) break;
        if (event == LOOP) o->loop = o->used, o->intro = o->ticks;
        if (!(o->ticks & 31) && !decoder_continue())
        {
            o->error = "Canceled";
            return false;
        }
        if (o->ticks >= FRAME_LIMIT) goto large;
        for (unsigned i = 0; i < chips; i++)
        {
            if (!render(m + i)) return false;
            if (!emit(o, &m[i].player, i)) goto large;
        }
        if (o->used == o->limit) goto large;
        if (o->data) o->data[o->used] = 0x63;
        o->used++;
        o->ticks++;
    }
    if (o->used == o->limit) goto large;
    if (o->data) o->data[o->used] = 0x66;
    o->used++;
    return true;
large:
    o->error = "File too large";
    return false;
}

static void put32(uint8_t *dst, uint32_t value)
{
    for (unsigned i = 0; i < 4; i++) dst[i] = value >> (i * 8);
}

static void metadata(track_info_t *info, const module_t *m)
{
    const uint8_t *f = m->file;
    if (m->type == PT3)
    {
        format_tag(info, "TITLE", TEXT_LEGACY, f + 30, 32);
        format_tag(info, "ARTIST", TEXT_LEGACY, f + 66, 32);
    }
    else if (m->type == PT2) format_tag(info, "TITLE", TEXT_LEGACY, f + 101, 30);
    else if (m->type == PT1) format_tag(info, "TITLE", TEXT_LEGACY, f + 69, 30);
    else if (memcmp(f + 7, "SONG BY ST COMPILE", 18) && memcmp(f + 7, "SOUND TRACKER", 13))
        format_tag(info, "TITLE", TEXT_LEGACY, f + 7, 18);
    static const char names[][4] = {"PT3", "PT2", "PT1", "STC"};
    memcpy(info->codec, names[m->type], 4);
}

bool zx_load(decoder_t *d, track_info_t *info, uint8_t **file, uint32_t *size, uint32_t cap)
{
    const char *ext = strrchr(d->path, '.');
    const char *error = "Invalid ZX module";
    module_t *m = NULL;
    output_t out = {0};
    if (!ext || !*file || !*size || *size > 2 * 65535 + 16 || cap < VGM_HEADER + 17) goto fail;
    unsigned type;
    if (!strcasecmp(ext, ".pt3")) type = PT3;
    else if (!strcasecmp(ext, ".pt2")) type = PT2;
    else if (!strcasecmp(ext, ".pt1")) type = PT1;
    else if (!strcasecmp(ext, ".stc")) type = STC;
    else goto fail;

    const uint8_t *f = *file;
    unsigned first = *size, second = 0;
    bool mirror = type == PT3 && first > 98 && f[98] == MIRROR_PATTERNS;
    if (type == PT3 && first >= 16 && !memcmp(f + first - 2, "TS", 2) && f[first - 4] == '0')
    {
        const uint8_t *tail = f + first - 16;
        if (mirror || memcmp(tail, "PT3!", 4) || memcmp(tail + 6, "PT3!", 4) ||
            memcmp(tail + 12, "02TS", 4)) goto fail;
        first = le16(tail + 4);
        second = le16(tail + 10);
        if (first + second + 16 != *size || first <= 98 || second <= 98 ||
            f[first + 98] == MIRROR_PATTERNS) goto fail;
    }
    if (first > 65536) goto fail;
    unsigned chips = mirror || second ? 2 : 1;
    m = calloc(chips, sizeof(*m));
    if (!m) goto memory;
    m->file = f;
    m->end = f + first;
    m->type = type;
    if (type == STC ? !stc_header(m, first) : !pro_header(m, first)) goto fail;
    if (mirror)
    {
        m[1] = m[0];
        for (unsigned i = 0; i < MIRROR_PATTERNS; i++)
            m[1].patterns[i] = m->patterns[MIRROR_PATTERNS - 1 - i];
    }
    if (second)
    {
        m[1].file = m->end;
        m[1].end = m->end + second;
        m[1].type = PT3;
        if (!pro_header(m + 1, second)) goto fail;
    }

    // Count before allocating. Growing the log by realloc could require
    // two simultaneous copies close to the DS memory ceiling.
    out.limit = cap - 16;
    if (!convert(m, chips, &out)) goto fail;
    uint32_t bytes = out.used;
    out = (output_t){.limit = bytes, .data = malloc(bytes + 16)};
    if (!out.data) goto memory;
    if (!convert(m, chips, &out) || out.used != bytes) goto fail;
    uint8_t *v = out.data;
    memset(v, 0, VGM_HEADER);
    memset(v + bytes, 0, 16);
    memcpy(v, "Vgm ", 4);
    put32(v + 4, bytes - 4);
    put32(v + 8, 0x151);
    put32(v + 0x18, out.ticks * (44100 / HZ));
    put32(v + 0x1c, out.loop - 0x1c);
    put32(v + 0x20, (out.ticks - out.intro) * (44100 / HZ));
    put32(v + 0x24, HZ);
    put32(v + 0x34, VGM_HEADER - 0x34);
    put32(v + 0x74, CLOCK | (chips == 2 ? 0x40000000 : 0));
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
