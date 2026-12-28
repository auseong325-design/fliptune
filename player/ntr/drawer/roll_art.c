// DS Fliptune's little theatre. One strip of type runs behind the two
// windows. Its position and every moving part are functions of song time.
#include <string.h>
#include "roll_art.h"
#include "gfx.h"
#include "utext.h"
#include "preferences.h"
#include "opening_data.h"
#include "../version.h"

enum { WING = 20, WIDTH = 256 - 2 * WING, ROOF = 48, SILL = 56, SONG_Y = 1213, TRAVEL = SONG_Y - 211 };

#define INK   RGB(16, 8, 32)
#define WINE  RGB(80, 32, 64)
#define BRASS RGB(170, 99, 57)
#define HONEY RGB(255, 197, 106)
#define PAPER RGB(255, 244, 218)

enum { NAME, HEADING, QUIET, FINISH, FLOURISH };
enum { CREDITS, BOX, TRACK_TITLE, SONG, AUTHOR, SYSTEM, SOUND, VIDEO, FONTS, LANGUAGE, TESTS, THANKS, ENCORE };

static const char *caption(int id)
{
    switch (id)
    {
    case CREDITS:  return TX("크레딧 룸", "Credits Room");
    case BOX:      return TX("오르골", "Music box");
    case TRACK_TITLE: return TX("곡명", "Now playing");
    case SONG:     return TX("불이 꺼진 뒤에도", "A Light Left On");
    case AUTHOR:   return TX("만든 이", "Created by");
    case SYSTEM:   return TX("시스템", "System");
    case SOUND:    return TX("소리", "Sound");
    case VIDEO:    return TX("동영상", "Video");
    case FONTS:    return TX("글꼴", "Fonts");
    case LANGUAGE: return TX("언어", "Language");
    case TESTS:    return TX("테스트", "Testing");
    case THANKS:   return TX("들어 주셔서 감사합니다.", "Thank you for listening.");
    default:       return TX("앞으로도 계속 들어주세요:)", "Hope you’ll keep listening :)");
    }
}

// Rows are in pixels from the top LCD at time zero. Only resolve a
// translated string while it is on stage. Keep all 12 rows at the hinge.
static const struct { uint16_t y; uint8_t style, id; const char *text; } roll[] = {
    {  72, HEADING, CREDITS, NULL },
    { 113, HEADING, TRACK_TITLE, NULL },
    { 136, NAME,    SONG, NULL },
    { 157, QUIET,   0, "6/8    ·    01:31" },

    { 198, HEADING, AUTHOR, NULL },
    { 221, NAME,    0, "auseong325-design" },

    { 272, HEADING, SYSTEM, NULL },
    { 296, NAME,    0, "BlocksDS  ·  Wonderful" },
    { 317, NAME,    0, "libnds  ·  FatFs" },
    { 338, NAME,    0, "Rust  ·  GCC  ·  picolibc" },

    { 385, HEADING, SOUND, NULL },
    { 409, NAME,    0, "Helix DNA  ·  dr_flac" },
    { 430, NAME,    0, "WavPack  ·  Monkey's Audio" },
    { 451, NAME,    0, "ALAC  ·  FFmpeg  ·  Musepack" },
    { 472, NAME,    0, "Xiph.Org  ·  Opus  ·  Speex" },
    { 493, NAME,    0, "libxmp  ·  OpenMPT  ·  MilkyTracker" },
    { 514, NAME,    0, "HivelyTracker  ·  AHX  ·  HVL" },
    { 535, NAME,    0, "Game_Music_Emu  ·  SAP" },
    { 556, NAME,    0, "ymfm  ·  jsSID  ·  S98  ·  MDX" },
    { 577, NAME,    0, "MuseScore_General  ·  MIDI" },
    { 598, NAME,    0, "Fliptune  ·  QOA  ·  WebA  ·  XMI" },
    { 619, NAME,    0, "CREDITS.md  ·  Formats.md" },

    { 666, HEADING, VIDEO, NULL },
    { 690, NAME,    0, "PL_MPEG  ·  kjmp2" },

    { 737, HEADING, FONTS, NULL },
    { 761, NAME,    0, "Galmuri  ·  Lee Minseo" },
    { 782, NAME,    0, "Noto  ·  Unifont  ·  Fusion Pixel" },
    { 803, NAME,    0, "Heebo  ·  Sarabun" },

    { 850, HEADING, LANGUAGE, NULL },
    { 874, NAME,    0, "3DS Fliptune" },
    { 895, NAME,    0, "Unicode  ·  Unihan" },

    { 942, HEADING, TESTS, NULL },
    { 966, NAME,    0, "melonDS  ·  QEMU" },
    { 987, NAME,    0, "TWiLight Menu++  ·  nds-bootstrap" },

    {1010, HEADING, 0, "T3 Code" },
    {1029, NAME,    0, "Claude  ·  Opus 5.6" },
    {1047, NAME,    0, "Codex  ·  GPT-6.3 Astra" },

    {1071, FLOURISH, 0, NULL },
    {1097, NAME,    0, "DS Fliptune  " APP_VERSION },
    {1119, FINISH,  THANKS, NULL },
    {1137, NAME,    ENCORE, NULL },
    {1156, FLOURISH, 0, NULL },
    {1175, QUIET,   BOX, NULL },
    {SONG_Y, NAME,  SONG, NULL }
};

