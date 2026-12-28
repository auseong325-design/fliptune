// Doom MUS, Miles XMIDI and HMI Sound Operating System songs. See DOS.md.
// These readers write the same event stream as smf.c. No intermediate MIDI
// file, device drivers, game-specific banks or work in the rendering path.
#include <stdlib.h>
#include <string.h>
#include "msynth.h"
#include "seq.h"
#include "tags.h"

enum { MUS, XMI, HMI, HMP };
enum {
#ifdef MUSIC_NTR
    LIMIT = 512 * 1024,          // Each of the input score and the event stream
#else
    LIMIT = 3 * 1024 * 1024,
#endif
    TRACKS = 64, SECONDS = 2 * 3600,
};

typedef struct {
    const uint8_t *p, *end;
    uint32_t tick;
    uint8_t running;
} track_t;

typedef struct {
    uint32_t tick;
    uint8_t channel, key;
} gate_t;

typedef struct {
    seq_t *q;
    track_info_t *info;
    unsigned type, tracks;
    track_t track[TRACKS];
    gate_t gate[HOLDS];         // Pending releases, latest first
    unsigned gates;
    tempo_map_t clock;
    uint32_t last_tick;         // Last safe tick at this tempo
    uint64_t frame;
    unsigned events, burst;
} score_t;

// A change of tempo cannot reinterpret already elapsed time. Compute a limit
// here so a long or malformed VLQ never overflows the Q24 tick product.
static void period(score_t *s, uint32_t tick, uint64_t per)
{
    tempo_change(&s->clock, tick, per);
    uint64_t end = (uint64_t)SECONDS * SYNTH_RATE << 24;
    uint64_t last = tick + (end - s->clock.base) / per;
    s->last_tick = last < UINT32_MAX ? last : UINT32_MAX - 1;
}

static bool advance(score_t *s, uint32_t tick)
{
    if (tick > s->last_tick || s->q->failed || s->q->size > LIMIT) return false;
    uint64_t at = tempo_frame(&s->clock, tick);
    if (at / BLOCK != s->frame / BLOCK) s->burst = 0;
    s->frame = at;
    if (++s->burst > 512) return false;   // Bound the work of one synth block
    return (++s->events & 127) || decoder_continue();
}

// MIDI lengths, note durations, MUS and HMI delays are most significant
// group first. HMP reverses both the order and the stop bit for delays only.
static bool number(const uint8_t **p, const uint8_t *end, bool hmp, uint32_t *value)
{
    uint32_t v = 0;
    for (unsigned i = 0; i < 4 && *p < end; i++)
    {
        unsigned b = *(*p)++;
        if (hmp) v |= (b & 127) << (7 * i);
        else v = (v << 7) | (b & 127);
        if ((b >= 128) == hmp) { *value = v; return true; }
    }
    return false;
}

static bool doom(score_t *s, const uint8_t *p, const uint8_t *end)
{
    static const uint8_t cc[] = { 0, 0, 1, 7, 10, 11, 91, 93, 64, 67, 120, 123, 126, 127, 121 };
    uint8_t velocity[16];
    memset(velocity, 127, sizeof(velocity));
    period(s, 0, ((uint64_t)SYNTH_RATE << 24) / 140);
    uint32_t tick = 0;
    while (p < end && advance(s, tick))
    {
        unsigned event = *p++, kind = (event >> 4) & 7, ch = event & 15;
        if (ch == 15) ch = 9;                // GM drums
        else if (ch == 9) ch = 15;
        if (kind == 6) return true;
        if (kind != 5 && p == end) return false;
        unsigned a = kind == 5 ? 0 : *p++;
        switch (kind)
        {
        case 0:
            if (a > 127) return false;
            seq_put(s->q, s->frame, EV_OFF, ch, a, 0);
            break;
        case 1:
            if (a & 128)
            {
                if (p == end || *p > 127) return false;
                velocity[ch] = *p++;
            }
            seq_put(s->q, s->frame, velocity[ch] ? EV_ON : EV_OFF, ch, a & 127, velocity[ch]);
            break;
        case 2:
            seq_put(s->q, s->frame, EV_BEND, ch, (a & 1) << 6, a >> 1);
            break;
        case 3:
            if (a < 10 || a > 14) return false;
            seq_put(s->q, s->frame, EV_CC, ch, cc[a], 0);
            break;
        case 4:
        {
            if (a > 9 || p == end) return false;
            unsigned b = *p++;
            if (!a) seq_put(s->q, s->frame, EV_PROGRAM, ch, b & 127, 0);
            else seq_put(s->q, s->frame, EV_CC, ch, cc[a], b > 127 ? 127 : b);
            break;
        }
        case 5: break;                       // Measure mark
        default: return false;
        }
        if (event & 128)
        {
            uint32_t delay;
            if (!number(&p, end, false, &delay) || delay > s->last_tick - tick) return false;
            tick += delay;
        }
    }
    return false;                            // Missing score end
}

