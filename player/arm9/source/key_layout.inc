// Each page uses the existing geometry, including Shift and Delete.
// Glyph pointers stay valid across edits and language changes.
typedef struct { const char *name; char key[2][37][4]; } key_page_t;
typedef struct { uint8_t local_first, count, page[3]; } key_plan_t;
#include "keyboard_data.inc"
_Static_assert(sizeof(key_plans) / sizeof(*key_plans) == LANGUAGE_COUNT, "keyboard IDs");

int keycap_start(void)
{
    if (!language_en) return KBD_KO;
    return key_plans[language_id].local_first ? KBD_EXTRA : KBD_EN;
}

int keycap_next(int page)
{
    const key_plan_t *plan = &key_plans[language_id];
    if (page == KBD_KO) return plan->local_first ? KBD_EXTRA : KBD_EN;
    if (page == KBD_EN) return !plan->local_first && plan->count ? KBD_EXTRA : KBD_KO;
    if (page >= KBD_EXTRA && page - KBD_EXTRA < plan->count)
    {
        if (page - KBD_EXTRA + 1 < plan->count) return page + 1;
        return plan->local_first ? KBD_EN : KBD_KO;
    }
    return KBD_KO;
}

static const key_page_t *key_page(int page)
{
    const key_plan_t *plan = &key_plans[language_id];
    unsigned index = (unsigned)page - KBD_EXTRA;
    return index < plan->count ? &key_pages[plan->page[index]] : NULL;
}

const char *keycap_name(int page)
{
    const key_page_t *p = key_page(page);
    if (p) return p->name;
    if (page == KBD_SYMBOL) return "#+=";
    return page == KBD_EN ? "ABC" : "KO";
}

const char *keycap_extra(int page, bool shifted, unsigned pos)
{
    const key_page_t *p = key_page(page);
    return p && pos < 37 ? p->key[shifted][pos] : "";
}

// The search and naming keyboards edit logical UTF-8 byte offsets. Arrange
// only their short preview, keeping a map back to those offsets for touch.
// The keyboard produces no explicit bidi controls or Arabic vowel marks.
typedef struct {
    uint8_t at, size, form;
    int8_t dir;
} input_glyph_t;

static bool joins(unsigned form, int side)
{
    return form == 0x40 || key_forms[form][side];
}

const key_order_t *keycap_order(const char *text)
{
    static input_glyph_t glyphs[KEY_LINE + 1];
    static key_order_t out;
    const unsigned char *s = (const unsigned char *)text;
    int n = 0, count = 0, base = 0;
    bool right = false;
    while (s[n])
    {
        if (n >= KEY_LINE) return NULL;
        int at = n, c = s[n++], dir = 0;
        while ((s[n] & 0xc0) == 0x80) ++n;
        if (n > KEY_LINE) return NULL;
        if (n-at == 2) c = ((c & 31) << 6) | (s[at+1] & 63);
        // Hebrew and Arabic letters; numbers keep their own reading order.
        if ((c>=0x5d0 && c<=0x5ea) || (c>=0x620 && c<=0x64a) ||
            (c>=0x671 && c<=0x6d3))
        {
            dir = -1;
            right = true;
        }
        else if ((c>='0' && c<='9') || (c>=0x660 && c<=0x669) || (c>=0x6f0 && c<=0x6f9))
        {
            glyphs[count++] = (input_glyph_t){at, n-at, 0, 1};
            continue;
        }
        else if ((c>='a' && c<='z') || (c>='A' && c<='Z') || c>=128) dir = 1;
        if (!base) base = dir;
        glyphs[count++] = (input_glyph_t){at, n-at, c>=0x600 && c<=0x6ff ? c-0x600 : 0, dir};
    }
    if (!right) return NULL;
    out.rtl = base < 0;
    // Spaces inside a run inherit its direction. At a change of direction
    // they belong to the paragraph. Order within numbers remains intact.
    for (int i=0; i<count; )
    {
        if (glyphs[i].dir) { ++i; continue; }
        int from = i;
        while (i<count && !glyphs[i].dir) ++i;
        int prev = from ? glyphs[from-1].dir : base;
        int next = i<count ? glyphs[i].dir : base;
        while (from<i) glyphs[from++].dir = prev == next ? prev : base;
    }
    int x = 0;
    // Walk the runs in paragraph order, then each character in its
    // own direction. Write the output once even for mixed digits.
    int cursor = out.rtl ? count : 0;
    while (out.rtl ? cursor>0 : cursor<count)
    {
        int lo=cursor, hi=cursor, dir=glyphs[out.rtl ? cursor-1 : cursor].dir;
        if (out.rtl)
        {
            while (lo && glyphs[lo-1].dir==dir) --lo;
            cursor=lo;
        }
        else
        {
            while (hi<count && glyphs[hi].dir==dir) ++hi;
            cursor=hi;
        }
        for (int j=lo; j<hi; ++j)
        {
            int k = dir<0 ? hi-1-(j-lo) : j;
            input_glyph_t g = glyphs[k];
            int begin = x;
            if (key_forms[g.form][0])
            {
                int before = k && joins(glyphs[k-1].form,2) && joins(g.form,1);
                int after = k+1<count && joins(g.form,2) && joins(glyphs[k+1].form,1);
                unsigned form = key_forms[g.form][before + 2*after];
                if (!form) form = key_forms[g.form][0];
                out.text[x++] = (char)(0xe0 | (form>>12));
                out.text[x++] = (char)(0x80 | ((form>>6)&63));
                out.text[x++] = (char)(0x80 | (form&63));
            }
            else
            {
                memcpy(out.text+x, text+g.at, g.size);
                x += g.size;
            }
            out.edge[g.at] = dir<0 ? x : begin;
            if (k+1==count) out.edge[n] = dir<0 ? begin : x;
        }
    }
    out.text[x] = 0;
    return &out;
}
