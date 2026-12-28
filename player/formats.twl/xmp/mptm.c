// OpenMPT's sample-mode IT subset. Reject a second sequence or any 228
// data that would change the pitches, notes or order read by the IT player.
// See README.md for references and the deliberately limited layouts.
#include <stdlib.h>
#include <string.h>
#include "tags.h"
#include "mptm.h"

typedef struct {
    const uint8_t *ptr;
    unsigned len;
} span_t;

typedef struct {
    span_t name, value;
} field_t;

static bool take(span_t *s, unsigned len, span_t *v)
{
    if (len > s->len) return false;
    v->ptr = s->ptr;
    v->len = len;
    s->ptr += len;
    s->len -= len;
    return true;
}

// A two-bit tag selects 1, 2, 4 or 8 bytes. Only names use a one-bit tag.
static bool integer(span_t *s, unsigned bits, unsigned *v)
{
    span_t b;
    if (!s->len) return false;
    unsigned len = 1u << (*s->ptr & ((1u << bits) - 1));
    if (!take(s, len, &b)) return false;
    uint64_t n = 0;
    for (unsigned i = len; i; i--) n = (n << 8) | b.ptr[i - 1];
    n >>= bits;
    if (n > UINT32_MAX) return false;
    *v = n;
    return true;
}

static bool label(span_t s, const char *key)
{
    return s.len == strlen(key) && !memcmp(s.ptr, key, s.len);
}

// The writer uses variable-length IDs, a numeric version, explicit start
// positions and sizes, and a directory at the end of each object.
static unsigned fields(span_t object, const char *id, field_t out[8])
{
    span_t s = object, b;
    unsigned version, count, pos;
    if (!take(&s, 4, &b) || memcmp(b.ptr, "228", 3) ||
        !take(&s, b.ptr[3], &b) || !label(b, id) ||
        !take(&s, 4, &b) || memcmp(b.ptr, "\x1f\x08\0\1", 4) ||
        !integer(&s, 2, &version) || !take(&s, 1, &b) || *b.ptr != 1 ||
        !integer(&s, 2, &count) || count > 8 || !integer(&s, 2, &pos) ||
        pos < object.len - s.len || pos >= object.len) return 0;
    span_t map = {object.ptr + pos, object.len - pos};
    for (unsigned i = 0; i < count; i++)
    {
        unsigned len, at;
        if (!integer(&map, 1, &len) || !len || !take(&map, len, &out[i].name) ||
            !integer(&map, 2, &at) || at != object.len - s.len ||
            !integer(&map, 2, &len) || at > pos || len > pos - at ||
            !take(&s, len, &out[i].value)) return 0;
    }
    return map.len || object.len - s.len != pos ? 0 : count;
}

static bool sequence(span_t footer, const uint8_t *orders, unsigned length, unsigned speed, unsigned tempo)
{
    field_t f[8];
    if (fields(footer, "mptm", f) != 1 || !label(f[0].name, "mptSeqC") ||
        fields(f[0].value, "mptSeqC", f) != 3 ||
        !label(f[0].name, "n") || f[0].value.len != 1 || *f[0].value.ptr != 1 ||
        !label(f[1].name, "c") || f[1].value.len != 1 || *f[1].value.ptr ||
        f[2].name.len != 1 || *f[2].name.ptr) return false;
    unsigned count = fields(f[2].value, "mptSeq", f);
    bool got_length = false, got_order = false;
    for (unsigned i = 0; i < count; i++)
    {
        span_t v = f[i].value;
        if (f[i].name.len != 1) return false;
        switch (*f[i].name.ptr)
        {
        case 'u': case 'n': break; // Name and encoding
        case 'l':
            if (got_length || v.len != 2 || le16(v.ptr) != length) return false;
            got_length = true;
            break;
        case 'a':
            if (got_order || v.len != length * 2) return false;
            for (unsigned k = 0; k < length; k++)
            {
                unsigned pat = orders[k];
                if (le16(v.ptr + 2 * k) != (pat >= 254 ? pat + 0xff00 : pat)) return false;
            }
            got_order = true;
            break;
        case 's': if (v.len != 4 || le32(v.ptr) != speed) return false; break;
        case 't': if (v.len != 4 || le32(v.ptr) != tempo * 10000) return false; break;
        case 'r': if (v.len != 2 || le16(v.ptr)) return false; break;
        default: return false;
        }
    }
    return got_length && got_order;
}

