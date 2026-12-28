// The DS credits own no stream or bitmap. The song's pin positions are
// also the scroll clock, so a seek, nap or replay moves both screens too.
#include <nds.h>
#include "../../arm9/source/studio/shell.h"
#include "host.h"
#include "roll_art.h"
#include "roll_audio.h"

static uint32_t position, last;
static bool playing, asleep, dragging;

static bool enter(const char *arg)
{
    position = 0;
    playing = asleep = true;
    dragging = false;
    roll_audio_open();
    return true;
}

void roll_rest(void)
{
    if (!asleep) roll_audio_frame(position, false, 0);
    asleep = true;
    dragging = false;
}

static bool advance(void)
{
    const uint32_t t = ms();
    bool moving = playing && !dragging;
    if (moving && !asleep)
    {
        position += t - last;
        if (position >= roll_audio_length())
        {
            position = roll_audio_length();
            playing = false;
        }
    }
    last = t;
    asleep = false;
    roll_audio_frame(position, playing && !dragging, host_volume());
    return moving;
}

static bool input(const pad_t *p)
{
    const bool button = p->tap && p->y >= 164;
    if ((p->down & (KEY_B | KEY_START)) || (button && p->x < 46))
    {
        leave_drawer();
        return true;
    }
    if (p->rep & (KEY_UP | KEY_DOWN))
        host_set_volume(host_volume() + ((p->rep & KEY_UP) ? 1 : -1));
    const uint32_t end = roll_audio_length();
    if (p->tap) dragging = p->x >= 42 && p->x <= 214 && p->y >= 150 && p->y < 164;
    if (dragging)
    {
        int x = p->x - 46;
        position = x <= 0 ? 0 : x >= 164 ? end : end * x / 164;
        if (p->lift || !p->touch) dragging = false;
        if (position == end) playing = false;
    }
    else if ((p->down & KEY_Y) || (button && p->x >= 210))
    {
        position = 0;
        playing = true;
    }
    else if ((p->down & KEY_A) || (button && p->x >= 94 && p->x < 162) ||
             (p->tap && p->x >= 76 && p->x < 190 && p->y >= 58 && p->y < 150))
    {
        if (position == end) position = 0;
        playing = !playing;
    }
    else if (p->rep & (KEY_LEFT | KEY_RIGHT))
    {
        if (p->rep & KEY_LEFT) position = position < 5000 ? 0 : position - 5000;
        else if (position + 5000 < end) position += 5000;
        else { position = end; playing = false; }
    }
    return true;
}

static void paint(bool all)
{
    roll_paint(position, roll_audio_length(), playing && !dragging, roll_audio_light(), all);
}

const page_t page_credits = {
    .open = enter, .close = roll_audio_close, .draw = paint, .input = input, .tick = advance
};