// A pair of dithered scanlines for both LCDs. The central pool of light
// would otherwise break into wide vertical bands at five bits per channel.
static uint16_t sky[2][WIDTH];

static int magnitude(int x) { return x < 0 ? -x : x; }

static void star(int s, int x, int y, int r, uint16_t c)
{
    rect(s, x - r, y, 2 * r + 1, 1, c);
    rect(s, x, y - r, 1, 2 * r + 1, c);
    if (r > 2) rect(s, x - 1, y - 1, 3, 3, c);
    rect(s, x, y, 1, 1, PAPER);
}

static void sky_rows(int s, int from, int to)
{
    uint16_t *dst = utext_fb(s);
    for (int y = from; y < to; y++)
        memcpy(dst + y * 256 + WING, sky[y & 1], sizeof(sky[0]));
    gfx_dirty(s, WING, from, WIDTH, to - from);
}

// The ribbon of the upper curtain runs down into the wings. Lay it in
// once, outside the area where scrolling type will land.
static void wings(void)
{
    static const uint16_t velvet[] = {
        RGB(44, 17, 46), RGB(69, 21, 58), RGB(97, 30, 65), RGB(129, 41, 76),
        RGB(156, 53, 86), RGB(130, 39, 78), RGB(82, 24, 60), RGB(50, 13, 43)
    };
    static const uint8_t threshold[2][4] = {{0, 4, 1, 5}, {6, 2, 7, 3}};
    for (int i = 0; i < WIDTH; i++)
    {
        int x = 2 * i + 1 - WIDTH;
        int dim = x * x * 11 >> 15;
        for (int j = 0; j < 2; j++)
        {
            int t = threshold[j][i & 3];
            sky[j][i] = RGB(29 - dim + t, 21 - dim * 3 / 4 + t, 50 - dim * 3 / 2 + t);
        }
    }
    sky_rows(TOP, 0, ROOF);
    for (int y = 0; y < 192 + 111; y++)
    {
        int s = y < 192 ? TOP : BOT;
        uint16_t *line = utext_fb(s) + (y - 192 * s) * 256;
        int bow = y < ROOF ? (ROOF - y) * (ROOF - y) >> 5 : 0;
        int w = WING + bow - (y < 149 ? y : 298 - y) / 20;
        for (int x = 0; x < WING + bow; x++)
        {
            uint16_t c = velvet[(x - (w >> 1)) & 7];
            if (x >= w) c = INK;
            else if (x == w - 1) c = y < ROOF ? HONEY : BRASS;
            else if (x == w - 2) c = WINE;
            else if (x == w - 4 && y < 37) c = BRASS;
            else if (y >= 146 && y < 151) c = y == 147 ? HONEY : BRASS;
            line[x] = line[255 - x] = c;
        }
    }
    uint16_t *mark = utext_fb(TOP) + 7 * 256 + (256 - WORD_WIDTH) / 2;
    for (int y = 0; y < WORD_HEIGHT; y++)
    for (int x = 0; x < WORD_WIDTH; x++)
    {
        int i = y * WORD_WIDTH + x;
        int k = (word_art[i >> 1] >> (4 * (i & 1))) & 15;
        if (k) mark[y * 256 + x] = 0x8000 | word_colours[k];
    }
    for (int side = -1; side <= 1; side += 2)
    {
        int x = 128 + side * 79;
        star(TOP, x, 26, 3, HONEY);
        star(TOP, x + side * 11, 35, 1, BRASS);
        x = 128 + side * 112;
        rect(TOP, x, 149, 1, 12, BRASS);
        rrect(TOP, x - 2, 159, 5, 6, HONEY);
    }
}

