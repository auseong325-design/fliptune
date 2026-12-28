// QOA, from the format specification at https://qoaformat.org/qoa-specification.pdf.
// A frame is independently decodable. Keep only a pair of 20-sample slices.
#include <stdlib.h>
#include <string.h>
#include "tags.h"

enum { SLICE = 20, FRAME = 256 * SLICE };
typedef struct { int h[4], w[4]; } predictor_t;
typedef struct {
    uint32_t count, pos, rate, stride;
    unsigned channels, in_frame, used, have;
    predictor_t state[2];
    int16_t pcm[SLICE * 2];
} qoa_t;

static unsigned frame_size(unsigned channels, unsigned samples)
{
    return 8 + channels * (16 + 8 * ((samples + SLICE - 1) / SLICE));
}

static bool frame_header(decoder_t *d, qoa_t *q, unsigned samples)
{
    uint8_t h[8];
    if (dio_read(d, h, 8) != 8 || h[0] != q->channels || (be32(h) & 0xffffff) != q->rate ||
        be16(h + 4) != samples || be16(h + 6) != frame_size(q->channels, samples)) return false;
    for (unsigned ch = 0; ch < q->channels; ch++)
    {
        uint8_t b[16];
        if (dio_read(d, b, sizeof(b)) != sizeof(b)) return false;
        for (int i = 0; i < 4; i++)
        {
            q->state[ch].h[i] = (int16_t)be16(b + 2 * i);
            q->state[ch].w[i] = (int16_t)be16(b + 8 + 2 * i);
        }
    }
    q->in_frame = samples;
    return true;
}

static bool qoa_open(decoder_t *d, track_info_t *info)
{
    uint8_t h[16];
    if (d->file_size < 40 || d->file_size > INT32_MAX || dio_read(d, h, 16) != 16 || memcmp(h, "qoaf", 4))
        return false;
    unsigned channels = h[8], rate = be32(h + 8) & 0xffffff, samples = be32(h + 4);
    if (!channels || channels > 2 || rate < 1000 || rate > 96000) return false;
    unsigned stride = frame_size(channels, FRAME);
    unsigned full = (d->file_size - 9) / stride, last = 8 + full * stride;
    uint8_t t[8];
    if (dio_seek(d, last, SEEK_SET) || dio_read(d, t, 8) != 8) return false;
    unsigned tail = be16(t + 4);
    uint64_t total = (uint64_t)full * FRAME + tail;
    // Zero in the file header means an unspecified length. Require a constant
    // rate/layout even there, and use the last frame to recover the length.
    if (!tail || tail > FRAME || total > UINT32_MAX || (samples && total != samples) ||
        d->file_size - last != frame_size(channels, tail)) return false;
    qoa_t *q = d->priv = calloc(1, sizeof(*q));
    if (!q) return false;
    q->count = total;
    q->channels = channels;
    q->rate = rate;
    q->stride = stride;
    if (dio_seek(d, last, SEEK_SET) || !frame_header(d, q, tail) ||
        dio_seek(d, 8, SEEK_SET) || !frame_header(d, q, full ? FRAME : tail)) return false;
    info->channels = channels;
    info->rate = rate;
    info->total_frames = total;
    info->bits = 16;
    info->gapless = true;
    strcpy(info->codec, "QOA");
    return true;
}

static void slice(predictor_t *p, const uint8_t *b, int16_t *pcm, unsigned channels, unsigned n)
{
    // round((code + 1)^2.75) and four times the positive dequantizer values.
    static const uint16_t scales[] = {1,7,21,45,84,138,211,304,421,562,731,928,1157,1419,1715,2048};
    static const uint8_t mag[] = {3,10,18,28};
    unsigned s = scales[b[0] >> 4];
    uint32_t bottom = be32(b + 4), top = (be32(b) << 4) | (bottom >> 28);
    bottom <<= 4;
    for (unsigned i = 0; i < n; i++, pcm += channels)
    {
        unsigned code = top >> 29;
        top = (top << 3) | (bottom >> 29);
        bottom <<= 3;
        int r = (s * mag[code >> 1] + 2) / 4;
        if (code & 1) r = -r;
        // Accumulate modulo 2^32, including for extreme predictor states.
        uint32_t sum = 0;
        for (int j = 0; j < 4; j++) sum += (uint32_t)p->h[j] * p->w[j];
        int x = ((int32_t)sum >> 13) + r, delta = r >> 4;
        x = x > 32767 ? 32767 : x < -32768 ? -32768 : x;
        for (int j = 0; j < 4; j++) p->w[j] += p->h[j] < 0 ? -delta : delta;
        p->h[0] = p->h[1];
        p->h[1] = p->h[2];
        p->h[2] = p->h[3];
        p->h[3] = *pcm = x;
    }
}

static int qoa_read(decoder_t *d, int16_t *out, int max)
{
    qoa_t *q = d->priv;
    int done = 0;
    while (done < max && q->pos < q->count)
    {
        if (q->used == q->have)
        {
            unsigned left = q->count - q->pos;
            if (!q->in_frame && !frame_header(d, q, left < FRAME ? left : FRAME)) return -1;
            uint8_t tmp[16];
            const uint8_t *b = dio_view(d, q->channels * 8, tmp);
            if (!b) return -1;
            q->used = 0;
            q->have = q->in_frame < SLICE ? q->in_frame : SLICE;
            q->in_frame -= q->have;
            for (unsigned ch = 0; ch < q->channels; ch++)
                slice(&q->state[ch], b + 8 * ch, q->pcm + ch, q->channels, q->have);
        }
        unsigned n = q->have - q->used;
        if (n > (unsigned)(max - done)) n = max - done;
        if (out) memcpy(out + done * q->channels, q->pcm + q->used * q->channels, n * 2 * q->channels);
        done += n;
        q->pos += n;
        q->used += n;
    }
    return done;
}

static uint64_t qoa_seek(decoder_t *d, uint64_t frame)
{
    qoa_t *q = d->priv;
    if (frame >= q->count) return q->pos = q->count;
    uint32_t i = (uint32_t)frame / FRAME;
    if (dio_seek(d, 8 + i * q->stride, SEEK_SET)) return q->pos;
    q->in_frame = q->used = q->have = 0;
    q->pos = i * FRAME;
    qoa_read(d, NULL, frame - q->pos);
    return q->pos;
}

static void qoa_close(decoder_t *d) { free(d->priv); }

const decoder_ops_t qoa_ops = {
    .open = qoa_open, .read16 = qoa_read, .seek = qoa_seek, .close = qoa_close, .probe = qoa_open
};
