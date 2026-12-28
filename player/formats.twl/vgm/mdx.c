// X68000 MDX -> VGM 1.71. See mdx.md for format references and limits.
// Only the open path interprets MML. The existing VGM rack renders and seeks.
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include "mdx.h"
#include "mdx_bank.h"
#include "tags.h"

enum {
    FM = 8, TRACKS = 16, DEPTH = 8, PATCH = 27,
    NOTES = 96, BANKS = 16, HEADER = 0x100, PAD = 16,
    MAX_COMMANDS = 1 << 20, MAX_INSTANT = 4096, MAX_EVENTS = 1 << 19,
    MAX_TIME = 3600 * 44100, MAX_BURST = 4096, IO_BYTES = 8192
};
#define NEVER UINT32_MAX

typedef struct {
    uint32_t start, stop, loop;          // Relative to the first big-endian offset
    bool notes;
} part_t;

typedef struct {
    uint32_t pos, bytes;
    uint16_t id;                         // VGM data block number + 1, zero if unused
} sample_t;

typedef struct {
    decoder_t io;
    sample_t *samples;
    unsigned count;
    uint32_t bytes;                      // Referenced data including block headers
} pdx_t;

typedef struct {
    decoder_t *source;
    const uint8_t *data, *patch[256], *first;
    unsigned channels;
    bool needs_bank;
    part_t part[TRACKS];
    pdx_t pdx;
} score_t;

typedef struct {
    uint32_t body;
    uint16_t left;
} repeat_t;

typedef struct {
    uint32_t start;
    int16_t step;
    uint16_t period;
    uint8_t wave;
    bool enabled;
} lfo_t;

typedef struct {
    uint32_t pc, next, cut, trigger, sounding;    // Absolute MDX clocks
    uint32_t entered, period;
    repeat_t repeat[DEPTH];
    const uint8_t *patch;
    int detune, transpose, slide, bend;
    lfo_t pitch, level;
    int last_pitch, last_level;
    uint8_t id, depth, note, volume, pan, gate, delay, extra;
    uint8_t lfo_delay, sensitivity, bank, speed, lane;
    bool on, tie, hold, waiting, signal, lfo_sync;
} channel_t;

typedef struct {
    uint8_t *out;                       // NULL on the sizing pass
    uint32_t length, limit, sent;       // Bytes written and VGM time emitted
    uint32_t first, loop_pos, loop_tick;
    uint32_t now, end, loop_start;      // MDX clocks
    uint32_t tick, fraction;            // VGM samples at 44100 Hz, then 1/625 sample
    uint32_t events, commands, instant;
    uint32_t fade_next;
    unsigned fade_step, fade, tempo, measured;
    unsigned lanes, owner[2];
    uint32_t busy[2];
    bool music, loop, too_big;
    channel_t ch[TRACKS];
} run_t;

static bool fail(decoder_t *d, const char *why)
{
    if (!d->error[0]) snprintf(d->error, sizeof(d->error), "%s", why);
    return false;
}

static bool progress(decoder_t *d)
{
    return decoder_continue() || fail(d, "Cancelled");
}

static void store32(uint8_t *p, uint32_t value)
{
    for (unsigned i = 0; i < 4; i++) p[i] = value >> (8 * i);
}

// Number of following bytes. Negative means unknown or truncated. The
// preliminary walk also establishes the destination of the final F1 jump.
static int operands(const uint8_t *p, uint32_t left)
{
    unsigned op = *p;
    if (op < 0x80) return 0;
    if (op < 0xe0) return 1;
    if (left < 2) return -1;
    switch (op)
    {
    case 0xff: case 0xfd: case 0xfc: case 0xfb: case 0xf8:
    case 0xf0: case 0xef: case 0xed: case 0xe9: return 1;
    case 0xfe: case 0xf6: case 0xf5: case 0xf4: case 0xf3: case 0xf2: return 2;
    case 0xfa: case 0xf9: case 0xf7: case 0xee: case 0xe8: return 0;
    case 0xf1: return p[1] ? 2 : 1;
    case 0xec: case 0xeb: case 0xea: return p[1] & 128 ? 1 : 5;
    case 0xe7:
        if (p[1] == 2) return 7;
        return p[1] == 1 || p[1] == 3 || p[1] == 5 || p[1] == 6 ? 2 : -1;
    case 0xe6: return p[1] == 1 ? 3 : p[1] == 2 || p[1] == 3 ? 2 : -1;
    default: return -1;
    }
}