static void rule(int s, int y, int gap, uint16_t c)
{
    int len = WIDTH / 2 - gap;
    if (len > 26) len = 26;
    if (len < 8) return;
    for (int side = -1; side <= 1; side += 2)
    {
        int x = 128 + side * gap;
        rect(s, side < 0 ? x - len : x, y, len, 1, blend(INK, c, 130));
        rect(s, x - 1, y - 1, 3, 3, c);
    }
}

static void type(int s, int offset)
{
    const int lo = s == TOP ? ROOF : 0, hi = s == TOP ? 192 : SILL;
    gfx_clip(WING, lo, WIDTH, hi - lo);
    sky_rows(s, lo, hi);
    // Dust is fixed in the light, so it cannot be mistaken for punctuation.
    for (int k = 0; k < (s == TOP ? 18 : 6); k++)
    {
        int x = WING + 4 + ((k * 17) & 31);
        int y = lo + (k * 43 + 21) % (hi - lo);
        rect(s, k & 1 ? x : 255 - x, y, 1, 1, k % 3 ? RGB(88, 64, 80) : BRASS);
    }
    for (unsigned i = 0; i < sizeof(roll) / sizeof(*roll); i++)
    {
        int y = roll[i].y - offset - 192 * s;
        if (y >= hi) break;
        if (y + 12 <= lo) continue;
        // Fade only at the two outside ends. A line crossing the hinge is
        // painted with exactly the same colour and baseline on both LCDs.
        int edge = s == TOP ? y - lo + 11 : hi - y;
        int fade = edge < 20 ? edge * 13 : 255;
        int style = roll[i].style;
        uint16_t color = style == QUIET ? RGB(205, 164, 156) :
                         style == NAME ? PAPER : HONEY;
        color = blend(sky[0][WIDTH / 2], color, fade);
        if (style == FLOURISH)
        {
            rule(s, y + 6, 10, color);
            for (int k = -3; k <= 3; k++)
                rect(s, 128 - k, y + 3 + magnitude(k), 1, 7 - 2 * magnitude(k), color);
            continue;
        }
        const char *t = roll[i].text ? roll[i].text : caption(roll[i].id);
        if (roll[i].id == SONG && utext_width(t) <= WIDTH - 30)
        {
            // Draw notes in pixels so they also work with the small DS font.
            int dx = (utext_width(t) + 1) / 2 + 10;
            for (int x = 128 - dx; x <= 128 + dx; x += 2 * dx)
            {
                rect(s, x - 3, y + 7, 5, 3, color);
                rect(s, x, y + 1, 2, 7, color);
                rect(s, x + 2, y + 2, 2, 2, color);
            }
        }
        if (style == HEADING) rule(s, y + 6, (utext_width(t) + 1) / 2 + 10, color);
        gfx_text(s, FONT_12, WING, y, WIDTH, t, color, CENTER, 0);
    }
    gfx_noclip();
}

enum { CASE_X = 82, CASE_Y = SILL, RAIL = 157 };

// Varnished boards and an oval of warm light. The high edge of the
// boards is still in shadow. The closer seams are farther apart.
static uint16_t stage_pixel(int x, int y)
{
    int u = x - 128, d = magnitude(u);
    if (y < 111)
    {
        int h = y - SILL;
        int glow = h * 2 - d / 2;
        if (d > h + 30) glow -= (d - h - 30) * 3;
        if (d < h + 18) glow += h / 2;
        uint16_t c = sky[y & 1][x - WING];
        return glow > 0 ? blend(c, RGB(159, 88, 71), glow) : c;
    }
    int v = y - 135;
    int r = u * u + v * v * 19;
    int a = (13700 - r) >> 6;
    if (a < 1) return INK;
    int grain = (x * 17 + y * 47 + ((x + y * 13) >> 2)) & 15;
    int seam = (y == 115 || y == 120 || y == 126 || y == 133 || y == 141 || y == 150);
    if (seam || ((x + ((y * 3 + 11) >> 5) * 61) & 127) == 0) a >>= 1;
    int shadow = u * u + (3 * v + u - 7) * (3 * v + u - 7);
    if (shadow < 2560) a = shadow < 1024 ? a >> 2 : a * ((shadow >> 3) - 64) >> 8;
    return blend(INK, RGB(242, 148, 77), a + grain);
}

static void stage(int x, int y, int w, int h)
{
    uint16_t *fb = utext_fb(BOT);
    for (int j = y; j < y + h; j++)
        for (int i = x; i < x + w; i++) fb[j * 256 + i] = stage_pixel(i, j);
    gfx_dirty(BOT, x, y, w, h);
}

