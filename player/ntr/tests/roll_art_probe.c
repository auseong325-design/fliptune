// Host and ARMv5TE, using the drawer's real clipping, dirty rows and font.
#include <string.h>
#include "../../tests/arm_harness.h"
#include "../arm9/lang.h"
#include "../drawer/port.h"
#include "../drawer/roll_art.h"
#include "../ui.h"
#include "gfx.h"

enum { FRAME = 256 * 192, END = 90901 };
static uint16_t lcd[2][FRAME], visible[2][FRAME], author[12 * 256];
static uint32_t trace[600], count;
static bool overflow;

uint16_t *host_screen(int s) { return lcd[s]; }
void ui_test_draw(int s) { (void)s; }
void ui_test_text_overflow(int x, int y, int need, int width, const char *text)
{
    (void)x; (void)y; (void)need; (void)width; (void)text;
    overflow = true;
}

static int frame(uint32_t ms, uint32_t length, bool playing, unsigned pulse, bool all)
{
    roll_paint(ms, length, playing, pulse, all);
    for (int s = 0; s < 2; s++)
    {
        int lo, hi;
        bool dirty = gfx_present(s);
        REQUIRE(port_rows(s, &lo, &hi) == dirty);
        REQUIRE(lo >= 0 && lo <= hi && hi <= 192);
        REQUIRE(!all || (lo == 0 && hi == 192));
        if (dirty) memcpy(visible[s] + lo * 256, lcd[s] + lo * 256, (hi - lo) * 512);
    }
    REQUIRE(!memcmp(lcd, visible, sizeof(lcd)));
    memset(lcd, 0, sizeof(lcd));
    roll_paint(ms, length, playing, pulse, true);
    REQUIRE(!memcmp(lcd, visible, sizeof(lcd)));
    uint32_t hash = 2166136261u;
    for (int s = 0; s < 2; s++)
    {
        int lo, hi;
        REQUIRE(gfx_present(s) && port_rows(s, &lo, &hi) && lo == 0 && hi == 192);
        for (int i = 0; i < FRAME; i++)
        {
            REQUIRE(lcd[s][i] & 0x8000);
            hash = (hash ^ lcd[s][i]) * 16777619u;
        }
    }
    roll_paint(ms, length, playing, pulse, false);
    REQUIRE(!gfx_present(TOP) && !gfx_present(BOT));
    REQUIRE(!overflow && count < sizeof(trace) / sizeof(*trace));
    trace[count++] = hash;
    return 0;
}

// Reassemble each possible split of the name from the two physical
// buffers. At no point should either half be lost, repeated or dimmed.
static int hinge(void)
{
    const char *name = "auseong325-design";
    const uint16_t ink = RGB(255, 244, 218);
    int x = (256 - ui_text_width(name)) / 2;
    ui_text_draw(author, x, 0, 256 - x, name, ink);
    unsigned seen = 0;
    for (int ms = 3000; ms < 6000; ms += 80)
    {
        REQUIRE(frame(ms, END, true, ms & 255, false) == 0);
        for (int cut = 0; cut <= 12; cut++)
        {
            bool match = true;
            for (int row = 0; row < 12 && match; row++)
            {
                int y = 192 - cut + row;
                uint16_t *line = lcd[y / 192] + (y % 192) * 256;
                for (int j = x; j < 256 - x; j++)
                    if ((line[j] == ink) != (author[row * 256 + j] == ink)) { match = false; break; }
            }
            if (match) seen |= 1u << cut;
        }
    }
    REQUIRE(seen == 0x1fff);
    return 0;
}

int exercise(unsigned language)
{
    language_id = language;
    language_en = language != LANG_KO;
    gfx_clip(13, 15, 210, 162);
    REQUIRE(frame(0, END, true, 255, true) == 0);
    REQUIRE(gfx_clip_rect.x0 == 13 && gfx_clip_rect.x1 == 223 &&
            gfx_clip_rect.y0 == 15 && gfx_clip_rect.y1 == 177);
    gfx_noclip();
    REQUIRE(frame(0, END, true, 0, false) == 0);
    REQUIRE(trace[count - 1] != trace[count - 2]);
    REQUIRE(hinge() == 0);
    for (unsigned ms = 0; ms < END; ms += 389)
        REQUIRE(frame(ms, END, true, ms & 255, false) == 0);
    REQUIRE(frame(END, END, false, 0, false) == 0);
    REQUIRE(frame(END + 1, END, false, 0, false) == 0);
    REQUIRE(trace[count - 1] == trace[count - 2]);
    REQUIRE(frame(0, END, false, 0, false) == 0);
    REQUIRE(frame(0, END, true, 0, false) == 0);
    REQUIRE(trace[count - 1] != trace[count - 2]);
    REQUIRE(frame(0, 0, false, 0, false) == 0);
    REQUIRE(frame(UINT32_MAX, UINT32_MAX, false, 0, false) == 0);
    return 0;
}

int main(void)
{
    for (unsigned id = LANG_KO; id <= LANG_EN; id++)
    {
        int err = run_case(id);
        if (err) return err;
    }
#ifndef __arm__
    bool localized = false;
    for (unsigned id = 0; id < LANGUAGE_COUNT; id++)
    {
        REQUIRE(lang_set(id, NULL));
        if (id > LANG_EN && strcmp(language_text("Credits Room"), "Credits Room")) localized = true;
        for (unsigned ms = 0; ms < END; ms += 12000)
            roll_paint(ms, END, true, 127, true);
        roll_paint(END, END, false, 0, true);
        REQUIRE(!overflow);
    }
    REQUIRE(localized); // Don't pass a stale pack that only supplied the English fallback.
#endif
    emit(1, trace, count * sizeof(*trace));
    return 0;
}
