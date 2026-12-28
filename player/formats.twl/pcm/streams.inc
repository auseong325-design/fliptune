// A checkpoint always describes the next complete frame to decode. Keep
// partial AUD packets and HCOM words, so even a large packet can be resumed.
enum { STREAM_FRAMES = 512, MARKS = 64, HCOM_DEPTH = 32 };

typedef struct {
    uint32_t frame, at;          // Frame and byte offsets relative to the stream
    int value[2];
    union {
        struct { uint32_t word, sum, bits; };     // HCOM
        struct {
            int index[2];                        // IMA step indices
            uint16_t packed, remaining;          // AUD bytes and frames left
            bool stored;
        };
    };
} pcm_cursor_t;

typedef struct pcm_stream {
    pcm_cursor_t cursor, mark[MARKS];
    uint32_t spacing, marks;
    int16_t samples[STREAM_FRAMES * 2];
    uint8_t scratch[STREAM_FRAMES * 4];
    uint16_t tree[][2];          // HCOM only
} pcm_stream_t;

static bool aud_header(const pcm_t *s, pcm_cursor_t *c, const uint8_t *h)
{
    unsigned bytes = le16(h), out = le16(h + 2);
    if (le32(h + 4) != 0xdeaf || !bytes || !out || out % s->block ||
        bytes + 8 > s->bytes - c->at) return false;
    unsigned frames = out / s->block;
    bool last = bytes + 8 == s->bytes - c->at;
    // The early SND1 header needs one pass to establish s->frames.
    if (s->frames && (frames > s->frames - c->frame || last != (frames == s->frames - c->frame))) return false;
    c->stored = bytes == out;
    if (s->code == AUD_IMA)
    {
        // Each channel gets one byte per pair of frames. The last high
        // nibble may be padding when the sample count is odd.
        if ((!last && (frames & 1)) || bytes != ((frames + 1) / 2) * s->in) return false;
    }
    else if (s->code == AUD_SND1)
    {
        if (out > bytes * 64) return false;
        c->value[0] = 128;
    }
    else if (!c->stored) return false;
    c->packed = bytes;
    c->remaining = frames;
    c->at += 8;
    return true;
}

// SND1 commands produce 1..256 samples. Stop between commands so a read
// never needs a buffer the size of the whole uncompressed packet.
static unsigned snd1(pcm_cursor_t *c, const uint8_t *p, unsigned bytes, int16_t *out)
{
    static const int8_t delta[16] = {-9,-8,-6,-5,-4,-3,-2,-1,0,1,2,3,4,5,6,8};
    unsigned i = 0, made = 0;
    int x = c->value[0];
    while (i < bytes)
    {
        unsigned op = p[i], count = (op & 63) + 1, mode = op >> 6;
        bool single = mode == 2 && (op & 32);
        unsigned need = mode == 3 || single ? 0 : count;
        unsigned n = mode == 0 ? 4 * count : mode == 1 ? 2 * count : single ? 1 : count;
        if (n > c->remaining - made) return 0;
        if (made + n > STREAM_FRAMES) break;
        i++;
        if (need > bytes - i) return 0;
        for (unsigned k = 0; k < n; k++)
        {
            if (mode == 0) x += (int)(p[i + k / 4] >> (2 * (k & 3)) & 3) - 2;
            if (mode == 1) x += delta[p[i + k / 2] >> (4 * (k & 1)) & 15];
            if (mode == 2) x = single ? x + (int)((op & 31) ^ 16) - 16 : p[i + k];
            x = x < 0 ? 0 : x > 255 ? 255 : x;
            out[made++] = (x - 128) * 256;
        }
        i += need;
    }
    c->value[0] = x;
    c->at += i;
    c->packed -= i;
    return made;
}