static bool inspect(const score_t *s, part_t *part)
{
    uint32_t pc = part->start, commands = 0;
    while (pc < part->stop)
    {
        const uint8_t *p = s->data + pc;
        int n = operands(p, part->stop - pc);
        if (n < 0 || (uint32_t)n >= part->stop - pc) return false;
        if (++commands > MAX_COMMANDS || (!(commands & 1023) && !progress(s->source))) return false;
        if (*p >= 0x80 && *p < 0xe0) part->notes = true;
        pc += n + 1;
        if (*p == 0xf1)
        {
            part->stop = pc;
            if (n == 1) return true;
            unsigned back = 65536 - be16(p + 1);
            if (back <= 3 || back > pc - part->start) return false;
            part->loop = pc - back;
            // The interpreter must reach this exact command boundary before
            // it may follow the jump, even if an offset points into a note.
            return true;
        }
    }
    return false;
}

static const uint8_t *preamble(const uint8_t *file, uint32_t size, uint32_t *title)
{
    uint32_t n = 0;
    while (n + 3 <= size && n < 4096 && memcmp(file + n, "\r\n\x1a", 3)) n++;
    if (n + 4 > size || n == 4096) return NULL;
    *title = n;
    n += 3;
    return memchr(file + n, 0, size - n > 256 ? 256 : size - n);
}

static bool header(score_t *s, const uint8_t *file, uint32_t size, uint32_t *title)
{
    const uint8_t *zero = preamble(file, size, title);
    if (!zero) return false;
    const uint8_t *data = s->data = zero + 1;
    size -= data - file;
    if (size < 20) return false;
    unsigned voices = be16(data), table = voices;
    for (unsigned i = 2; i < 20; i += 2)
        if (be16(data + i) < table) table = be16(data + i);
    // Some compilers put the instruments or an extra channel first.
    if (table != 20)
    {
        if (table < 34 || size < 34) return false;
        for (unsigned i = 20; i < 34; i += 2)
            if (be16(data + i) < table) table = be16(data + i);
        if (table != 34) return false;
    }
    if (voices > size) return false;
    s->channels = table / 2 - 1;
    uint32_t end = size;
    for (unsigned i = 0; i < s->channels; i++)
    {
        unsigned at = be16(data + i * 2 + 2);
        if (at < table || at >= size) return false;
        if (at >= voices && at < end) end = at;
        s->part[i].start = at;
    }
    for (unsigned i = 0; i < s->channels; i++)
    {
        part_t *t = s->part + i;
        t->stop = voices > t->start ? voices : size;
        for (unsigned j = 0; j < s->channels; j++)
        {
            unsigned at = s->part[j].start;
            if (at > t->start && at < t->stop) t->stop = at;
        }
        unsigned prev = 0;
        while (prev < i && s->part[prev].start != t->start) prev++;
        if (prev < i) *t = s->part[prev];
        else if (!inspect(s, t)) return false;
        if (i >= FM && t->notes) s->needs_bank = true;
    }
    if (end - voices > PATCH * 256 + 1) return false;
    for (uint32_t i = voices; i + PATCH <= end; i += PATCH)
    {
        if (!s->first) s->first = data + i;
        s->patch[data[i]] = data + i;
    }
    return true;
}

// The MDX names a bank in its own directory. Resolve just a leaf, including
// names stored in Shift JIS. A cached track must not touch the card at all.
static int bank_file(decoder_t *d, const uint8_t *name)
{
    if (!*name || !d->path) return -1;
    size_t dir = strlen(d->path);
    while (dir && !strchr("/\\:", d->path[dir - 1])) dir--;
    size_t n = strlen((const char *)name);
    if (!n || n >= TAG_LEN || dir + n + 5 > 512) return -1;
    for (size_t i = 0; i < n; i++) if (name[i] < 32) return -1;

    struct { track_info_t info; char path[512]; } *tmp = calloc(1, sizeof(*tmp));
    if (!tmp)
    {
        fail(d, "Out of memory");
        return -1;
    }
    int fd = -1;
    char *leaf = tmp->info.tags.title;
    size_t ascii = 0;
    while (ascii < n && name[ascii] < 128) ascii++;
    if (ascii == n) memcpy(leaf, name, n + 1);
    else format_tag(&tmp->info, "TITLE", TEXT_SJIS, name, n);
    n = strlen(leaf);
    if (n >= 4 && !strcasecmp(leaf + n - 4, ".pdx")) n -= 4;
    if (n && n < TAG_LEN - 3 && dir + n + 5 <= sizeof(tmp->path) && leaf[0] != '.' &&
        leaf[n - 1] != '.' && leaf[n - 1] != ' ' && !strpbrk(leaf, "/\\:*?<>|\""))
    {
        memcpy(tmp->path, d->path, dir);
        memcpy(tmp->path + dir, leaf, n);
        const char *ext[] = {leaf[n] ? leaf + n : ".pdx", ".PDX", ".pdx"};
        for (unsigned i = 0; i < 3 && fd < 0; i++)
        {
            if (i && !strcmp(ext[0], ext[i])) continue;
            memcpy(tmp->path + dir + n, ext[i], 5);
            int flags = O_RDONLY;
#if !defined(__NDS__) && defined(O_NOFOLLOW) && defined(O_NONBLOCK)
            flags |= O_NOFOLLOW | O_NONBLOCK;
#endif
            fd = open(tmp->path, flags);
        }
    }
    free(tmp);
    return fd;
}

