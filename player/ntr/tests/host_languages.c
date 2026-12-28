// The DS loader, keyboard and pixel widths with host ASan/UBSan.
// Run in a disposable directory containing a copy of nitro:/languages.bin.
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../arm9/lang.c"
#include "../arm9/order.h"
#include "../ui.h"
#include "../../arm9/source/typing.h"

static bool fail_alloc;
static unsigned calls, glyphs, boards;

void *__real_malloc(size_t);
void *__wrap_malloc(size_t n) { return fail_alloc ? NULL : __real_malloc(n); }
static void pump(void) { calls++; }

static void fits(const char *label, int room)
{
    if (!label || !*label || ui_text_width(label) > room)
    {
        fprintf(stderr, "%s: '%s' needs %d px in %d px\n", language_code(language_id),
                label ? label : "(null)", ui_text_width(label), room);
        exit(1);
    }
}

static void setting(text_id_t label, const char *value)
{
    // The list ends at x=235, the first label starts at x=30, gap=4.
    fits(T(label), 201 - ui_text_width(value));
    assert(strlen(T(label)) + 2 + strlen(value) < 128);
}

static void layout(void)
{
    static const struct { text_id_t title, first, last; } settings[] = {
        {T_SET_LANGUAGE, T_V_LANGUAGE, T_V_LANGUAGE},
        {T_SET_RESUME, T_V_RESUME_PAUSED, T_V_RESUME_PLAY},
        {T_SET_LID, T_V_LID_KEEP, T_V_LID_SLEEP},
        {T_SET_SOUND, T_V_SOUND_SRC, T_V_SOUND_DIRECT},
        {T_SET_SCREEN, T_V_NEVER, T_V_3M},
        {T_SET_SHUFFLE, T_V_OFF, T_V_ON},
        {T_SET_REPEAT, T_V_REPEAT_ALL, T_V_REPEAT_ONE},
    };
    for (unsigned i = 0; i < sizeof(settings)/sizeof(*settings); ++i)
        for (int v = settings[i].first; v <= settings[i].last; ++v)
            setting(settings[i].title, T(v));
    for (int i = 0; i < T_COUNT; ++i) fits(T(i), 232);
    fits(language_name(language_id), 186 - ui_text_width(language_code(language_id)) - ui_text_width("  "));
    fits(T(T_SET_LANGUAGE), UI_LANG_PREV-31);
    fits(T(T_V_LANGUAGE), UI_LANG_NEXT-UI_LANG_NAME);
    unsigned row = language_row(language_id);
    assert(language_at(row) == language_id);
    assert(language_neighbor(1) == language_at((row+1)%LANGUAGE_COUNT));
    assert(language_neighbor(-1) == language_at((row+LANGUAGE_COUNT-1)%LANGUAGE_COUNT));
    if (!language_en) return;

    static const struct { const char *label; int pixels; } controls[] = {
        {"Choose a song",130}, {"SELECT + Up   Find",130}, {"Partial",37},
        {"No playable music",174}, {"No favorites yet",174}, {"Tap the star during play.",174},
        {"Press B to go up.",174}, {"No storage",130}, {"Check launcher",130},
        {"Memory card",119}, {"Settings",119}, {"Favorites",119}, {"Language",119},
        {"◀ ▶ Pages    SELECT+X Mark",244}, {"SELECT Player    B Close",244},
        {"LOW                         HIGH",244}, {"Del",60}, {"Play",60}, {"Back",60},
        {"Notes",76}, {"Sticky",76}, {"Paint",76}, {"Diary",76}, {"Flipbook",76},
        {"Mixtape",76}, {"Lyrics",76}, {"Voice",76}, {"Photo",76},
        {"Browse",54}, {"Find",54}, {"Desk",54}, {"Tools",54}, {"Files",79}, {"Music",79},
        {"Space",61}, {"Done",49}, {"Enter",49}, {"Cancel",79}, {"Close",79},
        {"Nothing here yet",240}, {"Leave the first page while a song plays",240},
        {"Keys: phone pad",115}, {"Keys: full",115}, {"Song notes: open",115},
        {"Song notes: corner",115}, {"Song notes: hide",115}, {"Show another",115},
        {"Open the bin",115}, {"Menu",99}, {"Queue",99}, {"Search",116}, {"Now playing",116},
        {"Spectrum",116}, {"Mute",116}, {"Sound",116}, {"Sleep",116}, {"Memory card",116},
        {"Previous",116}, {"Next",116}, {"Add bookmark",116}, {"Go to",86}, {"Slides",116},
        {"Remove bookmark",116}, {"Sound on",116},
        {"Credits Room",186}
    };
    for (unsigned i = 0; i < sizeof(controls)/sizeof(*controls); ++i)
        fits(language_text(controls[i].label), controls[i].pixels);
    for (int i = 0; i < 4; ++i)
        fits(language_text("Screen saver"), 201 - ui_text_width(lang_saver(i)));
    fits(language_text("Find in folder"), 201 - ui_text_width("SELECT + ↑"));
    fits(language_text("Visualizer"), 201 - ui_text_width(language_text("Spectrum")));
    fits(language_text("Visualizer"), 201 - ui_text_width(language_text("Stereo")));
    fits(language_text("Start sound"), 201 - ui_text_width(T(T_V_ON)));
}

