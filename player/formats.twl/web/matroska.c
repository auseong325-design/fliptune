// Matroska audio and audio-only WebM. RFC 8794 and RFC 9559.
// Traverse each level within its parent. Nested unknown-sized elements are
// only meaningful for a streaming Segment and its Clusters.
#include <stdlib.h>
#include <string.h>
#include "packets.h"

enum {
    EBML = 0x1a45dfa3, SEGMENT = 0x18538067, INFO = 0x1549a966, TRACKS = 0x1654ae6b,
    TAGS = 0x1254c367, CLUSTER = 0x1f43b675, SIMPLE = 0xa3, GROUP = 0xa0, BLOCK = 0xa1
};

typedef struct { uint32_t id, data, end; bool unknown; } element_t;

static unsigned width(uint8_t first)
{
    return first ? (unsigned)__builtin_clz((unsigned)first) - 23 : 0;
}

static uint64_t number(const uint8_t *buf, unsigned bytes)
{
    uint64_t n = 0;
    while (bytes--) n = (n << 8) | *buf++;
    return n;
}

static bool element(decoder_t *d, uint32_t at, uint32_t end, element_t *e)
{
    uint8_t h[12];
    if (at >= end || end - at < 2) return false;
    unsigned bytes = end - at < sizeof(h) ? end - at : sizeof(h);
    if (!get_bytes(d, at, h, bytes)) return false;
    unsigned key = width(h[0]);
    if (!key || key > 4 || key >= bytes) return false;
    unsigned len = width(h[key]);
    if (!len || len + key > bytes) return false;
    e->id = number(h, key);
    e->data = at + key + len;
    uint64_t mask = (UINT64_C(1) << (7 * len)) - 1;
    uint64_t size = number(h + key, len) & mask;
    e->unknown = size == mask;
    if (e->unknown)
    {
        if (e->id != CLUSTER && e->id != SEGMENT) return false;
        e->end = end;
        return true;
    }
    if (size > end - e->data) return false;
    e->end = e->data + size;
    return true;
}

static uint64_t integer(decoder_t *d, const element_t *e)
{
    uint8_t h[8];
    unsigned bytes = e->end - e->data;
    if (bytes > 8 || (bytes && !get_bytes(d, e->data, h, bytes))) return UINT64_MAX;
    return number(h, bytes);
}

static bool text(decoder_t *d, const element_t *e, char *out, unsigned room)
{
    unsigned n = e->end - e->data;
    if (n >= room) n = room - 1;
    out[n] = 0;
    return !n || get_bytes(d, e->data, out, n);
}

static bool overview(decoder_t *d, track_info_t *info, const element_t *parent, double *seconds)
{
    element_t e;
    double ticks = 0;
    uint64_t scale = 1000000;
    unsigned left = 128;
    for (uint32_t at = parent->data; at < parent->end; at = e.end)
    {
        if (!left-- || !element(d, at, parent->end, &e)) return false;
        switch (e.id)
        {
        case 0x2ad7b1:
            scale = integer(d, &e);
            if (!scale || scale > 1000000000) return false;
            break;
        case 0x4489:
            if (e.end - e.data == 4)
            {
                float f;
                uint32_t bits = integer(d, &e);
                memcpy(&f, &bits, 4);
                ticks = f;
            }
            else if (e.end - e.data == 8)
            {
                uint64_t bits = integer(d, &e);
                memcpy(&ticks, &bits, 8);
            }
            if (!(ticks >= 0 && ticks < 1e16)) return false;
            break;
        case 0x7ba9:
        {
            char title[TAG_LEN];
            if (!text(d, &e, title, sizeof(title))) return false;
            format_tag(info, "TITLE", TEXT_UTF8, title, strlen(title));
            break;
        }
        }
    }
    *seconds = ticks * scale * 1e-9;
    return *seconds < 1e7;
}

// Ignore nested or binary tags. A malformed optional tag must not block audio.
static void tags(decoder_t *d, track_info_t *info, const element_t *parent)
{
    element_t t, item, e;
    unsigned left = 512;
    for (uint32_t at = parent->data; at < parent->end; at = t.end)
    {
        if (!left-- || !element(d, at, parent->end, &t)) return;
        if (t.id != 0x7373) continue;
        for (uint32_t sub = t.data; sub < t.end; sub = item.end)
        {
            if (!left-- || !element(d, sub, t.end, &item)) return;
            if (item.id != 0x67c8) continue;
            char key[48] = "", val[TAG_LEN] = "";
            for (uint32_t i = item.data; i < item.end; i = e.end)
            {
                if (!left-- || !element(d, i, item.end, &e)) return;
                if (e.id == 0x45a3 && !text(d, &e, key, sizeof(key))) return;
                if (e.id == 0x4487 && !text(d, &e, val, sizeof(val))) return;
            }
            if (*key && *val) format_tag(info, key, TEXT_UTF8, val, strlen(val));
        }
    }
}

