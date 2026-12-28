// LH5 as used by VTX and YM. No file system or archive extraction. Every
// block describes two canonical codes and one temporary code for lengths.
#include <stdlib.h>
#include <string.h>
#include "logs.h"
#include "tags.h"

enum { LITERALS = 510, LENGTHS = 19, DISTANCES = 14, BITS = 16 };

typedef struct {
    const uint8_t *at, *end;
    uint32_t bits;
    unsigned have;
    bool failed;
} reader_t;

typedef struct {
    uint16_t count[BITS + 1];
    uint16_t *order;
    bool single;
} tree_t;

typedef struct {
    uint8_t length[LITERALS];
    uint16_t literal[LITERALS], small[LENGTHS];
    tree_t main, aux;
} tables_t;

// The largest request is 16 bits. At most seven unconsumed bits remain.
static unsigned get(reader_t *r, unsigned n)
{
    while (r->have < n)
    {
        if (r->at == r->end) { r->failed = true; return 0; }
        r->bits = r->bits << 8 | *r->at++;
        r->have += 8;
    }
    r->have -= n;
    return (r->bits >> r->have) & ((1u << n) - 1);
}

static bool build(tree_t *tree, const uint8_t *length, unsigned n)
{
    uint16_t at[BITS + 1];
    unsigned space = 1, used = 0;
    tree->single = false;
    memset(tree->count, 0, sizeof(tree->count));
    for (unsigned i = 0; i < n; i++) tree->count[length[i]]++;
    for (unsigned k = 1; k <= BITS; k++)
    {
        space *= 2;
        if (tree->count[k] > space) return false;
        space -= tree->count[k];
        at[k] = used;
        used += tree->count[k];
    }
    if (space) return false;
    for (unsigned i = 0; i < n; i++)
        if (length[i]) tree->order[at[length[i]]++] = i;
    return true;
}

static unsigned symbol(reader_t *r, const tree_t *tree)
{
    if (tree->single) return tree->order[0];
    unsigned index = 0, offset = 0;
    for (unsigned k = 1; k <= BITS; k++)
    {
        index = index * 2 + get(r, 1);
        unsigned count = tree->count[k];
        if (index < count) return tree->order[offset + index];
        offset += count;
        index -= count;
    }
    r->failed = true;
    return 0;
}

// The length tree inserts a run of up to three zeros after symbols 0,1,2.
// The distance tree uses the same length coding without this special case.
static bool small_tree(reader_t *r, tables_t *t, unsigned total, unsigned width)
{
    unsigned n = get(r, width);
    if (n > total) return false;
    if (!n)
    {
        t->aux.single = true;
        t->small[0] = get(r, width);
        return !r->failed && t->small[0] < total;
    }
    memset(t->length, 0, n);
    for (unsigned i = 0; i < n;)
    {
        unsigned len = get(r, 3);
        if (len == 7) while (get(r, 1)) if (++len > BITS) return false;
        t->length[i++] = len;
        if (i == 3 && total == LENGTHS) i += get(r, 2);
    }
    return !r->failed && build(&t->aux, t->length, n);
}

static bool literal_tree(reader_t *r, tables_t *t)
{
    unsigned n = get(r, 9);
    if (n > LITERALS) return false;
    if (!n)
    {
        t->main.single = true;
        t->literal[0] = get(r, 9);
        return !r->failed && t->literal[0] < LITERALS;
    }
    for (unsigned i = 0; i < n;)
    {
        unsigned c = symbol(r, &t->aux);
        if (r->failed) return false;
        if (c >= 3) t->length[i++] = c - 2;
        else
        {
            unsigned zeros = c == 0 ? 1 : c == 1 ? 3 + get(r, 4) : 20 + get(r, 9);
            if (zeros > n - i) return false;
            memset(t->length + i, 0, zeros);
            i += zeros;
        }
    }
    return !r->failed && build(&t->main, t->length, n);
}

static bool unpack(tables_t *t, const uint8_t *p, uint32_t n, uint8_t *dst, uint32_t full)
{
    reader_t r = {.at = p, .end = p + n};
    t->main.order = t->literal;
    t->aux.order = t->small;
    uint32_t written = 0, poll = 0;
    unsigned blocks = 0;
    while (written < full)
    {
        if (!(blocks++ & 63) && !decoder_continue()) return false;
        unsigned tokens = get(&r, 16);
        if (!tokens || tokens > full - written || !small_tree(&r, t, LENGTHS, 5) ||
            !literal_tree(&r, t) || !small_tree(&r, t, DISTANCES, 4)) return false;
        while (tokens--)
        {
            if (written >= poll)
            {
                if (!decoder_continue()) return false;
                poll = written + 2048;
            }
            unsigned code = symbol(&r, &t->main);
            if (r.failed) return false;
            if (code < 256)
            {
                if (written == full) return false;
                dst[written++] = code;
                continue;
            }
            unsigned length = code - 253;
            unsigned slot = symbol(&r, &t->aux);
            unsigned distance = slot ? 1 + (1u << (slot - 1)) + get(&r, slot - 1) : 1;
            if (r.failed || length > full - written) return false;
            // The initial 8 KiB dictionary is filled with spaces. The output
            // itself supplies its history, including overlapping repetitions.
            while (length--)
            {
                dst[written] = distance > written ? 0x20 : dst[written - distance];
                written++;
            }
        }
    }
    // Non-byte-aligned blocks may leave padding bits at the end.
    return !r.failed && r.at == r.end;
}

