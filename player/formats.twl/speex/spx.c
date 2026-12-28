// One Ogg Speex stream. All offsets are file offsets and all time positions
// count PCM frames, including the leading delay unless stated otherwise.
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "tags.h"
#include "speex/speex.h"
#include "speex/speex_callbacks.h"
#include "speex/speex_stereo.h"
#include "sb_celp.h"

enum {
    CONTINUED = 1, BOS = 2, EOS = 4, PAGE_MAX = 27 + 255 + 255 * 255,
    FRAME_MAX = 640, PACKET_MAX = 2048, FRAMES_MAX = 10, HISTORY = 64
};

typedef struct {
    uint32_t at, body, end, sequence;
    uint64_t granule;       // UINT64_MAX if no packet ends here
    uint8_t flags, count, lace[255];
} page_t;

typedef struct {
    uint32_t page;
    unsigned segment;
    uint64_t sample;
} anchor_t;

// The excitation noise and vocoder phase depend on all prior mode choices.
// Save this small part of the state at packet boundaries during playback.
// The filters themselves are rebuilt by decoding a short stretch on seek.
typedef struct {
    uint32_t index, page, seed[3];
    uint8_t segment, phase, dtx;
} history_t;

typedef struct {
    history_t history[HISTORY];
    SpeexBits bits;
    SpeexStereoState stereo;
    void *decoder;
    int16_t pcm[2 * FRAME_MAX];
} audio_t;

typedef struct {
    audio_t *audio;         // Not needed by library scans
    unsigned channels, frame, per_packet, delay, trim;
    uint32_t serial, last, interval, next_index;
    uint64_t total, position;
    anchor_t first;
    page_t page;
    unsigned segment, left; // Next lace and unread bytes in this part of a packet
    bool more, failed;
    unsigned remaining;     // Frames still encoded in bits
    unsigned used, have;    // Samples per channel in pcm
    uint8_t packet[PACKET_MAX], scratch[1024];
} spx_t;

static bool fail(decoder_t *d, const char *text)
{
    snprintf(d->error, sizeof(d->error), "%s", text);
    return false;
}

// The Ogg CRC is MSB first. A nibble table fits in 64 bytes.
static uint32_t checksum(uint32_t crc, const uint8_t *p, unsigned n)
{
    static const uint32_t table[16] = {
        0x00000000, 0x04c11db7, 0x09823b6e, 0x0d4326d9, 0x130476dc, 0x17c56b6b, 0x1a864db2, 0x1e475005,
        0x2608edb8, 0x22c9f00f, 0x2f8ad6d6, 0x2b4bcb61, 0x350c9b64, 0x31cd86d3, 0x3c8ea00a, 0x384fbdbd
    };
    while (n--)
    {
        crc ^= (uint32_t)*p++ << 24;
        crc = (crc << 4) ^ table[crc >> 28];
        crc = (crc << 4) ^ table[crc >> 28];
    }
    return crc;
}

// Verify a complete page without holding a second copy of its body. Leave
// the file positioned at the first payload byte for sequential reads.
static bool read_page(decoder_t *d, uint32_t at)
{
    spx_t *s = d->priv;
    page_t *p = &s->page;
    uint8_t h[27];
    if (at + sizeof(h) > (uint32_t)d->file_size || dio_seek(d, at, SEEK_SET) ||
        dio_read(d, h, sizeof(h)) != sizeof(h) || memcmp(h, "OggS", 5) || h[5] > 7 || !h[26]) return false;
    p->at = at;
    p->flags = h[5];
    p->sequence = le32(h + 18);
    p->granule = le64(h + 6);
    p->count = h[26];
    if (!at)
    {
        if (p->flags != BOS || p->sequence || p->granule) return false;
        s->serial = le32(h + 14);
    }
    else if ((p->flags & BOS) || le32(h + 14) != s->serial) return false;
    if (dio_read(d, p->lace, p->count) != p->count) return false;
    p->body = at + sizeof(h) + p->count;
    p->end = p->body;
    for (unsigned i = 0; i < p->count; i++) p->end += p->lace[i];
    if (p->end > (uint32_t)d->file_size || !!(p->flags & EOS) != (p->end == (uint32_t)d->file_size)) return false;

    uint32_t want = le32(h + 22);
    memset(h + 22, 0, 4);
    uint32_t crc = checksum(checksum(0, h, sizeof(h)), p->lace, p->count);
    for (unsigned left = p->end - p->body, blocks = 0; left;)
    {
        unsigned n = left < sizeof(s->scratch) ? left : sizeof(s->scratch);
        const uint8_t *data = dio_view(d, n, s->scratch);
        if (!data) return false;
        crc = checksum(crc, data, n);
        left -= n;
        if (left && !(++blocks & 3) && !decoder_continue()) return false;
    }
    s->segment = 0;
    return crc == want && !dio_seek(d, p->body, SEEK_SET);
}

