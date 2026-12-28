// Bounded AHX / HVL loader and Fliptune decoder. File layout and replay
// conventions from HivelyTracker 1.9, Copyright (c) 2006-2018, Pete Gordon.
// BSD-3-Clause. See LICENSE and README.md.
#include <stdlib.h>
#include <string.h>

#include "hvl.h"
#include "tags.h"

enum { FILE_LIMIT = 80 * 1024 };
#ifdef MUSIC_NTR
enum { SNAP_BYTES = 16 * 1024 };
#else
enum { SNAP_BYTES = 48 * 1024 };
#endif

static bool fail(decoder_t *d, const char *why)
{
    snprintf(d->error, sizeof(d->error), "%s", why);
    return false;
}

// The title offset is a 16-bit boundary. Validate every variable-length
// record against it before retaining a reference. Do not cast file bytes
// to structs or use the input's strings as unbounded C strings.
static bool parse(decoder_t *d, hvl_t *m, track_info_t *info)
{
    const uint8_t *f = m->file;
    m->hvl = !memcmp(f, "HVL", 3) && f[3] < 2;
    if (!m->hvl && (memcmp(f, "THX", 3) || f[3] > 2)) return fail(d, "Unknown AHX/HVL format");
    unsigned at = m->hvl ? 16 : 14, end = be16(f + 4);
    unsigned subs = f[13], instruments = f[12], tracks = f[11] + 1;
    m->count = be16(f + 6) & 4095;
    m->channels = m->hvl ? (f[8] >> 2) + 4 : 4;
    m->restart = be16(f + 8) & (m->hvl ? 1023 : 65535);
    m->rows = f[10];
    m->hz = 50 * (1 + ((f[6] >> 5) & 3));
    m->stereo = m->hvl ? f[15] : 2;
    m->gain = (m->hvl ? f[14] : 76) * 256 / 100;
    if (end < at || end >= (unsigned)d->file_size || !m->count || m->count > POSITIONS ||
        m->restart >= m->count || m->channels > CHANNELS || !m->rows || m->rows > ROWS ||
        !instruments || instruments > INSTRUMENTS || m->stereo > 4 || !m->gain) return false;
    if (d->song > subs + 1) return fail(d, "No such song");
    if (subs * 2 > end - at) return false;
    for (unsigned i = 0; i < subs; i++, at += 2)
    {
        unsigned start = be16(f + at);
        if (start >= (unsigned)m->count) return false;
        if (d->song == i + 2) m->start = start;
    }
    unsigned entries = m->count * m->channels;
    if (entries * 2 > end - at) return false;
    m->positions = f + at;
    for (unsigned i = 0; i < entries; i++, at += 2)
        if (f[at] >= tracks) return false;

    bool used[INSTRUMENTS + 1] = {false}, playable = false;
    m->offset = calloc(tracks * m->rows, sizeof(*m->offset));
    if (!m->offset) return fail(d, "Out of memory");
    for (unsigned t = (f[6] & 128) != 0; t < tracks; t++)
    {
        if (!(t & 15) && !decoder_continue()) return false;
        for (int r = 0; r < m->rows; r++)
        {
            if (at == end) return false;
            if (m->hvl && f[at] == 0x3f) { at++; continue; }
            unsigned bytes = m->hvl ? 5 : 3;
            if (bytes > end - at) return false;
            row_t row = hvl_row(f + at, m->hvl);
            if (row.note > 60 || row.instrument > instruments) return false;
            used[row.instrument] = true;
            if (row.fx[0] == 4 || row.fx[1] == 4) m->filtered = true;
            m->offset[t * m->rows + r] = at;
            at += bytes;
        }
    }
    unsigned stride = m->hvl ? 5 : 4;
    for (unsigned i = 1; i <= instruments; i++)
    {
        if (!(i & 7) && !decoder_continue()) return false;
        if (22 > end - at) return false;
        const uint8_t *ins = m->instrument[i] = f + at;
        at += 22;
        if ((ins[1] & 7) > 5 || ins[0] > 64 || ins[3] > 64 || ins[5] > 64 ||
            ins[8] > 64 || ins[21] * stride > end - at) return false;
        for (int j = 0; j < ins[21]; j++, at += stride)
        {
            command_t c = hvl_command(m, f + at);
            if (c.note > 60 || c.wave > 4) return false;
            if (c.wave && used[i]) playable = true;
            if (c.wave == 4) m->noise = true;
            for (int k = 0; k < 2; k++)
                if ((!c.fx[k] && c.param[k] && c.param[k] < 64 && c.param[k] != 32) ||
                    (c.fx[k] == 4 && (c.param[k] & 240))) m->filtered = true;
        }
    }
    if (at != end || !playable) return false;
    const uint8_t *title = f + end;
    const uint8_t *zero = memchr(title, 0, (size_t)d->file_size - end);
    if (!zero) return false;
    // A private tag buffer also permits two independent opens.
    uint8_t tag[128] = {TEXT_LEGACY};
    unsigned len = (unsigned)(zero - title);
    if (len >= sizeof(tag)) len = sizeof(tag) - 1;
    memcpy(tag + 1, title, len);
    decoder_parse_tag(info, "TITLE", tag, len + 1);
    strcpy(info->codec, m->hvl ? "HVL" : "AHX");
    info->rate = SYNTH_RATE;
    info->bits = 16;
    info->channels = 2;
    if (subs)
    {
        info->songs = subs + 1;
        info->tags.track = d->song ? d->song : 1;
    }
    return true;
}

