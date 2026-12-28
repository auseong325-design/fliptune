// Shorten v1..3 carrying a PCM RIFF header. Written from the bitstream
// descriptions linked in README.md. All state, including seek points, is
// private to an open song. No sample data or external tables are required.
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include "tags.h"

enum {
    ORDER = 16, MEANS = 8, MAX_BLOCK = 2048, HEADER = 4096,
    QUIT = 4, BLOCKSIZE = 5, BITSHIFT = 6, QLPC = 7, ZERO = 8, VERBATIM = 9,
#ifdef MUSIC_NTR
    MARKS = 32
#else
    MARKS = 96
#endif
};

typedef struct {
    uint32_t next, word;              // First unread byte and left-aligned pending bits
    unsigned bits;
} cursor_t;

typedef struct {
    int32_t history[ORDER], means[MEANS];
} channel_t;

typedef struct {
    cursor_t cursor;
    uint32_t frame;
    unsigned block, shift;
    channel_t side[2];
} point_t;

typedef struct {
    decoder_t *d;
    point_t point, start, *mark;
    unsigned marks, spacing;
    unsigned version, channels, depth, order, means;
    uint32_t total, have, used;
    bool failed;
    unsigned at, end, limit;
    uint8_t bytes[2048];
    int32_t *work;
    int16_t *pcm;
} shn_t;

// Never let one group of channel blocks consume an unbounded unary run.
static bool refill(shn_t *s)
{
    cursor_t *r = &s->point.cursor;
    if (s->at == s->end)
    {
        if (r->next >= s->limit || (long)r->next >= s->d->file_size) return false;
        s->end = dio_read(s->d, s->bytes, sizeof(s->bytes));
        s->at = 0;
        if (!s->end) return false;
    }
    if (!r->bits && s->end - s->at >= 4)
    {
        r->word = be32(s->bytes + s->at);
        s->at += 4;
        r->next += 4;
        r->bits = 32;
        return true;
    }
    do
    {
        r->word |= (uint32_t)s->bytes[s->at++] << (24 - r->bits);
        r->next++;
        r->bits += 8;
    } while (r->bits <= 24 && s->at < s->end);
    return true;
}

static uint32_t number(shn_t *s, unsigned bits)
{
    cursor_t *r = &s->point.cursor;
    if (s->failed || bits > 31) goto bad;
    unsigned zeros = 0;
    while (!r->word)
    {
        zeros += r->bits;
        r->bits = 0;
        if (zeros > 262144 || !refill(s)) goto bad;
    }
    unsigned lead = __builtin_clz(r->word);
    zeros += lead;
    r->bits -= lead + 1;
    r->word = (r->word << lead) << 1;
    if (zeros > (UINT32_MAX >> bits)) goto bad;
    if (!bits) return zeros;
    unsigned value = zeros << bits;
    if (r->bits < bits)
    {
        if (r->bits)
        {
            value |= r->word >> (32 - bits);
            bits -= r->bits;
            r->bits = r->word = 0;
        }
        while (r->bits < bits)
        {
            // A buffer boundary can leave a partial suffix. There are never
            // more than 31 requested bits and we refill from an empty word.
            if (!refill(s)) goto bad;
        }
    }
    value |= r->word >> (32 - bits);
    r->word <<= bits;
    r->bits -= bits;
    return value;
bad:
    s->failed = true;
    return 0;
}

static uint32_t integer(shn_t *s) { return number(s, number(s, 2)); }

static int32_t residual(shn_t *s, unsigned k)
{
    // The next complete residual often fits in the current word. Leave
    // word crossings and very long runs to the general number reader.
    cursor_t *r = &s->point.cursor;
    unsigned q = r->word ? __builtin_clz(r->word) : 32;
    unsigned used = q + k + 2;
    uint32_t x;
    if (used < 32 && used <= r->bits)
    {
        x = (q << (k + 1)) | ((r->word << (q + 1)) >> (31 - k));
        r->word <<= used;
        r->bits -= used;
    }
    else x = number(s, k + 1);
    return (int32_t)((x >> 1) ^ (0u - (x & 1)));
}

