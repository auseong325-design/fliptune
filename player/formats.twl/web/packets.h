// Single audio stream. Offsets are absolute, every end is exclusive.
#ifndef MUSIC_PACKETS_H
#define MUSIC_PACKETS_H
#include "tags.h"
#include "../ogg/opus_state.h"
#include "../ogg/vorbis.h"

enum { OPUS_MAX = 5760, OPUS_BYTES = 8192, VORBIS_BYTES = 32768 };

typedef struct {
    uint32_t first, end;
    uint32_t track, skip;         // track == 0 for Nintendo packet framing
    uint64_t duration, limit;     // Hint in frames, exact end if supplied
    int gain;
    unsigned channels, rate;
    vorbis_t *vorbis;             // NULL means Opus
} audio_stream_t;

typedef struct {
    uint64_t frame;               // Decoded position including pre-skip
    uint32_t at, cluster;         // 0 outside Cluster, UINT32_MAX for an open Cluster
    uint16_t overlap;             // Vorbis quarter-block from the preceding packet
} audio_pos_t;

typedef struct {
    uint32_t data;
    unsigned next, count;
    uint32_t size[256];
    int padding;                  // Positive at end, negative at start
} audio_block_t;

static inline bool get_bytes(decoder_t *d, uint32_t at, void *out, unsigned bytes)
{
    return at <= (uint32_t)d->file_size && bytes <= (uint32_t)d->file_size - at &&
           !dio_seek(d, at, SEEK_SET) && dio_read(d, out, bytes) == bytes;
}

bool matroska_open(decoder_t *d, track_info_t *info, audio_stream_t *s);
bool nx_open(decoder_t *d, audio_stream_t *s);
// Return 1 for a block, 0 at a clean end, -1 for damaged input.
int matroska_block(decoder_t *d, const audio_stream_t *s, audio_pos_t *pos, audio_block_t *block);
int nx_block(decoder_t *d, const audio_stream_t *s, audio_pos_t *pos, audio_block_t *block);
#endif
