// X68000 MDX score and optional PDX bank, for the VGM engine.
#ifndef VGM_MDX_H__
#define VGM_MDX_H__

#include "decoder.h"

// Takes ownership of *file only on success. The new *size excludes 16 zero
// bytes at the end of the allocation. On failure d->error describes why.
bool mdx_load(decoder_t *d, track_info_t *info, uint8_t **file, uint32_t *size, uint32_t cap);

#endif
