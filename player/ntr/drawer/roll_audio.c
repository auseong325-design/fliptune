// A Light Left On, DS edition. Send the pins as the page crosses them.
// No PCM buffer, callback or address of this unloadable module goes to ARM7.
#include "roll_audio.h"
#ifndef ROLL_AUDIO_TEST
#include <nds.h>
#endif
#include "../ntr_ipc.h"
#include "roll_audio_score.h"

enum { PINS = sizeof(roll_pins) / sizeof(roll_pins[0]), JUMP_MS = 120 };
static struct roll {
    uint32_t position, hit;
    uint16_t next;
    uint8_t strength, gain;
    bool open, touched, stopping;
} r;

void roll_audio_close(void)
{
    if (r.touched)
    {
        // Wait for silence before handing back the mixer. A lost reply
        // cannot pin the drawer in RAM or leave an SPU loop behind: even
        // the longest sample is a one-shot in the other CPU's own image.
        while (fifoCheckValue32(NTR_ROLL_FIFO)) fifoGetValue32(NTR_ROLL_FIFO);
        for (unsigned i = 0; i < 4; i++)
        {
            fifoSendValue32(NTR_ROLL_FIFO, NTR_ROLL_BARRIER);
            if (!fifoCheckValue32(NTR_ROLL_FIFO)) swiWaitForVBlank();
            if (fifoCheckValue32(NTR_ROLL_FIFO) && fifoGetValue32(NTR_ROLL_FIFO) == NTR_ROLL_BARRIER)
                break;
        }
    }
    r = (struct roll){0};
}

void roll_audio_open(void)
{
    if (r.open) roll_audio_close();
    r.open = true;
}

void roll_audio_frame(uint32_t position_ms, bool playing, unsigned volume)
{
    if (!r.open) return;
    uint32_t ms = position_ms < ROLL_END_MS ? position_ms : ROLL_END_MS;
    bool jump = ms < r.position || ms - r.position > JUMP_MS;
    unsigned gain = roll_gain[volume < 32 ? volume : 31];
    if (ms == ROLL_END_MS) playing = false;
    r.position = ms;
    if (jump || !playing)
    {
        r.strength = 0;
        if (jump) r.next = 0;
        while (r.next < PINS && roll_pins[r.next].ms < ms) r.next++;
    }
    if (r.gain && (r.stopping || jump || !playing || !gain))
    {
        r.stopping = !fifoSendValue32(NTR_ROLL_FIFO, 0);
        if (r.stopping) return;
        r.gain = 0;
    }
    if (!playing) return;
    if (r.gain && gain != r.gain && fifoSendValue32(NTR_ROLL_FIFO, gain))
        r.gain = gain;

    while (r.next < PINS && roll_pins[r.next].ms <= ms)
    {
        // A full FIFO may defer a pin by a frame. Never replay a backlog.
        if (ms - roll_pins[r.next].ms > JUMP_MS)
        {
            r.next++;
            continue;
        }
        unsigned v = roll_pins[r.next].velocity;
        if (gain)
        {
            uint32_t pin = NTR_ROLL_PIN(gain, v, roll_pins[r.next].key);
            if (!fifoSendValue32(NTR_ROLL_FIFO, pin)) break;
            r.touched = true;
            r.gain = gain;
        }
        r.hit = roll_pins[r.next++].ms;
        r.strength = v >= 96 ? 255 : 63 + v * 2;
    }
}

uint32_t roll_audio_length(void) { return ROLL_END_MS; }

unsigned roll_audio_light(void)
{
    uint32_t age = r.position - r.hit;
    if (age >= 256) return 0;
    unsigned left = 256 - age;
    return (r.strength * left * left) >> 16;
}