// Keep the plum lacquer, note card and steel teeth of the DS opening.
// Leave the key out of the print so its two bows can turn on their axle.
static void enamel(int x, int y, int w, int h, int light)
{
    uint16_t *fb = utext_fb(BOT) + CASE_Y * 256 + CASE_X;
    for (int j = y; j < y + h; j++)
        for (int i = x; i < x + w; i++)
        {
            int p = j * BOX_SIZE + i;
            int k = (box_art[p >> 1] >> (4 * (p & 1))) & 15;
            if (!k) continue;
            if (j >= 70 && j <= 89 && i <= 26 && (k == 1 || (k >= 10 && k <= 13)))
            {
                int edge = 17 + ((j - 69) * 5 >> 3);
                if (i < edge) continue;
                k = i == edge ? 1 : 2;
            }
            uint16_t c = 0x8000 | box_colours[k];
            if (k == 15) c = blend(c, RGB(255, 236, 172), light);
            fb[j * 256 + i] = c;
        }
    gfx_dirty(BOT, x + CASE_X, y + CASE_Y, w, h);
}

static const int8_t wave[32] = {
    0, 3, 6, 9, 11, 13, 15, 16, 16, 16, 15, 13, 11, 9, 6, 3,
    0,-3,-6,-9,-11,-13,-15,-16,-16,-16,-15,-13,-11,-9,-6,-3
};

static void key(int frame)
{
    const int x = CASE_X + 14, y = CASE_Y + 81;
    int a = wave[frame & 31], b = wave[(frame + 8) & 31];
    stage(x - 12, y - 13, 26, 27);
    enamel(2, 68, 26, 27, 0);
    for (int i = 0; i < 12; i++)
    {
        int j = y - (i >> 2);
        rect(BOT, x + i, j - 2, 1, 5, RGB(106, 54, 22));
        rect(BOT, x + i, j - 1, 1, 2, HONEY);
    }
    for (int side = -1; side <= 1; side += 2)
    {
        int cx = x + side * ((4 * a + 3 * b) >> 4);
        int cy = y + side * ((7 * b - a) >> 4);
        for (int j = 1; j < 6; j++)
            rect(BOT, x + ((cx - x) * j >> 3) - 1, y + ((cy - y) * j >> 3) - 1, 3, 3, BRASS);
        rrect(BOT, cx - 4, cy - 4, 9, 10, RGB(93, 46, 22));
        rrect(BOT, cx - 3, cy - 4, 7, 8, HONEY);
        rrect(BOT, cx - 2, cy - 2, 5, 5, BRASS);
        rect(BOT, cx - 1, cy - 1, 3, 3, RGB(67, 30, 25));
        rect(BOT, cx - 1, cy - 4, 3, 1, PAPER);
    }
    rrect(BOT, x - 2, y - 2, 5, 5, HONEY);
}

// Pins travel down the visible half of the tilted drum, slowing at the
// silhouette and dipping under the comb. No timers or floating point.
static void mechanism(int frame, int light)
{
    // A brief glint where the gilt meets the velvet, on the attack only.
    enamel(51, 4, 9, 9, 0);
    if (light > 96)
        star(BOT, CASE_X + 55, CASE_Y + 8, light >> 6, blend(HONEY, PAPER, light));
    enamel(35, 45, 45, 33, light);
    for (int i = 0; i < 9; i++)
    {
        int phase = (frame + i * 11) & 31;
        int x = CASE_X + 39 + i * 3;
        int y = CASE_Y + 60 - i + (wave[(phase - 8) & 31] * 5 >> 4);
        if (phase >= 16) continue;
        rect(BOT, x, y, 2, 2, BRASS);
        rect(BOT, x, y, 2, 1, PAPER);
    }
    int tooth = frame / 5 % 6;
    int x = CASE_X + 49 + 5 * tooth, y = CASE_Y + 71 - 2 * tooth;
    rect(BOT, x, y, 3, 1, blend(RGB(171, 193, 220), PAPER, light));
    rect(BOT, x - 1, y - 1, 3, 1, blend(RGB(205, 223, 245), HONEY, light));
}

static void air(int frame, int previous, int glow)
{
    for (int i = 0; i < 2; i++)
    {
        int t = (frame + 21 * i) & 31;
        int x = i ? 194 : 57, y = 95 - t;
        if (frame != previous) stage(x - 6, 95 - ((previous + 21 * i) & 31), 13, 11);
        int a = 15 - magnitude(15 - t);
        if (a <= 0) continue;
        uint16_t c = blend(stage_pixel(x, y), HONEY, a * 14 + (glow >> 3));
        x += wave[t] >> 3;
        rect(BOT, x, y, 2, 9, c);
        rect(BOT, x + 2, y + 1, 2, 3, c);
        rect(BOT, x + 4, y + 3, 1, 2, c);
        rect(BOT, x - 3, y + 7, 4, 4, c);
        rect(BOT, x - 4, y + 8, 6, 2, c);
    }
}

