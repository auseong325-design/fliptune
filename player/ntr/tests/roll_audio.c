// Exercise both ends of the DS credits transport on a little-endian host.
// cc -std=c11 -O1 -fsanitize=address,undefined roll_audio.c -o /tmp/roll && /tmp/roll
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#define FIFO_USER_07 14
#define ROLL_AUDIO_TEST
static bool fifoSendValue32(unsigned channel, uint32_t word);
static bool fifoCheckValue32(unsigned channel);
static uint32_t fifoGetValue32(unsigned channel);
static void swiWaitForVBlank(void);
#include "../drawer/roll_audio.c"

static uint32_t control[16], words[16];
static uint16_t timer[16], repeat[16];
static uintptr_t source[16];
static unsigned mixer, master = 41, blanks, barriers, attacks, refused;
static bool in_handler, ack, lose_ack;
#define SCHANNEL_CR(i) control[i]
#define SCHANNEL_VOL(i) (*(uint8_t *)&control[i])
#define SCHANNEL_LENGTH(i) words[i]
#define SCHANNEL_SOURCE(i) source[i]
#define SCHANNEL_TIMER(i) timer[i]
#define SCHANNEL_REPEAT_POINT(i) repeat[i]
#define SPU_CH_CUE 2
#define SOUNDXCNT_VOL_DIV(d) ((d) << 8)
#define SOUNDXCNT_PAN(p) ((p) << 16)
#define SOUNDXCNT_ENABLE (1u << 31)
#define SOUNDXCNT_ONE_SHOT (1u << 28)
#define SOUNDXCNT_FORMAT_ADPCM (2u << 29)
static void set_master(unsigned level) { mixer = level; }
static void swiDelay(unsigned cycles) { (void)cycles; }
#include "../arm7/roll_audio.h"

static void quiet(void)
{
    assert(!roll_level);
    for (unsigned i = ROLL_FIRST; i < ROLL_FIRST + ROLL_VOICES; ++i) assert(!control[i]);
}

static bool fifoSendValue32(unsigned channel, uint32_t word)
{
    assert(channel == NTR_ROLL_FIFO);
    if (in_handler)
    {
        assert(word == NTR_ROLL_BARRIER);
        quiet();             // Only acknowledge after ALL channels have stopped.
        ack = !lose_ack;
        return ack;
    }
    if (refused) { refused--; return false; }
    unsigned ch = ROLL_FIRST + roll_next;
    in_handler = true;
    roll_handler(word, NULL);
    in_handler = false;
    if (word == NTR_ROLL_BARRIER) barriers++;
    else if (word >> 7)
    {
        if (attacks < PINS)
            assert(word == NTR_ROLL_PIN(127u, roll_pins[attacks].velocity, roll_pins[attacks].key));
        attacks++;
        assert(mixer == 96);
        assert((control[ch] >> 27) == ((SOUNDXCNT_ENABLE | SOUNDXCNT_ONE_SHOT | SOUNDXCNT_FORMAT_ADPCM) >> 27));
        assert(source[ch] >= (uintptr_t)roll_bank && !(source[ch] & 3));
        assert(source[ch] + 4 * words[ch] <= (uintptr_t)roll_bank + sizeof(roll_bank));
        assert(words[ch] && timer[ch] && !repeat[ch] && SCHANNEL_VOL(ch));
    }
    return true;
}

static bool fifoCheckValue32(unsigned channel) { assert(channel == NTR_ROLL_FIFO); return ack; }
static uint32_t fifoGetValue32(unsigned channel)
{
    assert(fifoCheckValue32(channel));
    ack = false;
    return NTR_ROLL_BARRIER;
}
static void swiWaitForVBlank(void) { blanks++; }

int main(void)
{
    assert(roll_audio_length() == 90901 && PINS == 184 && sizeof(roll_pins[0]) == 4);
    control[0] = SOUNDXCNT_ENABLE;
    roll_handler(NTR_ROLL_PIN(127u, 70u, 5u), NULL);
    assert(control[0] == SOUNDXCNT_ENABLE);
    quiet();
    control[0] = 0;
    roll_handler(UINT32_MAX, NULL);
    roll_handler(NTR_ROLL_PIN(0u, 3u, 0u), NULL);
    quiet();
    // A whole play, sometimes crossing both pins of a rolled chord in one pass.
    roll_audio_open();
    unsigned n = 0;
    for (uint32_t ms = 0; ms < ROLL_END_MS; ms += 1 + (ms * 17 + 13) % 49)
    {
        roll_audio_frame(ms, true, 31);
        roll_audio_frame(ms, true, 31);
        while (n < PINS && roll_pins[n].ms <= ms) n++;
        assert(attacks == n && roll_audio_light() <= 255);
    }
    assert(n == PINS);
    roll_audio_frame(UINT32_MAX, true, 31);
    quiet();
    assert(!roll_audio_light() && mixer == master);
    roll_audio_frame(1262, true, 0);
    assert(roll_audio_light() && attacks == n);
    roll_audio_frame(1262, true, 31);
    assert(attacks == n);       // unmuting does not replay a missed attack
    roll_audio_frame(2106, true, 31);
    unsigned peak = roll_audio_light();
    n++;
    assert(peak && attacks == n);
    unsigned previous = UINT32_MAX;
    for (unsigned v = 31; v; v--)
    {
        roll_audio_frame(2150, true, v);
        unsigned div = control[3] >> 8 & 3;
        unsigned gain = SCHANNEL_VOL(3) * 16 >> (div == 3 ? 4 : div);
        assert(gain && gain <= previous && attacks == n);
        previous = gain;
    }
    assert(roll_audio_light() < peak);
    roll_audio_frame(2160, true, 0);
    quiet();
    roll_audio_frame(2532, true, 99);
    n++;
    assert(attacks == n && roll_level == 127);
    roll_audio_frame(2532, false, 31);
    quiet();
    assert(!roll_audio_light());
    roll_audio_frame(2532, true, 31);
    assert(attacks == n);
    roll_audio_frame(86977, true, 31);
    n++;
    assert(attacks == n);
    refused = 1;
    roll_audio_frame(3811, true, 31);
    roll_audio_frame(3828, true, 31);
    n += 2;
    assert(attacks == n && roll_next == 2);  // seek retries stop before new pins
    roll_audio_frame(0, true, 31);
    quiet();
    roll_audio_close();
    roll_audio_close();
    assert(barriers == 1 && !ack);
    // No late call can restart the bank after the page is closed.
    roll_audio_frame(1262, true, 31);
    quiet();
    control[2] = SOUNDXCNT_ENABLE | 37;
    roll_audio_open();
    roll_audio_frame(1262, true, 31);
    n++;
    assert(attacks == n);
    refused = 1;
    lose_ack = true;
    roll_audio_close();
    quiet();
    assert(blanks == 4 && barriers == 4 && control[2] == (SOUNDXCNT_ENABLE | 37));
    for (unsigned ch = 11; ch < 16; ch++) assert(!control[ch]);
    assert(!control[0] && !control[1]);
    printf("PASS %u pins, pause/seek/restart, mute, all gains, stop and lost ack\n", PINS);
}
