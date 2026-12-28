// Compile a complete score into one YM3812 log at open. No tracker state,
// parsing or memory management on the sample path. See adlib.md.
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "adlib.h"
#include "tags.h"

enum {
    CHANNELS = 9, HEADER = 0x100, PAD = 16, PIT = 1193182, HZ = 44100,
    MAX_TIME = 3600 * HZ, MAX_STEPS = 1 << 20, MAX_BURST = 512,
};

typedef struct {
    uint16_t pitch, target;
    uint8_t instrument, volume, portamento, effect, param;
} rad_channel_t;

typedef struct {
    const uint8_t *patch[128], *pattern[100];
    uint16_t length[100];
    rad_channel_t ch[CHANNELS];
    uint8_t speed, next;
    bool modern;
} rad_t;

typedef struct {
    uint32_t cursor;
    const uint8_t *instrument;
    int pitch, target;
    uint32_t age[2];
    int8_t fine;
    uint16_t delay;
    uint8_t transpose, skip, note, patch, cut, slide, glide;
    uint8_t volume[2], nextvol, vibrato, phase, wait, arp, arp_wait, hold;
} lds_channel_t;

typedef struct {
    lds_channel_t ch[CHANNELS];
    unsigned master, fade;
} lds_t;

typedef struct {
    uint8_t note, bend, volume;
    const uint8_t *patch;
} rix_channel_t;

typedef struct {
    uint8_t *out;
    uint32_t used, limit, ticks, written, burst, steps;
    uint32_t whole, part, divisor, fraction;
    uint32_t start[256], time[256], loop, loop_time;
    uint8_t row[256], reg[256], known[32];
    bool note, elapsed;
    const char *error;
    const uint8_t *description;
    union {
        rad_t rad;
        lds_t lds;
        rix_channel_t rix[11];
    } song;
} score_t;

static const uint8_t op[CHANNELS] = {0, 1, 2, 8, 9, 10, 16, 17, 18};
// The HSC table starts at C, the very same OPL pairs start at C# in RAD.
static const uint16_t pitch[12] = {363, 385, 408, 432, 458, 485, 514, 544, 577, 611, 647, 686};

static bool fail(score_t *s, const char *error)
{
    if (!s->error) s->error = error;
    return false;
}

static int clamp(int n, int lo, int hi)
{
    return n < lo ? lo : n > hi ? hi : n;
}

static void put32(uint8_t *p, uint32_t n)
{
    for (unsigned i = 0; i < 4; i++, n >>= 8) p[i] = n;
}

// First pass counts bytes. The second pass is bounded by that exact count.
static void triple(score_t *s, unsigned cmd, unsigned lo, unsigned hi)
{
    if (s->limit - s->used < 3)
    {
        fail(s, "File too large");
        return;
    }
    if (s->out)
    {
        s->out[s->used] = cmd;
        s->out[s->used + 1] = lo;
        s->out[s->used + 2] = hi;
    }
    s->used += 3;
}

static void flush(score_t *s)
{
    while (s->written < s->ticks && !s->error)
    {
        unsigned n = s->ticks - s->written;
        if (n > 65535) n = 65535;
        triple(s, 0x61, n, n >> 8);
        s->written += n;
    }
}

static void reg(score_t *s, unsigned addr, uint8_t value)
{
    uint8_t bit = 1u << (addr & 7);
    if ((s->known[addr >> 3] & bit) && s->reg[addr] == value) return;
    if (s->burst >= MAX_BURST)
    {
        fail(s, "Too many AdLib events");
        return;
    }
    s->burst++;
    s->known[addr >> 3] |= bit;
    s->reg[addr] = value;
    flush(s);
    triple(s, 0x5a, addr, value);
}

// Fractions carry across rows, including speed changes. One-tick updates
// need no software division on ARM9.
static void clock_rate(score_t *s, unsigned period, unsigned rate)
{
    uint32_t samples = HZ * period;
    s->whole = samples / rate;
    s->part = samples % rate;
    s->divisor = rate;
}

static bool advance(score_t *s, unsigned n)
{
    if (s->error) return false;
    if (++s->steps > MAX_STEPS) return fail(s, "Too many AdLib events");
    if (!(s->steps & 63) && !decoder_continue()) return fail(s, "Cancelled");
    if (!n) return true;
    uint32_t count = s->whole * n;
    if (n == 1)
    {
        s->fraction += s->part;
        if (s->fraction >= s->divisor) s->fraction -= s->divisor, count++;
    }
    else if (s->part)
    {
        uint64_t frac = s->fraction + (uint64_t)s->part * n;
        count += frac / s->divisor;
        s->fraction = frac % s->divisor;
    }
    if (count > MAX_TIME - s->ticks) return fail(s, "AdLib song too long");
    s->ticks += count;
    if (count)
    {
        s->burst = 0;
        if (s->note) s->elapsed = true;
    }
    return true;
}

