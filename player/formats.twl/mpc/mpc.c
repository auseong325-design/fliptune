// Musepack SV7 / SV8. Player I/O, bounded packet reader and seek index.
// The fixed-point libmpcdec core and its BSD notice are in this directory.
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include "decoder.h"
#include "tags.h"
#include "mpc_core.h"

enum { WINDOW = 8192, LOOKAHEAD = 6144, POINTS = 64, FRAME = MPC_FRAME_LENGTH,
       DELAY = MPC_DECODER_SYNTH_DELAY };

typedef struct {
    long first, end;                   // First SV7 word or SV8 AP header, audio end
    uint32_t total, trim, sv7_frames;  // Playable samples, leading trim, nominal frames
    unsigned packet_frames;
    uint8_t max_band, channels;
    bool ms, gapless, pns;
} header_t;

typedef struct {
    uint64_t bit;
    uint32_t rng1, rng2;
    int8_t scf[2][32];                 // Last SV7 scale factor in each channel/band
} point_t;

typedef struct {
    header_t h;
    mpc_decoder dec;
    point_t points[POINTS];
    unsigned shift, known;
    uint32_t next, pos;                // Next coded frame, next playable sample
    uint64_t bit, packet_end;
    long base, limit;
    bool failed;
    uint8_t window[WINDOW + 4];        // Guard bytes for peek and SV7 frame size
} mpc_t;

typedef struct { uint16_t key; long data, end; } packet_t;
enum { AP = 0x4150, EI = 0x4549, SE = 0x5345, SH = 0x5348 };
static const int rates[4] = {44100, 48000, 37800, 32000};

static bool fail(decoder_t *d, const char *message)
{
    snprintf(d->error, sizeof(d->error), "%s", message);
    return false;
}

static bool get_at(decoder_t *d, long at, void *p, size_t n)
{
    return !dio_seek(d, at, SEEK_SET) && dio_read(d, p, n) == n;
}

// Big-endian base-128, at most 32 significant bits on these players.
static bool number(const uint8_t *p, unsigned len, unsigned *i, uint32_t *value)
{
    uint32_t v = 0;
    for (unsigned n = 0; n < 5 && *i < len; n++)
    {
        unsigned b = p[(*i)++];
        if (v > (UINT32_MAX >> 7)) return false;
        v = (v << 7) | (b & 127);
        if (!(b & 128)) { *value = v; return true; }
    }
    return false;
}

// SV8 packet sizes include the key and the size field itself.
static bool packet(decoder_t *d, long at, long end, packet_t *b)
{
    uint8_t p[7];
    if (at < 0 || at >= end || end - at < 3) return false;
    unsigned n = end - at < 7 ? end - at : 7, i = 2;
    uint32_t size;
    if (!get_at(d, at, p, n) || p[0] < 'A' || p[0] > 'Z' || p[1] < 'A' || p[1] > 'Z' ||
        !number(p, n, &i, &size) || size < i || size > (uint32_t)(end - at)) return false;
    b->key = be16(p);
    b->data = at + i;
    b->end = at + size;
    return true;
}

// CRC-32/ISO-HDLC for the small stream header. No common/ library dependency.
static uint32_t header_crc(const uint8_t *p, unsigned n)
{
    uint32_t crc = UINT32_MAX;
    while (n--)
    {
        crc ^= *p++;
        for (unsigned j = 0; j < 8; j++)
            crc = crc & 1 ? (crc >> 1) ^ 0xedb88320u : crc >> 1;
    }
    return ~crc;
}

