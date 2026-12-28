// DS credits. The page owns the clock and pauses the queue before opening.
#ifndef NTR_DRAWER_ROLL_AUDIO_H
#define NTR_DRAWER_ROLL_AUDIO_H
#include <stdbool.h>
#include <stdint.h>

void roll_audio_open(void);
void roll_audio_frame(uint32_t position_ms, bool playing, unsigned volume);  // 0..31
void roll_audio_close(void);       // before leaving the page or resuming the queue
uint32_t roll_audio_length(void);  // ms, including the last ring
unsigned roll_audio_light(void);   // 0..255, also follows the pins when muted
#endif
