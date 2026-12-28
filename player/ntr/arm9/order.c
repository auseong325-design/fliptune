#include <limits.h>
#include <stdlib.h>
#include <string.h>

#include "order.h"
#include "ui.h"

// The keyboard's joining and bidi rules cover the Hebrew, Arabic and
// Persian letters it can enter. Keep normal Latin and CJK draws cheap.
static bool has_rtl(const char *s, int bytes)
{
    for (int i = 0; i < bytes && s[i]; i++)
        if ((uint8_t)s[i] >= 0xd7 && (uint8_t)s[i] <= 0xdb) return true;
    return false;
}

const key_order_t *ds_order(const char *s, int bytes)
{
    static char input[KEY_LINE + 1];
    if (!s || bytes <= 0 || bytes > KEY_LINE || !has_rtl(s, bytes)) return NULL;
    memcpy(input, s, bytes);
    input[bytes] = 0;
    return keycap_order(input);
}

const char *ds_display(const char *s)
{
    if (!s || !has_rtl(s, KEY_LINE)) return s;
    const key_order_t *line = keycap_order(s);
    return line ? line->text : s;
}

int ds_column(const key_order_t *line, int caret, int grid)
{
    if (caret < 0 || caret > KEY_LINE) return 0;
    int end = line->edge[caret];
    if (grid)
    {
        int n = 0;
        for (int i = 0; i < end; i++) n += ((uint8_t)line->text[i] & 0xc0) != 0x80;
        return grid * n;
    }
    static char prefix[2 * KEY_LINE];
    memcpy(prefix, line->text, end);
    prefix[end] = 0;
    return ui_text_width(prefix);
}

int ds_nearest(const key_order_t *line, const char *s, int bytes, int x, int grid)
{
    int best = 0, gap = INT_MAX;
    // Mixed-direction runs have nonmonotone logical offsets.
    for (int i = 0; i <= bytes; i++)
    {
        if (i < bytes && ((uint8_t)s[i] & 0xc0) == 0x80) continue;
        int d = abs(ds_column(line, i, grid) - x);
        if (d < gap) { best = i; gap = d; }
    }
    return best;
}
