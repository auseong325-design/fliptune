#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "formats.h"

#ifdef MUSIC_NTR
#define HERE F_DS
#elif defined(MUSIC_FORMATS_ALL)
#define HERE F_DSI
#else
#define HERE 0      // Tools that only link the MP3 and FLAC decoders
#endif

// An extension this player does not link must not pull in its decoder.
#define DECLARE(e, o, f) extern const decoder_ops_t o __attribute__((weak));
MUSIC_FORMATS(DECLARE)
extern const decoder_ops_t film_ops __attribute__((weak));

static const music_format_t table[] = {
#define ROW(e, o, f) {e, &o, f},
    MUSIC_FORMATS(ROW)
#ifdef MUSIC_NTR
    {"dpg", &film_ops, F_DS},
#endif
};

size_t format_split(const char *path, unsigned *song)
{
    return song_split(path, strlen(path), song);
}

const char *format_label(const char *path)
{
    static char text[4][160];
    static unsigned turn;
    const char *slash = strrchr(path, '/'), *name = slash ? slash + 1 : path;
    unsigned song;
    size_t n = format_split(name, &song);
    if (!song) return name;
    char *out = text[turn++ & 3];
    const char *dot = strrchr(name, '.');
    if (dot && dot > name) n = dot - name;
    if (n > 140) for (n = 140; n && ((uint8_t)name[n] & 0xc0) == 0x80; n--) {}
    snprintf(out, sizeof(text[0]), "%.*s #%u", (int)n, name, song);
    return out;
}

static const music_format_t *row_of(const char *path)
{
    size_t n = format_split(path, NULL), dot = n;
    while (dot && path[dot-1] != '.' && path[dot-1] != '/') dot--;
    if (!dot || path[dot-1] != '.') return NULL;
    const char *ext = path + dot;
    n -= dot;
    for (unsigned i = 0; i < sizeof(table) / sizeof(*table); i++)
    {
        const music_format_t *f = table + i;
        if ((i < 2 || (f->flags & HERE)) && !strncasecmp(f->ext, ext, n) && !f->ext[n]) return f;
    }
    return NULL;
}

const music_format_t *format_find(const char *path)
{
    const music_format_t *f = row_of(path);
    return f && f->ops ? f : NULL;
}

bool format_known(const char *path) { return row_of(path) != NULL; }

const decoder_ops_t *format_guess(const decoder_ops_t *named, const char *path, const uint8_t h[64], unsigned attempt)
{
    static const decoder_ops_t *const files[] = {
        &mp3_ops, &mpa_ops, &adts_ops, &flac_ops, &pcm_ops, &ogg_ops, &m4a_ops, &wma_ops, &tta_ops, &wv_ops, &ape_ops,
        &qoa_ops, &web_ops, &speex_ops, &mpc_ops, &shn_ops};
    static const struct { uint8_t at; char mark[5]; const decoder_ops_t *ops; } marks[] = {
        {4, "ftyp", &m4a_ops}, {4, "moov", &m4a_ops}, {0, "OggS", &ogg_ops}, {0, "fLaC", &flac_ops}, {8, "WAVE", &pcm_ops},
        {8, "AIFF", &pcm_ops}, {8, "AIFC", &pcm_ops}, {0, "caff", &pcm_ops}, {0, "\x30\x26\xb2\x75", &wma_ops},
        {0, "qoaf", &qoa_ops}, {0, "\x1a\x45\xdf\xa3", &web_ops}, {0, "\x01\x00\x00\x80", &web_ops},
        {0, "MPCK", &mpc_ops}, {8, "8SVX", &pcm_ops}, {0, "NIST", &pcm_ops},
        {0, "ajkg", &shn_ops}, {0, "TTA1", &tta_ops}, {0, "wvpk", &wv_ops}, {0, "MAC ", &ape_ops}};
    const decoder_ops_t *list[12];
    unsigned n = 0;
    bool file = false, frames = named == &mp3_ops || named == &mpa_ops || named == &adts_ops;
    for (unsigned i = 0; i < sizeof(files) / sizeof(*files); i++) file |= files[i] == named;
    // The same suffix is used by Imago Orpheus modules and id FM logs.
    // Do not send a damaged IM10 module to a register log reader.
    if (named == &xmp_ops && memcmp(h + 60, "IM10", 4))
    {
        size_t len = format_split(path, NULL);
        if (len >= 4 && !strncasecmp(path + len - 4, ".imf", 4)) list[n++] = &vgm_ops;
    }
    if (named == &stream_ops && !memcmp(h, "KTSS", 4) && h[32] == 9) list[n++] = &web_ops;
    if (file && !memcmp(h, "OggS", 4) && h[26] && h[26] <= 29 &&
        !memcmp(h + 27 + h[26], "Speex   ", 8)) list[n++] = &speex_ops;
    for (unsigned i = 0; file && i < sizeof(marks) / sizeof(*marks); i++)
        if (!memcmp(h + marks[i].at, marks[i].mark, 4) && marks[i].ops) list[n++] = marks[i].ops, frames = false;
    frames |= file && !n && ((h[0] == 0xff && h[1] >= 0xe0) || !memcmp(h, "ID3", 3));
    list[n++] = named;
    if (file && !memcmp(h, "caff", 4)) list[n++] = &m4a_ops;            // Packets in a CAF file
    if (file && !memcmp(h + 8, "WAVE", 4)) list[n++] = &mp3_ops;        // MP3 in a WAVE file
    if (frames) list[n++] = &mp3_ops, list[n++] = &mpa_ops, list[n++] = &adts_ops;
    for (unsigned i = 0; i < n; i++)
    {
        bool before = !list[i];
        for (unsigned k = 0; k < i; k++) before |= list[k] == list[i];
        if (!before && !attempt--) return list[i];
    }
    return NULL;
}
