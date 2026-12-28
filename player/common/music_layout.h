// Geometry shared by the two 256-pixel displays. No heap or card access.
#ifndef MUSIC_LAYOUT_H
#define MUSIC_LAYOUT_H

#include <stdint.h>
#include <string.h>

// The estimate for an unindexed VBR track can end before its audio does.
static inline int music_progress(uint32_t pos, uint32_t length, int width)
{
    if (!length) return 0;
    return pos >= length ? width : (int)((uint64_t)pos * width / length);
}

// Leave the normal renderer in charge of clipping and drawing "..". On a
// long row keep the end too (disc/track numbers and the file extension).
// Both renderers measure UTF-8 in pixels, not characters. Return the part
// to right-align, and reserve its pixels out of the original row width.
static inline const char *music_list_tail(const char *name, int *width,
                                          int (*measure)(const char *))
{
    const char *tail = name + strlen(name);
    const char *start = NULL;
    const char *word = NULL;
    int room = *width / 3, used = 0;
    for (int i = 0; i < 12 && tail > name; ++i)
    {
        const char *p = tail - 1;
        while (p > name && (*p & 0xc0) == 0x80) --p;
        // Measure each character once. Keep the cut off a zero-advance
        // mark, including when a combining sequence meets the width limit.
        char glyph[5] = {0};
        if (tail - p > 4) break;
        memcpy(glyph, p, tail - p);
        int n = measure(glyph);
        if (used + n > room) break;
        used += n;
        tail = p;
        if (!n || *p == ' ') continue;
        start = p;
        if ((i >= 4 || *p == '#') && p > name && (p[-1] == ' ' || p[-1] == '_' || p[-1] == '/'))
            word = p;
    }
    if (tail == name || !start) return NULL;
    tail = word ? word : start;
    *width -= measure(tail);
    return tail;
}

#endif
