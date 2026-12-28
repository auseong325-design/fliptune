// Skin helpers from ui.h: 12 px UFH2 bitmap font (player/arm9/data/font12.bin,
// layout from tools/gen_player_fonts.py), rectangles and hit boxes.
#include <stddef.h>
#include <string.h>

#include "font12_bin.h"
#include "ui.h"

// Only the 12 px face is kept on the DS. Each record holds a UTF-16
// code, signed bearing, advance and twelve rows of 16 pixels.
#include "extra12.inc"

static int extra_index(uint32_t c)
{
    unsigned lo = 0, hi = sizeof(extra12) / sizeof(*extra12);
    while (lo < hi)
    {
        unsigned mid = (lo + hi) >> 1;
        if (extra12[mid].code == c) return (int)mid;
        if (extra12[mid].code < c) lo = mid + 1;
        else hi = mid;
    }
    return -1;
}

static struct {
    uint32_t count, height;
    const uint8_t *cp, *adv, *index, *halves;
} font;

static uint32_t rd32(const uint8_t *p)
{
    return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint16_t rd16(const uint8_t *p)
{
    return p[0] | (p[1] << 8);
}

static bool font_ready(void)
{
    if (font.count)
        return true;
    const uint8_t *d = font12_bin;
    if (memcmp(d, "UFH2", 4) != 0)
        return false;
    uint32_t count = rd32(d + 4), height = rd32(d + 8);
    uint32_t cp = rd32(d + 12), adv = rd32(d + 16), bmp = rd32(d + 20);
    // Reject a table that would read outside the embedded file.
    if (!count || count > 65535 - sizeof(extra12)/sizeof(*extra12) || height != 12 ||
        cp > font12_bin_size - 2 * count || adv > font12_bin_size - count ||
        bmp > font12_bin_size - 4 * count)
        return false;
    font.height = height;
    font.cp = d + cp;
    font.adv = d + adv;
    font.index = d + bmp;
    font.halves = font.index + 4 * count;
    font.count = count;
    return true;
}

static int find(uint32_t c)
{
    if (c > 0xFFFF)
        return -1;
    // Use the compact face for Latin extensions, Greek and Cyrillic.
    if (c >= 0x100 && c < 0x530)
    {
        int extra = extra_index(c);
        if (extra >= 0) return (int)font.count + extra;
    }
    int lo = 0, hi = (int)font.count - 1;
    while (lo <= hi)
    {
        int mid = (lo + hi) / 2;
        uint16_t v = rd16(font.cp + 2 * mid);
        if (v == c)
            return mid;
        if (v < c)
            lo = mid + 1;
        else
            hi = mid - 1;
    }
    int extra = extra_index(c);
    return extra < 0 ? -1 : (int)font.count + extra;
}

// One UTF-8 character; invalid bytes give U+FFFD.
static uint32_t next_cp(const char **s)
{
    const unsigned char *p = (const unsigned char *)*s;
    uint32_t c = *p++;
    int extra = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    if (c >= 0x80 && extra == 0)
        c = 0xFFFD;
    else if (extra)
    {
        c &= 0x3F >> extra;
        for (int i = 0; i < extra; i++)
        {
            if ((*p & 0xC0) != 0x80)
            {
                c = 0xFFFD;
                break;
            }
            c = (c << 6) | (*p++ & 0x3F);
        }
    }
    *s = (const char *)p;
    return c;
}

// Most labels are measured and then immediately painted. The immutable
// 12 px font lets the two passes share a 512-byte glyph cache. Comparing
// the full code point keeps colliding Hangul and ASCII characters distinct.
static int glyph(uint32_t c)
{
    static struct { uint16_t cp, index; } cache[128];
    unsigned slot = (c ^ (c >> 7)) & 127;
    if (cache[slot].index && cache[slot].cp == c)
        return cache[slot].index - 1;
    int g = find(c);
    if (g < 0)
        g = find('?');
    if (c <= 0xFFFF && (unsigned)g < 0xFFFF)
    {
        cache[slot].cp = (uint16_t)c;
        cache[slot].index = (uint16_t)(g + 1);
    }
    return g;
}

static int advance(int g)
{
    if (g < 0) return 0;
    return (unsigned)g < font.count ? font.adv[g] : extra12[g - font.count].advance;
}

int ui_text_width(const char *s)
{
    if (!s || !font_ready())
        return 0;
    int w = 0;
    while (*s)
        w += advance(glyph(next_cp(&s)));
    return w;
}

const char *ui_key_label(const char *s)
{
    static char label[8] = "◌";
    if (!s || (uint8_t)*s < 0xc0 || !font_ready()) return s;
    const char *p = s;
    int g = glyph(next_cp(&p));
    if (*p || g < 0 || advance(g) != 0) return s;
    memcpy(label + 3, s, (size_t)(p - s) + 1);
    return label;
}

int ui_text_fit(const char *s, int w)
{
    if (!s || !font_ready())
        return 0;
    const char *p = s;
    int x = 0;
    while (*p)
    {
        const char *q = p;
        int a = advance(glyph(next_cp(&q)));
        if (x + a > w)
            break;
        x += a;
        p = q;
    }
    return (int)(p - s);
}

static int clip_y0, clip_y1 = UI_H, clip_x0, clip_x1 = UI_W;
void ui_text_clip(int x0, int y0, int x1, int y1)
{
    clip_x0 = x0; clip_y0 = y0; clip_x1 = x1; clip_y1 = y1;
}

static void draw_glyph(uint16_t *fb, int g, int x, int y, int minx, int maxx, uint16_t color)
{
    if (g < 0)
        return;
    const uint8_t *b, *bottom;
    if ((unsigned)g < font.count)
    {
        // The packer verifies both indices and all 12 rows for every glyph.
        const uint8_t *ids = font.index + 4 * g;
        b = font.halves + 12 * rd16(ids);
        bottom = font.halves + 12 * rd16(ids + 2);
    }
    else
    {
        unsigned index = g - font.count;
        x += extra12[index].bearing;
        b = (const uint8_t *)extra12[index].rows;
        bottom = b + 12;
    }
    for (uint32_t r = 0; r < 12; r++, b += 2)
    {
        if (r == 6) b = bottom;
        int yy = y + (int)r;
        if (yy < clip_y0 || yy >= clip_y1)
            continue;
        uint16_t bits = rd16(b);
        if (!bits)
            continue;
        uint16_t *line = fb + yy * UI_W;
        for (int i = 0; i < 16; i++)
        {
            int xx = x + i;
            if ((bits & (0x8000 >> i)) && xx >= minx && xx < maxx)
                line[xx] = color;
        }
    }
}

int ui_text_draw(uint16_t *fb, int x, int y, int max_w, const char *s, uint16_t color)
{
    if (!fb || !s || max_w <= 0 || !font_ready())
        return 0;
    int minx = x < clip_x0 ? clip_x0 : x;
    int maxx = x + max_w > clip_x1 ? clip_x1 : x + max_w;
    bool clipped = s[ui_text_fit(s, max_w)] != 0;
    int dot = glyph('.');
    int ell = clipped ? 2 * advance(dot) : 0;
    int cx = x;
    const char *p = s;
    while (*p)
    {
        int g = glyph(next_cp(&p));
        int a = advance(g);
        if (ell && cx + a > x + max_w - ell)
            break;
        draw_glyph(fb, g, cx, y, minx, maxx, color);
        cx += a;
    }
    if (ell)
    {
        draw_glyph(fb, dot, cx, y, minx, maxx, color);
        cx += advance(dot);
        draw_glyph(fb, dot, cx, y, minx, maxx, color);
        cx += advance(dot);
    }
    // Glyphs are clipped at x + max_w even when the ".." alone is wider.
    return cx - x < max_w ? cx - x : max_w;
}

void ui_fill(uint16_t *fb, int x, int y, int w, int h, uint16_t color)
{
    if (!fb)
        return;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > UI_W) w = UI_W - x;
    if (y + h > UI_H) h = UI_H - y;
    if (w <= 0 || h <= 0)
        return;
    for (int r = 0; r < h; r++)
    {
        uint16_t *line = fb + (y + r) * UI_W + x;
        for (int i = 0; i < w; i++)
            line[i] = color;
    }
}