static bool xiph_length(decoder_t *d, uint32_t *at, uint32_t end, uint32_t *length)
{
    uint8_t byte;
    uint32_t n = 0;
    do {
        if (*at >= end || n > 1024 * 1024 || !get_bytes(d, (*at)++, &byte, 1)) return false;
        n += byte;
    } while (byte == 255);
    *length = n;
    return true;
}

static bool vorbis_headers(decoder_t *d, track_info_t *info, audio_stream_t *s, const element_t *priv)
{
    uint8_t id[30], marker[7];
    uint32_t at = priv->data, end = priv->end, first, comments;
    if (end - at < 47 || !get_bytes(d, at++, marker, 1) || marker[0] != 2 ||
        !xiph_length(d, &at, end, &first) || first != 30 ||
        !xiph_length(d, &at, end, &comments) || comments < 7 || end - at < first + comments ||
        !get_bytes(d, at, id, first) || memcmp(id, "\1vorbis", 7) || le32(id + 7) ||
        !id[11] || id[11] > 2 || !(id[29] & 1)) return false;
    s->channels = id[11];
    s->rate = le32(id + 12);
    if (s->rate < 8000 || s->rate > 96000) return false;
    at += first;
    if (!get_bytes(d, at, marker, 7) || memcmp(marker, "\3vorbis", 7)) return false;
    format_comments(d, info, comments - 7);
    at += comments;
    unsigned bytes = end - at;
    if (bytes < 8 || bytes > 128 * 1024) return false;
    uint8_t *setup = calloc(1, bytes + VORBIS_PAD);
    if (!setup) return false;
    if (get_bytes(d, at, setup, bytes) && !memcmp(setup, "\5vorbis", 7))
    {
        const char *error = NULL;
        s->vorbis = vorbis_open(id, setup, bytes, &error);
        if (!s->vorbis && error) snprintf(d->error, sizeof(d->error), "%s", error);
    }
    free(setup);
    return s->vorbis != NULL;
}

static bool entry(decoder_t *d, track_info_t *info, audio_stream_t *s, const element_t *parent)
{
    element_t e, priv = {0};
    uint64_t type = 0, number = 0, delay = 0;
    bool encoded = false, enabled = true;
    char codec[16] = "";
    unsigned left = 128;
    for (uint32_t at = parent->data; at < parent->end; at = e.end)
    {
        if (!left-- || !element(d, at, parent->end, &e)) return false;
        switch (e.id)
        {
        case 0x83: type = integer(d, &e); break;
        case 0xb9: enabled = integer(d, &e) != 0; break;
        case 0xd7: number = integer(d, &e); break;
        case 0x86: if (!text(d, &e, codec, sizeof(codec))) return false; break;
        case 0x63a2: priv = e; break;
        case 0x56aa: delay = integer(d, &e); break;
        case 0x6d80: encoded = true; break;
        case 0x23314f:
            // TrackTimestampScale defaults to 1.0, sometimes stored explicitly.
            if (!((e.end - e.data == 4 && integer(d, &e) == 0x3f800000) ||
                  (e.end - e.data == 8 && integer(d, &e) == UINT64_C(0x3ff0000000000000))))
                encoded = true;
            break;
        }
    }
    if (!enabled) return true;
    if (type != 2) return type != 1;
    if (encoded || s->track || !number || number > UINT32_MAX || delay > 1000000000) return false;
    s->track = number;
    if (!strcmp(codec, "A_VORBIS")) return !delay && vorbis_headers(d, info, s, &priv);
    uint8_t h[19];
    if (strcmp(codec, "A_OPUS") || priv.end - priv.data < 19 || !get_bytes(d, priv.data, h, 19) ||
        memcmp(h, "OpusHead", 8) || h[8] > 15 || !h[9] || h[9] > 2 || h[18]) return false;
    s->channels = h[9];
    s->rate = 48000;
    s->skip = delay ? (delay * 48000 + 500000000) / 1000000000 : le16(h + 10);
    s->gain = (int16_t)le16(h + 16);
    return true;
}

bool matroska_open(decoder_t *d, track_info_t *info, audio_stream_t *s)
{
    element_t e, sub;
    uint32_t size = d->file_size;
    if (!element(d, 0, size, &e) || e.id != EBML || e.end > 4096) return false;
    char doc[16] = "";
    for (uint32_t i = e.data; i < e.end; i = sub.end)
    {
        if (!element(d, i, e.end, &sub)) return false;
        if (sub.id == 0x4282 && !text(d, &sub, doc, sizeof(doc))) return false;
    }
    if (strcmp(doc, "matroska") && strcmp(doc, "webm")) return false;
    unsigned left = 512;
    do {
        if (!left-- || !element(d, e.end, size, &e)) return false;
    } while (e.id == 0xec || e.id == 0xbf);
    if (e.id != SEGMENT) return false;
    s->end = e.end;
    double seconds = 0;
    for (uint32_t at = e.data; at < s->end; at = e.end)
    {
        if (!left-- || !element(d, at, s->end, &e)) return false;
        if (e.id == INFO && !overview(d, info, &e, &seconds)) return false;
        if (e.id == TAGS) tags(d, info, &e);
        if (e.id == TRACKS)
        {
            for (uint32_t i = e.data; i < e.end; i = sub.end)
            {
                if (!left-- || !element(d, i, e.end, &sub)) return false;
                if (sub.id == 0xae && !entry(d, info, s, &sub)) return false;
            }
        }
        if (e.id == CLUSTER)
        {
            if (!s->track) return false;
            s->first = at;
            uint64_t length = (uint64_t)(seconds * s->rate + 0.5);
            if (length > s->skip) s->duration = length - s->skip;
            return true;
        }
        if (!decoder_continue()) return false;
    }
    return false;
}