static unsigned aud_block(decoder_t *d, pcm_t *s, pcm_cursor_t *c)
{
    pcm_stream_t *e = s->stream;
    if (!c->remaining)
    {
        uint8_t h[8];
        if (s->bytes - c->at < 8 || dio_read(d, h, 8) != 8 || !aud_header(s, c, h)) return 0;
    }
    unsigned n = c->remaining < STREAM_FRAMES ? c->remaining : STREAM_FRAMES;
    unsigned bytes = c->stored ? n * s->block : s->code == AUD_IMA ? ((n + 1) / 2) * s->in :
                     c->packed < 2 * n ? c->packed : 2 * n;
    if (bytes > c->packed) return 0;
    const uint8_t *p = dio_view(d, bytes, e->scratch);
    if (!p) return 0;
    if (!c->stored && s->code == AUD_SND1) n = snd1(c, p, bytes, e->samples);
    else
    {
        if (c->stored)
            for (unsigned i = 0; i < n * s->in; i++)
                e->samples[i] = s->valid == 8 ? (p[i] - 128) * 256 : (int16_t)le16(p + 2*i);
        else
            for (unsigned i = 0; i < n; i++)
                for (unsigned ch = 0; ch < s->in; ch++)
                {
                    unsigned v = p[(i / 2) * s->in + ch] >> (4 * (i & 1)) & 15;
                    // Westwood rounds the product once, unlike IMA WAVE.
                    int diff = ((v & 7) * 2 + 1) * ima_step[c->index[ch]] >> 3;
                    e->samples[i * s->in + ch] = ima_update(c->value + ch, c->index + ch, v, diff);
                }
        c->packed -= bytes;
        c->at += bytes;
    }
    c->remaining -= n;
    if ((c->packed == 0) != (c->remaining == 0)) return 0;
    return n;
}

static bool hcom_block(decoder_t *d, pcm_t *s, pcm_cursor_t *c, unsigned n)
{
    pcm_stream_t *e = s->stream;
    uint32_t bytes = s->bytes - c->at;
    if (bytes > sizeof(e->scratch)) bytes = sizeof(e->scratch);
    const uint8_t *p = bytes ? dio_view(d, bytes, e->scratch) : e->scratch;
    if (!p) return false;
    unsigned i = 0;
    if (!c->frame) e->samples[i++] = (c->value[0] - 128) * 256;
    for (; i < n; i++)
    {
        unsigned node = 0;
        // All branches were checked for depth and range at open.
        while (e->tree[node][0] < 0x8000)
        {
            if (!c->bits)
            {
                if (bytes < 4) return false;
                c->word = be32(p);
                c->sum -= c->word;
                c->bits = 32;
                p += 4;
                bytes -= 4;
                c->at += 4;
            }
            node = e->tree[node][c->word >> 31];
            c->word <<= 1;
            c->bits--;
        }
        int v = e->tree[node][1];
        c->value[0] = (s->code == HCOM_DELTA ? c->value[0] + v : v) & 255;
        e->samples[i] = (c->value[0] - 128) * 256;
    }
    return c->frame + n < s->frames || (c->at == s->bytes && !c->sum);
}

static inline int dpcm_sample(code_t code, int last, int8_t x)
{
    int step = code == SDX2 ? 2 * x * abs(x) : x * x * x / 64;
    return clip16(step + ((x & 1) ? last : 0));
}

static bool delta_block(decoder_t *d, pcm_t *s, pcm_cursor_t *c, unsigned n)
{
    pcm_stream_t *e = s->stream;
    unsigned bytes = s->code == FIB ? (n + 1) / 2 : n * s->in;
    if (bytes > s->bytes - c->at) return false;
    const uint8_t *p = dio_view(d, bytes, e->scratch);
    if (!p) return false;
    c->at += bytes;
    if (s->code == FIB)
    {
        static const int8_t fib[16] = {-34,-21,-13,-8,-5,-3,-2,-1,0,1,2,3,5,8,13,21};
        for (unsigned i = 0; i < n; i++)
        {
            unsigned v = p[i / 2] >> (i & 1 ? 0 : 4) & 15;
            c->value[0] = (uint8_t)(c->value[0] + fib[v]);
            e->samples[i] = (int8_t)c->value[0] * 256;
        }
    }
    else
    {
        for (unsigned i = 0; i < bytes; i++)
        {
            unsigned ch = i & (s->in - 1);
            e->samples[i] = c->value[ch] = dpcm_sample(s->code, c->value[ch], p[i]);
        }
    }
    return true;
}