const ui_hitbox_t ui_default_hitboxes[] = {
    {   0, 0, 32, UI_HEADER_H, UI_CTL_BACK },
    { 160, 0, 32, UI_HEADER_H, UI_CTL_FAVORITE },
    { 192, 0, 32, UI_HEADER_H, UI_CTL_SHUFFLE },
    { 224, 0, 32, UI_HEADER_H, UI_CTL_REPEAT },
    { 0, UI_LIST_Y + 0 * UI_ROW_H, UI_W, UI_ROW_H, UI_CTL_ROW0 + 0 },
    { 0, UI_LIST_Y + 1 * UI_ROW_H, UI_W, UI_ROW_H, UI_CTL_ROW0 + 1 },
    { 0, UI_LIST_Y + 2 * UI_ROW_H, UI_W, UI_ROW_H, UI_CTL_ROW0 + 2 },
    { 0, UI_LIST_Y + 3 * UI_ROW_H, UI_W, UI_ROW_H, UI_CTL_ROW0 + 3 },
    { 0, UI_LIST_Y + 4 * UI_ROW_H, UI_W, UI_ROW_H, UI_CTL_ROW0 + 4 },
    { 0, UI_LIST_Y + 5 * UI_ROW_H, UI_W, UI_ROW_H, UI_CTL_ROW0 + 5 },
    {   0, UI_TRANSPORT_Y, 51, UI_TRANSPORT_H, UI_CTL_PREV },
    {  51, UI_TRANSPORT_Y, 52, UI_TRANSPORT_H, UI_CTL_PLAY_PAUSE },
    { 103, UI_TRANSPORT_Y, 51, UI_TRANSPORT_H, UI_CTL_NEXT },
    { 154, UI_TRANSPORT_Y, 51, UI_TRANSPORT_H, UI_CTL_VOL_DOWN },
    { 205, UI_TRANSPORT_Y, 51, UI_TRANSPORT_H, UI_CTL_VOL_UP },
};
const int ui_default_hitbox_count = sizeof(ui_default_hitboxes) / sizeof(ui_default_hitboxes[0]);

