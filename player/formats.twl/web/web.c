// Audio only. Do not use the movie packet index or allocate for the size of
// the file. Packet lengths, not rounded millisecond timestamps, drive seeks.
#include <stdlib.h>
#include <string.h>
#include "packets.h"

enum { MARKS = 128, SHORT_TRACK = 256 * 1024, PREROLL = 19200 };

typedef struct {
    audio_stream_t stream;
    audio_pos_t pos, mark[MARKS];
    unsigned marks;
    uint64_t spacing;
    audio_block_t block;
    opus_state_t *opus;
    uint8_t *packet, *pcm;
    unsigned width, used, have;
    uint64_t goal;
    bool ended;
} web_t;

static void close_stream(decoder_t *d)
{
    web_t *w = d->priv;
    if (w->stream.vorbis) vorbis_close(w->stream.vorbis);
    if (w->opus) opus_state_close(w->opus);
    free(w->packet);
    free(w->pcm);
    free(w);
}

static void remember(web_t *w)
{
    if (w->pos.frame < w->mark[w->marks - 1].frame + w->spacing) return;
    if (w->marks == MARKS)
    {
        w->marks /= 2;
        w->spacing *= 2;
        for (unsigned i = 1; i < w->marks; i++) w->mark[i] = w->mark[i * 2];
    }
    w->mark[w->marks++] = w->pos;
}

// Advance one packet, optionally just counting it on the way to a seek point.
// A block is also the smallest independently addressable unit for laced audio.
static int advance(decoder_t *d, web_t *w, bool count)
{
    audio_block_t *b = &w->block;
    audio_stream_t *s = &w->stream;
    if (b->next == b->count)
    {
        remember(w);
        int result = s->track ? matroska_block(d, s, &w->pos, b) : nx_block(d, s, &w->pos, b);
        if (result <= 0) return result;
    }
    unsigned index = b->next++, bytes = b->size[index];
    uint8_t head[2], *packet = count ? head : w->packet;
    unsigned read = count && bytes > 2 ? 2 : bytes;
    if (!get_bytes(d, b->data, packet, read)) return -1;
    b->data += bytes;
    unsigned frames;
    if (s->vorbis)
    {
        unsigned quarter = vorbis_block(s->vorbis, packet[0]) / 4;
        if (!quarter) return -1;
        frames = w->pos.overlap ? w->pos.overlap + quarter : 0;
        w->pos.overlap = quarter;
    }
    else
    {
        frames = opus_state_frames(packet, read);
        if (!frames || frames > OPUS_MAX) return -1;
    }
    unsigned before = !index && b->padding < 0 ? -b->padding : 0;
    unsigned after = b->next == b->count && b->padding > 0 ? b->padding : 0;
    if (before + after > frames) return -1;
    uint64_t first = w->pos.frame;
    w->pos.frame += frames - before - after;
    if (count) return 1;
    int got;
    if (s->vorbis)
    {
        memset(packet + bytes, 0, VORBIS_PAD);
        got = vorbis_decode(s->vorbis, packet, bytes, (int32_t *)w->pcm);
        // The first Vorbis packet at a checkpoint only restores the overlap.
        if (!got && w->pos.frame <= w->goal) return 1;
    }
    else got = opus_state_decode(w->opus, packet, bytes, (int16_t *)w->pcm, OPUS_MAX);
    if (got < 0 || (unsigned)got != frames) return -1;
    if (w->pos.frame <= w->goal) return 1;
    w->used = before + (first < w->goal ? (unsigned)(w->goal - first) : 0);
    w->have = frames - after;
    if (s->limit && w->pos.frame > s->limit + s->skip)
    {
        uint64_t cut = w->pos.frame - (s->limit + s->skip);
        w->have -= cut < w->have ? (unsigned)cut : w->have;
    }
    return 1;
}

static int fill(decoder_t *d, web_t *w)
{
    unsigned interval = 0;
    while (!w->ended && w->used >= w->have)
    {
        const audio_stream_t *s = &w->stream;
        if (s->limit && w->pos.frame >= s->limit + s->skip) break;
        if (++interval == 16)
        {
            interval = 0;
            if (!decoder_continue())
            {
                // A cancelled seek is reported at the position reached.
                // A subsequent read must not keep scanning to the old goal.
                if (w->goal > w->pos.frame)
                    w->goal = w->pos.frame > s->skip ? w->pos.frame : s->skip;
                break;
            }
        }
        int result = advance(d, w, w->pos.frame + PREROLL < w->goal);
        if (result <= 0)
        {
            w->ended = true;
            return result;
        }
    }
    return w->have > w->used;
}