#ifdef MUSIC_USB
static uint8_t *const *bank_parts;
static long bank_bytes;

int mdx_usb_open(const char *path, const uint8_t *head, uint32_t bytes)
{
    const char *ext = strrchr(path, '.');
    if (!ext || strcasecmp(ext, ".mdx")) return -1;
    uint32_t title;
    if (!preamble(head, bytes, &title)) return -1;
    decoder_t source = {.path = path};
    int fd = bank_file(&source, head + title + 3);
    return source.error[0] ? -2 : fd;
}

void mdx_usb_bank(uint8_t *const *parts, long bytes)
{
    bank_parts = parts;
    bank_bytes = bytes;
}
#endif

// Directory only. Keep offsets, never a second copy of the ADPCM payload.
// Invalid, absent and empty rows cannot become VGM data blocks.
static bool read_bank(pdx_t *b, decoder_t *d, const uint8_t *name)
{
    decoder_t *io = &b->io;
    off_t size;
    if (d->fd < 0)
    {
#ifdef MUSIC_USB
        // Slot-1 belongs to USB. Do not attempt any file operation here.
        if (!bank_parts || !*name) return true;
        io->parts = bank_parts;
        size = bank_bytes;
#else
        return true;
#endif
    }
    else
    {
        io->fd = bank_file(d, name);
        if (io->fd < 0) return !d->error[0];
        // Prefer stat on FAT to avoid walking the entire cluster chain.
#ifdef __NDS__
        struct stat st;
        if (!fstat(io->fd, &st) && st.st_size > 0) size = st.st_size;
        else
#endif
            size = lseek(io->fd, 0, SEEK_END);
    }
    if (size < NOTES * 8 || size > 0x7fffffff) return true;
    io->file_size = (long)size;
    io->capacity = IO_BYTES;
    io->iobuf = aligned_alloc(32, IO_BYTES);
    if (!io->iobuf) return fail(d, "Out of memory");
    uint32_t first = io->file_size;
    for (unsigned bank = 0; bank < BANKS && (bank + 1) * NOTES * 8 <= first; bank++)
    {
        if (!progress(d)) return false;
        sample_t *v = realloc(b->samples, (b->count + NOTES) * sizeof(*v));
        if (!v) return fail(d, "Out of memory");
        b->samples = v;
        for (unsigned j = 0; j < NOTES; j++)
        {
            uint8_t row[8];
            if (dio_read(io, row, 8) != 8) return fail(d, "Cannot read PDX");
            uint32_t at = be32(row), n = be32(row + 4);
            if (at < (bank + 1) * NOTES * 8 || at > (uint32_t)io->file_size || n > (uint32_t)io->file_size - at) n = 0;
            if (n && at < first) first = at;
            v[b->count++] = (sample_t){at, n, 0};
        }
    }
    return true;
}

// The sizing pass marks used rows. Identical ranges shared by several note
// numbers need one block. Give them IDs in directory order, starting at 1.
static bool size_bank(decoder_t *d, pdx_t *b, uint32_t room)
{
    unsigned id = 0;
    for (unsigned i = 0; i < b->count; i++)
    {
        sample_t *a = b->samples + i;
        if (!(i & 31) && !progress(d)) return false;
        if (!a->id) continue;
        unsigned j = 0;
        for (; j < i; j++)
        {
            sample_t *p = b->samples + j;
            if (p->id && a->pos == p->pos && a->bytes == p->bytes) break;
        }
        if (j < i) a->id = b->samples[j].id;
        else
        {
            a->id = ++id;
            if (room - b->bytes < a->bytes + 7) return false;
            b->bytes += a->bytes + 7;
        }
    }
    return true;
}

static bool copy_bank(decoder_t *d, pdx_t *b, uint8_t *dst)
{
    unsigned id = 1;
    for (unsigned i = 0; i < b->count; i++)
    {
        const sample_t *a = b->samples + i;
        if (a->id != id) continue;
        id++;
        if (dio_seek(&b->io, a->pos, SEEK_SET)) return false;
        dst[0] = 0x67, dst[1] = 0x66, dst[2] = 4;
        store32(dst + 3, a->bytes);
        dst += 7;
        for (uint32_t left = a->bytes; left;)
        {
            uint32_t n = left < IO_BYTES ? left : IO_BYTES;
            if (!progress(d) || dio_read(&b->io, dst, n) != n) return false;
            dst += n;
            left -= n;
        }
    }
    return true;
}

