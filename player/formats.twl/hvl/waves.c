// Integer synthesis and mixing for AHX / HVL. Wave equations and filter
// constants adapted from HivelyTracker 1.9, Replayer_Windows/hvl_tables.c.
// Copyright (c) 2006-2018, Pete Gordon. BSD-3-Clause. See LICENSE.
#include <stdlib.h>
#include <string.h>
#include "hvl.h"
#include "tables.h"

// The original clips the integer part and keeps the fraction in range.
static inline int clip(int x)
{
    return x >= 128 * 65536 ? 127 * 65536 : x < -128 * 65536 ? -128 * 65536 : x;
}

// Shape 0..5 triangle, 6..11 saw, 12..43 pulse, 44 noise. Filter positions
// 1..31 return the low output, 33..63 the high output. 32 bypasses this.
static void filter(int shape, int index, const int8_t *src, int n, int8_t *lp, int8_t *hp)
{
    int at = index * 45 + shape;
    int mid = filter_state[at] * 256, low = filter_state[at + 31 * 45] * 256;
    int f = 25 + index * 9;
    for (int i = 0; i < n; i++)
    {
        int hi = clip(src[i] * 65536 - mid - low);
        mid = clip(mid + (hi >> 8) * f);
        low = clip(low + (mid >> 8) * f);
        if (lp) lp[i] = low >> 16;
        if (hp) hp[i] = hi >> 16;
    }
}

static void white_noise(int8_t *buf)
{
    uint32_t r = 0x41595321u;
    for (int i = 0; i < NOISE_SIZE; i++)
    {
        buf[i] = r & 256 ? (r & 32768 ? -128 : 127) : (int8_t)r;
        r = ((r >> 5) | (r << 27)) ^ 0x9au;
        uint32_t last = r;
        r = (r << 2) | (r >> 30);
        r ^= (last + r) & 65535;
        r = (r >> 3) | (r << 29);
    }
}

bool hvl_waves(hvl_t *m)
{
    for (int n = 4; n <= 128; n *= 2)
    {
        int8_t *tri = m->oscillators[0] + n - 4, *saw = m->oscillators[1] + n - 4;
        for (int j = 0; j < n; j++) saw[j] = -128 + j * (256 / (n - 1));
        for (int j = 0; j < n / 2; j++)
        {
            int v = (j < n / 4 ? j : n / 2 - j) * (512 / n);
            tri[j] = v == 128 ? 127 : v;
            tri[j + n / 2] = -v;
        }
    }
    // Noise alone has a moving, nonperiodic 640-sample window. Precompute
    // both outputs in one pass so sweeping it cannot stall the audio thread.
    if (!m->noise) return true;
    m->noise_data = malloc((m->filtered ? 63 : 1) * NOISE_SIZE);
    if (!m->noise_data) return false;
    white_noise(m->noise_data);
    if (m->filtered)
        for (int i = 0; i < 31; i++)
        {
            if (!decoder_continue()) return false;
            filter(44, i, m->noise_data, NOISE_SIZE, m->noise_data + (1 + i) * NOISE_SIZE,
                   m->noise_data + (32 + i) * NOISE_SIZE);
        }
    return true;
}

static const int8_t *source(hvl_t *m, const voice_t *v, wave_t *cache)
{
    int pos = v->filter.value;
    if (v->wave == 4)
    {
        int slot = !m->filtered || pos == 32 ? 0 : pos < 32 ? pos : pos - 1;
        return m->noise_data + slot * NOISE_SIZE + v->noise_start;
    }
    int n = 4 << v->length;
    int width = v->square.value * (32 >> v->length);
    width = bounded(width > 32 ? 64 - width : width, 1, 32);
    unsigned key = (width << 16) | (pos << 8) | (v->length << 4) | v->wave;
    if (cache->key == key) return cache->samples;
    int8_t *out = cache->samples;
    const int8_t *raw;
    int shape;
    if (v->wave == 3)
    {
        shape = 11 + width;
        memset(out, 0x80, 128 - 2 * width);
        memset(out + 128 - 2 * width, 0x7f, 2 * width);
        raw = out;
    }
    else
    {
        raw = m->oscillators[v->wave - 1] + n - 4;
        if (pos == 32) return raw;
        shape = 6 * (v->wave - 1) + v->length;
    }
    if (pos != 32)
        filter(shape, (pos - 1) & 31, raw, v->wave == 3 ? 128 : n,
               pos < 32 ? out : NULL, pos > 32 ? out : NULL);
    if (v->wave == 3 && n < 128)
        for (int j = 1; j < n; j++) out[j] = out[j * (32 >> v->length)];
    cache->key = key;
    return out;
}

