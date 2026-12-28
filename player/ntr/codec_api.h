// Exports at the start of a DS codec image. The MP4 reader can borrow the
// existing Opus image for just the lifetime of one Opus track or probe.
#ifndef NTR_CODEC_API_H
#define NTR_CODEC_API_H
#include "decoder.h"
#include "../formats.twl/ogg/opus_state.h"

typedef struct {
    opus_state_t *(*open)(unsigned);
    void (*close)(opus_state_t *);
    void (*restart)(opus_state_t *);
    void (*gain)(opus_state_t *, int);
    unsigned (*frames)(const uint8_t *, int);
    int (*decode)(opus_state_t *, const uint8_t *, int, int16_t *, int);
} ntr_opus_t;

typedef struct {
    const decoder_ops_t *ops[2];
    const ntr_opus_t *opus;
} ntr_exports_t;

const ntr_opus_t *ntr_opus_acquire(decoder_t *d);
void ntr_opus_release(void);
#endif