// Backward jumps become VGM loops. A marker points at an actual command
// boundary, never into a coalesced delay. Jump-only cycles are invalid.
static bool enter(score_t *s, unsigned order, unsigned row)
{
    flush(s);
    if (s->error) return false;
    // RAD can revisit an order at a different row through Dxx. Its order
    // count is at most 128, so the other half of the table is available.
    if (s->start[order] && s->row[order] != row)
    {
        if (order >= 128) return false;
        order += 128;
        if (s->start[order] && s->row[order] != row) return false;
    }
    if (s->start[order])
    {
        if (s->time[order] < s->ticks)
        {
            s->loop = s->start[order];
            s->loop_time = s->time[order];
        }
        return false;
    }
    s->start[order] = s->used;
    s->time[order] = s->ticks;
    s->row[order] = row;
    memset(s->known, 0, sizeof(s->known));
    return true;
}

static void release(score_t *s, unsigned ch)
{
    reg(s, 0xb0 + ch, s->reg[0xb0 + ch] & ~0x20);
}

static void tune(score_t *s, unsigned ch, unsigned freq, bool on)
{
    reg(s, 0xa0 + ch, freq);
    reg(s, 0xb0 + ch, ((freq >> 8) & 31) | (on ? 32 : 0));
    unsigned slot = op[ch];
    if (on && ((s->reg[0x63 + slot] & 0xf0) || ((s->reg[0xc0 + ch] & 1) && (s->reg[0x60 + slot] & 0xf0))))
        s->note = true;
}

// HSC and RAD 1 interleave the carrier and modulator fields.
static void pair(score_t *s, unsigned ch, const uint8_t *p, bool hsc)
{
    unsigned slot = op[ch];
    for (unsigned i = 0; i < 2; i++)
    {
        const uint8_t *v = p + i;
        unsigned a = slot + (i ? 0 : 3);
        uint8_t tl = v[2];
        if (hsc && (tl & 0x40)) tl ^= 0x80;
        reg(s, 0x20 + a, v[0]);
        reg(s, 0x40 + a, tl);
        reg(s, 0x60 + a, v[4]);
        reg(s, 0x80 + a, v[6]);
        reg(s, 0xe0 + a, v[9] & 3);
    }
    reg(s, 0xc0 + ch, p[8] & 15);
}

// Resolve a jump marker within this order table. 0xff is a normal jump
// to entry 127 in RAD, but terminates an HSC song.
static bool position(const uint8_t *orders, unsigned count, unsigned *index, bool hsc)
{
    for (unsigned n = 0; n < count; n++)
    {
        if (*index >= count) return false;
        unsigned v = orders[*index];
        if (v < 128 || (hsc && v == 255)) return true;
        *index = v & 127;
    }
    return false;
}

// HSC AdLib Composer --------------------------------------------------------

static bool hsc(score_t *s, const uint8_t *data, uint32_t size)
{
    enum { BANK = 128 * 12, ORDERS = 51, FIRST = BANK + ORDERS, PATTERN = 64 * CHANNELS * 2 };
    if (size < FIRST + PATTERN || size > FIRST + 50 * PATTERN || (size - FIRST) % PATTERN) return false;
    const uint8_t *orders = data + BANK;
    unsigned count = (size - FIRST) / PATTERN, speed = 2, fade = 0;
    uint8_t instrument[CHANNELS], level[CHANNELS][2];
    uint16_t freq[CHANNELS] = {0};
    clock_rate(s, 65536, PIT);
    reg(s, 8, 0x80);
    for (unsigned ch = 0; ch < CHANNELS; ch++)
    {
        instrument[ch] = ch;
        pair(s, ch, data + 12 * ch, true);
        level[ch][0] = s->reg[0x43 + op[ch]];
        level[ch][1] = s->reg[0x40 + op[ch]];
    }
    unsigned order = 0;
    while (order < ORDERS)
    {
        if (!position(orders, ORDERS, &order, true)) return false;
        unsigned pat = orders[order];
        if (pat == 255) break;
        if (pat >= count) return false;
        if (!enter(s, order, 0)) return s->loop != 0;
        order++;
        const uint8_t *cell = data + FIRST + pat * PATTERN;
        bool done = false;
        for (unsigned row = 0; row < 64 && !done; row++)
        {
            for (unsigned ch = 0; ch < CHANNELS; ch++, cell += 2)
            {
                unsigned note = cell[0], fx = cell[1], n = fx & 15, a = op[ch];
                if (note & 128)
                {
                    if (fx >= 128) return false;
                    release(s, ch);
                    instrument[ch] = fx;
                    pair(s, ch, data + 12 * fx, true);
                    level[ch][0] = s->reg[0x43 + a];
                    level[ch][1] = s->reg[0x40 + a];
                    continue;
                }
                if (note > 96 && note != 0x7f) return false;
                const uint8_t *ins = data + 12 * instrument[ch];
                int slide = 0;
                switch (fx >> 4)
                {
                case 0:
                    if (n == 1) done = true;
                    else if (n == 3) fade = 32;
                    else if (n == 5 || n == 6) reg(s, 0xbd, n == 5 ? 32 : 0);
                    else if (n) return false;
                    break;
                case 1: slide = n; break;
                case 2: slide = -(int)n; break;
                case 5:
                    if (n > 4 || !(s->reg[0xbd] & 32)) return false;
                    reg(s, 0xbd, 32);
                    reg(s, 0xbd, 32 | (1u << n));
                    s->note = true;
                    break;
                case 6: reg(s, 0xc0 + ch, (ins[8] & 1) | ((n & 7) << 1)); break;
                case 10:
                case 11:
                case 12:
                    if (fx < 0xb0 || fx >= 0xc0) level[ch][0] = (level[ch][0] & 0xc0) | (n << 2);
                    if ((fx >= 0xb0 && fx < 0xc0) || (fx >= 0xc0 && (ins[8] & 1)))
                        level[ch][1] = (level[ch][1] & 0xc0) | (n << 2);
                    break;
                case 13: order = n; done = true; break;
                case 15: speed = n + 1; break;
                default: return false;
                }
                bool drum = ch >= 6 && (s->reg[0xbd] & 32);
                unsigned drum_bit = ch == 6 ? 16 : ch == 7 ? 1 : 2;
                if (note)
                {
                    release(s, ch);
                    if (drum) reg(s, 0xbd, s->reg[0xbd] & ~drum_bit);
                    if (note == 0x7f) continue;
                    note--;
                    freq[ch] = (note / 12) * 1024 + pitch[note % 12] + (ins[11] >> 4);
                }
                else if (!slide || !(s->reg[0xb0 + ch] & 32)) continue;
                freq[ch] = clamp(freq[ch] + slide, 1, 8191);
                tune(s, ch, freq[ch], !drum);
                if (drum)
                {
                    reg(s, 0xbd, s->reg[0xbd] | drum_bit);
                    s->note = true;
                }
            }
            if (fade) fade--;
            for (unsigned ch = 0; ch < CHANNELS; ch++)
                for (unsigned k = 0; k < 2; k++)
                {
                    unsigned v = level[ch][k];
                    int add = k && !(s->reg[0xc0 + ch] & 1) ? 0 : 2 * fade;
                    reg(s, (k ? 0x40 : 0x43) + op[ch], (v & 0xc0) | clamp((v & 63) + add, 0, 63));
                }
            if (!advance(s, speed)) return false;
        }
    }
    return true;
}

