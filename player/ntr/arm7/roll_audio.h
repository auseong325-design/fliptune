// Private to arm7/main.c. These three ADPCM one-shots live in IWRAM with
// the handler. The ARM9 never passes a pointer to a drawer or card buffer.
#include "roll_audio_bank.h"

enum { ROLL_FIRST = 3, ROLL_VOICES = 8 };
static uint8_t roll_level, roll_next, roll_velocity[ROLL_VOICES];

// Keep the mixer at the cue reference level. Use the divider to preserve
// the balance of soft bass notes at the bottom of the player's volume curve.
static unsigned roll_volume(unsigned velocity)
{
    unsigned product = velocity * (roll_level == 127 ? 128 : roll_level);
    unsigned div = product < 1024 ? 3 : product < 4096 ? 2 : product < 8192 ? 1 : 0;
    unsigned shift = div == 3 ? 3 : 7 - div;
    unsigned volume = (product + (1u << (shift - 1))) >> shift;
    return SOUNDXCNT_VOL_DIV(div) | (volume > 127 ? 127 : volume);
}

static void roll_stop(void)
{
    if (!roll_level) return;
    // A short release on pause and seek, on just these channels.
    for (unsigned step = 0; step < 6; step++)
    {
        bool ringing = false;
        for (unsigned i = ROLL_FIRST; i < ROLL_FIRST + ROLL_VOICES; i++)
        {
            if (!(SCHANNEL_CR(i) & SOUNDXCNT_ENABLE)) continue;
            SCHANNEL_VOL(i) >>= 1;
            ringing = true;
        }
        if (!ringing) break;
        swiDelay(1400);
    }
    for (unsigned i = ROLL_FIRST; i < ROLL_FIRST + ROLL_VOICES; i++)
        SCHANNEL_CR(i) = 0;
    roll_level = roll_next = 0;
    if (!(SCHANNEL_CR(SPU_CH_CUE) & SOUNDXCNT_ENABLE)) set_master(master);
}

static void roll_handler(uint32_t word, void *unused)
{
    (void)unused;
    if (!word || word == NTR_ROLL_BARRIER)
    {
        roll_stop();
        if (word) fifoSendValue32(NTR_ROLL_FIFO, word);
        return;
    }
    if (SCHANNEL_CR(NTR_CH_LEFT) & SOUNDXCNT_ENABLE) return;
    unsigned gain = word & 127, velocity = (word >> 7) & 127, key = word >> 14;
    if (!gain || key >= sizeof(roll_keys) / sizeof(roll_keys[0])) return;
    if (!roll_level)
    {
        if (!velocity) return;
        set_master(96);
    }
    if (gain != roll_level)
    {
        roll_level = gain;
        for (unsigned i = 0; i < ROLL_VOICES; i++)
        {
            if (!(SCHANNEL_CR(ROLL_FIRST + i) & SOUNDXCNT_ENABLE)) continue;
            unsigned volume = roll_volume(roll_velocity[i]);
            // Update just the low bytes, without retriggering the attack.
            volatile uint8_t *reg = (volatile uint8_t *)&SCHANNEL_CR(ROLL_FIRST + i);
            reg[0] = volume;
            reg[1] = volume >> 8;
        }
    }
    if (!velocity) return;
    unsigned ch = ROLL_FIRST + roll_next;
    roll_velocity[roll_next] = velocity;
    roll_next = (roll_next + 1) % ROLL_VOICES;
    SCHANNEL_CR(ch) = 0;
    SCHANNEL_SOURCE(ch) = (uintptr_t)(roll_bank + roll_keys[key].at);
    SCHANNEL_TIMER(ch) = (uint16_t)-roll_keys[key].timer;
    SCHANNEL_REPEAT_POINT(ch) = 0;
    SCHANNEL_LENGTH(ch) = roll_keys[key].words;
    SCHANNEL_CR(ch) = SOUNDXCNT_ENABLE | SOUNDXCNT_ONE_SHOT | SOUNDXCNT_FORMAT_ADPCM |
                      SOUNDXCNT_PAN(roll_keys[key].pan) | roll_volume(velocity);
}
