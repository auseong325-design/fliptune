// Compiled three-channel ZX Spectrum trackers. See psc.md.
#ifndef MUSIC_PSC_H
#define MUSIC_PSC_H

#include "decoder.h"

// cap includes the 16 bytes of zero padding after the VGM. On success
// release the original file and replace it. On error the caller owns it.
bool psc_load(decoder_t *d, track_info_t *info, uint8_t **file, uint32_t *size, uint32_t cap);

#endif