// Reality Adlib Tracker -----------------------------------------------------

static void rad_volume(score_t *s, unsigned ch, unsigned value)
{
    rad_t *r = &s->song.rad;
    rad_channel_t *c = r->ch + ch;
    const uint8_t *ins = r->patch[c->instrument];
    c->volume = value;
    if (!ins) return;
    for (unsigned i = 0; i < 2; i++)
    {
        if (i && !(s->reg[0xc0 + ch] & 1)) break;
        unsigned tl = r->modern ? ins[5 + i * 5] : ins[2 + i];
        unsigned gain = (63 - (tl & 63)) * value / 64;
        reg(s, (i ? 0x40 : 0x43) + op[ch], (tl & 0xc0) | (63 - gain));
    }
}

static void rad_patch(score_t *s, unsigned ch, unsigned id)
{
    rad_t *r = &s->song.rad;
    const uint8_t *p = r->patch[id];
    r->ch[ch].instrument = id;
    if (r->modern)
    {
        // 2-op algorithms store the carrier first. OPL2 folds the pan to mono.
        for (unsigned i = 0; i < 2; i++)
        {
            unsigned a = op[ch] + (i ? 0 : 3);
            const uint8_t *v = p + 4 + 5 * i;
            reg(s, 0x20 + a, v[0]);
            reg(s, 0x40 + a, v[1]);
            reg(s, 0x60 + a, v[2]);
            reg(s, 0x80 + a, v[3]);
            reg(s, 0xe0 + a, v[4]);
        }
        reg(s, 0xc0 + ch, (p[0] & 1) | ((p[1] & 7) << 1));
    }
    else pair(s, ch, p, false);
    rad_volume(s, ch, r->modern ? p[3] : 64);
}

static bool rad_event(score_t *s, unsigned ch, unsigned key, unsigned id, unsigned fx, unsigned param)
{
    rad_t *r = &s->song.rad;
    rad_channel_t *c = r->ch + ch;
    unsigned note = key & 15;
    if ((note == 13 || note == 14) || (id && !r->patch[id]) || param > 99) return false;
    unsigned freq = note && note < 13 ? ((key & 0x70) << 6) + pitch[note - 1] : 0;
    c->effect = fx;
    c->param = param;
    if (note == 15) release(s, ch);
    if (fx == 3 || fx == 5)
    {
        if (freq) c->target = freq;
        if (fx == 3 && param) c->portamento = param;
        return true;
    }
    if (id) rad_patch(s, ch, id);
    if (freq)
    {
        if (!c->instrument) return false;
        if (id) release(s, ch);
        c->pitch = freq;
        tune(s, ch, freq, true);
    }
    switch (fx)
    {
    case 0: case 1: case 2: case 10: break;
    case 12:
        if (param > 64) return false;
        rad_volume(s, ch, param);
        break;
    case 13:
        if (param >= 64) return false;
        r->next = param;
        break;
    case 15:
        if (!param) return false;
        r->speed = param;
        break;
    default: return false;
    }
    return true;
}

