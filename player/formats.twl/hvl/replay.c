// AHX / HivelyTracker tick engine. Adapted from Replayer_Windows/hvl_replay.c,
// Copyright (c) 2006-2018, Pete Gordon. BSD-3-Clause. See LICENSE.
#include <string.h>
#include "hvl.h"
#include "periods.h"

enum { FOLLOW = 1000, SLIDE = 1, PORTAMENTO = 2 };

static row_t row_at(const hvl_t *m, int position, int row, int channel)
{
    int track = m->positions[2 * (position * m->channels + channel)];
    unsigned off = m->offset[track * m->rows + row];
    return off ? hvl_row(m->file + off, m->hvl) : (row_t){0};
}

static int delay_of(row_t r, int speed)
{
    for (int i = 0; i < 2; i++)
    {
        int p = r.param[i];
        if (r.fx[i] == 14 && (p >> 4) == 13 && (p & 15) && (p & 15) < speed) return p & 15;
    }
    return 0;
}

// Scan and playback must agree on the exact order of tempo and position
// commands. A delayed effect can change the next row's speed, not the
// number of ticks already assigned to this one.
static int next_row(const hvl_t *m, order_t *s, voice_t *voices)
{
    int dest = s->hundreds, line = 0, ticks = 0, when = 0;
    bool jump = false;
    uint8_t delayed[CHANNELS];
    do
    {
        int following = 16;
        for (int i = 0; i < m->channels; i++)
        {
            if (when && delayed[i] != when)
            {
                if (delayed[i] > when && delayed[i] < following) following = delayed[i];
                continue;
            }
            row_t r = row_at(m, s->position, s->row, i);
            if (!when)
            {
                delayed[i] = delay_of(r, s->speed);
                if (voices)
                {
                    voice_t *v = voices + i;
                    v->step = r;
                    v->delay = delayed[i];
                    v->volume_step = 0;
                    v->transpose = (int8_t)m->positions[2 * (s->position * m->channels + i) + 1];
                    int pos = s->position, row = s->row + 1;
                    if (row == m->rows)
                    {
                        row = 0;
                        if (++pos == m->count) pos = 0;
                    }
                    v->next_instrument = row_at(m, pos, row, i).instrument != 0;
                }
                if (delayed[i])
                {
                    if (delayed[i] < following) following = delayed[i];
                    continue;
                }
            }
            if (voices) voices[i].tempo = s->speed;
            for (int k = 0; k < 2; k++)
            {
                int p = r.param[k], decimal = 10 * (p >> 4) + (p & 15);
                switch (r.fx[k])
                {
                case 0:
                    if ((p & 15) && (p & 15) <= 9) dest = p & 15;
                    break;
                case 11:
                    // Bound the intermediate result too, even with many Bxx commands.
                    if (dest > 10) return -1;
                    dest = dest * 100 + decimal;
                    jump = true;
                    break;
                case 13:
                    dest = s->position + 1;
                    line = decimal < m->rows ? decimal : 0;
                    jump = true;
                    break;
                case 15:
                    if (!p) return 0;          // F00 ends the song
                    s->speed = p;
                    break;
                }
            }
        }
        if (!when) ticks = s->speed;
        when = following;
    } while (when < 16 && when < ticks);

    if (!jump && ++s->row < m->rows)
        s->hundreds = dest;
    else
    {
        if (!jump) dest = s->position + 1;
        if (dest > m->count) return -1;
        s->position = dest == m->count ? m->restart : dest;
        s->row = line;
        s->hundreds = 0;
    }
    return ticks;
}

bool hvl_duration(hvl_t *m)
{
    order_t s = {.position = m->start, .speed = 6}, anchor = {0};
    unsigned limit = MAX_SECONDS * m->hz, ticks = 0, start = 0;
    unsigned stride = 1, distance = 0;
    for (unsigned rows = 0; ticks <= limit; rows++)
    {
        if (!(rows & 63) && !decoder_continue()) return false;
        int pos = s.position, row = s.row, count = next_row(m, &s, NULL);
        if (count < 0) return false;
        if (!count)
        {
            synth_length(&m->clock, (uint64_t)ticks * SYNTH_RATE / m->hz, 0);
            return ticks != 0;
        }
        ticks += count;
        if (s.position > pos || (s.position == pos && s.row > row)) continue;
        // Detect a repeated backwards transition with constant storage. Both
        // the tempo and pending hundreds digit can affect the next transition.
        if (start && s.position == anchor.position && s.row == anchor.row &&
            s.speed == anchor.speed && s.hundreds == anchor.hundreds)
        {
            uint32_t body = start + (SYNTH_LOOPS - 1) * (ticks - start);
            if (body > limit) return false;
            synth_length(&m->clock, (uint64_t)body * SYNTH_RATE / m->hz, SYNTH_FADE * SYNTH_RATE);
            return true;
        }
        if (!start || ++distance == stride)
        {
            anchor = s;
            start = ticks;
            distance = 0;
            stride *= 2;
        }
    }
    return false;
}

