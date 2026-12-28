// Miles XMIDI. Walk the two IFF roots in place, even during a library scan.
// Only the requested EVNT is subsequently copied into memory (dos.c).
#include <string.h>
#include "seq.h"
#include "tags.h"

typedef struct {
    uint32_t pos, end;
} span_t;

typedef struct {
    decoder_t *d;
    unsigned chunks, songs, wanted;
    span_t selected;
} directory_t;

// All ends, including the root's, are at most INT32_MAX. Validate the size
// before adding it. A pad byte belongs to the parent, never to the events.
static bool chunk(directory_t *dir, span_t *parent, span_t *data, uint8_t *id)
{
    uint8_t h[8];
    decoder_t *d = dir->d;
    if (++dir->chunks > 32768 || !decoder_continue() || parent->end - parent->pos < 8 ||
        dio_seek(d, parent->pos, SEEK_SET) || dio_read(d, h, 8) != 8) return false;
    memcpy(id, h, 4);
    data->pos = parent->pos + 8;
    uint32_t size = be32(h + 4);
    if (size > parent->end - data->pos) return false;
    data->end = data->pos + size;
    parent->pos = data->end;
    if ((size & 1) && parent->pos < parent->end) parent->pos++;
    return true;
}

// A typed chunk starts with a four-character type, then its children.
static bool group(directory_t *dir, span_t *data, const char *type)
{
    uint8_t id[4];
    if (data->end - data->pos < 4 || dio_seek(dir->d, data->pos, SEEK_SET) ||
        dio_read(dir->d, id, 4) != 4 || memcmp(id, type, 4)) return false;
    data->pos += 4;
    return true;
}

static bool sequence(directory_t *dir, span_t form)
{
    if (!group(dir, &form, "XMID") || ++dir->songs > 9999) return false;
    bool found = false;
    while (form.pos < form.end)
    {
        span_t data;
        uint8_t id[4];
        if (!chunk(dir, &form, &data, id)) return false;
        if (memcmp(id, "EVNT", 4)) continue;       // TIMB, RBRN, unknown extensions
        if (found || data.end == data.pos) return false;
        if (dir->songs == dir->wanted) dir->selected = data;
        found = true;
    }
    return found;
}

bool xmi_select(decoder_t *d, track_info_t *info, uint32_t *at, uint32_t *bytes)
{
    directory_t dir = { .d = d, .wanted = d->song ? d->song : 1 };
    span_t file = { 0, d->file_size }, root;
    uint8_t id[4];
    unsigned declared = 0;
    if (!chunk(&dir, &file, &root, id)) return false;
    if (!memcmp(id, "FORM", 4) && group(&dir, &root, "XDIR"))
    {
        while (root.pos < root.end)
        {
            span_t data;
            if (!chunk(&dir, &root, &data, id)) return false;
            if (!memcmp(id, "INFO", 4))
            {
                if (declared || data.end - data.pos < 2 || dio_read(d, id, 2) != 2) return false;
                declared = le16(id);
                if (!declared) return false;
            }
        }
        if (!declared || !chunk(&dir, &file, &root, id) || memcmp(id, "CAT ", 4)) return false;
    }
    if (!memcmp(id, "CAT ", 4))
    {
        if (!group(&dir, &root, "XMID")) return false;
        while (root.pos < root.end)
        {
            span_t form;
            if (!chunk(&dir, &root, &form, id)) return false;
            if (!memcmp(id, "FORM", 4) && !sequence(&dir, form)) return false;
        }
    }
    else
    {
        // A stand-alone FORM XMID, without an XDIR or CAT.
        if (memcmp(id, "FORM", 4) || !sequence(&dir, root)) return false;
    }
    if ((declared && declared != dir.songs) || !dir.songs) return false;
    if (dir.wanted > dir.songs)
    {
        snprintf(d->error, sizeof(d->error), "No such song");
        return false;
    }
    info->songs = dir.songs;
    if (dir.songs > 1) info->tags.track = dir.wanted;
    *at = dir.selected.pos;
    *bytes = dir.selected.end - dir.selected.pos;
    return true;
}
