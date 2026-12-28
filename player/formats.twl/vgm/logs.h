// Input side of the VGM rack. The original data stays in memory, with one
// cursor in each seek snapshot. All time values here use output frames.
#ifndef VGM_LOGS_H__
#define VGM_LOGS_H__

#include "decoder.h"

// Chip numbers in the extra VGM header.
enum {
    SN76489, YM2413, YM2612, YM2151, SEGAPCM, RF5C68, YM2203, YM2608, YM2610, YM3812, YM3526, Y8950, YMF262,
    RF5C164 = 0x10, PWM, AY8910, DMG, NES, UPD7759 = 0x16, OKIM6258, OKIM6295, K051649, K054539, HUC6280, C140,
    K053260, POKEY, QSOUND, WSWAN = 0x21, SAA1099 = 0x23,
};

enum { LOG_DEVICES = 64, LOG_UNUSED = 255 };
typedef enum { LOG_NONE, LOG_S98, LOG_DRO, LOG_IMF, LOG_WLF, LOG_PSG, LOG_YM, LOG_VTX, LOG_CMF } log_kind_t;

typedef struct {
    uint32_t clock;
    uint8_t chip, second, pan, ym;        // Muting bits of S98, YM2149 variant
} log_device_t;

typedef struct {
    log_kind_t kind;
    const uint8_t *data;
    uint32_t start, stop, loop;           // Byte offsets, or 1-based AY frame numbers
    uint32_t numerator, denominator;      // Seconds per tick
    uint64_t step;                        // Output frames per tick, STEP_TIME fraction bits
    uint32_t substep;                     // Another 32 fractional bits for long songs
    uint8_t count, dro_version, hardware;
    uint8_t stride;                       // AY dump: 0 for planar, 16 for packed
    uint16_t patches, patch_count;        // CMF
    uint16_t ay_limit[3][2];              // Longest representable envelope step
    uint8_t ram;                          // One bit per OPNA with writes to sample RAM
    bool preload;                         // Large upload before the first delay
    log_device_t device[LOG_DEVICES];
} log_input_t;

typedef struct {
    uint8_t channel, key, high;
} log_voice_t;

typedef struct {
    uint8_t program[16], volume[16], status, rhythm, steal;
    int8_t shift[16];
    log_voice_t voice[9];
} log_cmf_t;

typedef struct {
    uint64_t time;
    uint32_t fraction, pos;
    uint16_t envelope[3][2];             // Original AY periods, before limiting
    uint8_t bank;
    log_cmf_t cmf;
} log_cursor_t;

typedef struct {
    void *owner;
    uint32_t at;
    bool sound, scan, wrote, ram_byte;
    uint8_t uploading;
} log_output_t;

// Supplied by vgm.c. During the initial walk this marks all the chips and
// memory needed. During playback it writes to the rack at output->at.
void logs_write(log_output_t *output, const log_device_t *device, unsigned port, unsigned reg, unsigned data);

log_kind_t logs_kind(const char *path);
bool logs_open(log_input_t *l, log_kind_t kind, decoder_t *d, track_info_t *info, uint8_t **file, uint32_t *size,
               uint32_t limit, void *owner, uint64_t *frames);
const log_device_t *logs_device(const log_input_t *l, unsigned chip, unsigned second);
void logs_start(const log_input_t *l, log_cursor_t *s, void *owner);
bool logs_run(const log_input_t *l, log_cursor_t *s, void *owner, uint64_t base, uint64_t end, bool sound);

// A raw -lh5- bitstream for VTX, or one member of an LHA archive for YM.
// A successful call replaces the owned file with its decoded contents.
bool logs_unpack(decoder_t *d, uint8_t **file, uint32_t *size, uint32_t limit, uint32_t offset, uint32_t full);

bool logs_cmf_header(log_input_t *l, track_info_t *info, uint32_t size);
void logs_cmf_init(log_cursor_t *s, log_output_t *out, const log_device_t *dev);
bool logs_cmf_event(const log_input_t *l, log_cursor_t *s, log_output_t *out, uint32_t *delay);
void logs_text(track_info_t *info, const char *key, const uint8_t *data, uint32_t n, int encoding);

#endif