// Find a page starting in [lo, hi). For a backwards lookup it must end
// exactly at 'end'. Never accept a magic string in a payload on its own.
static bool find_page(decoder_t *d, uint32_t lo, uint32_t hi, uint32_t end)
{
    spx_t *s = d->priv;
    while (lo < hi)
    {
        uint32_t n = hi - lo;
        if (n > sizeof(s->scratch) - 3) n = sizeof(s->scratch) - 3;
        if (dio_seek(d, lo, SEEK_SET) || dio_read(d, s->scratch, n + 3) != n + 3) return false;
        unsigned i = 0;
        for (; i < n; i++)
            if (s->scratch[i] == 'O' && !memcmp(s->scratch + i, "OggS", 4)) break;
        lo += i;
        if (i < n && read_page(d, lo++) && (!end || end == s->page.end)) return true;
        if (!decoder_continue()) return false;
    }
    return false;
}

static bool previous_page(decoder_t *d, uint32_t end)
{
    if (end < 28) return false;
    uint32_t lo = end > PAGE_MAX ? end - PAGE_MAX : 0;
    for (uint32_t hi = end - 27; hi > lo;)
    {
        uint32_t begin = hi - lo > 4096 ? hi - 4096 : lo;
        if (find_page(d, begin, hi, end)) return true;
        hi = begin;
    }
    return false;
}

static bool next_page(decoder_t *d, bool continuation)
{
    spx_t *s = d->priv;
    page_t *p = &s->page;
    uint32_t next = p->sequence + 1;
    return !(p->flags & EOS) && read_page(d, p->end) && p->sequence == next &&
           !!(p->flags & CONTINUED) == continuation;
}

// A packet may span pages. Large comments and optional header packets
// pass through this cursor without ever growing the audio packet buffer.
static bool span(decoder_t *d, bool continuation)
{
    spx_t *s = d->priv;
    page_t *p = &s->page;
    if (s->segment == p->count && !next_page(d, continuation)) return false;
    s->left = 0;
    do {
        unsigned n = p->lace[s->segment++];
        s->left += n;
        s->more = n == 255;
    } while (s->more && s->segment < p->count);
    return true;
}

static bool take(decoder_t *d, uint8_t *dst, uint32_t n)
{
    spx_t *s = d->priv;
    while (n)
    {
        if (!s->left && (!s->more || !decoder_continue() || !span(d, true) || !s->left)) return false;
        unsigned k = s->left < n ? s->left : n;
        if (dst)
        {
            if (dio_read(d, dst, k) != k) return false;
            dst += k;
        }
        else if (dio_seek(d, k, SEEK_CUR)) return false;
        s->left -= k;
        n -= k;
    }
    return true;
}

static bool finish_packet(decoder_t *d)
{
    spx_t *s = d->priv;
    for (;;)
    {
        if (!take(d, NULL, s->left)) return false;
        if (!s->more) return true;
        if (!decoder_continue() || !span(d, true)) return false;
    }
}

static int packet(decoder_t *d)
{
    spx_t *s = d->priv;
    unsigned n = 0;
    if (!span(d, false)) return -1;
    for (;;)
    {
        unsigned k = s->left;
        if (k > PACKET_MAX - n || !take(d, s->packet + n, k)) return -1;
        n += k;
        if (!s->more) return (int)n;
        if (!span(d, true)) return -1;
    }
}

static bool comments(decoder_t *d, track_info_t *info)
{
    spx_t *s = d->priv;
    uint8_t word[4], *text = s->packet;
    if (!span(d, false) || !take(d, word, 4) || !take(d, NULL, le32(word)) || !take(d, word, 4)) return false;
    for (uint32_t count = le32(word), i = 0; i < count && i < 512; i++)
    {
        if (!take(d, word, 4)) return false;
        uint32_t n = le32(word), head = n < 23 ? n : 23;
        if (!take(d, text, head)) return false;
        if (n > 23 && !info->art_size && !strncasecmp((char *)text, "METADATA_BLOCK_PICTURE=", 23))
        {
            if (!s->left && (!s->more || !span(d, true))) return false;
            info->art_page = s->page.at;
            info->art_offset = dio_tell(d);
            info->art_coding = ART_OGG_BASE64;
            info->art_size = n - 23;
            if (!take(d, NULL, n - 23)) return false;
        }
        else
        {
            unsigned keep = n < 1024 ? n : 1024;
            if (!take(d, text + head, keep - head) || !take(d, NULL, n - keep)) return false;
            format_comment(info, text, keep);
        }
    }
    return finish_packet(d);
}