static inline uint32_t wrap(uint32_t p)
{
    return p >= PHASE_WRAP ? p - PHASE_WRAP : p;
}

// One call spans at most a tick. Even at period 113, the PAL clock advances
// fewer than 640 samples in 1/50 s, so a single subtraction always suffices.
static void skip(voice_t *v, unsigned n)
{
    v->phase = wrap(v->phase + n * v->delta);
    if (v->ring_base) v->ring_phase = wrap(v->ring_phase + n * v->ring_delta);
}

// Only the noise window needs to wrap inside the sample loop. Pass a
// constant so ARM9 can remove the per-sample branch for periodic sources.
static inline __attribute__((always_inline)) void mix_voice(hvl_t *m, voice_t *v, const int8_t *src, unsigned count, bool noise)
{
    unsigned mask = (4u << v->length) - 1;
    const int8_t *ring = m->oscillators[v->ring_saw] + mask - 3;
    uint32_t p = v->phase, q = v->ring_phase, dp = v->delta, dq = v->ring_delta;
    int l = v->pan == 255 ? 0 : pan_gain[256 - v->pan] * v->level;
    int r = pan_gain[v->pan] * v->level;
    // Keep the full phase even for short oscillators. 640 is divisible by
    // all the oscillator lengths, and a voice can switch to noise mid-note.
    unsigned main_mask = noise ? 0xffff : mask;
    if (v->ring_base)
    {
        for (unsigned j = 0; j < count; j++)
        {
            int a = (src[(p >> 16) & main_mask] * ring[(q >> 16) & mask]) >> 7;
            m->mix[j][0] += (a * l) >> 7;
            m->mix[j][1] += (a * r) >> 7;
            p += dp;
            if (noise) p = wrap(p);
            q += dq;
        }
        v->ring_phase = wrap(q);
    }
    else
        for (unsigned j = 0; j < count; j++)
        {
            int a = src[(p >> 16) & main_mask];
            m->mix[j][0] += (a * l) >> 7;
            m->mix[j][1] += (a * r) >> 7;
            p += dp;
            if (noise) p = wrap(p);
        }
    v->phase = wrap(p);
}

static void channel(hvl_t *m, unsigned i, unsigned count)
{
    voice_t *v = m->state->voice + i;
    if (!v->level) { skip(v, count); return; }
    const int8_t *src = source(m, v, m->cache + i);
    if (v->wave == 4) mix_voice(m, v, src, count, true);
    else mix_voice(m, v, src, count, false);
}

void hvl_mix(hvl_t *m, int16_t *dst, unsigned count)
{
    if (!dst)
    {
        for (int i = 0; i < m->channels; i++) skip(m->state->voice + i, count);
        return;
    }
    while (count)
    {
        unsigned n = count < MIX_BLOCK ? count : MIX_BLOCK;
        memset(m->mix, 0, n * sizeof(m->mix[0]));
        for (int i = 0; i < m->channels; i++) channel(m, i, n);
        for (unsigned j = 0; j < n; j++)
        {
            *dst++ = bounded((m->mix[j][0] * m->gain) >> 8, -32768, 32767);
            *dst++ = bounded((m->mix[j][1] * m->gain) >> 8, -32768, 32767);
        }
        count -= n;
    }
}