static void rad_tick(score_t *s, unsigned ch)
{
    rad_channel_t *c = s->song.rad.ch + ch;
    unsigned fx = c->effect;
    if (fx == 10 || fx == 5)
    {
        int delta = c->param >= 50 ? c->param - 50 : -c->param;
        rad_volume(s, ch, clamp(c->volume + delta, 0, 64));
    }
    if (!c->pitch || !(s->reg[0xb0 + ch] & 32)) return;
    int delta;
    if (fx == 1 || fx == 2) delta = fx == 1 ? c->param : -c->param;
    else if ((fx == 3 || fx == 5) && c->target && c->pitch != c->target)
        delta = c->target > c->pitch ? c->portamento : -c->portamento;
    else return;
    int block = c->pitch >> 10, f = (c->pitch & 1023) + delta;
    if (f > 686 && block < 7) f -= 344, block++;
    if (f < 343 && block > 0) f += 344, block--;
    unsigned next = block * 1024 + clamp(f, 343, 686);
    if ((fx == 3 || fx == 5) && ((delta > 0 && next > c->target) || (delta < 0 && next < c->target)))
        next = c->target;
    c->pitch = next;
    tune(s, ch, next, true);
}

// Parse a sparse row without expanding the pattern. Both encodings share
// the row and channel end bits, but pack quite different payloads.
static bool rad_row(score_t *s, const uint8_t **cursor, const uint8_t *end, bool play)
{
    rad_t *r = &s->song.rad;
    const uint8_t *p = *cursor;
    unsigned seen = 0, flags;
    do
    {
        if (p == end) return false;
        flags = *p++;
        unsigned ch = flags & 15, key = 0, id = 0, fx = 0, param = 0;
        if (ch >= CHANNELS || (seen & (1u << ch))) return false;
        seen |= 1u << ch;
        if (r->modern)
        {
            if (flags & 64)
            {
                if (p == end) return false;
                key = *p++;
                if (key & 128) id = r->ch[ch].instrument;
            }
            if (flags & 32)
            {
                if (p == end || !*p || *p >= 128 || (key & 128)) return false;
                id = *p++;
            }
            if (flags & 16)
            {
                if (end - p < 2) return false;
                fx = *p++;
                param = *p++;
            }
        }
        else
        {
            if ((flags & 0x70) || end - p < 2) return false;
            key = *p++;
            id = ((key & 128) >> 3) | (*p >> 4);
            fx = *p++ & 15;
            if (fx)
            {
                if (p == end) return false;
                param = *p++;
            }
        }
        if (play && !rad_event(s, ch, key, id, fx, param)) return false;
    } while (!(flags & 128));
    *cursor = p;
    return true;
}

static bool rad_pattern(score_t *s, unsigned index, unsigned first)
{
    rad_t *r = &s->song.rad;
    const uint8_t *p = r->pattern[index], *end = p ? p + r->length[index] : NULL;
    r->next = 255;
    for (unsigned row = 0; row < 64; row++)
    {
        bool play = row >= first && r->next == 255;
        for (unsigned ch = 0; ch < CHANNELS; ch++) r->ch[ch].effect = 0;
        if (p)
        {
            if (p == end || (*p & 127) < row) return false;
            if ((*p & 127) == row)
            {
                bool last = *p++ & 128;
                if (!rad_row(s, &p, end, play)) return false;
                if (last)
                {
                    if (r->modern && p != end) return false;
                    p = NULL;
                }
            }
        }
        if (!play) continue;
        bool effect = false;
        for (unsigned ch = 0; ch < CHANNELS; ch++) effect |= r->ch[ch].effect != 0;
        if (!effect)
        {
            if (!advance(s, r->speed)) return false;
            continue;
        }
        for (unsigned t = 0; t < r->speed; t++)
        {
            for (unsigned ch = 0; ch < CHANNELS; ch++)
                if (r->ch[ch].effect) rad_tick(s, ch);
            if (!advance(s, 1)) return false;
        }
    }
    return !p;
}