static unsigned completions(const spx_t *s)
{
    unsigned n = 0;
    for (unsigned i = s->page.at == s->first.page ? s->first.segment : 0; i < s->page.count; i++)
        n += s->page.lace[i] < 255;
    return n;
}

// Even if the page ends in a partial packet, its granule names the end
// of the last complete one. Resume there so the partial packet is kept.
static anchor_t after_page(const spx_t *s)
{
    unsigned i = s->page.count;
    while (i && s->page.lace[i - 1] == 255) i--;
    return (anchor_t){s->page.at, i, s->page.granule + s->delay};
}

static bool restore(decoder_t *d, anchor_t a)
{
    spx_t *s = d->priv;
    if (!read_page(d, a.page) || a.segment > s->page.count) return false;
    unsigned offset = 0;
    for (unsigned i = 0; i < a.segment; i++) offset += s->page.lace[i];
    s->segment = a.segment;
    s->position = a.sample;
    s->next_index = (uint32_t)(s->position / s->interval) + 1;
    s->remaining = s->used = s->have = 0;
    return !dio_seek(d, offset, SEEK_CUR);
}

static void reset_audio(spx_t *s)
{
    audio_t *a = s->audio;
    speex_decoder_ctl(a->decoder, SPEEX_RESET_STATE, NULL);
    if (s->channels == 2)
    {
        speex_stereo_state_reset(&a->stereo);
        SpeexCallback stereo = {.callback_id = SPEEX_INBAND_STEREO,
                                .func = speex_std_stereo_request_handler, .data = &a->stereo};
        speex_decoder_ctl(a->decoder, SPEEX_SET_HANDLER, &stereo);
    }
}

// Only the last packet can be short. Xiph may put a terminator in place
// of each missing frame. Count the real frames with the decoder itself.
static unsigned last_frames(decoder_t *d, anchor_t start, unsigned packets)
{
    spx_t *s = d->priv;
    if (s->per_packet == 1) return 1;
    if (!restore(d, start)) return 0;
    while (--packets)
        if (packet(d) <= 0) return 0;
    int bytes = packet(d);
    if (bytes <= 0) return 0;
    audio_t *a = s->audio;
    speex_bits_set_bit_buffer(&a->bits, s->packet, bytes);
    for (unsigned i = 0; i < s->per_packet; i++)
    {
        int result = speex_decode_int(a->decoder, &a->bits, a->pcm);
        if (result == -1 && !a->bits.overflow) return i;
        if (result || a->bits.overflow || !decoder_continue()) return 0;
    }
    return s->per_packet;
}

static bool duration(decoder_t *d)
{
    spx_t *s = d->priv;
    const page_t *p = &s->page;
    // A first non-final audio page tells us the encoder lookahead.
    // A single-page file has only the final position, which also trims
    // padding. In that case use the v4 defaults including the QMF delay.
    unsigned n = completions(s);
    while (!n)
    {
        if (p->end - s->first.page > PACKET_MAX + PAGE_MAX || !next_page(d, true)) return false;
        n = completions(s);
    }
    unsigned packet_frames = s->frame * s->per_packet;
    if (p->flags & EOS) s->delay = s->frame == 160 ? 40 : s->frame == 320 ? 143 : 349;
    else
    {
        uint32_t decoded = n * packet_frames;
        if (p->granule > decoded || decoded - p->granule >= s->frame) return false;
        s->delay = decoded - p->granule;
        if (!previous_page(d, d->file_size)) return false;
    }
    s->last = p->at;
    s->total = p->granule;
    n = completions(s);
    if (!(p->flags & EOS) || !n || p->lace[p->count - 1] == 255 || !s->total ||
        s->total > (uint64_t)d->file_size * 2 * s->frame) return false;
    if (d->probing) return true;

    anchor_t tail = s->first;
    while (p->at > s->first.page)
    {
        uint32_t sequence = p->sequence;
        if (!previous_page(d, p->at) || p->sequence + 1 != sequence || p->at < s->first.page) return false;
        if (completions(s))
        {
            if (p->granule >= s->total) return false;
            tail = after_page(s);
            break;
        }
        if (s->last - p->end > PACKET_MAX + PAGE_MAX) return false;
    }
    unsigned final = last_frames(d, tail, n);
    uint64_t decoded = tail.sample + (n - 1) * packet_frames + final * s->frame;
    if (!final || decoded < s->total || decoded - s->total > packet_frames + s->delay) return false;
    // Some muxers omit the encoder flush. Keep the granule duration, but
    // never discard more at the start than the actual packet count permits.
    int lookahead = 0;
    speex_decoder_ctl(s->audio->decoder, SPEEX_GET_LOOKAHEAD, &lookahead);
    s->trim = s->delay + lookahead;
    if (s->trim > decoded - s->total) s->trim = decoded - s->total;
    return true;
}