// Commands and waits. Coalesce all time passing between successive writes.
// At a loop point even the waits must split on a command boundary.
static void byte(run_t *r, uint8_t x)
{
    if (!r->out) r->length++;
    else if (r->length >= r->limit) r->too_big = true;
    else r->out[r->length++] = x;
}

static void flush(run_t *r)
{
    if (r->sent == r->tick) return;
    while (r->sent < r->tick)
    {
        uint32_t n = r->tick - r->sent;
        if (n > 65535) n = 65535;
        byte(r, 0x61);
        byte(r, n);
        byte(r, n >> 8);
        r->sent += n;
    }
    r->first = r->length;
}

static void write_reg(run_t *r, uint8_t op, uint8_t reg, uint8_t value)
{
    flush(r);
    byte(r, op);
    byte(r, reg);
    byte(r, value);
}

static void fm(run_t *r, uint8_t reg, uint8_t data)
{
    write_reg(r, 0x54, reg, data);
    if (reg == 8 && (data & 0x78)) r->music = true;
    if (reg == 0x12) r->tempo = data;
}

static int clamp(int x, int hi) { return x < 0 ? 0 : x > hi ? hi : x; }

// LFO steps and portamento have eight more fractional bits than the OPM
// pitch and total level registers. Derive phase from the absolute clock so
// that rests can be skipped, including when the LFO is free running.
static int modulation(const lfo_t *l, uint32_t now)
{
    if (!l->enabled || !l->period || now < l->start) return 0;
    uint32_t t = now - l->start, span = l->period;
    int x;
    switch (l->wave & 3)
    {
    case 0: x = (int)(t % span) - (int)(span / 2); break;
    // The square wave stores a signed peak in the same 1/256 units
    // as a ramp's step. Its period field is the number of clocks per side.
    case 1: x = t / span & 1 ? -1 : 1; break;
    case 2:
        x = (int)((t + span / 2) % (span * 2));
        if (x > (int)span) x = (int)(span * 2) - x;
        x -= span / 2;
        break;
    default: x = (int)(((t / span * 1664525u + 1013904223u) >> 23) & 511) - 256; break;
    }
    return x * l->step / 256;
}

static void volume(run_t *r, channel_t *c)
{
    // The MDX register groups follow physical order M1 M2 C1 C2.
    static const uint8_t carriers[8] = {8, 8, 8, 8, 12, 14, 14, 15};
    if (!c->patch) return;
    int v = c->volume;
    int tl = v & 128 ? v & 127 : (16 - clamp(v, 15)) * 8 / 3;
    tl = clamp(tl + modulation(&c->level, r->now) + (int)r->fade, 127);
    if (tl == c->last_level) return;
    unsigned mask = carriers[c->patch[1] & 7];
    for (unsigned i = 0; i < 4; i++)
    {
        bool carrier = (mask >> i) & 1;
        if (!carrier && c->last_level >= 0) continue;
        int base = c->patch[7 + i] & 127;
        fm(r, 0x60 + i * 8 + c->id, clamp(base + (carrier ? tl : 0), 127));
    }
    c->last_level = tl;
}

static void instrument(run_t *r, channel_t *c, const uint8_t *v)
{
    c->patch = v;
    if (!v) return;
    fm(r, 0x20 + c->id, c->pan << 6 | (v[1] & 63));
    for (unsigned group = 0; group < 6; group++)
        if (group != 1)
            for (unsigned i = 0; i < 4; i++)
                fm(r, 0x40 + 32 * group + 8 * i + c->id, v[3 + group * 4 + i]);
    c->last_level = -1;
    volume(r, c);
}

static void pitch(run_t *r, channel_t *c)
{
    // MDX 80 is D#0. KC 00 is C#0 at 3.58 MHz. At 4 MHz the remaining
    // correction after that whole tone is +5/64 semitone.
    int bend = (int)((int64_t)c->bend * (r->now - c->sounding) / 256);
    int fine = (c->note + c->transpose) * 64 + 5 + c->detune + bend + modulation(&c->pitch, r->now);
    fine = clamp(fine, 96 * 64 - 1);
    int note = fine >> 6;
    if (c->last_pitch < 0 || note != c->last_pitch >> 6) fm(r, 0x28 + c->id, note + note / 3);
    if (c->last_pitch < 0 || ((fine ^ c->last_pitch) & 63)) fm(r, 0x30 + c->id, (fine & 63) << 2);
    c->last_pitch = fine;
}

static void oki(run_t *r, unsigned lane, uint8_t reg, uint8_t value)
{
    write_reg(r, 0xb7, (lane << 7) | reg, value);
}

static void release(run_t *r, channel_t *c)
{
    if (!c->on) return;
    if (c->id < FM) fm(r, 8, c->id);
    else
    {
        flush(r);
        byte(r, 0x94);
        byte(r, c->lane);
        oki(r, c->lane, 0, 1);
        r->owner[c->lane] = 0;
    }
    c->on = false;
}