// An even SDX2 or CBD2 code is an absolute sample. Most distant seeks need
// only the preceding sector. If either channel lacks a reset, replay from
// the checkpoint as usual, without exposing any partly reconstructed audio.
static bool sync_dpcm(decoder_t *d, pcm_t *s, uint32_t frame)
{
    unsigned bytes = 128 * s->in;
    pcm_cursor_t c = {.frame = frame, .at = frame * s->in};
    if (dio_seek(d, s->start + c.at - bytes, SEEK_SET)) return false;
    const uint8_t *p = dio_view(d, bytes, s->stream->scratch);
    if (!p) return false;
    for (unsigned ch = 0; ch < s->in; ch++)
    {
        unsigned i = bytes + ch;
        do {
            if (i < s->in) return false;
            i -= s->in;
        } while (p[i] & 1);
        for (; i < bytes; i += s->in) c.value[ch] = dpcm_sample(s->code, c.value[ch], p[i]);
    }
    s->stream->cursor = c;
    s->held_count = 0;
    return true;
}

static bool stream_block(decoder_t *d, pcm_t *s)
{
    pcm_stream_t *e = s->stream;
    pcm_cursor_t c = e->cursor;
    s->held_at = c.frame;
    s->held_count = 0;
    unsigned n = s->frames - c.frame;
    if (!n || dio_seek(d, s->start + c.at, SEEK_SET)) return false;
    if (n > STREAM_FRAMES) n = STREAM_FRAMES;
    if (s->code >= AUD_PCM) n = aud_block(d, s, &c);
    else if (s->code >= HCOM)
    {
        if (!hcom_block(d, s, &c, n)) return false;
    }
    else if (!delta_block(d, s, &c, n)) return false;
    if (!n) return false;
    s->held_count = n;
    c.frame += n;
    e->cursor = c;
    uint32_t last = e->mark[e->marks - 1].frame;
    if (e->marks < MARKS && c.frame > last && c.frame - last >= e->spacing)
        e->mark[e->marks++] = c;
    return true;
}

static int read_stream(decoder_t *d, pcm_t *s, int16_t *out, unsigned n)
{
    if (s->pos - s->held_at >= s->held_count && !stream_block(d, s))
    {
        decoder_bad_frames++;
        return -1;
    }
    unsigned at = s->pos - s->held_at;
    if (n > s->held_count - at) n = s->held_count - at;
    memcpy(out, s->stream->samples + at * s->in, n * s->in * 2);
    s->pos += n;
    return n;
}

static uint32_t seek_stream(decoder_t *d, pcm_t *s, uint32_t frame)
{
    pcm_stream_t *e = s->stream;
    if (frame == s->frames || frame - s->held_at < s->held_count) return s->pos = frame;
    unsigned i = e->marks - 1;
    while (i && e->mark[i].frame > frame) i--;
    if (frame < e->cursor.frame || e->mark[i].frame > e->cursor.frame)
    {
        e->cursor = e->mark[i];
        s->held_count = 0;
    }
    if ((s->code == SDX2 || s->code == CBD2) && frame - e->cursor.frame > STREAM_FRAMES &&
        sync_dpcm(d, s, frame)) return s->pos = frame;
    while (e->cursor.frame < frame)
        if (!decoder_continue() || !stream_block(d, s)) return s->pos = e->cursor.frame;
    return s->pos = frame;
}