static bool spx_open(decoder_t *d, track_info_t *info)
{
    spx_t *s = d->priv = calloc(1, sizeof(*s));
    if (!s) return fail(d, "Out of memory");
    if (!read_page(d, 0)) return fail(d, "Damaged Ogg header");
    int bytes = packet(d);
    const uint8_t *h = s->packet;
    if (bytes < 80 || memcmp(h, "Speex   ", 8) || le32(h + 32) != (unsigned)bytes)
        return fail(d, "Not an Ogg Speex file");

    unsigned mode = le32(h + 40), extra = le32(h + 68);
    s->channels = le32(h + 48);
    s->frame = le32(h + 56);
    s->per_packet = le32(h + 64);
    if (mode >= SPEEX_NB_MODES || le32(h + 28) > 1 || le32(h + 44) != 4 ||
        le32(h + 36) != (8000u << mode) || s->frame != (160u << mode) ||
        !s->channels || s->channels > 2 || !s->per_packet || s->per_packet > FRAMES_MAX || extra > 16)
        return fail(d, "Unsupported Speex stream");

    // A checkpoint about every half second, always between packets.
    s->interval = (25 + s->per_packet - 1) / s->per_packet * s->per_packet * s->frame;
    strcpy(info->codec, "Speex");
    info->channels = s->channels;
    info->bits = 16;
    info->rate = le32(h + 36);
    info->vbr = le32(h + 60) != 0;
    unsigned bitrate = le32(h + 52);
    if (!info->vbr && bitrate >= 1000 && bitrate <= 100000) info->kbps = (bitrate + 500) / 1000;

    if (!comments(d, info)) return fail(d, "Damaged Speex comments");
    for (unsigned i = 0; i < extra; i++)
        if (!span(d, false) || !finish_packet(d)) return fail(d, "Damaged Speex header");
    if (s->segment == s->page.count && !next_page(d, false)) return fail(d, "No Speex audio");
    s->first = (anchor_t){s->page.at, s->segment, 0};
    if (!d->probing)
    {
        s->audio = calloc(1, sizeof(*s->audio));
        if (!s->audio || !(s->audio->decoder = speex_decoder_init(speex_mode_list[mode])))
            return fail(d, "Out of memory");
    }
    if (!duration(d)) return fail(d, "Damaged Speex stream");
    info->total_frames = s->total;
    if (d->probing) return true;
    reset_audio(s);
    return restore(d, s->first) || fail(d, "Damaged Ogg page");
}

static void spx_close(decoder_t *d)
{
    spx_t *s = d->priv;
    if (s->audio && s->audio->decoder) speex_decoder_destroy(s->audio->decoder);
    free(s->audio);
    free(s);
}

static void noise_history(spx_t *s, history_t *h, bool restore_state)
{
    void *state = s->audio->decoder;
    unsigned i = 0;
    for (unsigned n = s->frame; n > NB_FRAME_SIZE; n >>= 1, i++)
    {
        SBDecState *band = state;
        if (restore_state) band->seed = h->seed[i];
        else h->seed[i] = band->seed;
        state = band->st_low;
    }
    DecState *nb = state;
    if (restore_state)
    {
        nb->seed = h->seed[i];
        nb->voc_offset = h->phase;
        nb->dtx_enabled = h->dtx;
    }
    else
    {
        h->seed[i] = nb->seed;
        h->phase = nb->voc_offset;
        h->dtx = nb->dtx_enabled;
    }
}

