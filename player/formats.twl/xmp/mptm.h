#ifndef FLIPTUNE_MPTM_H
#define FLIPTUNE_MPTM_H

#include "decoder.h"

// Length of the IT-compatible prefix, zero for other OpenMPT feature sets.
uint32_t mptm_payload(decoder_t *d);

#endif