static bool rad(score_t *s, const uint8_t *data, uint32_t size)
{
    if (size < 20 || memcmp(data, "RAD by REALiTY!!", 16)) return false;
    rad_t *r = &s->song.rad;
    const uint8_t *p = data + 18, *end = data + size;
    unsigned flags = data[17], bpm = 125;
    r->modern = data[16] == 0x21;
    r->speed = flags & 31;
    if (!r->speed || (r->modern ? (flags & 128) : (data[16] != 0x10 || (flags & 32) || size > 65535))) return false;
    if (flags & 32)
    {
        bpm = le16(p);
        if (bpm < 46 || bpm > 300 || (flags & 64)) return false;
        p += 2;
    }
    if (flags & 64) clock_rate(s, 65536, PIT);
    else clock_rate(s, 5, 2 * bpm);
    if (r->modern || (flags & 128))
    {
        s->description = p;
        size_t left = end - p;
        const uint8_t *zero = memchr(p, 0, left > 8192 ? 8192 : left);
        if (!zero) return false;
        p = zero + 1;
    }
    while (p < end && *p)
    {
        unsigned id = *p++;
        if (id > (r->modern ? 127 : 31) || r->patch[id]) return false;
        if (r->modern)
        {
            if (p == end || end - p < 1 + *p + 24) return false;
            p += 1 + *p;
            // No MIDI, riffs, paired OPL3 channels or OPL3-only waveforms.
            if ((p[0] & 0x87) > 1 || p[3] > 64 || p[8] > 3 || p[13] > 3) return false;
            r->patch[id] = p;
            p += 24;
        }
        else
        {
            if (end - p < 11 || p[9] > 3 || p[10] > 3) return false;
            r->patch[id] = p;
            p += 11;
        }
    }
    if (end - p < 2) return false;
    p++;
    unsigned count = *p++;
    if (!count || count > 128 || (size_t)(end - p) < count) return false;
    const uint8_t *orders = p;
    p += count;
    if (r->modern)
    {
        while (p < end && *p != 255)
        {
            unsigned pat = *p++;
            if (pat >= 100 || r->pattern[pat] || end - p < 2) return false;
            unsigned n = le16(p);
            p += 2;
            if (!n || (size_t)(end - p) < n) return false;
            r->pattern[pat] = p;
            r->length[pat] = n;
            p += n;
        }
        if (end - p != 2 || p[0] != 255 || p[1] != 255) return false;
    }
    else
    {
        if (end - p < 64) return false;
        for (unsigned i = 0; i < 32; i++)
        {
            unsigned at = le16(p + i * 2);
            if (!at) continue;
            if (at < (unsigned)(p + 64 - data) || at >= size) return false;
            unsigned stop = size;
            for (unsigned k = 0; k < 32; k++)
            {
                unsigned other = le16(p + k * 2);
                if (other > at && other < stop) stop = other;
            }
            r->pattern[i] = data + at;
            r->length[i] = stop - at;
        }
    }
    unsigned order = 0, row = 0;
    while (order < count)
    {
        if (!position(orders, count, &order, false)) return false;
        unsigned pat = orders[order];
        if (pat >= (r->modern ? 100 : 32)) return false;
        if (!enter(s, order, row)) return s->loop != 0;
        if (!rad_pattern(s, pat, row)) return false;
        row = r->next == 255 ? 0 : r->next;
        order++;
    }
    return true;
}

// Conventional C-based keys, in 1/128 semitone. The RIX player has a
// slightly higher tuning than Loudness. Interpolate between adjacent keys.
static unsigned keyed_pitch(int units, bool rix)
{
    static const uint16_t rix_f[13] = {343, 364, 385, 408, 433, 459, 486, 515, 546, 579, 614, 650, 686};
    unsigned key = clamp(units, 0, 96 * 128 - 1), i = (key >> 7) % 12;
    unsigned a = rix ? rix_f[i] : i ? pitch[i - 1] : 343;
    unsigned b = rix ? rix_f[i + 1] : pitch[i];
    return key / (12 * 128) * 1024 + a + (((b - a) * (key & 127) + 64) >> 7);
}

// Softstar RIX -------------------------------------------------------------

static unsigned rix_slot(unsigned ch)
{
    // Single-operator percussion: snare, tom, cymbal, hi-hat.
    static const uint8_t single[4] = {20, 18, 21, 17};
    return ch <= 6 ? op[ch] + 3 : single[ch - 7];
}

static void rix_level(score_t *s, unsigned ch, bool drums)
{
    rix_channel_t *c = &s->song.rix[ch];
    if (!c->patch) return;
    bool single = drums && ch > 6;
    unsigned slot = single ? rix_slot(ch) : op[ch] + 3u;
    const uint8_t *v = c->patch + (single ? 0 : 26);
    unsigned gain = (63 - (v[16] & 63)) * c->volume;
    reg(s, 0x40 + slot, ((v[0] & 3) << 6) | (63 - (gain + 63) / 127));
}

// An embedded INS has two records of 13 LE words, then two waveform words.
static void rix_patch(score_t *s, unsigned ch, bool drums)
{
    const uint8_t *p = s->song.rix[ch].patch;
    bool single = drums && ch > 6;
    for (unsigned i = 0; i < (single ? 1u : 2u); i++)
    {
        unsigned a = single ? rix_slot(ch) : op[ch] + 3 * i;
        const uint8_t *v = p + 26 * i;
        unsigned flags = (v[2] & 15) | ((v[22] & 1) << 4) | ((v[10] & 1) << 5) |
                         ((v[20] & 1) << 6) | ((v[18] & 1) << 7);
        reg(s, 0x20 + a, flags);
        if (!single && !i) reg(s, 0x40 + a, ((v[0] & 3) << 6) | (v[16] & 63));
        reg(s, 0x60 + a, ((v[6] & 15) << 4) | (v[12] & 15));
        reg(s, 0x80 + a, ((v[8] & 15) << 4) | (v[14] & 15));
        reg(s, 0xe0 + a, p[52 + 2 * i] & 3);
    }
    if (!single) reg(s, 0xc0 + ch, ((p[4] & 7) << 1) | !p[24]);
    rix_level(s, ch, drums);
}