static bool decode_frame(decoder_t *d)
{
    spx_t *s = d->priv;
    audio_t *a = s->audio;
    if (!s->remaining)
    {
        if (s->position == (uint64_t)s->next_index * s->interval)
        {
            history_t *h = &a->history[s->next_index % HISTORY];
            h->index = s->next_index++;
            h->page = s->page.at;
            h->segment = s->segment;
            noise_history(s, h, false);
        }
        int bytes = packet(d);
        if (bytes <= 0) return false;
        speex_bits_set_bit_buffer(&a->bits, s->packet, bytes);
        s->remaining = s->per_packet;
    }
    if (speex_decode_int(a->decoder, &a->bits, a->pcm) || a->bits.overflow) return false;
    if (s->channels == 2) speex_decode_stereo_int(a->pcm, s->frame, &a->stereo);
    s->remaining--;
    s->used = 0;
    s->have = s->frame;
    return true;
}

static int spx_read16(decoder_t *d, int16_t *out, int max_frames)
{
    spx_t *s = d->priv;
    uint64_t end = s->total + s->trim;
    if (s->failed) return -1;
    if (s->position >= end) return 0;
    while (s->used == s->have)
    {
        if (!decode_frame(d))
        {
            s->failed = true;
            decoder_bad_frames++;
            return -1;
        }
        if (s->position < s->trim)
        {
            unsigned skip = s->trim - s->position;
            s->used = skip < s->have ? skip : s->have;
            s->position += s->used;
        }
    }
    unsigned n = s->have - s->used;
    if (n > (unsigned)max_frames) n = max_frames;
    if (n > end - s->position) n = end - s->position;
    if (out) memcpy(out, s->audio->pcm + s->used * s->channels, n * s->channels * sizeof(*out));
    s->used += n;
    s->position += n;
    return n;
}

// Bisect by page positions. A page cut in the middle by a guess still
// belongs to the lower interval. Finish on exact boundaries from 'lo'.
static bool locate(decoder_t *d, uint64_t start, anchor_t *best)
{
    spx_t *s = d->priv;
    uint32_t lo = s->first.page, hi = s->last;
    page_t *p = &s->page;
    *best = s->first;
    if (start <= s->delay) return true;
    uint64_t wanted = start - s->delay;
    while (hi - lo > 8192)
    {
        uint32_t mid = lo + (hi - lo) / 2;
        if (!find_page(d, mid, hi, 0) || p->granule > wanted)
            hi = mid;
        else
        {
            if (completions(s)) *best = after_page(s);
            lo = p->end;
            if (lo >= hi) break;
        }
        if (!decoder_continue()) return false;
    }
    while (lo < hi)
    {
        if (!read_page(d, lo) || !decoder_continue()) return false;
        if (completions(s))
        {
            if (p->granule > wanted) break;
            *best = after_page(s);
        }
        lo = p->end;
    }
    return true;
}

static uint64_t played(const spx_t *s)
{
    return s->position > s->trim ? s->position - s->trim : 0;
}

static uint64_t spx_seek(decoder_t *d, uint64_t frame)
{
    spx_t *s = d->priv;
    if (frame >= s->total)
    {
        s->position = s->total + s->trim;
        s->failed = false;
        return s->total;
    }
    // Allow about 750 ms to rebuild prediction filters after a jump.
    // Exact loops can replay the entire history, including the noise seed.
    uint64_t raw = frame + s->trim;
    unsigned preroll = 38 * s->frame, step = s->frame * s->per_packet;
    uint64_t start = !d->exact_seek && raw > preroll ? raw - preroll : 0;
    if (d->exact_seek || s->failed || played(s) > frame || s->position < start)
    {
        uint32_t index = start / s->interval;
        history_t *h = &s->audio->history[index % HISTORY];
        bool saved = index && h->index == index;
        anchor_t a = {h->page, h->segment, (uint64_t)index * s->interval};
        if ((!saved && !locate(d, start, &a)) || !restore(d, a))
        {
            s->failed = true;
            return played(s);
        }
        reset_audio(s);
        s->failed = false;
        if (saved) noise_history(s, h, true);
        // Count whole packets without synthesizing the audio before preroll.
        while (index && !saved && s->position + step <= start)
        {
            if (packet(d) <= 0)
            {
                s->failed = true;
                decoder_bad_frames++;
                return played(s);
            }
            s->position += step;
            if (!decoder_continue()) return played(s);
        }
        s->next_index = (uint32_t)(s->position / s->interval) + 1;
    }
    while (played(s) < frame)
    {
        uint64_t left = frame - played(s);
        int n = left < s->frame ? (int)left : (int)s->frame;
        if (spx_read16(d, NULL, n) <= 0 || !decoder_continue()) break;
    }
    return played(s);
}

const decoder_ops_t speex_ops = {
    .open = spx_open, .read16 = spx_read16, .seek = spx_seek, .close = spx_close
};