int ui_hit_boxes(const ui_hitbox_t *boxes, int count, int x, int y)
{
    for (int i = 0; i < count; i++)
    {
        const ui_hitbox_t *b = &boxes[i];
        if (x >= b->x && x < b->x + b->w && y >= b->y && y < b->y + b->h)
            return b->control;
    }
    return UI_CTL_NONE;
}

int ui_default_hit(const ui_snapshot_t *s, int x, int y)
{
    if (s && x >= 32 && x < 160 && y >= 0 && y < UI_LIST_Y &&
        (ui_has_menu(s->list_kind) || s->list_kind == UI_LIST_QUEUE)) return UI_CTL_MENU;
    if (s && s->tools && (unsigned)x < UI_W && y >= UI_LIST_Y && y < UI_TRANSPORT_Y)
        return UI_CTL_TOOL0 + 2 * ((y-UI_LIST_Y)*4/UI_LIST_H) + (x >= UI_W/2);
    if (s && s->list_count > UI_ROWS && x >= UI_SCROLLBAR_X && x < UI_W &&
        y >= UI_LIST_Y && y < UI_LIST_Y + UI_LIST_H)
        return UI_CTL_SCROLLBAR;
    return ui_hit_boxes(ui_default_hitboxes, ui_default_hitbox_count, x, y);
}