// The rack can address two OKIM6258s. A single P channel always uses chip
// zero. For EX-PCM prefer a free chip, then the hit nearest its natural end.
static void pcm_note(run_t *r, channel_t *c, pdx_t *b)
{
    static const uint16_t rate[] = {1953, 2604, 3906, 5208, 7813};    // Bytes/s
    static const uint8_t divider[] = {0, 1, 0, 1, 2};
    static const uint8_t pan[] = {3, 1, 2, 0};
    unsigned row = c->bank * NOTES + c->note;
    if (c->on) release(r, c);
    if (row >= b->count || !b->samples[row].bytes || c->speed > 4 || !c->pan) return;
    sample_t *a = b->samples + row;
    if (!r->out) a->id = 1;
    unsigned lane = 0;
    if (r->owner[0] && r->busy[0] > r->tick && (!r->owner[1] || r->busy[1] < r->busy[0])) lane = 1;
    if (r->owner[lane]) release(r, &r->ch[r->owner[lane]]);
    c->lane = lane;
    if (r->lanes <= lane) r->lanes = lane + 1;
    r->owner[lane] = c->id;
    unsigned hz = rate[c->speed];
    uint64_t until = r->tick + ((uint64_t)a->bytes * 44100 + hz - 1) / hz;
    r->busy[lane] = until > MAX_TIME ? MAX_TIME : (uint32_t)until;
    uint32_t clock = c->speed < 2 ? 4000000 : 8000000;
    for (unsigned i = 0; i < 4; i++) oki(r, lane, 8 + i, clock >> (8 * i));
    oki(r, lane, 12, divider[c->speed]);
    oki(r, lane, 2, pan[c->pan]);
    oki(r, lane, 0, 2);
    byte(r, 0x92);
    byte(r, lane);
    for (unsigned i = 0; i < 4; i++) byte(r, hz >> (8 * i));
    byte(r, 0x95);
    byte(r, lane);
    byte(r, a->id - 1);
    byte(r, (a->id - 1) >> 8);
    byte(r, 0);
    r->music = c->on = true;
}

static bool start(score_t *s, run_t *r, channel_t *c)
{
    c->trigger = NEVER;
    c->sounding = r->now;
    if (c->id >= FM)
    {
        pcm_note(r, c, &s->pdx);
        return true;
    }
    if (!c->patch) return false;
    if (c->lfo_delay && !c->on) c->pitch.start = c->level.start = r->now + c->lfo_delay;
    c->last_pitch = -1;
    pitch(r, c);
    volume(r, c);
    if (!c->on)
    {
        if (c->lfo_sync) fm(r, 1, 2), fm(r, 1, 0);
        fm(r, 8, (c->patch[2] & 15) << 3 | c->id);
        c->on = true;
    }
    return true;
}

static bool note(score_t *s, run_t *r, channel_t *c, unsigned op, unsigned duration)
{
    duration += c->extra;
    c->extra = 0;
    c->next = r->now + duration;
    c->cut = c->trigger = NEVER;
    if (op < 0x80)
    {
        if (!c->hold) release(r, c);
        c->tie = false;
        return true;
    }
    if (c->id < FM && !c->patch) instrument(r, c, s->patch[0] ? s->patch[0] : s->first);
    unsigned gate = c->gate;
    int length = gate & 128 ? (int)duration + (int8_t)gate : (int)(duration * gate / 8);
    if (length < 1) length = 1;
    if (!c->tie && !c->hold) c->cut = r->now + ((unsigned)length > duration ? duration : (unsigned)length);
    c->tie = false;
    c->note = op - 0x80;
    c->bend = c->slide;
    c->slide = 0;
    if (!c->delay) return start(s, r, c);
    if (c->delay < duration && r->now + c->delay < c->cut) c->trigger = r->now + c->delay;
    return true;
}

// Normal encoders point F5 at the loop body or its writable counter byte.
// Keep the counters outside the (possibly shared) channel byte strings.
static bool back_to(uint32_t after, unsigned displacement, uint32_t body)
{
    unsigned back = 65536 - displacement;
    return back == after - body || back == after - body + 1;
}

static uint32_t escape(const uint8_t *data, const part_t *part, uint32_t body, uint32_t pc, unsigned distance)
{
    // F4 normally points at the offset word of F5. Accept an address of
    // the opcode or the next instruction only with the matching back link.
    static const unsigned adjust[] = {1, 0, 3};
    for (unsigned i = 0; i < 3; i++)
    {
        uint32_t at = pc + distance - adjust[i];
        if (at >= pc && at + 3 <= part->stop && data[at] == 0xf5 && back_to(at + 3, be16(data + at + 1), body))
            return at + 3;
    }
    return 0;
}