static bool header8(decoder_t *d, track_info_t *info, header_t *h, long at)
{
    uint8_t p[17]; // CRC, version, two variable integers, two packed bytes
    packet_t b;
    if (!packet(d, at, h->end, &b) || b.key != SH || b.end - b.data < 9 ||
        b.end - b.data > (long)sizeof(p)) return false;
    unsigned n = b.end - b.data, i = 5;
    uint32_t samples, skip;
    if (!get_at(d, b.data, p, n) || p[4] != 8 || be32(p) != header_crc(p + 4, n - 4) ||
        !number(p, n, &i, &samples) || !number(p, n, &i, &skip) ||
        samples <= skip || samples > UINT32_MAX - 2 * FRAME || i + 2 != n) return false;
    unsigned rate = p[i] >> 5;
    h->max_band = (p[i] & 31) + 1;
    h->channels = (p[i+1] >> 4) + 1;
    if (rate > 3 || h->max_band > 31 || h->channels > 2) return false;
    h->ms = (p[i+1] & 8) != 0;
    h->packet_frames = 1u << ((p[i+1] & 7) * 2);
    h->gapless = true;
    h->total = samples - skip;
    h->trim = skip + DELAY;
    h->pns = true; // Without encoder information, preserve the noise state.
    info->rate = rates[rate];
    // Skip optional chunks by extent. On-disk seek tables are never trusted.
    for (unsigned k = 0; k < 128; k++)
    {
        at = b.end;
        if (!packet(d, at, h->end, &b) || b.key == SE || b.key == SH) return false;
        if (b.key == AP)
        {
            h->first = at;
            return b.end > b.data && (samples - 1) / FRAME < (uint64_t)(h->end - at) * 8;
        }
        if (b.key == EI && b.end - b.data == 4)
        {
            if (!get_at(d, b.data, p, 1)) return false;
            h->pns = (p[0] & 1) != 0;
        }
        if (!decoder_continue()) return false;
    }
    return false;
}

static bool header7(decoder_t *d, track_info_t *info, header_t *h, long at)
{
    uint8_t p[28];
    if (h->end - at < 28 || !get_at(d, at, p, sizeof(p))) return false;
    uint32_t flags = le32(p + 8), tail = le32(p + 20), count = le32(p + 4);
    unsigned last = (tail >> 20) & 2047;
    if (!last) last = FRAME;
    h->max_band = (flags >> 24) & 63;
    h->ms = (flags >> 30) & 1;
    h->channels = 2;
    h->packet_frames = 1;
    h->sv7_frames = count;
    h->gapless = tail >> 31;
    h->first = at + 24; // The encoder byte shares a little-endian word with frame 0.
    h->end -= (h->end - h->first) & 3;
    if (!count || count > (UINT32_MAX - 2 * FRAME) / FRAME || !h->max_band ||
        h->max_band > 31 || (flags >> 31) || last > FRAME ||
        (uint64_t)count * (28 + 2 * h->max_band) + 8 > (uint64_t)(h->end - h->first) * 8)
        return false;
    h->trim = DELAY;
    h->total = count * FRAME - (h->gapless ? FRAME - last : DELAY);
    info->rate = rates[(flags >> 16) & 3];
    return true;
}

static bool header(decoder_t *d, track_info_t *info, header_t *h)
{
    uint8_t p[4];
    memset(h, 0, sizeof(*h));
    long start = format_tags(d, info, &h->end);
    if (start < 0 || h->end - start < 4 || !get_at(d, start, p, 4)) return fail(d, "Not a Musepack file");
    if (!memcmp(p, "MPCK", 4))
    {
        if (!header8(d, info, h, start + 4)) return fail(d, "Invalid Musepack SV8 header");
    }
    else if (!memcmp(p, "MP+", 3))
    {
        if ((p[3] & 15) != 7) return fail(d, "Only Musepack SV7 and SV8 are supported");
        if (!header7(d, info, h, start)) return fail(d, "Invalid Musepack SV7 header");
    }
    else return fail(d, "Not a Musepack file");
    memcpy(info->codec, "MPC", 4);
    info->total_frames = h->total;
    info->channels = h->channels;
    info->gapless = h->gapless;
    info->vbr = true;
    info->bits = 16;
    return true;
}

// A full subband frame fits the lookahead. AP packets can be much larger.
// Read through the engine's sector buffer and reverse only whole SV7 words.
static bool window(decoder_t *d, mpc_t *m, mpc_bits_reader *r)
{
    long at = (long)(m->bit >> 3);
    if (at < m->h.first || at >= m->h.end) return false;
    if (at < m->base || at >= m->limit || (m->limit - at < LOOKAHEAD && m->limit < m->h.end))
    {
        long base = at;
        if (m->h.sv7_frames) base -= (base - m->h.first) & 3;
        unsigned n = m->h.end - base < WINDOW ? m->h.end - base : WINDOW;
        if (!get_at(d, base, m->window, n)) return false;
        if (m->h.sv7_frames)
        {
            for (unsigned i = 0; i < n; i += 4)
            {
                uint8_t *p = m->window + i, a = p[0], b = p[1];
                p[0] = p[3]; p[1] = p[2]; p[2] = b; p[3] = a;
            }
        }
        memset(m->window + n, 0, 4);
        m->base = base;
        m->limit = base + n;
    }
    r->data = m->window;
    r->pos = (unsigned)(m->bit - (uint64_t)m->base * 8);
    r->end = (m->limit - m->base) * 8;
    return true;
}

