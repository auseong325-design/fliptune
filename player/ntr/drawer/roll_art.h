#ifndef NTR_ROLL_ART_H
#define NTR_ROLL_ART_H
#include <stdbool.h>
#include <stdint.h>

// Absolute song time, including while paused. light is the note envelope
// (0..255). The first call and any invalidation of the two LCDs need all.
void roll_paint(uint32_t ms, uint32_t length_ms, bool playing, unsigned light, bool all);
#endif