static void marker(run_t *r)
{
    // Several channels can cross their loop points at this instant. Loop
    // from before *all* their writes, including a preceding key-off.
    flush(r);
    r->loop_start = r->now;
    r->loop_pos = r->first;
    r->loop_tick = r->tick;
}

static void lfo(run_t *r, channel_t *c, unsigned op, const uint8_t *a)
{
    bool enabled = a[0] != 0x80;
    if (op == 0xea)
    {
        if (!(a[0] & 128))
        {
            c->lfo_sync = (a[0] & 64) != 0;
            fm(r, 0x1b, a[0] & 3);
            fm(r, 0x18, a[1]);
            fm(r, 0x19, a[2] | 128);
            fm(r, 0x19, a[3] & 127);
            c->sensitivity = a[4];
        }
        fm(r, 0x38 + c->id, enabled ? c->sensitivity : 0);
    }
    else
    {
        lfo_t *l = op == 0xec ? &c->pitch : &c->level;
        if (!(a[0] & 128))
        {
            l->wave = a[0];
            l->period = be16(a + 1);
            l->step = (int16_t)be16(a + 3);
        }
        l->enabled = enabled;
        l->start = r->now;
    }
}

static bool commands(score_t *s, run_t *r, channel_t *c)
{
    const part_t *part = s->part + c->id;
    for (;;)
    {
        if (++r->instant > MAX_INSTANT || ++r->commands > MAX_COMMANDS || c->pc >= part->stop || r->too_big) return false;
        if (r->length - r->first > MAX_BURST || (!(r->commands & 255) && !progress(s->source))) return false;
        if (c->pc == part->loop && c->entered == NEVER)
        {
            if (c->depth) return false;
            c->entered = r->now;
            marker(r);
        }
        const uint8_t *p = s->data + c->pc, *a = p + 1;
        int n = operands(p, part->stop - c->pc);
        if (n < 0 || (uint32_t)n >= part->stop - c->pc) return false;
        c->pc += n + 1;
        unsigned op = *p;
        if (op < 0xe0) return note(s, r, c, op, (op < 0x80 ? op : *a) + 1);
        switch (op)
        {
        case 0xff: r->tempo = *a; break;
        case 0xfe: fm(r, a[0], a[1]); break;
        case 0xfd:
            if (c->id < FM)
            {
                if (!s->patch[*a]) return false;
                instrument(r, c, s->patch[*a]);
            }
            else c->bank = *a;
            break;
        case 0xfc:
            c->pan = *a & 3;
            if (c->id < FM && c->patch) fm(r, 0x20 + c->id, (c->pan << 6) | (c->patch[1] & 63));
            break;
        case 0xfb: case 0xfa: case 0xf9:
        {
            int step = op == 0xf9 ? 1 : -1;
            if (op == 0xfb) c->volume = *a;
            else if (c->volume & 128) c->volume = 128 | clamp((c->volume & 127) - step, 127);
            else c->volume = clamp(c->volume + step, 15);
            if (c->id < FM) volume(r, c);
            break;
        }
        case 0xf8: c->gate = *a; break;
        case 0xf7: c->tie = true; break;
        case 0xf6:
            if (c->depth == DEPTH) return false;
            c->repeat[c->depth++] = (repeat_t){c->pc, *a ? *a : 256};
            break;
        case 0xf5: case 0xf4:
        {
            if (!c->depth) return false;
            repeat_t *rep = c->repeat + c->depth - 1;
            if (op == 0xf5)
            {
                if (!back_to(c->pc, be16(a), rep->body)) return false;
                if (--rep->left) c->pc = rep->body;
                else c->depth--;
            }
            else
            {
                uint32_t at = escape(s->data, part, rep->body, c->pc, be16(a));
                if (!at) return false;
                if (rep->left == 1) c->depth--, c->pc = at;
            }
            break;
        }
        case 0xf3: c->detune = (int16_t)be16(a); break;
        case 0xf2: c->slide = (int16_t)be16(a); break;
        case 0xf1:
            if (c->depth) return false;
            if (!part->loop)
            {
                release(r, c);
                c->next = NEVER;
                r->measured++;
                marker(r);
                return true;
            }
            if (c->entered >= r->now) return false;
            if (!c->period)
            {
                c->period = r->now - c->entered;
                r->measured++;
            }
            c->pc = part->loop;
            break;
        case 0xf0: c->delay = *a; break;
        case 0xef:
        {
            if (*a >= s->channels) return false;
            channel_t *target = r->ch + *a;
            if (target->waiting) target->waiting = false, target->next = r->now;
            else target->signal = true;
            break;
        }
        case 0xee:
            if (c->signal) c->signal = false;
            else
            {
                c->waiting = true;
                c->next = NEVER;
                return true;
            }
            break;
        case 0xed:
            if (c->id < FM) fm(r, 0x0f, *a);
            else c->speed = *a;
            break;
        case 0xec: case 0xeb: case 0xea:
            if (c->id < FM) lfo(r, c, op, a);
            break;
        case 0xe9: c->lfo_delay = *a; break;
        case 0xe8: break;                // EX-PCM, already determined by the table
        case 0xe7:
            switch (*a)
            {
            case 1:
                if (r->fade_next == NEVER)
                {
                    r->fade_step = a[1] ? a[1] : 1;
                    r->fade_next = r->now + r->fade_step;
                }
                break;
            case 3: c->hold = (a[1] & 1) != 0; break;
            case 5: c->extra = a[1]; break;
            // PCM8 driver calls and the reserved flag have no hardware equivalent.
            }
            break;
        case 0xe6:
            if (*a == 1) c->detune = (int16_t)(c->detune + (int16_t)be16(a + 1));
            else if (*a == 2) c->transpose = (int8_t)a[1];
            else c->transpose = (int8_t)(c->transpose + (int8_t)a[1]);
            break;
        default: return false;
        }
    }
}