// The mixer releases a key as a unit. Retire an old duration when that key
// is struck again, so the original deadline cannot cut the new note short.
static bool note(score_t *s, uint32_t tick, unsigned ch, unsigned key, unsigned velocity, uint32_t length)
{
    if (s->type != HMP)
    {
        for (unsigned i = 0; i < s->gates; i++)
        {
            gate_t *g = &s->gate[i];
            if (g->channel != ch || g->key != key) continue;
            memmove(g, g + 1, (--s->gates - i) * sizeof(*g));
            if (velocity) seq_put(s->q, s->frame, EV_OFF, ch, key, 0);
            break;
        }
        if (velocity)
        {
            if (s->gates == HOLDS || length >= UINT32_MAX - tick) return false;
            unsigned i = s->gates++;
            while (i && s->gate[i-1].tick <= tick + length)
            {
                s->gate[i] = s->gate[i-1];
                i--;
            }
            s->gate[i] = (gate_t){ tick + length, ch, key };
        }
    }
    seq_put(s->q, s->frame, velocity ? EV_ON : EV_OFF, ch, key, velocity);
    return true;
}

static bool step(track_t *t, unsigned type)
{
    uint32_t delay = 0;
    if (type == XMI)
    {
        // No running status. Add all leading data bytes, including zeros.
        const uint8_t *start = t->p;
        while (t->p < t->end && *t->p < 128)
        {
            delay += *t->p++;
            if (delay > 120 * SECONDS) return false;
            if (!((t->p - start) & 4095) && !decoder_continue()) return false;
        }
    }
    else if (!number(&t->p, t->end, type == HMP, &delay)) return false;
    if (delay >= UINT32_MAX - t->tick || t->p == t->end) return false;
    t->tick += delay;
    return true;
}

static bool special(score_t *s, track_t *t, unsigned status)
{
    const uint8_t *p = t->p;
    if (p == t->end) return false;
    if (status == 0xfe && s->type == HMI)
    {
        // Non-musical SOS records. Skip only within this track.
        unsigned type = *p++, bytes = type == 0x15 ? 6 : 2;
        if (type == 0x10)
        {
            if (t->end - p < 3) return false;
            bytes = 8 + p[2];
        }
        if (t->end - p < (int)bytes) return false;
        t->p = p + bytes;
        return true;
    }
    if (status != 0xff && status != 0xf0 && status != 0xf7) return false;
    unsigned kind = status == 0xff ? *p++ : 0;
    uint32_t n;
    if (!number(&p, t->end, false, &n) || n > (uint32_t)(t->end - p)) return false;
    t->p = p + n;
    if (status == 0xff)
    {
        if (kind == 0x2f)
        {
            if (n) return false;
            t->p = NULL;
        }
        else if (kind == 0x51 && s->type != XMI)
        {
            if (n != 3) return false;
            uint32_t us = (p[0] << 16) | (p[1] << 8) | p[2];
            if (!us) return false;
            period(s, t->tick, ((uint64_t)us * SYNTH_RATE << 24) / 60000000);
        }
        else if (kind == 3 && t == s->track && !s->info->tags.title[0])
            format_tag(s->info, "TITLE", TEXT_LEGACY, p, n < 256 ? n : 256);
    }
    else if (status == 0xf0 && n && n <= 128 && p[n-1] == 0xf7)
    {
        for (unsigned i = 0; i < n - 1; i++) if (p[i] > 127) return false;
        seq_exclusive(s->q, s->frame, 0, p, n - 1);
    }
    return true;
}

static bool control(score_t *s, unsigned ch, unsigned a, unsigned b)
{
    seq_t *q = s->q;
    if (s->type == HMP && (a == 110 || a == 111))
    {
        if (a == 110) seq_loop(q, s->frame);
        else if (q->looped) seq_back(q, s->frame, 0);
        return true;                         // Includes SOS values above 127
    }
    if (b > 127) return false;
    if (s->type == XMI)
    {
        if (a == 114) a = 0;                 // AIL patch bank
        else if (a == 116 && !q->looped)
        {
            seq_loop(q, s->frame);
            q->passes = b;
            return true;
        }
        else if (a == 117 && q->looped)
        {
            if (b >= 64) seq_back(q, s->frame, q->passes);
            return true;
        }
        else if ((a >= 110 && a <= 120) || (a >= 32 && a <= 46) || (a >= 58 && a <= 63))
            return true;                     // Branch points, callbacks, hardware controls
    }
    seq_put(q, s->frame, EV_CC, ch, a, b);
    return true;
}