static bool checksum(const uint8_t *p, uint32_t n, uint16_t want, uint32_t skip)
{
    // CRC-16/IBM, polynomial 0xa001, low nibble first.
    static const uint16_t table[] = {
        0, 0xcc01, 0xd801, 0x1400, 0xf001, 0x3c00, 0x2800, 0xe401,
        0xa001, 0x6c00, 0x7800, 0xb401, 0x5000, 0x9c01, 0x8801, 0x4400
    };
    uint16_t crc = 0;
    for (uint32_t i = 0; i < n; i++)
    {
        if (!(i & 0x3fff) && !decoder_continue()) return false;
        // A level-2 header's checksum is calculated with its own field zeroed.
        if (i != skip && i != skip + 1) crc ^= p[i];
        crc = (crc >> 4) ^ table[crc & 15];
        crc = (crc >> 4) ^ table[crc & 15];
    }
    return crc == want;
}

static bool member(const uint8_t *h, uint32_t n, uint32_t *offset, uint32_t *packed, uint32_t *full, int *crc)
{
    if (n < 22 || (memcmp(h + 2, "-lh5-", 5) && memcmp(h + 2, "-lh0-", 5))) return false;
    *packed = le32(h + 7);
    *full = le32(h + 11);
    unsigned level = h[20];
    uint32_t at;
    if (level < 2)
    {
        at = 2 + h[0];
        uint32_t name = 22 + h[21];
        if (at < name || at > n || *packed > n - at) return false;
        uint8_t sum = 0;
        for (uint32_t i = 2; i < at; i++) sum += h[i];
        if (sum != h[1]) return false;
        if (at >= name + 2) *crc = le16(h + name);
        else if (at != name) return false;
        if (level == 1)
        {
            if (at < name + 5) return false;
            for (unsigned count = 0; le16(h + at - 2); count++)
            {
                uint32_t bytes = le16(h + at - 2);
                if (bytes < 3 || bytes > *packed || count >= 1024) return false;
                at += bytes;
                *packed -= bytes;
            }
        }
    }
    else if (level == 2)
    {
        at = le16(h);
        if (at < 26 || at > n || *packed > n - at) return false;
        *crc = le16(h + 21);
        uint32_t pos = 24, field = 0;
        for (unsigned count = 0; le16(h + pos); count++)
        {
            uint32_t len = le16(h + pos);
            if (len < 3 || len > at - pos - 2 || count >= 1024) return false;
            if (h[pos + 2] == 0)
            {
                if (field || len < 5) return false;
                field = pos + 3;
            }
            pos += len;
        }
        if (at - pos > 3 || (field && !checksum(h, at, le16(h + field), field))) return false;
    }
    else return false;
    *offset = at;
    uint32_t left = n - at - *packed;
    return left == 0 || (left == 1 && !h[n - 1]);
}

bool logs_unpack(decoder_t *d, uint8_t **file, uint32_t *size, uint32_t limit, uint32_t offset, uint32_t full)
{
    uint8_t *raw = *file;
    uint32_t packed = offset <= *size ? *size - offset : 0;
    int crc = -1;
    bool archive = !offset;
    if (archive && !member(raw, *size, &offset, &packed, &full, &crc)) goto bad;
    if (!full || !packed) goto bad;
    if (full > limit)
    {
        snprintf(d->error, sizeof(d->error), "File too large");
        return false;
    }
    if (archive && raw[5] == '0')
    {
        if (packed != full || (crc >= 0 && !checksum(raw + offset, full, crc, full))) goto bad;
        memmove(raw, raw + offset, full);
        *size = full;
        return true;
    }
    tables_t *t = malloc(sizeof(*t));
    uint8_t *out = t ? malloc(full) : NULL;
    if (!out)
    {
        free(t);
        snprintf(d->error, sizeof(d->error), "Out of memory");
        return false;
    }
    bool ok = unpack(t, raw + offset, packed, out, full);
    free(t);
    if (!ok || (crc >= 0 && !checksum(out, full, crc, full))) { free(out); goto bad; }
    free(raw);
    *file = out;
    *size = full;
    return true;
bad:
    snprintf(d->error, sizeof(d->error), "Damaged or unsupported LH5 data");
    return false;
}
