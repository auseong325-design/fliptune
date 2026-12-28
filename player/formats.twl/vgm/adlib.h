// AdLib tracker inputs for the VGM rack. See adlib.md for the accepted variants.
#ifndef FLIPTUNE_ADLIB_H
#define FLIPTUNE_ADLIB_H

#include "decoder.h"

// After dio_load, for .rad, .hsc, .lds and .rix (case insensitive).
// Success replaces and frees *file, and leaves 16 zero bytes after *size.
// Failure leaves *file and *size unchanged. The caller still owns *file.
bool adlib_load(decoder_t *d, track_info_t *info, uint8_t **file, uint32_t *size, uint32_t cap);

#endif
