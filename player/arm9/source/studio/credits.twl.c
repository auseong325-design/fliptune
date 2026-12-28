// A quiet stage of its own, reached only through Settings > Device.
// The names above the lamp follow the music. Paging never moves a pin.
#include <stdio.h>
#include <nds.h>
#include "shell.h"
#include "../../../toys.twl/curtain.h"

static struct {
    int card, last, position, light, painted;
    uint32_t manual;
    bool playing, dark, corner;
} stage;

static bool enter(const char *arg)
{
    (void)arg;
    stage.card = 0;
    stage.last = stage.position = stage.painted = -1;
    stage.light = 255;
    stage.manual = 0;
    stage.playing = true;
    stage.dark = stage.corner = false;
    curtain_open(now()->prefs.still);
    return true;
}

static bool input(const pad_t *p)
{
    if (p->down & (KEY_B | KEY_START)) { leave_drawer(); return true; }
    if (!app_screens_visible()) return true;
    if (p->down & KEY_A) curtain_play();
    if (p->down & KEY_X) curtain_lid();
    if (p->down & KEY_Y) { curtain_rewind(); stage.manual = 0; }
    if (p->held & (KEY_L | KEY_R)) curtain_turn(p->held & KEY_L ? -2 : 2);
    if (p->rep & KEY_UP) curtain_wind(150);
    if (p->rep & (KEY_LEFT | KEY_RIGHT))
    {
        stage.card = (stage.card + (p->rep & KEY_LEFT ? CURTAIN_CARDS-1 : 1)) % CURTAIN_CARDS;
        stage.manual = ms() + 12000;
    }
    // Keep a way out with the stylus alone. The corner is off the stage.
    bool corner = p->x < 34 && p->y >= 157;
    if (p->tap) stage.corner = corner;
    if (stage.corner)
    {
        if (p->lift && corner) leave_drawer();
        if (p->lift) stage.corner = false;
    }
    else if (p->touch || p->lift) curtain_pen(p->x, p->y, p->tap, p->lift);
    return true;
}

static bool tick(void)
{
    // A pending file or a remote command may have started a different
    // track since this page paused the old one. Give it the output.
    if (player_playing()) { leave_drawer(); return false; }
    if (!app_screens_visible())
    {
        if (!stage.dark) curtain_rest();
        stage.dark = true;
        stage.corner = false;
        return false;
    }
    if (stage.dark) { curtain_rest(); stage.dark = false; }
    curtain_frame(app_gain(), now()->economy);
    if (stage.manual && (int32_t)(ms()-stage.manual) >= 0) stage.manual = 0;
    if (!stage.manual) stage.card = curtain_page();
    stage.light = stage.manual || now()->economy ? 255 : curtain_light();
    return stage.card != stage.last || stage.playing != curtain_turning() ||
           stage.position != curtain_progress() || stage.light != stage.painted;
}

static void plate(int screen, int y, int h)
{
    gfx_dirty(screen,0,y,256,h);
    curtain_backdrop(screen == TOP, utext_fb(screen), y, h);
}

#define GOLD RGB(255,206,123)
#define IVORY RGB(255,244,216)
#define DIM RGB(192,163,119)
#define BRONZE RGB(104,73,41)

static void line(const char *text, int y, int font, uint16_t color)
{
    if (utext_width_font(font, text) > 238) font = FONT_12;
    gfx_text(TOP, font, 9, y, 238, text, blend(0, color, stage.light), CENTER, 0);
}

static void credit_heading(const char *title)
{
    int font = utext_width_font(FONT_16, title) <= 206 ? FONT_16 : FONT_12;
    gfx_text(TOP, font, 23, 50 + (font == FONT_12)*2, 210, title, blend(0, GOLD, stage.light), CENTER, 0);
    for (int k = 0; k < 5; k++)
    {
        rect(TOP, 13+k, 58-k, 2, 1, DIM);
        rect(TOP, 13+k, 58+k, 2, 1, DIM);
        rect(TOP, 241-k, 58-k, 2, 1, DIM);
        rect(TOP, 241-k, 58+k, 2, 1, DIM);
    }
}

static void credit_card(const char *title, const char *a, const char *b, const char *d)
{
    credit_heading(title);
    line(a, 76, FONT_12, IVORY);
    line(b, 94, FONT_16, IVORY);
    line(d, 118, FONT_12, DIM);
}