static uint64_t web_seek(decoder_t *d, uint64_t frame)
{
    web_t *w = d->priv;
    audio_stream_t *s = &w->stream;
    if (s->limit && frame > s->limit) frame = s->limit;
    if (frame > UINT64_MAX - s->skip) frame = UINT64_MAX - s->skip;
    w->goal = frame + s->skip;
    unsigned i = w->marks - 1;
    while (i && w->mark[i].frame + PREROLL > w->goal) i--;
    w->pos = w->mark[i];
    w->block.count = w->block.next = 0;
    w->used = w->have = 0;
    w->ended = false;
    if (s->vorbis) vorbis_restart(s->vorbis);
    else opus_state_restart(w->opus);
    if (frame && fill(d, w) <= 0 && w->pos.frame < frame + s->skip)
        return w->pos.frame > s->skip ? w->pos.frame - s->skip : 0;
    return frame;
}

static int web_read(decoder_t *d, void *out, int max)
{
    web_t *w = d->priv;
    int result = fill(d, w);
    if (result <= 0) return result;
    unsigned n = w->have - w->used;
    if (n > (unsigned)max) n = max;
    memcpy(out, w->pcm + w->used * w->width, n * w->width);
    w->used += n;
    return n;
}

static int web_read16(decoder_t *d, int16_t *out, int max) { return web_read(d, out, max); }
static int web_read32(decoder_t *d, int32_t *out, int max) { return web_read(d, out, max); }
static const decoder_ops_t opus_packets = {.read16 = web_read16, .close = close_stream, .seek = web_seek};

static bool web_open(decoder_t *d, track_info_t *info)
{
    uint8_t sig[4];
    if (!get_bytes(d, 0, sig, 4)) return false;
    web_t *w = d->priv = calloc(1, sizeof(*w));
    if (!w) return false;
    audio_stream_t *s = &w->stream;
    if (be32(sig) == 0x1a45dfa3)
    {
        if (!matroska_open(d, info, s)) return false;
    }
    else if (!nx_open(d, s)) return false;
    if (!s->vorbis && !HAVE_OPUS) return false;
    w->pos.at = s->first;
    w->mark[w->marks++] = w->pos;
    w->spacing = s->rate / 2;
    // Short tracks get an exact sample count even when the muxer supplies
    // no duration. For long streams without a duration, sample a bounded
    // prefix. This is a UI hint only, never an end marker or a seek index.
    unsigned budget = !d->probing && s->end - s->first <= SHORT_TRACK ? 8192 : s->duration ? 1 : 32;
    for (unsigned i = 0; i < budget; i++)
    {
        int result = advance(d, w, true);
        if (result < 0 || (!result && w->pos.frame <= s->skip)) return false;
        if (!result)
        {
            uint64_t frames = w->pos.frame - s->skip;
            if (s->limit > frames) return false;
            if (!s->limit) s->limit = frames;
            s->duration = s->limit;
            break;
        }
        if ((i & 127) == 127 && !decoder_continue()) return false;
    }
    if (!s->duration && w->pos.frame && w->pos.at > s->first)
    {
        uint64_t estimate = w->pos.frame * (s->end - s->first) / (w->pos.at - s->first);
        if (estimate > s->skip) s->duration = estimate - s->skip;
    }
    info->channels = s->channels;
    info->rate = s->rate;
    info->bits = s->vorbis ? 24 : 16;
    info->total_frames = s->duration;
    info->vbr = true;
    info->gapless = s->limit && (s->track || s->skip);
    strcpy(info->codec, s->vorbis ? "VORBIS" : "OPUS");
    if (d->probing) return true;
    if (!s->vorbis)
    {
        w->opus = opus_state_open(s->channels);
        if (!w->opus) return false;
        if (s->gain) opus_state_gain(w->opus, s->gain);
        d->ops = &opus_packets;
    }
    w->width = s->channels * (s->vorbis ? 4 : 2);
    w->packet = malloc(s->vorbis ? VORBIS_BYTES + VORBIS_PAD : OPUS_BYTES);
    w->pcm = malloc(w->width * (s->vorbis ? vorbis_max_frames(s->vorbis) : OPUS_MAX));
    if (!w->packet || !w->pcm) return false;
    web_seek(d, 0);
    return true;
}

const decoder_ops_t web_ops = {
    .open = web_open, .probe = web_open, .read = web_read32, .seek = web_seek, .close = close_stream
};
