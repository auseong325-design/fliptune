// Rows belong to the picker. Config, dictionaries and keyboard layouts
// continue to use their original, stable IDs.
_Static_assert(sizeof(language_order) == LANGUAGE_COUNT, "language picker");

unsigned language_at(unsigned row)
{
    return row < LANGUAGE_COUNT ? language_order[row] : LANG_EN;
}

unsigned language_row(unsigned id)
{
    for (unsigned i = 0; i < LANGUAGE_COUNT; ++i)
        if (language_order[i] == id) return i;
    return 0;
}

unsigned language_neighbor(int dir)
{
    return language_at((language_row(language_id) + (dir < 0 ? LANGUAGE_COUNT-1 : 1)) % LANGUAGE_COUNT);
}

// The generator checks the argument list. Enforce the very same conversions
// here too, before handing any card-backed format string to snprintf.
static bool same_format(const char *source, const char *target)
{
    for (;;)
    {
        source = strchr(source, '%');
        target = strchr(target, '%');
        if (!source || !target) return !source && !target;
        source++;
        target++;
        while (*source && strchr("-+ #0.123456789hljztL", *source))
            if (*source++ != *target++) return false;
        if (*source != *target) return false;
        if (!*source) return true;
        source++;
        target++;
    }
}

const char *language_text(const char *en)
{
    if (!en || language_id <= LANG_EN) return en;
    // Never called on titles, lyric lines or file names. Key order and
    // collisions are checked by tools/locale_build.py.
    uint32_t hash = 2166136261u;
    for (const uint8_t *p = (const uint8_t *)en; *p; p++)
        hash = (hash ^ *p) * 16777619u;
    unsigned lo = 0, hi = WORDS;
    while (lo < hi)
    {
        unsigned i = (lo + hi) >> 1;
        if (hash < word_keys[i]) hi = i;
        else if (hash > word_keys[i]) lo = i + 1;
        else
        {
            uint32_t pos = offset(data, i);
            if (!pos) return en;
            const char *s = (const char *)data + pos;
            return same_format(en, s) ? s : en;
        }
    }
    return en;
}
