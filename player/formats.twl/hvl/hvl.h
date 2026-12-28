// AHX / HivelyTracker. Adapted from HivelyTracker's BSD-3-Clause replayer.
// Copyright (c) 2006-2018, Pete Gordon. See LICENSE.
#ifndef FLIPTUNE_HVL_H
#define FLIPTUNE_HVL_H

#include "decoder.h"
#include "synth.h"

enum {
    CHANNELS = 16, INSTRUMENTS = 64, POSITIONS = 1000, ROWS = 64,
    NOISE_CYCLE = 640, NOISE_SIZE = NOISE_CYCLE * 3, PHASE_WRAP = NOISE_CYCLE << 16,
    MIX_BLOCK = 128, MAX_SECONDS = 30 * 60
};

typedef struct {
    uint8_t note, instrument, fx[2], param[2];
} row_t;

typedef struct {
    uint8_t note, wave, fx[2], param[2];
    bool fixed;
} command_t;

typedef struct {
    int position, row, speed, hundreds;
} order_t;

typedef struct {
    int value, low, high, direction, wait;
    bool on, init, entering;
} sweep_t;

typedef struct {
    uint32_t phase, delta, ring_phase, ring_delta;
    uint32_t random;
    int noise_start;
    const uint8_t *ins;             // Inside the validated, immutable file
    row_t step;
    int delay, tempo, transpose, hold_transpose;
    bool next_instrument;
    int envelope, attack, decay, sustain, release;
    int attack_step, decay_step, release_step;
    int hard_cut, cut_wait, cut_ticks;
    bool cut, cut_release;
    int volume, volume_step, master, subvolume, level;
    int base_pan, pan;
    int slide, slide_step, slide_limit, slide_mode;
    int vibrato_delay, vibrato_pos, vibrato_depth, vibrato_offset;
    int index, list_speed, list_wait, list_slide, list_step;
    int note, base, ring_base;
    bool fixed, ring_fixed, ring_saw, plant, ring_plant;
    int wave, length, filter_speed, override_filter;
    bool override_square;
    sweep_t square, filter;
} voice_t;

// Nothing here points into a cache or the output buffer. A seek snapshot
// therefore needs no fixups. The file lives longer than all the snapshots.
typedef struct {
    order_t next;
    unsigned wait, fraction, left;
    uint64_t frame;
    voice_t voice[];
} cursor_t;

typedef struct {
    unsigned key;
    int8_t samples[128];
} wave_t;

typedef struct {
    uint8_t *file;
    const uint8_t *positions, *instrument[INSTRUMENTS + 1];
    uint16_t *offset;               // Zero is an empty row, else strictly before title
    bool hvl;
    int channels, count, rows, start, restart, stereo, gain, hz;
    bool noise, filtered;
    int8_t *noise_data;
    int8_t oscillators[2][252];
    wave_t *cache;
    int32_t mix[MIX_BLOCK][2];
    synth_clock_t clock;
    cursor_t *state;
    size_t state_size;
    uint8_t *snapshots;
    unsigned saved, capacity;
    uint32_t interval;
} hvl_t;

static inline int bounded(int n, int lo, int hi)
{
    return n < lo ? lo : n > hi ? hi : n;
}

static inline row_t hvl_row(const uint8_t *p, bool hvl)
{
    if (hvl) return (row_t){p[0], p[1], {p[2] >> 4, p[2] & 15}, {p[3], p[4]}};
    return (row_t){p[0] >> 2, ((p[0] & 3) << 4) | (p[1] >> 4), {p[1] & 15, 0}, {p[2], 0}};
}

static inline command_t hvl_command(const hvl_t *m, const uint8_t *p)
{
    if (m->hvl) return (command_t){p[2] & 63, p[1] & 7, {p[0] & 15, (p[1] >> 3) & 15},
                                   {p[3], p[4]}, (p[2] & 64) != 0};
    static const uint8_t effect[8] = {0, 1, 2, 3, 4, 5, 12, 15};
    command_t c = {p[1] & 63, ((p[0] & 3) << 1) | (p[1] >> 7),
                   {effect[(p[0] >> 2) & 7], effect[p[0] >> 5]}, {p[2], p[3]}, (p[1] & 64) != 0};
    if (!m->file[3])                // AHX v0 predates filter modulation
        for (int i = 0; i < 2; i++) if (c.fx[i] == 4) c.param[i] &= 15;
    return c;
}

bool hvl_duration(hvl_t *m);
void hvl_reset(hvl_t *m);
bool hvl_tick(hvl_t *m);
bool hvl_waves(hvl_t *m);
void hvl_mix(hvl_t *m, int16_t *dst, unsigned count);

#endif