static bool frame7(decoder_t *d, mpc_t *m, bool skip)
{
    mpc_bits_reader r;
    if (!window(d, m, &r) || r.end - r.pos < 20) return false;
    uint32_t bits = (be32(r.data + (r.pos >> 3)) >> (12 - (r.pos & 7))) & 0xfffff;
    r.pos += 20;
    if (!bits || bits > r.end - r.pos) return false;
    unsigned avail = r.end;
    r.end = r.pos + bits;
    if (!mpc_unpack_sv7(&m->dec, &r, skip)) return false;
    // The last nominal frame has an extra 11-bit sample count. Gapless
    // streams can have one more frame to flush the synthesis delay.
    if (m->next + 1 == m->h.sv7_frames && m->h.gapless)
    {
        if (avail - r.end < 11) return false;
        unsigned last = (be32(r.data + (r.end >> 3)) >> (21 - (r.end & 7))) & 2047;
        if (last > FRAME || (last ? last : FRAME) != (m->h.total - 1) % FRAME + 1) return false;
        r.end += 11;
    }
    m->bit = (uint64_t)m->base * 8 + r.end;
    return true;
}

static bool audio_packet(decoder_t *d, mpc_t *m)
{
    long at = (long)(m->bit >> 3);
    for (unsigned i = 0; i < 128; i++)
    {
        packet_t b;
        if (!packet(d, at, m->h.end, &b) || b.key == SE || b.key == SH) return false;
        if (b.key == AP)
        {
            m->bit = (uint64_t)b.data * 8;
            m->packet_end = (uint64_t)b.end * 8;
            return b.data < b.end;
        }
        at = b.end;
        if (!decoder_continue()) return false;
    }
    return false;
}

static bool frame8(decoder_t *d, mpc_t *m, bool key)
{
    mpc_bits_reader r;
    if (m->bit >= m->packet_end || !window(d, m, &r)) return false;
    if (m->packet_end < (uint64_t)m->limit * 8)
        r.end = (unsigned)(m->packet_end - (uint64_t)m->base * 8);
    if (!mpc_unpack_sv8(&m->dec, &r, key)) return false;
    m->bit = (uint64_t)m->base * 8 + r.pos;
    if (((m->next + 1) & (m->h.packet_frames - 1)) == 0)
    {
        if (m->packet_end - m->bit > 7) return false;
        m->bit = m->packet_end;
    }
    return true;
}

static void remember(mpc_t *m)
{
    if (m->known >= POINTS || m->next != (m->known << m->shift)) return;
    point_t *p = &m->points[m->known++];
    p->bit = m->bit;
    p->rng1 = m->dec.rng1;
    p->rng2 = m->dec.rng2;
    if (m->h.sv7_frames)
    {
        for (unsigned i = 0; i <= m->h.max_band; i++)
        {
            p->scf[0][i] = m->dec.SCF_Index_L[i][2];
            p->scf[1][i] = m->dec.SCF_Index_R[i][2];
        }
    }
}

static void restore(mpc_t *m, unsigned index)
{
    const point_t *p = &m->points[index];
    m->bit = p->bit;
    m->next = index << m->shift;
    m->failed = false;
    // A checkpoint is always on a packet boundary. Rebuild the polyphase
    // history by decoding at least DELAY samples before the requested PCM.
    mpc_decoder *c = &m->dec;
    memset(c, 0, sizeof(*c));
    c->ms = m->h.ms;
    c->max_band = m->h.max_band;
    c->channels = m->h.channels;
    c->rng1 = p->rng1;
    c->rng2 = p->rng2;
    if (m->h.sv7_frames)
    {
        for (unsigned i = 0; i <= m->h.max_band; i++)
        {
            c->SCF_Index_L[i][2] = p->scf[0][i];
            c->SCF_Index_R[i][2] = p->scf[1][i];
        }
    }
}