static void rix_pitch(score_t *s, unsigned ch, bool drum)
{
    rix_channel_t *c = &s->song.rix[ch];
    int n = (c->note - 12) * 128 + c->bend - 128;
    if (!drum || ch == 6 || ch == 8) tune(s, ch, keyed_pitch(n, true), !drum);
    if (drum && ch == 8) tune(s, 7, keyed_pitch(n + 7 * 128, true), false);
}

static bool rix(score_t *s, const uint8_t *data, uint32_t size)
{
    if (size < 20 || le16(data) != 0x55aa || data[2] > 1) return false;
    unsigned bank = le16(data + 8), start = le16(data + 12);
    if (bank < 20 || start <= bank || (start - bank) % 64 || start > size || (size - start) % 2) return false;
    unsigned count = (start - bank) / 64;
    if (count > 256) return false;
    bool drums = data[2];
    for (unsigned i = 0; i < 11; i++) s->song.rix[i].volume = 127, s->song.rix[i].bend = 128;
    if (drums) reg(s, 0xbd, 32);
    clock_rate(s, 1, 70);
    // The timer consumes 14 delay units at a time. Carry the unused units
    // across commands, rather than rounding every separate wait up.
    unsigned spare = 0;
    for (uint32_t at = start; at < size; at += 2)
    {
        unsigned word = le16(data + at), kind = word >> 12, ch = (word >> 8) & 15, value = word & 255;
        if (word == 0x8000) return at + 2 == size;
        if (kind < 9 || kind > 12)
        {
            unsigned ticks = (word + 13 - spare) / 14;
            spare = spare + ticks * 14 - word;
            if (!advance(s, ticks)) return false;
            continue;
        }
        if (ch >= (drums ? 11u : 9u) || !advance(s, 0)) return false;
        bool drum = drums && ch >= 6;
        rix_channel_t *c = &s->song.rix[ch];
        switch (kind)
        {
        case 9:
            if (value >= count) return false;
            c->patch = data + bank + 64 * value;
            rix_patch(s, ch, drums);
            break;
        case 10:
            c->bend = value;
            if (c->note) rix_pitch(s, ch, drum);
            break;
        case 11:
            c->volume = value > 127 ? 127 : value;
            rix_level(s, ch, drums);
            break;
        case 12:
            if (value > 127 || (value && !c->patch)) return false;
            c->note = value;
            if (drum)
            {
                unsigned bit = 1u << (10 - ch);
                reg(s, 0xbd, s->reg[0xbd] & ~bit);
                if (value)
                {
                    rix_pitch(s, ch, true);
                    reg(s, 0xbd, s->reg[0xbd] | bit);
                    s->note = true;
                }
            }
            else
            {
                release(s, ch);
                if (value) rix_pitch(s, ch, false);
            }
            break;
        }
    }
    return false;
}

// Loudness Sound System -----------------------------------------------------

// Small, symmetric parabolic LFO. One period is 128 phase units.
static int wave(unsigned phase)
{
    int x = phase & 63;
    int y = x * (64 - x);
    return phase & 64 ? -y : y;
}

static void lds_level(score_t *s, unsigned ch)
{
    lds_channel_t *c = s->song.lds.ch + ch;
    const uint8_t *p = c->instrument;
    for (unsigned i = 0; i < 2; i++)
    {
        int gain = c->volume[i];
        unsigned trem = p[17 + i], start = (i ? p[19] & 15 : p[19] >> 4) * 2;
        if (trem && c->age[i] >= start)
        {
            unsigned phase = (c->age[i] - start) * (trem >> 4);
            gain -= (1024 - wave(phase + 32)) * (trem & 15) / 2049;
        }
        if (gain < 0) gain = 0;
        if (i || (p[10] & 1)) gain = (gain * s->song.lds.master) >> 8;
        reg(s, 0x40 + op[ch] + 3 * i, (p[5 * i + 1] & 0xc0) | (63 - gain));
    }
}

static void lds_play(score_t *s, unsigned ch, const uint8_t *bank)
{
    lds_channel_t *c = s->song.lds.ch + ch;
    const uint8_t *p = bank + 46 * c->patch;
    int tune16 = (c->note - 12) * 16 + (int8_t)p[14] + c->fine;
    c->fine = 0;
    if (c->glide && c->instrument && (s->reg[0xb0 + ch] & 32))
    {
        c->target = tune16;
        c->slide = c->glide;
        c->glide = 0;
        return;
    }
    c->glide = 0;
    release(s, ch);
    c->instrument = p;
    for (unsigned i = 0; i < 2; i++)
    {
        const uint8_t *v = p + 5 * i;
        unsigned a = op[ch] + i * 3;
        unsigned gain = v[1] & 63;
        if (c->nextvol && (i || (p[10] & 1))) gain = (gain * c->nextvol) >> 6;
        c->volume[i] = gain;
        reg(s, 0x20 + a, v[0]);
        reg(s, 0x60 + a, v[2]);
        reg(s, 0x80 + a, v[3]);
        reg(s, 0xe0 + a, v[4] & 3);
    }
    reg(s, 0xc0 + ch, p[10] & 15);
    c->nextvol = 0;
    c->cut = p[11];
    c->slide = p[12];
    if (!c->pitch || !c->slide || p[13]) c->pitch = tune16;
    c->target = tune16 + (int8_t)p[13];
    c->vibrato = p[15];
    c->wait = p[16];
    if (!(c->hold & 0xf0)) c->age[0] = 0;
    if (!(c->hold & 0x0f)) c->age[1] = 0;
    c->phase = c->arp = c->arp_wait = 0;
    lds_level(s, ch);
    tune(s, ch, keyed_pitch(c->pitch * 8, false), true);
}