void hvl_reset(hvl_t *m)
{
    static const uint8_t left[5] = {128, 96, 64, 32, 0}, right[5] = {128, 160, 193, 225, 255};
    cursor_t *s = m->state;
    memset(s, 0, m->state_size);
    s->next = (order_t){.position = m->start, .speed = 6};
    for (int i = 0; i < m->channels; i++)
    {
        voice_t *v = s->voice + i;
        v->pan = v->base_pan = ((i & 3) == 1 || (i & 3) == 2) ? right[m->stereo] : left[m->stereo];
        v->master = 64;
        v->filter.value = 32;
        v->delta = 1;
        v->random = NOISE_CYCLE;
        v->hold_transpose = FOLLOW;
    }
}

static sweep_t sweep(int value, int a, int b)
{
    return (sweep_t){.value = value, .low = a < b ? a : b, .high = a < b ? b : a};
}

static void instrument(voice_t *v, const uint8_t *ins)
{
    v->ins = ins;
    v->phase = v->ring_phase = 0;
    v->ring_base = 0;
    v->pan = v->base_pan;
    v->slide = v->slide_step = v->slide_limit = 0;
    v->volume = ins[0];
    v->subvolume = 64;
    v->envelope = 0;
    v->attack = ins[2];
    v->decay = ins[4];
    v->sustain = ins[6];
    v->release = ins[7];
    v->attack_step = v->attack ? ins[3] * 256 / v->attack : 0;
    v->decay_step = v->decay ? (ins[5] - ins[3]) * 256 / v->decay : 0;
    v->release_step = v->release ? (ins[8] - ins[5]) * 256 / v->release : 0;
    v->vibrato_delay = ins[13];
    v->vibrato_depth = ins[14] & 15;
    v->vibrato_pos = v->vibrato_offset = 0;
    v->hard_cut = (ins[14] >> 4) & 7;
    v->cut_release = (ins[14] & 128) != 0;
    v->length = ins[1] & 7;
    int shift = 5 - v->length;
    v->square = sweep(v->square.value, ins[16] >> shift, ins[17] >> shift);
    v->filter = sweep(32, ins[12] & 127, ins[19] & 63);
    v->filter_speed = (ins[1] >> 3) | ((ins[12] & 128) >> 2);
    v->override_filter = 0;
    v->override_square = false;
    v->index = v->list_wait = 0;
    v->list_speed = ins[20];
}

static void volume(hvl_t *m, voice_t *v, int p, bool list)
{
    if (p <= 64) v->volume = p;
    else if (p >= 0x50 && p <= 0x90)
    {
        if (list) v->subvolume = p - 0x50;
        else for (int i = 0; i < m->channels; i++) m->state->voice[i].master = p - 0x50;
    }
    else if (p >= 0xa0 && p <= 0xe0) v->master = p - 0xa0;
}

// The two effect columns run in three passes, with the instrument started
// between the first two. A portamento uses the previous track note.
static void trigger(hvl_t *m, voice_t *v)
{
    const row_t *r = &v->step;
    int note = r->note;
    v->delay = -1;
    if (note) v->hold_transpose = FOLLOW;
    for (int i = 0; i < 2; i++)
    {
        int p = r->param[i], lo = p & 15;
        switch (r->fx[i])
        {
        case 5: case 10: v->volume_step = (p >> 4) - lo; break;
        case 7: v->pan = v->base_pan = p ^ 128; break;
        case 14:
            if ((p >> 4) == 12 && lo && lo < v->tempo)
            {
                v->cut_wait = lo;
                v->cut = true;
                v->cut_release = false;
            }
            break;
        case 15: v->tempo = p; break;
        }
    }
    if (r->instrument) instrument(v, m->instrument[r->instrument]);
    v->slide_mode = 0;
    for (int i = 0; i < 2; i++)
    {
        int fx = r->fx[i], p = r->param[i];
        if (fx == 9)
        {
            v->square.value = p >> (5 - v->length);
            v->override_square = true;
        }
        if (fx == 3 || fx == 5)
        {
            if (fx == 3 && p) v->slide_step = p;
            if (note)
            {
                int diff = period[note] - period[v->note];
                if (diff != v->slide) v->slide_limit = diff;
            }
            v->slide_mode = PORTAMENTO;
            note = 0;
        }
    }
    if (note) { v->note = note; v->plant = true; }
    for (int i = 0; i < 2; i++)
    {
        int p = r->param[i], lo = p & 15;
        switch (r->fx[i])
        {
        case 1: case 2:
            v->slide_mode = SLIDE;
            v->slide_step = r->fx[i] == 1 ? -p : p;
            break;
        case 4:
            if (p > 0 && p < 64) v->override_filter = p;
            if (p > 64 && p < 128) v->filter.value = p - 64;
            break;
        case 12: volume(m, v, p, false); break;
        case 14:
            switch (p >> 4)
            {
            case 1: v->slide -= lo; v->plant = true; break;
            case 2: v->slide += lo; v->plant = true; break;
            case 4: v->vibrato_depth = lo; break;
            case 10: v->volume = bounded(v->volume + lo, 0, 64); break;
            case 11: v->volume = bounded(v->volume - lo, 0, 64); break;
            case 15: if (m->hvl && m->file[3] && lo == 1) v->hold_transpose = v->transpose; break;
            }
            break;
        }
    }
}