static void program(void)
{
    char count[96];
    switch (stage.card)
    {
    case 0:
        credit_card(TX("크레딧 룸", "Credits Room"), TX("만든 이", "Created by"),
             "auseong325-design", "DSi Fliptune  " APP_VERSION);
        break;
    case 1:
        credit_heading(TX("오르골", "Music box"));
        snprintf(count, sizeof(count), "%s  ·  6/8  ·  01:31", TX("곡명", "Title"));
        line(count, 75, FONT_12, DIM);
        line(TX("불이 꺼진 뒤에도", "A Light Left On"), 92, FONT_16, GOLD);
        line(TX("왼쪽 태엽을 감아 연주하세요", "Wind the key on the left to play."), 116, FONT_12, IVORY);
        break;
    case 2:
        credit_card(TX("시스템", "System"), "libnds  ·  FatFs  ·  Rust",
             "BlocksDS  ·  Wonderful", "DSWiFi  ·  lwIP  ·  Mbed TLS");
        break;
    case 3:
        credit_card(TX("소리", "Sound"), "Helix DNA  ·  dr_flac  ·  ALAC",
             "WavPack  ·  Monkey's Audio", "FFmpeg  ·  Musepack");
        break;
    case 4:
        credit_card(TX("소리", "Sound"), "Xiph.Org  ·  Opus  ·  Speex",
             "Fliptune  ·  QOA  ·  WebA", "Vorbis  ·  Matroska  ·  MKA");
        break;
    case 5:
        credit_card(TX("소리", "Sound"), "libxmp  ·  OpenMPT  ·  MilkyTracker",
             "HivelyTracker", "AHX  ·  HVL");
        break;
    case 6:
        credit_card(TX("소리", "Sound"), "Game_Music_Emu  ·  SAP  ·  jsSID",
             "ymfm  ·  S98  ·  MDX", "MuseScore_General  ·  MIDI  ·  XMI");
        break;
    case 7:
        credit_card(TX("동영상", "Video"), "h264bsd  ·  libvpx  ·  FFmpeg",
             "PL_MPEG  ·  kjmp2", "Tremor  ·  libogg  ·  Wuffs  ·  TJpgDec");
        break;
    case 8:
        credit_card(TX("글꼴", "Fonts"), "Noto  ·  Nanum  ·  Unifont",
             "Galmuri  ·  Lee Minseo", "Fusion Pixel  ·  Heebo  ·  Sarabun");
        break;
    case 9:
        snprintf(count, sizeof(count), "%d", LANGUAGE_COUNT);
        credit_card(TX("언어", "Language"), count, "3DS Fliptune", "Unicode  ·  Unihan");
        break;
    case 10:
        credit_card(TX("테스트", "Testing"), "melonDS  ·  QEMU", "GBAtemp", "TWiLight Menu++  ·  nds-bootstrap");
        break;
    case 11:
        credit_heading("T3 Code");
        line("Claude  ·  Opus 5.6", 68, FONT_12, IVORY);
        line("Codex  ·  GPT-6.3 Astra", 81, FONT_12, IVORY);
        line(TX("들어 주셔서 감사합니다.", "Thank you for listening."), 94, FONT_16, GOLD);
        line(TX("앞으로도 계속 들어주세요:)", "Hope you’ll keep listening :)"), 110, FONT_12, IVORY);
        line("CREDITS.md", 123, FONT_12, DIM);
        break;
    }
}

static void controls(void)
{
    const char *names[] = {stage.playing ? TX("멈춤", "Pause") : TX("재생", "Play"),
                           TX("뚜껑", "Lid"), TX("뒤로", "Back")};
    const char *keys[] = {"A", "X", "B"};
    int width[3], total = 0;
    for (int i = 0; i < 3; i++)
    {
        width[i] = utext_width_font(FONT_12, names[i]);
        total += width[i] + 19;
    }
    bool compact = total > 226;
    if (compact) total -= width[1] + 19;
    int gap = compact ? 12 : 9;
    int x = (256 - total - gap*(2-compact))/2;
    for (int i = 0; i < 3; i++)
    {
        if (compact && i == 1) continue;
        rrect(TOP, x, 151, 15, 15, BRONZE);
        rrect(TOP, x+1, 152, 13, 13, RGB(37,25,14));
        gfx_text(TOP, FONT_12, x, 152, 15, keys[i], GOLD, CENTER, 0);
        gfx_text(TOP, FONT_12, x+19, 152, width[i]+2, names[i], IVORY, LEFT, 0);
        x += 19 + width[i] + gap;
    }
}

static void draw(bool all)
{
    if (all)
    {
        plate(TOP,0,192);
        plate(BOT,0,192);
    }
    bool change = stage.last != stage.card;
    if (all || change || stage.light != stage.painted)
    {
        if (!all) plate(TOP,45,90);
        program();
        stage.painted = stage.light;
        stage.last = stage.card;
    }
    if (all || change || stage.position != curtain_progress())
    {
        stage.position = curtain_progress();
        if (!all) plate(TOP,135,11);
        rect(TOP,40,140,176,1,BRONZE);
        rect(TOP,40,140,stage.position*176/100,1,DIM);
        for (int i = 0; i < CURTAIN_CARDS; i++)
        {
            int r = i == stage.card ? 4 : 2;
            for (int k = -r; k <= r; k++)
            {
                int w = r - (k < 0 ? -k : k);
                rect(TOP, 40 + i*176/(CURTAIN_CARDS-1) - w, 140+k, w*2+1, 1, r==4 ? GOLD : DIM);
            }
        }
    }
    if (all || stage.playing != curtain_turning())
    {
        stage.playing = curtain_turning();
        if (!all) plate(TOP,146,24);
        controls();
    }
}

const page_t page_credits = {
    .ko = "크레딧 룸", .en = "Credits Room",
    .open = enter, .close = curtain_close, .input = input, .tick = tick, .draw = draw
};
