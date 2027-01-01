#pragma once
#include "art.h"

// One in-flight cover. Only large, embedded pictures use this optional cache.
// The source stays authoritative. The thumbnail is disposable.
bool thumb_begin(const art_src_t *src, uint16_t *vram);
void thumb_finish(const uint16_t *vram);
void thumb_cancel(void);