static bool waveform(shn_t *s, track_info_t *info, uint8_t *data)
{
    // A WAV header may span several VERBATIM commands. Bound the aggregate,
    // require exactly the first byte of PCM to follow, and respect odd chunks.
    unsigned size = 0, pos = 12, align = s->channels * s->depth / 8;
    bool format = false;
    for (;;)
    {
        if (number(s, 2) != VERBATIM) return false;
        unsigned n = number(s, 5);
        if (!n || n > HEADER - size) return false;
        for (unsigned i = 0; i < n; i++)
        {
            unsigned b = number(s, 8);
            if (b > 255 || s->failed) return false;
            data[size++] = b;
        }
        if (size < 12) continue;
        if (memcmp(data, "RIFF", 4) || memcmp(data + 8, "WAVE", 4)) return false;
        while (pos + 8 <= size)
        {
            const uint8_t *p = data + pos;
            uint32_t length = le32(p + 4);
            if (!memcmp(p, "data", 4))
            {
                if (!format || size != pos + 8 || !length || length % align || length > INT32_MAX ||
                    le32(data + 4) < pos + length) return false;
                s->total = length / align;
                return true;
            }
            if (length > HEADER - pos - 8) return false;
            unsigned next = pos + 8 + length + (length & 1);
            if (next > size) break;
            if (!memcmp(p, "fmt ", 4))
            {
                if (format || length < 16 || le16(p + 8) != 1 || le16(p + 10) != s->channels ||
                    le16(p + 20) != align || le16(p + 22) != s->depth) return false;
                uint32_t rate = le32(p + 12);
                if (rate < 8000 || rate > 48000 || le32(p + 16) != rate * align) return false;
                info->rate = rate;
                format = true;
            }
            pos = next;
        }
    }
}

// History is at the coded scale. Starting with version 2, only the running
// means move to the original sample scale when the bit shift changes.
static bool channel(shn_t *s, unsigned ch, unsigned command)
{
    point_t *p = &s->point;
    channel_t *side = p->side + ch;
    int32_t *x = s->work + ORDER;
    unsigned n = p->block;
    if (command == ZERO)
        memset(x, 0, n * sizeof(*x));
    else
    {
        unsigned k = number(s, 3);
        if (k > 30) return false;
        int32_t mean = s->depth == 8 ? 128 : 0;
        if (s->means)
        {
            int sum = s->version >= 2 ? s->means / 2 : 0;
            for (unsigned j = 0; j < s->means; j++) sum += side->means[j];
            mean = sum / (int)s->means;
            if (s->version >= 2) mean >>= p->shift == 32 ? 31 : p->shift;
        }
        memcpy(s->work, side->history, sizeof(side->history));
        // Pad to four taps with zeroes. All histories have ORDER samples.
        // Fold the mean into a block constant instead of subtracting it
        // inside the dot product (up to 1,536,000 taps/s at 48 kHz).
        uint32_t coeff[ORDER] = {0};
        uint32_t bias = s->version >= 2 ? 32 : 0;
        unsigned order = 0;
        if (command == QLPC)
        {
            order = number(s, 2);
            if (order > s->order) return false;
            for (unsigned j = 0; j < order; j++)
            {
                int32_t value = residual(s, 5);
                if (value < INT16_MIN || value > INT16_MAX) return false;
                coeff[j] = value;
                bias -= coeff[j] * mean;
            }
        }
        // Finish bit decoding before prediction, keeping the predictor's
        // history and coefficients in registers on the ARM9.
        for (unsigned i = 0; i < n; i++)
        {
            x[i] = residual(s, k);
            if (s->failed) return false;
        }
        for (int i = 0; i < (int)n; i++)
        {
            int32_t predict;
            switch (command)
            {
                case 0: predict = mean; break;
                case 1: predict = x[i - 1]; break;
                case 2: predict = 2 * x[i - 1] - x[i - 2]; break;
                case 3: predict = 3 * (x[i - 1] - x[i - 2]) + x[i - 3]; break;
                default:
                {
                    uint32_t sum = bias;
                    for (int j = 0; j < (int)order; j += 4)
                    {
                        sum += coeff[j] * x[i - 1 - j];
                        sum += coeff[j + 1] * x[i - 2 - j];
                        sum += coeff[j + 2] * x[i - 3 - j];
                        sum += coeff[j + 3] * x[i - 4 - j];
                    }
                    predict = ((int32_t)sum >> 5) + mean;
                }
            }
            int32_t sample = (int32_t)((uint32_t)predict + x[i]);
            if (sample < INT16_MIN || sample > INT16_MAX) return false;
            x[i] = sample;
        }
    }
    int sum = s->version >= 2 ? n / 2 : 0;
    // Version 1 signals an all-zero block with BITSHIFT 32.
    int factor = p->shift == 32 ? 0 : 1 << p->shift;
    int16_t *out = s->pcm + ch;
    unsigned stride = s->channels;
    bool narrow = s->depth == 8;
    for (unsigned i = 0; i < n; i++)
    {
        if (!factor && x[i]) return false;
        int32_t value = x[i] * factor;
        if (narrow)
        {
            if ((uint32_t)value > 255) return false;
            value = (value - 128) * 256;
        }
        if (value < INT16_MIN || value > INT16_MAX) return false;
        out[i * stride] = value;
        sum += x[i];
    }
    if (s->means)
    {
        memmove(side->means, side->means + 1, (s->means - 1) * sizeof(int32_t));
        side->means[s->means - 1] = sum / (int)n * (s->version >= 2 ? factor : 1);
    }
    memcpy(side->history, s->work + n, sizeof(side->history));
    return true;
}