static void close_module(decoder_t *d)
{
    hvl_t *m = d->priv;
    if (!m) return;
    free(m->snapshots);
    free(m->state);
    free(m->cache);
    free(m->noise_data);
    free(m->offset);
    free(m->file);
    free(m);
    d->priv = NULL;
}

static bool open_module(decoder_t *d, track_info_t *info)
{
    if (d->file_size < 16 || d->file_size > FILE_LIMIT) return fail(d, "Invalid AHX/HVL size");
    hvl_t *m = calloc(1, sizeof(*m));
    if (!m) return fail(d, "Out of memory");
    d->priv = m;                       // The decoder closes partial opens too
    m->file = malloc((size_t)d->file_size);
    if (!m->file) return fail(d, "Out of memory");
    if (dio_read(d, m->file, d->file_size) != (size_t)d->file_size) return fail(d, "Cannot read module");
    if (!parse(d, m, info))
        return d->error[0] ? false : fail(d, "Damaged AHX/HVL module");
    if (!hvl_duration(m)) return fail(d, "Invalid or overlong AHX/HVL song");
    info->total_frames = m->clock.end;
    if (d->probing) return true;

    m->state_size = (sizeof(cursor_t) + m->channels * sizeof(voice_t) + 7u) & ~(size_t)7;
    m->state = malloc(m->state_size);
    m->cache = calloc(m->channels, sizeof(*m->cache));
    if (!m->state || !m->cache || !hvl_waves(m)) return fail(d, "Out of memory or cancelled");
    hvl_reset(m);
    // Snapshots are optional. With little free memory a rewind still works.
    m->capacity = SNAP_BYTES / m->state_size;
    unsigned useful = m->clock.end / (5 * SYNTH_RATE);
    if (m->capacity > useful) m->capacity = useful;
    if (m->capacity)
    {
        m->snapshots = malloc(m->capacity * m->state_size);
        if (!m->snapshots) m->capacity = 0;
    }
    m->interval = m->clock.end / (m->capacity + 1) + 1;
    return true;
}

static cursor_t *snapshot(const hvl_t *m, unsigned i)
{
    return (cursor_t *)(m->snapshots + i * m->state_size);
}

static void advance(hvl_t *m, int16_t *out, uint64_t goal)
{
    cursor_t *s = m->state;
    unsigned polls = 0;
    while (s->frame < goal)
    {
        if (!s->left)
        {
            if (!out && !(polls++ & 15) && !decoder_continue()) break;
            if (m->saved < m->capacity && s->frame >= (m->saved + 1) * m->interval)
            {
                memcpy(snapshot(m, m->saved), s, m->state_size);
                m->saved++;
            }
            if (!hvl_tick(m)) break;
        }
        unsigned n = s->left;
        if (n > goal - s->frame) n = goal - s->frame;
        hvl_mix(m, out, n);
        if (out) out += 2 * n;
        s->frame += n;
        s->left -= n;
    }
}

static int read_module(decoder_t *d, int16_t *out, int max_frames)
{
    hvl_t *m = d->priv;
    int n = synth_want(&m->clock, max_frames);
    if (n <= 0) return 0;
    advance(m, out, m->clock.pos + n);
    n = m->state->frame - m->clock.pos;
    if (!n) return -1;
    // Same squared ramp as synth_advance. This decoder only ever uses
    // SYNTH_FADE seconds, so the ARM9 can use a constant 32-bit divisor.
    _Static_assert(32768 % SYNTH_FADE == 0 && SYNTH_RATE <= UINT32_MAX / 32768, "fade scale");
    uint64_t left = m->clock.end - m->clock.pos;
    if (left < (uint64_t)m->clock.fade + n)
    {
        int first = left > m->clock.fade ? (int)(left - m->clock.fade) : 0;
        for (int i = first; i < n; i++)
        {
            uint32_t x = (uint32_t)(left - i) * (32768 / SYNTH_FADE) / SYNTH_RATE;
            int gain = (int)(x * x >> 15);
            out[i * 2] = (out[i * 2] * gain) >> 15;
            out[i * 2 + 1] = (out[i * 2 + 1] * gain) >> 15;
        }
    }
    m->clock.pos += n;
    return n;
}

static uint64_t seek_module(decoder_t *d, uint64_t frame)
{
    hvl_t *m = d->priv;
    cursor_t *s = m->state;
    if (frame >= m->clock.end) return m->clock.pos = m->clock.end;
    if (frame < s->frame) hvl_reset(m);
    for (unsigned i = m->saved; i; i--)
    {
        const cursor_t *p = snapshot(m, i - 1);
        if (p->frame > frame) continue;
        if (p->frame > s->frame) memcpy(s, p, m->state_size);
        break;
    }
    advance(m, NULL, frame);
    return m->clock.pos = s->frame;
}

static unsigned levels(const decoder_t *d, uint8_t *out)
{
    const hvl_t *m = d->priv;
    if (!m || !m->state) return 0;
    for (int i = 0; i < m->channels; i++)
        out[i] = m->clock.pos < m->clock.end ? decoder_level(m->state->voice[i].level, 6) : 0;
    return m->channels;
}

const decoder_ops_t hvl_ops = {
    .open = open_module, .read16 = read_module, .seek = seek_module, .close = close_module,
    .probe = open_module, .levels = levels,
};