// Once every part has reached F1, we know the latest introduction and
// all repeat periods. Do not expand coprime patterns into hours of writes.
static uint32_t end_clock(run_t *r, unsigned count)
{
    uint32_t longest = 0, period = 1;
    for (unsigned i = 0; i < count; i++)
        if (r->ch[i].period > longest) longest = r->ch[i].period;
    if (!longest) return r->now;
    if (r->fade_next != NEVER) return NEVER;
    uint32_t limit = longest < 8192 ? 16384 : longest * 2;
    for (unsigned i = 0; i < count; i++)
    {
        uint32_t a = period, b = r->ch[i].period;
        if (!b) continue;
        while (b)
        {
            uint32_t t = a % b;
            a = b;
            b = t;
        }
        uint32_t factor = r->ch[i].period / a;
        if (period > limit / factor)
        {
            period = longest;
            break;
        }
        period *= factor;
    }
    r->loop = true;
    return r->loop_start + period;
}

// The next event can be many clocks away. Only a moving pitch or LFO
// requires visiting every intermediate timer interrupt.
static bool advance(run_t *r, unsigned count)
{
    uint32_t next = r->end < r->fade_next ? r->end : r->fade_next;
    for (unsigned i = 0; i < count; i++)
    {
        const channel_t *c = r->ch + i;
        if (c->next < next) next = c->next;
        if (c->trigger < next) next = c->trigger;
        if (c->cut < next) next = c->cut;
        if (i < FM && c->on && (c->bend || c->pitch.enabled || c->level.enabled) && next > r->now + 1)
            next = r->now + 1;
    }
    if (next == NEVER || next <= r->now) return false;       // Unsatisfied sync wait
    // Timer B at 4 MHz. One clock is (256-tempo)*1024/4000000 s.
    // 44100*1024/4000000 = 7056/625. Carry the remainder through tempo changes.
    uint32_t n = next - r->now;
    if (n > 511) return false;
    r->fraction += n * (256 - r->tempo) * 7056;
    r->tick += r->fraction / 625;
    r->fraction %= 625;
    r->now = next;
    return r->tick <= MAX_TIME;
}

static bool run(score_t *s, run_t *r, uint8_t *out, uint32_t limit, uint32_t end)
{
    memset(r, 0, sizeof(*r));
    r->out = out;
    r->limit = limit;
    r->fraction = 312;
    r->tempo = 200;
    r->fade_next = NEVER;
    r->end = end;
    for (unsigned i = 0; i < s->channels; i++)
    {
        channel_t *c = r->ch + i;
        c->id = i;
        c->pc = s->part[i].start;
        c->cut = c->trigger = c->entered = NEVER;
        c->gate = c->volume = 8;
        c->pan = 3;
        c->speed = 4;
    }
    for (;;)
    {
        for (unsigned i = 0; i < s->channels; i++)
        {
            channel_t *c = r->ch + i;
            if (c->cut == r->now) release(r, c), c->cut = NEVER;
        }
        if (r->now == r->end) break;
        uint32_t after_release = r->length;
        if (++r->events > MAX_EVENTS || (!(r->events & 127) && !progress(s->source))) return false;
        r->instant = 0;
        bool fading = r->now == r->fade_next;
        if (fading)
        {
            r->fade += 2;
            if (r->fade >= 128)
            {
                r->end = r->now;
                break;
            }
            r->fade_next += r->fade_step;
        }
        for (unsigned i = 0; i < s->channels; i++)
        {
            channel_t *c = r->ch + i;
            if (c->trigger == r->now)
            {
                if (!start(s, r, c)) return false;
            }
            else if (i < FM && c->on)
            {
                if (c->bend || c->pitch.enabled) pitch(r, c);
                if (fading || c->level.enabled) volume(r, c);
            }
        }
        // A later channel can wake an earlier one at the very same clock.
        bool again;
        do
        {
            again = false;
            for (unsigned i = 0; i < s->channels; i++)
                if (r->ch[i].next == r->now && !commands(s, r, r->ch + i)) return false;
            for (unsigned i = 0; i < s->channels; i++)
                if (r->ch[i].next == r->now) again = true;
        } while (again);
        if (r->length - r->first > MAX_BURST) return false;
        if (r->measured == s->channels && r->end == NEVER)
        {
            r->end = end_clock(r, s->channels);
            if (r->end == r->now)
            {
                // A wrap just established the duration. Keep key-offs of
                // the last notes, discard starts of the next iteration.
                flush(r);
                r->length = after_release > r->first ? after_release : r->first;
                break;
            }
        }
        if (r->length > r->limit) r->too_big = true;
        if (r->too_big || !advance(r, s->channels)) return false;
    }
    flush(r);
    byte(r, 0x66);
    if (r->length > r->limit) r->too_big = true;
    return r->music && r->tick && !r->too_big;
}