static void toggle(sweep_t *s, int sign)
{
    s->init = s->on = !s->on;
    s->direction = sign == 15 ? -1 : 1;
}

static void list_effect(hvl_t *m, voice_t *v, int fx, int p)
{
    switch (fx)
    {
    case 0:
        if (p > 0 && p < 64)
        {
            v->filter.value = v->override_filter ? v->override_filter : p;
            v->override_filter = 0;
        }
        break;
    case 1: v->list_step = -p; break;
    case 2: v->list_step = p; break;
    case 3:
        if (!v->override_square) v->square.value = p >> (5 - v->length);
        v->override_square = false;
        break;
    case 4:
        if (!p || (p & 15)) toggle(&v->square, p & 15);
        if (p >> 4) toggle(&v->filter, p >> 4);
        break;
    case 5: v->index = p; break;          // One instruction per tick, even for a self jump
    case 7: case 8:
        v->ring_base = (p & 127) <= 60 ? (p & 127) : 0;
        v->ring_fixed = !(p & 128);
        v->ring_saw = fx == 8;
        v->ring_plant = v->ring_base != 0;
        break;
    case 9: v->pan = p ^ 128; break;
    case 12: volume(m, v, p, true); break;
    case 15: v->list_speed = v->list_wait = p; break;
    }
}

static void performance(hvl_t *m, voice_t *v)
{
    if (v->index < v->ins[21])
    {
        // The original wait counter uses a signed byte and explicitly
        // retriggers at 128. Avoid depending on the target's plain char.
        if (v->list_wait <= 1 || v->list_wait >= 128)
        {
            const uint8_t *p = v->ins + 22 + v->index++ * (m->hvl ? 5 : 4);
            command_t c = hvl_command(m, p);
            v->list_wait = v->list_speed;
            if (c.wave) { v->wave = c.wave; v->list_slide = 0; }
            v->list_step = 0;
            for (int i = 0; i < 2; i++) list_effect(m, v, c.fx[i], c.param[i]);
            if (c.note)
            {
                v->base = c.note;
                v->fixed = c.fixed;
                v->plant = true;
            }
        }
        else v->list_wait--;
    }
    else if (v->list_wait) v->list_wait--;
    else v->list_step = 0;
    if (v->list_step)
    {
        v->list_slide = (int16_t)(v->list_slide + v->list_step);
        if (v->list_slide) v->plant = true;
    }
}

static void modulate(sweep_t *s, int steps, int wait, int low, int high)
{
    if (!s->on || --s->wait > 0) return;
    if (s->init)
    {
        s->init = false;
        if (s->value <= s->low) { s->entering = true; s->direction = 1; }
        else if (s->value >= s->high) { s->entering = true; s->direction = -1; }
    }
    while (steps--)
    {
        if (s->value == s->low || s->value == s->high)
        {
            if (s->entering) s->entering = false;
            else s->direction = -s->direction;
        }
        s->value += s->direction;
    }
    s->value = bounded(s->value, low, high);
    s->wait = wait > 0 ? wait : 1;
}

