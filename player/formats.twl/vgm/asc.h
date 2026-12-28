// Compiled Sound Tracker Pro and ASC Sound Master data for the AY rack.
#ifndef MUSIC_ASC_H
#define MUSIC_ASC_H

#include "decoder.h"

// cap includes the 16 zero bytes following the VGM data. A failed conversion
// leaves *file and *size intact and the caller still owns the input.
bool asc_load(decoder_t *d, track_info_t *info, uint8_t **file, uint32_t *size, uint32_t cap);

#endif
