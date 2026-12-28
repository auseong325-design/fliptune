// Compiled ZX Spectrum tracker modules, converted once at open.
#ifndef MUSIC_ZX_H
#define MUSIC_ZX_H

#include "decoder.h"

// On success the VGM replaces *file (including 16 zero bytes after *size).
// On error the caller retains the unmodified input and frees it as usual.
bool zx_load(decoder_t *d, track_info_t *info, uint8_t **file, uint32_t *size, uint32_t cap);

#endif