// Decode one frame. During seeks, unused frames need no filterbank work.
// A whole SV8 AP can be skipped when no noise state has to be reconstructed.
static bool advance(decoder_t *d, mpc_t *m, uint32_t first)
{
    bool skip = m->next < first;
    unsigned pack = m->h.packet_frames;
    bool key = !(m->next & (pack - 1));
    if (key) remember(m);
    if (m->h.sv7_frames)
    {
        if (!frame7(d, m, skip)) return false;
    }
    else
    {
        if (key && !audio_packet(d, m)) return false;
        if (key && !m->h.pns && m->next + pack <= first)
        {
            m->next += pack;
            m->bit = m->packet_end;
            return true;
        }
        if (!frame8(d, m, key)) return false;
    }
    if (!skip)
    {
        mpc_requantize(&m->dec);
        mpc_synthesize(&m->dec);
    }
    m->next++;
    return true;
}

static bool position(decoder_t *d, mpc_t *m, uint32_t pos)
{
    uint32_t raw = pos + m->h.trim;
    uint32_t first = (raw - DELAY) / FRAME, last = raw / FRAME;
    unsigned index = first >> m->shift;
    if (index >= m->known) index = m->known - 1;
    restore(m, index);
    while (m->next <= last)
        if (!decoder_continue() || !advance(d, m, first)) return false;
    m->pos = pos;
    return true;
}

static uint64_t seek_mpc(decoder_t *d, uint64_t want)
{
    mpc_t *m = d->priv;
    if (want >= m->h.total) return m->pos = m->h.total;
    if (!position(d, m, (uint32_t)want))
    {
        m->failed = true;
        m->pos = 0;
    }
    return m->pos;
}

static inline int32_t q31(int32_t sample)
{
    if (sample >= (1 << 29)) return INT32_MAX;
    if (sample < -(1 << 29)) return INT32_MIN;
    return sample * 4;
}

static int read_samples(decoder_t *d, int32_t *wide, int16_t *narrow, int max)
{
    mpc_t *m = d->priv;
    int done = 0;
    while (done < max && m->pos < m->h.total)
    {
        unsigned raw = m->pos + m->h.trim;
        if (m->failed || (raw / FRAME == m->next && !advance(d, m, 0)))
        {
            if (!m->failed) decoder_bad_frames++;
            m->failed = true;
            return done ? done : -1;
        }
        unsigned off = raw % FRAME, n = FRAME - off;
        if (n > m->h.total - m->pos) n = m->h.total - m->pos;
        if (n > (unsigned)(max - done)) n = max - done;
        const int32_t *left = m->dec.Y_L + off, *right = m->dec.Y_R + off;
        if (wide)
        {
            for (unsigned k = 0; k < n; k++)
            {
                *wide++ = q31(left[k]);
                if (m->h.channels == 2) *wide++ = q31(right[k]);
            }
        }
        else
        {
            for (unsigned k = 0; k < n; k++)
            {
                *narrow++ = q31(left[k]) >> 16;
                if (m->h.channels == 2) *narrow++ = q31(right[k]) >> 16;
            }
        }
        m->pos += n;
        done += n;
    }
    return done;
}

static int read_mpc(decoder_t *d, int32_t *out, int max) { return read_samples(d, out, NULL, max); }
static int read16_mpc(decoder_t *d, int16_t *out, int max) { return read_samples(d, NULL, out, max); }

static bool probe_mpc(decoder_t *d, track_info_t *info)
{
    header_t h;
    return header(d, info, &h);
}

static void close_mpc(decoder_t *d)
{
    free(d->priv);
    d->priv = NULL;
}

static bool open_mpc(decoder_t *d, track_info_t *info)
{
    header_t h;
    if (!header(d, info, &h)) return false;
    mpc_t *m = d->priv = calloc(1, sizeof(*m));
    if (!m) return fail(d, "Out of memory");
    m->h = h;
    m->known = 1;
    m->points[0].bit = (uint64_t)h.first * 8 + (h.sv7_frames ? 8 : 0);
    m->points[0].rng1 = m->points[0].rng2 = 1;
    unsigned frames = (h.total + h.trim + FRAME - 1) / FRAME;
    while ((1u << m->shift) < h.packet_frames || (POINTS << m->shift) < frames) m->shift++;
    mpc_init_tables();
    if (!position(d, m, 0)) return fail(d, "Damaged Musepack frame");
    return true;
}

const decoder_ops_t mpc_ops = {
    .open = open_mpc, .read = read_mpc, .seek = seek_mpc, .close = close_mpc,
    .read16 = read16_mpc, .probe = probe_mpc
};