static bool finish(shn_t *s)
{
    // Ignore original trailing chunks, then stop before optional seek tables.
    unsigned left = 16384;
    for (;;)
    {
        unsigned command = number(s, 2);
        if (command == QUIT) return !s->failed;
        if (command != VERBATIM) return false;
        unsigned n = number(s, 5);
        if (!n || n > left) return false;
        left -= n;
        while (n--) if (number(s, 8) > 255 || s->failed) return false;
    }
}

static bool block(shn_t *s)
{
    point_t *p = &s->point;
    if (s->failed || p->frame >= s->total) return false;
    if (s->mark && s->marks < MARKS && p->frame >= (s->marks + 1) * s->spacing &&
        (!s->marks || s->mark[s->marks - 1].frame < p->frame))
        s->mark[s->marks++] = *p;
    s->limit = p->cursor.next + 65536;
    unsigned ch = 0;
    for (unsigned i = 0; i < 32; i++)
    {
        unsigned command = number(s, 2);
        if (s->failed) return false;
        if (command == BITSHIFT)
        {
            p->shift = number(s, 2);
            if (p->shift > s->depth && p->shift != 32) return false;
        }
        else if (command == BLOCKSIZE)
        {
            unsigned n = integer(s);
            if (ch || !n || n > p->block || (n < 32 && n != s->total - p->frame)) return false;
            p->block = n;
        }
        else if (command < QUIT || command == QLPC || command == ZERO)
        {
            if (p->block > s->total - p->frame || !channel(s, ch, command) || s->failed) return false;
            if (++ch == s->channels)
            {
                if (p->block == s->total - p->frame && !finish(s)) return false;
                p->frame += p->block;
                s->used = 0;
                s->have = p->block;
                return true;
            }
        }
        else return false;
    }
    return false;
}

static void shn_close(decoder_t *d)
{
    shn_t *s = d->priv;
    if (!s) return;
    free(s->mark);
    free(s->pcm);
    free(s->work);
    free(s);
}

