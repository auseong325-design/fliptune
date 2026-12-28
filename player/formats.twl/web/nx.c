// Switch Opus packet streams. See README.md for supported wrappers.
#include <string.h>
#include "packets.h"

bool nx_open(decoder_t *d, audio_stream_t *s)
{
    uint8_t h[96];
    if (!get_bytes(d, 0, h, 32)) return false;
    uint32_t base = 0, limit = d->file_size, count = 0;
    if (!memcmp(h, "KTSS", 4))
    {
        if (!get_bytes(d, 0, h, sizeof(h)) || h[0x20] != 9 || h[0x28] != 1 ||
            le32(h + 0x2c) != 48000) return false;
        s->channels = h[0x29];
        s->first = le32(h + 0x40);
        uint32_t size = le32(h + 0x44);
        if (s->first < sizeof(h) || s->first > limit || size > limit - s->first) return false;
        s->end = s->first + size;
        count = le32(h + 0x30);
        s->skip = le16(h + 0x58);
    }
    else
    {
        if (!memcmp(h, "sadf", 4))
        {
            if (!get_bytes(d, 0, h, 48) || memcmp(h + 8, "opus", 4) || memcmp(h + 16, "head", 4))
                return false;
            base = le32(h + 0x1c);
            uint32_t size = le32(h + 0x20);
            if (base < 48 || base > limit || size > limit - base || size < 40) return false;
            limit = base + size;
            count = le32(h + 0x28);
            if (!get_bytes(d, base, h, 32)) return false;
        }
        if (le32(h) != 0x80000001 || h[8] || !le32(h + 12)) return false;
        s->channels = h[9];
        s->skip = le16(h + 28);
        uint32_t data = le32(h + 16), ctx = le32(h + 24);
        if (data < 32 || data > limit - base - 8) return false;
        if (ctx)
        {
            if (ctx < 32 || ctx > limit - base - 16 || !get_bytes(d, base + ctx, h, 16) ||
                le32(h) != 0x80000003) return false;
            if (!count) count = le32(h + 12);
        }
        if (!get_bytes(d, base + data, h, 8) || le32(h) != 0x80000004) return false;
        s->first = base + data + 8;
        uint32_t size = le32(h + 4);
        if (size > limit - s->first) return false;
        s->end = s->first + size;
    }
    if (s->channels < 1 || s->channels > 2 || s->end - s->first < 9 || count > INT32_MAX ||
        count > (uint64_t)(s->end - s->first) / 9 * OPUS_MAX) return false;
    s->rate = 48000;
    s->duration = s->limit = count;
    return true;
}

int nx_block(decoder_t *d, const audio_stream_t *s, audio_pos_t *pos, audio_block_t *b)
{
    if (pos->at == s->end) return 0;
    uint8_t packet[8];
    if (s->end - pos->at < 9 || !get_bytes(d, pos->at, packet, 8)) return -1;
    uint32_t bytes = be32(packet);
    if (!bytes || bytes > OPUS_BYTES || bytes > s->end - pos->at - 8) return -1;
    b->data = pos->at + 8;
    b->count = 1;
    b->next = 0;
    b->size[0] = bytes;
    b->padding = 0;
    pos->at = b->data + bytes;
    return 1;
}