static bool event(score_t *s, track_t *t)
{
    unsigned status = *t->p;
    if (status >= 128)
    {
        t->p++;
        if (status >= 0xf0) return special(s, t, status);
        t->running = status;
    }
    else if (!(status = t->running)) return false;

    unsigned type = status >> 4, ch = status & 15;
    bool two = type != 12 && type != 13;
    if (t->end - t->p < 1 + (int)two) return false;
    unsigned a = *t->p++, b = two ? *t->p++ : 0;
    if (a > 127) return false;
    if (type == 11) return control(s, ch, a, b);
    if (b > 127) return false;
    if (type == 8 || type == 9)
    {
        uint32_t length = 0;
        if (type == 9 && s->type != HMP && !number(&t->p, t->end, false, &length)) return false;
        return note(s, t->tick, ch, a, type == 9 ? b : 0, length);
    }
    unsigned kind = type == 10 ? EV_POLY : type == 12 ? EV_PROGRAM : type == 13 ? EV_PRESSURE : EV_BEND;
    seq_put(s->q, s->frame, kind, ch, a, b);
    return true;
}

// A track holds only its next event. Merge by tick and then by track index,
// releasing expired keys before new notes, even across tempo changes and EOT.
static bool merge(score_t *s, uint32_t rate)
{
    if (!rate || rate > 4096) return false;
    period(s, 0, ((uint64_t)SYNTH_RATE << 24) / rate);
    for (unsigned i = 0; i < s->tracks; i++) if (!step(s->track + i, s->type)) return false;
    for (;;)
    {
        uint32_t tick = UINT32_MAX;
        track_t *next = NULL;
        for (unsigned i = 0; i < s->tracks; i++)
        {
            track_t *t = s->track + i;
            if (t->p && t->tick < tick) { tick = t->tick; next = t; }
        }
        while (s->gates && s->gate[s->gates-1].tick <= tick)
        {
            gate_t *g = s->gate + --s->gates;
            if (!advance(s, g->tick)) return false;
            seq_put(s->q, s->frame, EV_OFF, g->channel, g->key, 0);
        }
        if (!next) return true;
        do
        {
            if (!advance(s, tick) || !event(s, next)) return false;
            if (!next->p) break;
            if (!step(next, s->type)) return false;
        } while (next->tick == tick && (!s->gates || s->gate[s->gates-1].tick > tick));
    }
}

static bool hmp(score_t *s, const uint8_t *p, uint32_t size)
{
    if (size < 0x308 || (p[8] && memcmp(p + 8, "013195", 6))) return false;
    uint32_t pos = p[8] ? 0x388 : 0x308;
    s->tracks = le32(p + 0x30);
    if (!s->tracks || s->tracks > TRACKS || pos > size) return false;
    for (unsigned i = 0; i < s->tracks; i++)
    {
        if (size - pos < 12) return false;
        uint32_t bytes = le32(p + pos + 4);
        if (bytes <= 12 || bytes > size - pos) return false;
        s->track[i].p = p + pos + 12;
        pos += bytes;
        s->track[i].end = p + pos;
    }
    return merge(s, le32(p + 0x38));
}

static bool hmi(score_t *s, const uint8_t *p, uint32_t size)
{
    if (size < 0xec) return false;
    s->tracks = le16(p + 0xe4);
    uint32_t table = le32(p + 0xe8);
    if (!table) table = 0x172;
    if (!s->tracks || s->tracks > TRACKS || table < 0xec || table > size || s->tracks * 4 > size - table)
        return false;
    uint32_t pos = le32(p + table);
    if (pos < table + 4 * s->tracks) return false;
    for (unsigned i = 0; i < s->tracks; i++)
    {
        uint32_t end = i + 1 == s->tracks ? size : le32(p + table + 4 * (i + 1));
        if (end > size || pos >= end || end - pos < 0x5b || memcmp(p + pos, "HMI-MIDITRACK", 13))
            return false;
        uint32_t head = le32(p + pos + 0x57);
        if (head < 0x5b || head >= end - pos) return false;
        s->track[i].p = p + pos + head;
        s->track[i].end = p + end;
        pos = end;
    }
    return merge(s, le16(p + 0xd4));
}

