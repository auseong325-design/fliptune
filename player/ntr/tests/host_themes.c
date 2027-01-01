// SPDX-License-Identifier: GPL-3.0-only
// Run only in the private test directory created by host.sh.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "pocket.h"
#include "settings.h"

#define SKINS SETTINGS_DIR "/skins/"
static const uint16_t blank[4*32];
const uint16_t *const builtin_skins[] = {blank,blank+32,blank+64,blank+96,blank+128};
static void pump(void) {}

static void restore(int number, const char *name)
{
    settings.palette = number;
    assert(settings_save());
    settings.palette = 0;
    settings_load();
    assert(settings.palette == number);
    theme_select(pump);
    assert(settings.palette == number && !strcmp(theme_title(), name));
}

static void cycle(int count, int silver, int black)
{
    themes_init(true);
    assert(theme_count() == count);
    int slot = 0;
    unsigned char seen[29] = {0};
    for (int i=0; i<theme_count(); ++i)
    {
        assert(slot >= 0 && slot < theme_count() && !seen[slot]);
        seen[slot] = 1;
        slot = theme_next(slot);
    }
    assert(!slot && theme_next(silver)==black && theme_next(black)==silver+1);
    restore(silver, "Wheel Classic");
    restore(theme_next(settings.palette), "Wheel Black");
    restore(theme_next(settings.palette), "SilverMix 7");
}

int main(void)
{
    // Keep the original numeric V1 slots in all three installation layouts.
    static const char *const duplicates[] = {"classicamp.dsk","lagoon.dsk","luna.dsk","tape.dsk"};
    static const char *const others[] = {
        "arcade.dsk","berry.dsk","crystal.dsk","diner.dsk","folder.dsk","ion.dsk",
        "matrix.dsk","matte.dsk","metro.dsk","orbit.dsk","pop.dsk","prism.dsk",
        "pulse.dsk","soda.dsk","stride.dsk","studio.dsk"
    };
    char path[96];
    settings_load();
    for (unsigned i=0; i<sizeof duplicates/sizeof *duplicates; ++i)
    {
        snprintf(path,sizeof path,SKINS "%s",duplicates[i]);
        assert(!rename(path,duplicates[i]));
    }
    cycle(25,10,22);
    restore(24, "Snowfall 2027");
    assert(!rename(SKINS "year2027n.dsk","year2027n.dsk"));
    cycle(24,10,22);
    restore(23, "Dawn 2027");
    assert(!rename(SKINS "year2027.dsk","year2027.dsk"));
    cycle(23,10,22); // Previous combined card, four built-ins and 19 external packs.
    for (unsigned i=0; i<sizeof others/sizeof *others; ++i)
    {
        snprintf(path,sizeof path,SKINS "%s",others[i]);
        assert(!rename(path,others[i]));
    }
    cycle(7,4,6);
    assert(!rename("year2027.dsk",SKINS "year2027.dsk"));
    cycle(8,4,6);
    restore(7, "Dawn 2027");
    assert(!rename("year2027n.dsk",SKINS "year2027n.dsk"));
    cycle(9,4,6);
    restore(8, "Snowfall 2027");
    for (unsigned i=0; i<sizeof others/sizeof *others; ++i)
    {
        snprintf(path,sizeof path,SKINS "%s",others[i]);
        assert(!rename(others[i],path));
    }
    for (unsigned i=0; i<sizeof duplicates/sizeof *duplicates; ++i)
    {
        snprintf(path,sizeof path,SKINS "%s",duplicates[i]);
        assert(!rename(duplicates[i],path));
    }
    enum { SILVER=11, MIX=12, TAPE=25, BLACK=26 };
    cycle(29,SILVER,BLACK);
    restore(28, "Snowfall 2027");
    assert(!rename(SKINS "year2027n.dsk","year2027n.dsk"));
    cycle(28,SILVER,BLACK);
    restore(27, "Dawn 2027");
    assert(!rename(SKINS "year2027.dsk","year2027.dsk"));
    cycle(27,SILVER,BLACK); // Source tree also includes the four built-in packs.
    assert(!theme_next(TAPE));
    restore(TAPE, "Tape Deck");
    assert(!rename(SKINS "wheelblack.dsk", SKINS "WHEELBLACK.DSK"));
    themes_init(true);
    assert(theme_next(SILVER)==BLACK);
    restore(BLACK, "Wheel Black");
    FILE *bad = fopen(SKINS "WHEELBLACK.DSK", "wb");
    assert(bad && !fclose(bad));
    theme_select(pump);
    assert(settings.palette==MIX && !strcmp(theme_title(), "SilverMix 7"));
    assert(!remove(SKINS "WHEELBLACK.DSK"));
    themes_init(true);
    assert(theme_count()==26 && theme_next(SILVER)==MIX && !theme_next(TAPE));
    themes_init(false);
    assert(theme_count()==4 && !theme_next(3));
    puts("DS themes PASS: 25/9/29, 24/8/28 and 23/7/27 slots, wheel traversal, settings restore, mixed case, damaged and missing pack");
    return 0;
}