static void lds_tick(score_t *s, unsigned ch, const uint8_t *bank, bool levels)
{
    lds_channel_t *c = s->song.lds.ch + ch;
    if (c->delay && !--c->delay) lds_play(s, ch, bank);
    if (c->cut && !--c->cut) release(s, ch);
    const uint8_t *p = c->instrument;
    if (!p || !(s->reg[0xb0 + ch] & 32)) return;
    if (levels || p[17] || p[18]) lds_level(s, ch);
    c->age[0]++;
    c->age[1]++;
    unsigned len = p[20] & 15;
    bool slide = c->slide && c->pitch != c->target;
    if (!slide && !c->vibrato && !len && !p[21]) return;
    if (slide) c->pitch += clamp(c->target - c->pitch, -c->slide, c->slide);
    int tune16 = c->pitch;
    if (c->wait) c->wait--;
    else if (c->vibrato && !slide)
    {
        tune16 += wave(c->phase) * ((c->vibrato & 15) + 1) / 1025;
        c->phase += 2 + (c->vibrato >> 4);
    }
    if (p[21 + c->arp] != 0x80)
    {
        tune16 += (int8_t)p[21 + c->arp] * 16;
        if (len && ++c->arp_wait > (p[20] >> 4))
        {
            c->arp_wait = 0;
            if (++c->arp >= len) c->arp = 0;
        }
    }
    tune(s, ch, keyed_pitch(tune16 * 8, false), true);
}

static bool lds(score_t *s, const uint8_t *data, uint32_t size)
{
    if (size < 17 || data[0] > 2 || !data[4] || data[3] > 63 || (data[14] & 32)) return false;
    unsigned period = le16(data + 1), tempo = data[3], patches = le16(data + 15);
    if (period < 1193 || !patches || patches > 256 || size < 19 + patches * 46) return false;
    const uint8_t *bank = data + 17, *orders = bank + patches * 46 + 2;
    unsigned count = le16(orders - 2), start = 21 + patches * 46 + count * 27;
    if (!count || count > 256 || start >= size || (size - start) % 2 || le16(data + start - 2)) return false;
    for (unsigned i = 0; i < count * CHANNELS; i++)
    {
        unsigned at = le16(orders + i * 3);
        if ((at & 1) || at >= size - start) return false;
    }

    clock_rate(s, period, PIT);
    reg(s, 0xbd, data[14]);
    lds_t *l = &s->song.lds;
    l->master = 256;
    if (!advance(s, 3)) return false;
    for (unsigned order = 0; order < count; )
    {
        if (!enter(s, order, 0)) return s->loop != 0;
        for (unsigned ch = 0; ch < CHANNELS; ch++)
        {
            const uint8_t *pos = orders + 27 * order + 3 * ch;
            l->ch[ch].cursor = start + le16(pos);
            l->ch[ch].transpose = pos[2];
            l->ch[ch].skip = 0;
        }
        bool done = false;
        order++;
        for (unsigned row = 0; row < data[4] && !done; row++)
        {
            bool levels = false;
            for (unsigned ch = 0; ch < CHANNELS; ch++)
            {
                lds_channel_t *c = l->ch + ch;
                if (c->skip)
                {
                    c->skip--;
                    continue;
                }
                if (c->cursor > size - 2) return false;
                unsigned value = data[c->cursor], cmd = data[c->cursor + 1];
                c->cursor += 2;
                if (!cmd && !value) continue;
                if (cmd < 128)
                {
                    int shift = (c->transpose & 63) - (c->transpose & 64);
                    int patch = (int)value + (c->transpose & 128 ? shift : 0);
                    int note = (int)cmd + (c->transpose & 128 ? 0 : shift);
                    if (patch < 0 || (unsigned)patch >= patches || note < 1 || note > 127) return false;
                    const uint8_t *ins = bank + 46 * patch;
                    if ((ins[20] & 15) > 12 || ins[4] > 3 || ins[9] > 3) return false;
                    c->note = note;
                    c->patch = patch;
                    c->delay = 1 + data[5 + ch];
                }
                else switch (cmd)
                {
                case 0x80: c->skip = value; break;
                case 0xff:
                    if (value > 64) return false;
                    if (c->instrument)
                    {
                        c->volume[1] = (c->volume[1] * value) >> 6;
                        if (c->instrument[10] & 1) c->volume[0] = (c->volume[0] * value) >> 6;
                        levels = true;
                    }
                    break;
                case 0xfe: tempo = value & 63; break;
                case 0xfd:
                    if (value > 64) return false;
                    c->nextvol = value;
                    break;
                case 0xfc: return true;
                case 0xfb: c->cut = 1; break;
                case 0xfa: done = true; break;
                case 0xf9:
                    if (value >= count) return false;
                    order = value;
                    done = true;
                    break;
                case 0xf8: c->pitch = 0; break;
                case 0xf7: c->phase = c->wait = 0; c->vibrato = value; break;
                case 0xf6: c->glide = value; break;
                case 0xf5: c->fine = (int8_t)value; break;
                case 0xf4: l->master = value ? value : 256; l->fade = 0; levels = true; break;
                case 0xf3: l->fade = value; break;
                case 0xf2: c->hold = value; break;
                case 0xf0: case 0xf1: break; // MIDI program and pan
                default:
                    if (cmd >= 0xa0) return false;
                    c->glide = cmd & 31;
                    break;
                }
            }
            for (unsigned t = 0; t <= tempo; t++)
            {
                for (unsigned ch = 0; ch < CHANNELS; ch++) lds_tick(s, ch, bank, levels);
                if (!advance(s, 1)) return false;
                levels = l->fade != 0;
                if (l->fade)
                {
                    int delta = l->fade < 128 ? -(int)l->fade : 256 - (int)l->fade;
                    l->master = clamp((int)l->master + delta, 0, 256);
                    if (!l->master || l->master == 256) l->fade = 0;
                }
            }
        }
    }
    return true;
}

