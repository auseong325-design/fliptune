// What a codec file offers, in the order of arm9/codecs.c.
#include "codec_api.h"
#ifndef SECOND
#define SECOND FIRST
#endif
extern const decoder_ops_t FIRST, SECOND;
#ifdef EXPORT_OPUS
static const ntr_opus_t opus = {
    opus_state_open, opus_state_close, opus_state_restart, opus_state_gain, opus_state_frames, opus_state_decode
};
#endif
__attribute__((section(".codec"), used)) static const ntr_exports_t table = {
    .ops = {&FIRST, &SECOND},
#ifdef EXPORT_OPUS
    .opus = &opus,
#endif
};