static void stream_setup(uint8_t *dst, unsigned lane)
{
    const uint8_t setup[] = {0x90, lane, 0x17 | (lane << 7), 0, 1, 0x91, lane, 4, 1, 0};
    memcpy(dst, setup, sizeof(setup));
}

static bool convert(decoder_t *d, score_t *s, run_t *r, uint8_t **file, uint32_t *size, uint32_t cap)
{
    if (cap <= HEADER + PAD) return fail(d, "File too large");
    uint32_t room = cap - HEADER - PAD;
    if (!run(s, r, NULL, room, NEVER))
    {
        if (r->too_big) return fail(d, "File too large");
        if (!r->music && s->needs_bank && !s->pdx.count) return fail(d, "Missing or damaged PDX");
        return fail(d, r->music ? "Invalid MDX sequence" : "No playable MDX notes");
    }
    uint32_t commands = r->length, setup = r->lanes * 10;
    if (setup > room - commands || !size_bank(d, &s->pdx, room - commands - setup))
        return fail(d, "File too large");
    uint32_t body = HEADER + s->pdx.bytes + setup, length = body + commands;
    uint8_t *vgm = malloc(length + PAD);
    if (!vgm) return fail(d, "Out of memory");
    memset(vgm, 0, HEADER);
    memset(vgm + length, 0, PAD);
    memcpy(vgm, "Vgm ", 4);
    store32(vgm + 4, length - 4);
    store32(vgm + 8, 0x171);
    store32(vgm + 0x18, r->tick);
    if (r->loop)
    {
        store32(vgm + 0x1c, body + r->loop_pos - 0x1c);
        store32(vgm + 0x20, r->tick - r->loop_tick);
    }
    store32(vgm + 0x30, 4000000);
    store32(vgm + 0x34, HEADER - 0x34);
    if (r->lanes)
    {
        store32(vgm + 0x90, 8000000 | (r->lanes > 1 ? 0x40000000 : 0));
        vgm[0x94] = 2;
        for (unsigned i = 0; i < r->lanes; i++) stream_setup(vgm + body - setup + i * 10, i);
        if (!copy_bank(d, &s->pdx, vgm + HEADER))
        {
            free(vgm);
            return fail(d, "Cannot read PDX");
        }
    }
    // Re-run into the exact allocation. No growing buffer, event list or
    // sample bank survives conversion alongside the finished VGM.
    if (!run(s, r, vgm + body, commands, r->end) || r->length != commands || r->tick != le32(vgm + 0x18))
    {
        free(vgm);
        return fail(d, "Invalid MDX sequence");
    }
    *file = vgm;
    *size = length;
    return true;
}

bool mdx_load(decoder_t *d, track_info_t *info, uint8_t **file, uint32_t *size, uint32_t cap)
{
    score_t *s = calloc(1, sizeof(*s));
    run_t *r = calloc(1, sizeof(*r));
    uint8_t *original = *file;
    uint32_t title;
    bool ok = false;
    d->error[0] = 0;
    if (s) s->source = d, s->pdx.io.fd = -1;
    if (!s || !r) fail(d, "Out of memory");
    else if (!header(s, original, *size, &title)) fail(d, "Invalid MDX data");
    else if ((!s->needs_bank || read_bank(&s->pdx, d, original + title + 3)) && convert(d, s, r, file, size, cap))
    {
        format_tag(info, "TITLE", TEXT_SJIS, original, title);
        snprintf(info->codec, sizeof(info->codec), "MDX");
        free(original);
        ok = true;
    }
    if (s)
    {
        if (s->pdx.io.fd >= 0) close(s->pdx.io.fd);
        free(s->pdx.io.iobuf);
        free(s->pdx.samples);
    }
    free(s);
    free(r);
    return ok;
}