// Adapter ------------------------------------------------------------------

static void rad_title(track_info_t *info, const uint8_t *p)
{
    // Only RAD has free text. Its description was checked for a terminator.
    uint8_t line[TAG_LEN];
    unsigned n = 0;
    while (*p > 1 && n < sizeof(line) - 1)
    {
        uint8_t ch = *p++;
        if (ch < 32)
        {
            if (n) while (ch-- && n < sizeof(line) - 1) line[n++] = ' ';
        }
        else if (n || ch != ' ') line[n++] = ch;
    }
    while (n && line[n - 1] == ' ') n--;
    if (n) format_tag(info, "TITLE", TEXT_LEGACY, line, n);
}

typedef bool (*convert_t)(score_t *, const uint8_t *, uint32_t);

bool adlib_load(decoder_t *d, track_info_t *info, uint8_t **file, uint32_t *size, uint32_t cap)
{
    const char *ext = d->path ? strrchr(d->path, '.') : NULL;
    const char *error = "Invalid AdLib data";
    const char *name;
    convert_t convert;
    score_t *s = NULL;
    uint8_t *output = NULL;
    if (!ext || !*file) goto failed;
    if (!strcasecmp(ext, ".rad")) name = "RAD", convert = rad;
    else if (!strcasecmp(ext, ".hsc")) name = "HSC", convert = hsc;
    else if (!strcasecmp(ext, ".lds")) name = "LDS", convert = lds;
    else if (!strcasecmp(ext, ".rix")) name = "RIX", convert = rix;
    else goto failed;
    if (cap <= HEADER + PAD + 1)
    {
        error = "File too large";
        goto failed;
    }
    s = malloc(sizeof(*s));
    if (!s) goto memory;
    uint32_t limit = cap - PAD - 1;
    for (unsigned pass = 0; pass < 2; pass++)
    {
        memset(s, 0, sizeof(*s));
        s->out = output;
        s->used = HEADER;
        s->limit = limit;
        if (!decoder_continue())
        {
            error = "Cancelled";
            goto failed;
        }
        reg(s, 1, 32); // Enable waveform selection on the YM3812
        if (!convert(s, *file, *size) || !s->elapsed) goto failed;
        flush(s);
        if (s->error) goto failed;
        if (!pass)
        {
            limit = s->used;
            output = malloc(limit + 1 + PAD);
            if (!output) goto memory;
        }
    }
    if (s->used != limit) goto failed;
    memset(output, 0, HEADER);
    memcpy(output, "Vgm ", 4);
    put32(output + 4, limit + 1 - 4);
    put32(output + 8, 0x171);
    put32(output + 0x18, s->ticks);
    if (s->loop)
    {
        put32(output + 0x1c, s->loop - 0x1c);
        put32(output + 0x20, s->ticks - s->loop_time);
    }
    put32(output + 0x34, HEADER - 0x34);
    put32(output + 0x50, 3579545);
    output[limit] = 0x66;
    memset(output + limit + 1, 0, PAD);
    if (s->description) rad_title(info, s->description);
    memcpy(info->codec, name, 4);
    free(*file);
    *file = output;
    *size = limit + 1;
    free(s);
    return true;

memory:
    error = "Out of memory";
failed:
    snprintf(d->error, sizeof(d->error), "%s", s && s->error ? s->error : error);
    free(output);
    free(s);
    return false;
}