// Read a VINT_VALUE, stripping the length marker. For signed differences
// between lace sizes, shift the range by 2^(7n-1)-1 as in RFC 9559 §10.3.
static bool vint(decoder_t *d, uint32_t *at, uint32_t end, int64_t *value, bool delta)
{
    uint8_t h[8];
    unsigned bytes = end - *at < 8 ? end - *at : 8;
    if (!bytes || !get_bytes(d, *at, h, bytes)) return false;
    unsigned n = width(h[0]);
    if (!n || n > bytes) return false;
    h[0] ^= 0x80 >> (n - 1);
    *value = number(h, n);
    if (delta) *value -= (INT64_C(1) << (7 * n - 1)) - 1;
    *at += n;
    return true;
}

static bool lace(decoder_t *d, audio_block_t *b, uint32_t at, uint32_t end, unsigned type, unsigned max)
{
    uint8_t count = 0;
    if (type && (at >= end || !get_bytes(d, at++, &count, 1) || !count)) return false;
    b->count = count + 1;
    b->next = 0;
    uint32_t used = 0;
    if (type == 2 && (end - at) % b->count) return false;
    for (unsigned i = 0; i < count; i++)
    {
        uint32_t size;
        if (type == 1)
        {
            if (!xiph_length(d, &at, end, &size)) return false;
        }
        else if (type == 2) size = (end - at) / b->count;
        else
        {
            int64_t n;
            if (!vint(d, &at, end, &n, i != 0)) return false;
            if (i) n += b->size[i - 1];
            if (n <= 0 || n > max) return false;
            size = n;
        }
        if (!size || size > max || used + size >= end - at) return false;
        b->size[i] = size;
        used += size;
    }
    if (end - at <= used || end - at - used > max) return false;
    b->size[count] = end - at - used;
    b->data = at;
    return true;
}

static int unpack(decoder_t *d, const audio_stream_t *s, const element_t *e, audio_block_t *b)
{
    element_t block = *e;
    b->padding = 0;
    if (e->id == GROUP)
    {
        unsigned left = 64;
        element_t child;
        for (uint32_t i = e->data; i < e->end; i = child.end)
        {
            if (!left-- || !element(d, i, e->end, &child)) return -1;
            if (child.id == BLOCK)
            {
                if (block.id == BLOCK) return -1;
                block = child;
            }
            if (child.id == 0xa4) return -1; // CodecState change
            if (child.id == 0x75a2)
            {
                unsigned n = child.end - child.data;
                if (!n || n > 8) return -1;
                unsigned shift = 64 - 8 * n;
                int64_t ns = (int64_t)(integer(d, &child) << shift) >> shift;
                if (ns < -1000000000 || ns > 1000000000) return -1;
                b->padding = (ns * s->rate + (ns < 0 ? -500000000 : 500000000)) / 1000000000;
            }
        }
        if (block.id != BLOCK) return -1;
    }
    uint32_t at = block.data;
    int64_t track;
    if (!vint(d, &at, block.end, &track, false) || !track || block.end - at < 4) return -1;
    if (track != s->track) return 0;
    uint8_t flags;
    if (!get_bytes(d, at + 2, &flags, 1)) return -1;
    return lace(d, b, at + 3, block.end, (flags >> 1) & 3, s->vorbis ? VORBIS_BYTES : OPUS_BYTES) ? 1 : -1;
}

int matroska_block(decoder_t *d, const audio_stream_t *s, audio_pos_t *p, audio_block_t *b)
{
    for (unsigned count = 0; count < 2048; count++)
    {
        if (p->at == s->end) return 0;
        if (p->at == p->cluster) p->cluster = 0;
        uint32_t end = p->cluster && p->cluster != UINT32_MAX ? p->cluster : s->end;
        element_t e;
        if (!element(d, p->at, end, &e)) return -1;
        p->at = e.end;
        if (e.id == CLUSTER)
        {
            if (p->cluster && p->cluster != UINT32_MAX) return -1;
            p->at = e.data;
            p->cluster = e.unknown ? UINT32_MAX : e.end;
        }
        else if (p->cluster && (e.id == SIMPLE || e.id == GROUP))
        {
            int result = unpack(d, s, &e, b);
            if (result) return result;
        }
        if ((count & 63) == 63 && !decoder_continue()) return -1;
    }
    return -1;
}