static void keyboard(void)
{
    unsigned seen = 0;
    int page = keycap_start();
    do
    {
        assert(page >= KBD_KO && page < KBD_EXTRA + 3 && page != KBD_SYMBOL);
        assert(!(seen & (1u << page)));
        seen |= 1u << page;
        fits(keycap_name(page), 40);
        if (page >= KBD_EXTRA)
        {
            boards++;
            for (int shift = 0; shift < 2; shift++)
                for (int k = 0; k < 37; k++)
                {
                    const char *ch = keycap_extra(page, shift, k);
                    assert(*ch && !strcmp(ch, keycap_glyph(page, shift, k + (k >= CAP_SHIFT))));
                    const char *legend = ui_key_label(ch);
                    fits(legend, 21);
                    if (!ui_text_width(ch)) assert(!strncmp(legend, "◌", 3));
                    char buf[8] = "";
                    type_edit_t e = {buf, sizeof(buf), 0, false};
                    assert(type_put(&e, ch) && !strcmp(buf, ch));
                    assert(type_erase(&e) && !*buf && !e.caret);
                    glyphs++;
                }
            assert(!*keycap_extra(page, false, 37));
        }
        page = keycap_next(page);
    } while (page != keycap_start());
    assert((seen & 3) == 3 && (language_id <= LANG_EN ? seen == 3 : (seen & 8)));
}

static void ordering(void)
{
    const char *words[] = {"سلام", "שלום", "فارسی"};
    for (unsigned i = 0; i < sizeof(words)/sizeof(*words); ++i)
    {
        const char *s = words[i];
        int n = strlen(s);
        const key_order_t *line = ds_order(s, n);
        assert(line && line->rtl && strcmp(s, line->text) && !line->edge[n]);
        for (int pos = 0; pos <= n; pos += 2)
            for (int grid = 0; grid <= 16; grid += 16)
            {
                int x = ds_column(line, pos, grid);
                assert(ds_nearest(line, s, n, x, grid) == pos);
            }
    }
    assert(!ds_order("Latin 한국어", 6));
    assert(strstr(ds_display("س12لام"), "12"));
    char many[KEY_LINE+4];
    for (int i = 0; i < KEY_LINE + 2; i += 2) memcpy(many+i, "س", 2);
    many[KEY_LINE+2] = 0;
    assert(!keycap_order(many));
    many[KEY_LINE] = 0;
    const key_order_t *last = keycap_order(many);
    assert(last && last->edge[0] == KEY_LINE * 3 / 2);
    assert(strlen(last->text) == last->edge[0]);
}

static void errors(void)
{
    assert(lang_set(6, NULL));
    char before[96];
    snprintf(before, sizeof(before), "%s", T(T_SETTINGS));
    assert(!strcmp(before, "Ajustes"));
    fail_alloc = true;
    assert(!lang_set(7, pump) && language_low_memory());
    assert(language_id == 6 && !strcmp(before, T(T_SETTINGS)));
    fail_alloc = false;
    assert(!lang_set(LANGUAGE_COUNT, NULL) && language_id == 6);
    assert(!same_format("t %u", "bad %s") && !same_format("no", "%d"));
    assert(same_format("%04lu %s", "ok %04lu %s"));
    assert(!strcmp(language_text("a user literal"), "a user literal"));
    // A different revision in NitroFS and a torn SD copy: leave the
    // previous dictionary intact, and still allow the built-in pair.
    FILE *f = fopen("nitro:/languages.bin", "r+b");
    assert(f && !fseek(f, languages[7].location + languages[7].packed - 1, SEEK_SET));
    int b = getc(f);
    assert(b != EOF && !fseek(f, -1, SEEK_CUR) && putc(b ^ 1, f) != EOF && !fclose(f));
    f = fopen("fat:/_dsmusic/languages.bin", "wb");
    assert(f && fputs("FTDS", f) >= 0 && !fclose(f));
    assert(!lang_set(7, NULL) && !language_low_memory());
    assert(language_id == 6 && !strcmp(T(T_SETTINGS), before));
    assert(lang_set(0, NULL) && !strcmp(T(T_SETTINGS), "설정"));
    assert(lang_set(1, NULL) && !strcmp(T(T_SETTINGS), "Settings"));
    // Exercise invalid references and truncated flag groups without I/O.
    static uint8_t buf[LANGUAGE_BYTES];
    uint32_t seed = 71;
    for (unsigned i = 0; i < 20000; ++i)
    {
        uint8_t input[52];
        for (unsigned j = 0; j < sizeof(input); ++j)
            input[j] = (seed = seed * 1664525u + 1013904223u) >> 24;
        assert(!expand(input, i % sizeof(input), buf, 1 + i % sizeof(buf)));
    }
}

int main(void)
{
    for (unsigned id = 0; id < LANGUAGE_COUNT; ++id)
    {
        calls = 0;
        assert(lang_set(id, pump) && language_id == id && language_en == (id != LANG_KO));
        assert(id <= LANG_EN ? !calls : calls > 1);
        calls = 0;
        assert(lang_set(id, pump) && !calls);
        layout();
        keyboard();
    }
    ordering();
    errors();
    printf("DS locale host PASS: %u languages, %u extra pages, %u key round trips, widths, RTL, failed changes and 20000 malformed inputs\n",
           LANGUAGE_COUNT, boards, glyphs);
    return 0;
}
