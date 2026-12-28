// One optional sample bank for the song being mirrored over DSpico.
#ifndef VGM_MDX_BANK_H__
#define VGM_MDX_BANK_H__

#include <stdint.h>

// While Slot-1 is still available, inspect the start of the song and open
// only a named, same-directory PDX. Returns -1 for no bank, -2 on failure.
int mdx_usb_open(const char *path, const uint8_t *head, uint32_t bytes);

// The USB session owns the buffers and clears this binding before freeing them.
void mdx_usb_bank(uint8_t *const *parts, long bytes);

#endif