static void control(int x, const char *letter, bool playing)
{
    const int y = 174;
    rrect(BOT, x - 16, y - 8, 16, 16, BRASS);
    rrect(BOT, x - 15, y - 7, 14, 14, WINE);
    gfx_text(BOT, FONT_12, x - 16, y - 6, 16, letter, PAPER, CENTER, 0);
    rect(BOT, x + 2, y - 7, 15, 15, INK);
    if (*letter == 'B')
    {
        rect(BOT, x + 4, y - 1, 11, 3, HONEY);
        for (int i = 0; i < 6; i++)
        {
            rect(BOT, x + 3 + i, y + i, 2, 1, HONEY);
            rect(BOT, x + 3 + i, y - i, 2, 1, HONEY);
        }
    }
    else if (*letter == 'Y')
    {
        rect(BOT, x + 3, y - 5, 2, 11, HONEY);
        for (int i = -5; i <= 5; i++)
            rect(BOT, x + 6 + magnitude(i), y + i, 8 - magnitude(i), 1, HONEY);
    }
    else if (playing)
    {
        rect(BOT, x + 4, y - 5, 3, 11, HONEY);
        rect(BOT, x + 11, y - 5, 3, 11, HONEY);
    }
    else
    {
        for (int i = -5; i <= 5; i++)
            rect(BOT, x + 4, y + i, 11 - magnitude(i) * 2, 1, HONEY);
    }
}

static void rail(int position)
{
    rect(BOT, 44, RAIL - 2, 169, 5, INK);
    rect(BOT, 46, RAIL, 165, 1, WINE);
    rect(BOT, 46, RAIL, position, 1, BRASS);
    star(BOT, 46 + position, RAIL, 2, HONEY);
}

void roll_paint(uint32_t ms, uint32_t length_ms, bool playing, unsigned light, bool all)
{
    static struct { bool ready, playing; int offset, frame, light, position; } last;
    if (!length_ms) length_ms = 91000;
    if (ms > length_ms) ms = length_ms;
    int frame = ms >> 6;
    int glow = light > 255 ? 255 : (light >> 4) * 17;
    // Ease into the roll and settle on the last line as the final note
    // decays. The end frame is also the replay screen.
    while (length_ms > UINT32_MAX / (TRAVEL + 20)) { length_ms >>= 1; ms >>= 1; }
    int at = ms * (TRAVEL + 20) / length_ms;
    int position = at * 164 / (TRAVEL + 20);
    int rest = TRAVEL + 20 - at;
    int offset = at < 20 ? at * at / 40 : rest < 20 ? TRAVEL - rest * rest / 40 : at - 10;
    all |= !last.ready;
    // The page owns both screens. Don't let a previous page's text clip
    // split a letter or suppress the dirty rows of a direct bitmap write.
    gfx_clip_t saved = gfx_clip_rect;
    bool clipped = saved.x0 || saved.y0 || saved.x1 != 256 || saved.y1 != 192;
    if (clipped) gfx_noclip();
    if (all)
    {
        wings();
        stage(WING, SILL, WIDTH, 111 - SILL);
        stage(0, 111, 256, RAIL - 111);
        enamel(0, 0, BOX_SIZE, BOX_SIZE, 0);
        star(BOT, 73, 71, 2, BRASS);
        star(BOT, 42, 94, 1, HONEY);
        star(BOT, 177, 88, 3, HONEY);
        star(BOT, 213, 72, 1, BRASS);
        rect(BOT, 0, RAIL - 2, 256, 192 - RAIL + 2, INK);
        control(22, "B", false);
        control(234, "Y", false);
        gfx_dirty(TOP, 0, 0, 256, 192);
        gfx_dirty(BOT, 0, 0, 256, 192);
    }
    if (all || offset != last.offset)
    {
        type(TOP, offset);
        type(BOT, offset);
    }
    if (all || frame != last.frame || glow != last.light)
    {
        mechanism(frame, glow);
        air(frame, all ? frame : last.frame, glow);
    }
    if (all || (frame >> 1) != (last.frame >> 1)) key(frame >> 1);
    if (all || position != last.position) rail(position);
    if (all || playing != last.playing) control(128, "A", playing);
    if (clipped) gfx_clip(saved.x0, saved.y0, saved.x1 - saved.x0, saved.y1 - saved.y0);
    last.ready = true;
    last.offset = offset;
    last.frame = frame;
    last.light = glow;
    last.position = position;
    last.playing = playing;
}