static bool parse(score_t *s, unsigned type, const uint8_t *p, uint32_t size, seq_t *q, track_info_t *info)
{
    memset(s, 0, sizeof(*s));
    s->q = q;
    s->info = info;
    s->type = type;
    bool ok;
    if (type == MUS) ok = doom(s, p, p + size);
    else if (type == HMP) ok = hmp(s, p, size);
    else if (type == HMI) ok = hmi(s, p, size);
    else
    {
        s->tracks = 1;
        s->track[0].p = p;
        s->track[0].end = p + size;
        ok = merge(s, 120);
    }
    if (!ok) return false;
    if (q->back && q->passes > 1 && q->loop_end > q->loop_start &&
        s->frame + (q->passes - 1) * (q->loop_end - q->loop_start) > (uint64_t)SYNTH_RATE * SECONDS)
        return false;
    seq_finish(q, s->frame);
    // A finish can be the only release of a held key. Include that deadline
    // in the length scan, so a very long hold is reached by fast-forwarding.
    if (!q->back && (type == MUS || type == HMP)) q->end = q->now;
    return !q->failed && q->size <= LIMIT;
}

int dos_read(decoder_t *d, seq_t *q, track_info_t *info)
{
    static const char *const name[] = { "MUS", "XMI", "HMI", "HMP" };
    uint8_t head[18];
    unsigned n = dio_read(d, head, sizeof(head)), type;
    uint32_t at = 0, size = d->file_size;
    if (n >= 4 && !memcmp(head, "MUS\x1a", 4))
    {
        type = MUS;
        if (n < 16 || le16(head + 8) > 15 || le16(head + 10) > 15) return SMF_BAD;
        at = le16(head + 6);
        size = le16(head + 4);
        if (at < 16 + 2 * le16(head + 12) || at > (uint32_t)d->file_size || size > d->file_size - at)
            return SMF_BAD;
    }
    else if (n >= 12 && ((!memcmp(head, "FORM", 4) && !memcmp(head + 8, "XDIR", 4)) ||
             ((!memcmp(head, "FORM", 4) || !memcmp(head, "CAT ", 4)) && !memcmp(head + 8, "XMID", 4))))
    {
        type = XMI;
        if (!xmi_select(d, info, &at, &size)) return SMF_BAD;
    }
    else if (n >= 8 && !memcmp(head, "HMIMIDIP", 8)) type = HMP;
    else if (n == 18 && !memcmp(head, "HMI-MIDISONG061595", 18)) type = HMI;
    else return SMF_NONE;

    if (!size) return SMF_BAD;
    if (type != XMI && d->song > 1)
    {
        snprintf(d->error, sizeof(d->error), "No such song");
        return SMF_BAD;
    }
    if (size > LIMIT)
    {
        snprintf(d->error, sizeof(d->error), "File too large");
        return SMF_BAD;
    }
    snprintf(info->codec, sizeof(info->codec), "%s", name[type]);
    int result = SMF_BAD;
    uint8_t *file = malloc(size);
    score_t *s = malloc(sizeof(*s));
    if (!file || !s) { q->failed = true; goto out; }
    if (dio_seek(d, at, SEEK_SET)) goto out;
    for (uint32_t done = 0; done < size;)
    {
        uint32_t part = size - done < 16384 ? size - done : 16384;
        if (!decoder_continue() || dio_read(d, file + done, part) != part) goto out;
        done += part;
    }

    // Validate before allocating a single contiguous stream. Leave enough
    // slack for the writer's largest delta reservation, even at the last event.
    seq_t count = { .count = true };
    seq_t *measure = q->count ? q : &count;
    if (!parse(s, type, file, size, measure, info))
    {
        snprintf(d->error, sizeof(d->error), "Invalid %s sequence", name[type]);
        goto out;
    }
    // A bank/setup-only first sequence must not hide the rest of an XMI
    // catalogue from decoder_songs(). An explicit request still needs notes.
    if (!measure->notes && !(q->count && !d->song && info->songs > 1)) goto out;
    if (!q->count)
    {
        q->room = count.size + 8;
        q->data = malloc(q->room);
        if (!q->data) { q->failed = true; goto out; }
        if (!parse(s, type, file, size, q, info)) goto out;
    }
    result = SMF_OK;
out:
    free(file);
    free(s);
    return result;
}