static void envelope(voice_t *v, int tempo)
{
    if (v->hard_cut && v->next_instrument)
    {
        if (v->cut) v->hard_cut = 0;
        else
        {
            v->cut = true;
            v->cut_wait = bounded(tempo - v->hard_cut, 0, tempo);
            v->cut_ticks = tempo - v->cut_wait;
        }
    }
    if (v->cut && v->cut_wait-- == 0)
    {
        v->cut = false;
        if (v->cut_release && v->cut_ticks)
        {
            v->release = v->cut_ticks;
            v->release_step = (v->ins[8] * 256 - v->envelope) / v->release;
            v->attack = v->decay = v->sustain = 0;
        }
        else v->volume = 0;
    }
    if (v->attack)
    {
        v->envelope += v->attack_step;
        if (!--v->attack) v->envelope = v->ins[3] * 256;
    }
    else if (v->decay)
    {
        v->envelope += v->decay_step;
        if (!--v->decay) v->envelope = v->ins[5] * 256;
    }
    else if (v->sustain) v->sustain--;
    else if (v->release)
    {
        v->envelope += v->release_step;
        if (!--v->release) v->envelope = v->ins[8] * 256;
    }
    v->volume = bounded(v->volume + v->volume_step, 0, 64);
}

static uint32_t increment(const voice_t *v, int base, bool fixed)
{
    int transpose = v->hold_transpose == FOLLOW ? v->transpose : v->hold_transpose;
    int note = fixed ? base : base + transpose + v->note - 1;
    int p = period[bounded(note, 0, 60)] + (fixed ? 0 : v->slide) + v->list_slide + v->vibrato_offset;
    // PAL Paula clock in Q16, constant-folded before the variable divide.
    const uint32_t clock = (3546895ULL << 16) / SYNTH_RATE;
    p = bounded(p, 113, 3424);
    uint32_t delta = clock / (unsigned)p;
#if SYNTH_RATE == 32728
    // Upstream rounds the first division to binary32. Exhausting all
    // 3312 legal periods gives just these three one-unit differences.
    if (p == 937 || p == 1874 || p == 1895) delta++;
#endif
    return delta;
}

static void frame(hvl_t *m, voice_t *v, int tempo)
{
    if (!v->ins) return;
    envelope(v, tempo);
    if (v->slide_mode == SLIDE)
    {
        v->slide = (int16_t)(v->slide + v->slide_step);
        v->plant = true;
    }
    if (v->slide_mode == PORTAMENTO && v->slide != v->slide_limit)
    {
        int diff = v->slide - v->slide_limit;
        int step = diff > 0 ? -v->slide_step : v->slide_step;
        v->slide = ((diff + step) ^ diff) < 0 ? v->slide_limit : (int16_t)(v->slide + step);
        v->plant = true;
    }
    if (v->vibrato_depth)
    {
        if (v->vibrato_delay) v->vibrato_delay--;
        else
        {
            v->vibrato_offset = (vibrato[v->vibrato_pos] * v->vibrato_depth) >> 7;
            v->vibrato_pos = (v->vibrato_pos + v->ins[15]) & 63;
            v->plant = true;
        }
    }
    performance(m, v);
    if (v->wave == 3) modulate(&v->square, 1, v->ins[18], 0, 255);
    int speed = v->filter_speed;
    modulate(&v->filter, speed < 4 ? 5 - speed : 1, speed - 3, 1, 63);
    if (v->wave == 4)
    {
        v->noise_start = v->random & (2 * NOISE_CYCLE - 2);
        uint32_t r = v->random + 2239384u;
        // Preserve the arithmetic right shift of the original 32-bit generator.
        uint32_t a = (r >> 8) | (r << 24);
        if (r >> 31) a |= 0xff000000u;
        v->random = ((a + 782323u) ^ 75u) - 6735u;
    }
    if (v->plant) v->delta = increment(v, v->base, v->fixed);
    if (v->ring_plant) v->ring_delta = increment(v, v->ring_base, v->ring_fixed);
    v->plant = v->ring_plant = false;
    int vol = (bounded(v->envelope >> 8, 0, 64) * v->volume) >> 6;
    v->level = v->wave ? (((vol * v->subvolume) >> 6) * v->master) >> 6 : 0;
}

bool hvl_tick(hvl_t *m)
{
    cursor_t *s = m->state;
    if (!s->wait)
    {
        int n = next_row(m, &s->next, s->voice);
        if (n <= 0) return false;
        s->wait = n;
        for (int i = 0; i < m->channels; i++)
            if (!s->voice[i].delay) trigger(m, s->voice + i);
    }
    for (int i = 0; i < m->channels; i++)
    {
        voice_t *v = s->voice + i;
        if (v->delay > 0) v->delay--;
        else if (!v->delay) trigger(m, v);
        frame(m, v, s->next.speed);
    }
    s->wait--;
    s->fraction += SYNTH_RATE;
    s->left = s->fraction / m->hz;
    s->fraction -= s->left * m->hz;
    return true;
}