// Inspect the optional song fields immediately before the 228 extension.
// They carry tempo modes, channels beyond IT's 64 and tempo swing.
static bool ordinary_timing(span_t s)
{
    if (s.len < 4) return false;
    unsigned p = s.len - 4;
    while (p && memcmp(s.ptr + p, "STPM", 4)) p--;
    if (memcmp(s.ptr + p, "STPM", 4)) return false;
    span_t b;
    if (!take(&s, p + 4, &b)) return false;
    while (s.len)
    {
        span_t key;
        if (!take(&s, 4, &key) || !take(&s, 2, &b) || !take(&s, le16(b.ptr), &b)) return false;
        if (label(key, "SnhC") || label(key, "SWNG") || label(key, "MIMA") ||
            label(key, "..MT") || label(key, "..PR")) return false;
        if (label(key, "...C") && (b.len != 2 || le16(b.ptr) > 64)) return false;
    }
    return true;
}

static bool read_at(decoder_t *d, uint32_t at, void *p, uint32_t bytes)
{
    return at <= (uint32_t)d->file_size && bytes <= (uint32_t)d->file_size - at &&
           !dio_seek(d, at, SEEK_SET) && dio_read(d, p, bytes) == bytes;
}

// The plain IT payload must be usable independently. All scratch memory is
// released before libxmp is entered. No OpenMPT plug-in is loaded or executed.
uint32_t mptm_payload(decoder_t *d)
{
    enum { MAX_MAP = 4096, SONG_WINDOW = 8192 };
    uint8_t h[80];
    if (d->file_size < 260 || !read_at(d, d->file_size - 4, h, 4)) return 0;
    uint32_t end = le32(h);
    if (end < 256 || end >= (uint32_t)d->file_size - 4 ||
        !read_at(d, 0, h, 64) || memcmp(h, "IMPM", 4)) return 0;
    unsigned size = d->file_size - 4 - end, window = end < SONG_WINDOW ? end : SONG_WINDOW;
    unsigned version = le16(h + 40), count = le16(h + 32), samples = le16(h + 36);
    unsigned patterns = le16(h + 38), speed = h[50], tempo = h[51];
    if (size > MAX_MAP || version < 0x88e || version > 0x891 || le16(h + 42) != 0x888 ||
        !count || count > 256 || !samples || samples > 255 || !patterns || patterns > 254 ||
        le16(h + 34) || (h[44] & 4) || !speed || tempo < 32) return 0;
    uint32_t first = 192 + count + 4 * (samples + patterns);
    if (first > end) return 0;
    uint8_t *buf = malloc(window + size + count);
    if (!buf) return 0;
    uint8_t *order = buf + window + size;
    bool ok = read_at(d, end - window, buf, window + size) && read_at(d, 192, order, count) &&
              ordinary_timing((span_t){buf, window}) &&
              sequence((span_t){buf + window, size}, order, count, speed, tempo);
    uint32_t start = end;
    for (unsigned i = 0; ok && i < samples; i++)
    {
        if (!read_at(d, 192 + count + 4 * i, h, 4)) { ok = false; break; }
        uint32_t at = le32(h);
        if (at && at < start) start = at;
        if (at && (at < first || at > end - 80 || !read_at(d, at, h, 80) ||
                   memcmp(h, "IMPS", 4) || (h[46] & 0xc0))) ok = false;
    }
    // History, pattern and channel names may precede the first sample.
    // Refuse plug-in routing or storage in that area.
    if (ok && (start - first > window || !read_at(d, first, buf, start - first))) ok = false;
    for (unsigned i = 0; ok && i + 4 <= start - first; i++)
        if (!memcmp(buf + i, "CHFX", 4) || !memcmp(buf + i, "FX", 2)) ok = false;
    free(buf);
    return ok ? end : 0;
}