static bool shn_open(decoder_t *d, track_info_t *info)
{
    uint8_t h[5];
    if (d->file_size < 16 || d->file_size > INT32_MAX || dio_read(d, h, 5) != 5 ||
        memcmp(h, "ajkg", 4) || !h[4] || h[4] > 3) return false;
    shn_t *s = d->priv = calloc(1, sizeof(*s));
    if (!s) return false;
    s->d = d;
    s->version = h[4];
    s->point.cursor.next = 5;
    s->limit = 16384;
    unsigned kind = integer(s);
    s->channels = integer(s);
    s->point.block = integer(s);
    s->order = integer(s);
    s->means = integer(s);
    unsigned skip = integer(s);
    if (s->failed || (kind != 5 && kind != 2) || !s->channels || s->channels > 2 ||
        s->point.block < 32 || s->point.block > MAX_BLOCK || s->order > ORDER ||
        s->means > MEANS || skip > HEADER) return false;
    s->depth = kind == 5 ? 16 : 8;
    while (skip--) if (number(s, 7) > 255 || s->failed) return false;
    size_t size = (s->point.block + ORDER) * sizeof(int32_t);
    s->work = malloc(size < HEADER ? HEADER : size);
    if (!s->work || !waveform(s, info, (uint8_t *)s->work)) return false;
    // Even a silent channel takes a five-bit ZERO command per block.
    uint32_t blocks = (s->total - 1) / s->point.block + 1;
    if ((uint64_t)blocks * s->channels * 5 > (uint64_t)d->file_size * 8) return false;
    s->pcm = malloc(s->point.block * s->channels * sizeof(int16_t));
    if (!s->pcm) return false;
    if (kind == 2)
        for (unsigned ch = 0; ch < s->channels; ch++)
            for (unsigned i = 0; i < s->means; i++) s->point.side[ch].means[i] = 128;
    s->start = s->point;
    if (!block(s)) return false;
    if (!d->probing && blocks > 1)
    {
        s->spacing = (s->total - 1) / (MARKS + 1) + 1;
        s->mark = malloc(MARKS * sizeof(point_t));    // Optional acceleration
    }
    info->channels = s->channels;
    info->total_frames = s->total;
    info->bits = 16;
    info->gapless = true;
    strcpy(info->codec, "SHN");
    return true;
}

static int shn_read(decoder_t *d, int16_t *out, int max)
{
    shn_t *s = d->priv;
    int done = 0;
    while (done < max)
    {
        if (s->used == s->have)
        {
            if (s->failed) return -1;
            if (s->point.frame == s->total) break;
            if (!block(s)) { s->failed = true; return -1; }
        }
        unsigned n = s->have - s->used;
        if (n > (unsigned)(max - done)) n = max - done;
        memcpy(out + done * s->channels, s->pcm + s->used * s->channels, n * s->channels * sizeof(*out));
        s->used += n;
        done += n;
    }
    return done;
}

static uint64_t shn_seek(decoder_t *d, uint64_t frame)
{
    shn_t *s = d->priv;
    if (frame >= s->total)
    {
        s->have = s->used = 0;
        s->failed = false;
        return s->point.frame = s->total;
    }
    if (!s->failed && frame >= s->point.frame - s->have && frame <= s->point.frame)
    {
        s->used = frame - (s->point.frame - s->have);
        return frame;
    }
    const point_t *p = &s->start;
    for (unsigned i = s->marks; i; i--)
        if (s->mark[i - 1].frame <= frame) { p = s->mark + i - 1; break; }
    if (s->failed || frame < s->point.frame || p->frame > s->point.frame)
    {
        if (dio_seek(d, p->cursor.next, SEEK_SET)) return s->point.frame - s->have + s->used;
        s->point = *p;
        s->at = s->end = s->have = s->used = 0;
        s->failed = false;
    }
    while (s->point.frame < frame)
    {
        s->used = s->have;
        if (!decoder_continue()) return s->point.frame;
        if (!block(s)) { s->failed = true; return s->point.frame; }
    }
    s->used = frame - (s->point.frame - s->have);
    return frame;
}

const decoder_ops_t shn_ops = {
    .open = shn_open, .read16 = shn_read, .seek = shn_seek, .close = shn_close, .probe = shn_open
};
