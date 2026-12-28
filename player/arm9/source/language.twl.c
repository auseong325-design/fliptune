// DSi-only. No allocation for Korean or English. Load one immutable pack
// on selection, outside the render and audio loops. Keep the current
// pack live until the next one is fully checked, then free it.
#include <stdlib.h>
#include <string.h>

#include "preferences.h"
#include "keycaps.h"
#include "studio/shell.h"

typedef struct {
    const char *code, *name, *english;
    uint32_t bytes, crc;
} language_t;

#include "language_data.inc"

_Static_assert(sizeof(languages) / sizeof(*languages) == LANGUAGE_COUNT, "language IDs");
enum { WORDS = sizeof(word_keys) / sizeof(*word_keys) };
static uint8_t *data;
static bool short_of_memory;
unsigned language_id = LANG_EN;

#include "key_layout.inc"

bool language_low_memory(void) { return short_of_memory; }

const char *language_name(unsigned id)
{
    return languages[id < LANGUAGE_COUNT ? id : LANG_EN].name;
}

const char *language_description(unsigned id)
{
    return languages[id < LANGUAGE_COUNT ? id : LANG_EN].english;
}

const char *language_code(unsigned id)
{
    return languages[id < LANGUAGE_COUNT ? id : LANG_EN].code;
}

static uint32_t offset(const uint8_t *table, unsigned index)
{
    uint32_t pos;
    memcpy(&pos, table + 4 * index, sizeof(pos));
    return pos;
}

static bool valid_offsets(const uint8_t *table, uint32_t size)
{
    // Zero means use the source literal. A nonzero offset must start
    // a nonempty NUL-terminated UTF-8 string after the index.
    if (table[size - 1]) return false;
    for (unsigned i = 0; i < WORDS; i++)
    {
        uint32_t at = offset(table, i);
        if (at && (at < WORDS * 4 || at >= size ||
                   (at > WORDS * 4 && table[at - 1]) || !table[at])) return false;
    }
    return true;
}

bool language_select(unsigned id)
{
    short_of_memory = false;
    if (id >= LANGUAGE_COUNT) return false;
    if (id != language_id)
    {
        uint8_t *next = NULL;
        if (id > LANG_EN)
        {
            const language_t *lang = &languages[id];
            if (lang->bytes <= WORDS * 4 || lang->bytes > LANGUAGE_BYTES) return false;
            next = big_alloc(lang->bytes);
            if (!next) { short_of_memory = true; return false; }
            if (!pack_language(lang->code, lang->crc, lang->bytes, next) ||
                !valid_offsets(next, lang->bytes))
            {
                free(next);
                return false;
            }
        }
        free(data);
        data = next;
    }
    language_en = id != LANG_KO;
    language_id = id;
    return true;
}

#include "language_lookup.inc"
