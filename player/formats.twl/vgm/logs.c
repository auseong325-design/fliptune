// Register logs from Japanese PCs, DOS and the AY family. Validate the
// entire command stream before starting any chip. See LOGS.md.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "logs.h"
#include "step.h"
#include "synth.h"
#include "tags.h"

static const char *const names[] = {NULL, "S98", "DRO", "IMF", "WLF", "PSG", "YM", "VTX", "CMF"};

log_kind_t logs_kind(const char *path)
{
    const char *dot = strrchr(path, '.');
    if (dot)
        for (unsigned i = 1; i < sizeof(names) / sizeof(names[0]); i++)
            if (!strcasecmp(dot + 1, names[i])) return (log_kind_t)i;
    return LOG_NONE;
}

static bool bom(const uint8_t *p, uint32_t n)
{
    return n >= 3 && !memcmp(p, "\xef\xbb\xbf", 3);
}

void logs_text(track_info_t *info, const char *key, const uint8_t *data, uint32_t n, int encoding)
{
    if (bom(data, n)) data += 3, n -= 3, encoding = TEXT_UTF8;
    if (key && n) format_tag(info, key, encoding, data, n);
}

// Read a sequence of zero-terminated strings without crossing into the
// following register dump. Keys without a destination just move the cursor.
static bool strings(track_info_t *info, const uint8_t *data, uint32_t end, uint32_t *pos,
                    int count, uint32_t limit, int encoding)
{
    static const char *const key[] = {"TITLE", "ARTIST", NULL, NULL, NULL};
    for (int i = 0; i < count; i++)
    {
        const uint8_t *p = data + *pos;
        uint32_t left = end - *pos;
        const uint8_t *zero = memchr(p, 0, left < limit ? left : limit);
        if (!zero) return false;
        logs_text(info, key[i], p, zero - p, encoding);
        *pos += zero - p + 1;
    }
    return true;
}

const log_device_t *logs_device(const log_input_t *l, unsigned chip, unsigned second)
{
    for (unsigned i = 0; i < l->count; i++)
        if (l->device[i].chip == chip && l->device[i].second == second) return l->device + i;
    return NULL;
}

static bool add_device(log_input_t *l, unsigned chip, uint32_t clock, unsigned pan, bool ym)
{
    unsigned second = 0;
    if (chip != LOG_UNUSED)
    {
        if (clock < 500000 || clock > 20000000) return false;
        for (unsigned i = 0; i < l->count; i++) second += l->device[i].chip == chip;
        if (second > 1) return false;
    }
    if (l->count == LOG_DEVICES) return false;
    l->device[l->count++] = (log_device_t){clock, chip, second, pan, ym};
    return true;
}

// --- S98 ------------------------------------------------------------------

// S98 permits full-width tag names. Fold only the key, leaving the value
// untouched for the shared UTF-8 / Shift-JIS decoder.
static const uint8_t *s98_key(const uint8_t *p, const uint8_t *end, char key[9])
{
    unsigned n = 0;
    while (p < end)
    {
        unsigned c = *p++;
        if (c == 0xef && end - p >= 2 && (p[0] == 0xbc || p[0] == 0xbd) && (p[1] & 0xc0) == 0x80)
        {
            c = (p[0] == 0xbc ? 32 : 96) + (p[1] & 63);
            p += 2;
        }
        else if (c == 0x82 && p < end && *p >= 0x60 && *p <= 0x79) c = 'A' + *p++ - 0x60;
        else if (c == 0x82 && p < end && *p >= 0x81 && *p <= 0x9a) c = 'a' + *p++ - 0x81;
        else if (c == 0x81 && p < end && *p == 0x81) c = '=', p++;
        if (c == '=')
        {
            key[n] = 0;
            while (p < end && (*p == ' ' || *p == '\t')) p++;
            return p;
        }
        if (c == ' ' || c == '\t') continue;
        if (c >= 'a' && c <= 'z') c -= 'a' - 'A';
        if (n == 8 || c < 'A' || c > 'Z') break;
        key[n++] = c;
    }
    return NULL;
}

static void s98_tags(track_info_t *info, const uint8_t *p, uint32_t n, int version)
{
    if (n > 65536) n = 65536;
    int encoding = TEXT_SJIS;          // Also detects unmarked UTF-8
    if (bom(p, n)) p += 3, n -= 3, encoding = TEXT_UTF8;
    if (n < 5 || memcmp(p, "[S98]", 5))
    {
        if (version < 3) logs_text(info, "TITLE", p, n, encoding);
        return;
    }
    p += 5, n -= 5;
    if (bom(p, n)) p += 3, n -= 3, encoding = TEXT_UTF8;
    const uint8_t *end = p + n;
    while (p < end && *p)
    {
        const uint8_t *line = p;
        while (p < end && *p && *p != '\n') p++;
        const uint8_t *stop = p;
        if (p < end && *p) p++;
        if (bom(line, stop - line)) line += 3, encoding = TEXT_UTF8;
        while (stop > line && (stop[-1] == '\r' || stop[-1] == ' ' || stop[-1] == '\t')) stop--;
        char key[9];
        const uint8_t *value = s98_key(line, stop, key);
        if (!value) continue;
        static const char *const keys[] = {"TITLE", "ARTIST", "ALBUM", "GENRE", "GAME", "COMPOSER"};
        for (unsigned k = 0; k < sizeof(keys) / sizeof(keys[0]); k++)
            if (!strcmp(keys[k], key))
            {
                logs_text(info, k == 4 ? "ALBUM" : k == 5 ? "ARTIST" : keys[k], value, stop - value, encoding);
                break;
            }
    }
}

static bool s98_header(log_input_t *l, track_info_t *info, uint32_t n)
{
    static const uint8_t chips[] = {
        LOG_UNUSED, AY8910, YM2203, YM2612, YM2608, YM2151, YM2413, YM3526, YM3812, YMF262,
        LOG_UNUSED, LOG_UNUSED, LOG_UNUSED, LOG_UNUSED, LOG_UNUSED, AY8910, SN76489
    };
    const uint8_t *h = l->data;
    if (n < 28 || memcmp(h, "S98", 3) || h[3] < '1' || h[3] > '3' || le32(h + 12)) return false;
    unsigned version = h[3] - '0';
    l->numerator = le32(h + 4);
    l->denominator = version >= 2 ? le32(h + 8) : 0;
    if (!l->numerator) l->numerator = 10;
    if (!l->denominator) l->denominator = 1000;
    uint32_t tag = le32(h + 16);
    l->start = le32(h + 20);
    l->loop = le32(h + 24);
    uint32_t min = version == 1 ? 28 : 32;
    if (l->start < min || l->start >= n) return false;
    uint32_t table_end = tag && tag < l->start ? tag : l->start;
    if (table_end < min) return false;
    unsigned count = 0;
    if (version == 3) count = le32(h + 28);
    else if (version == 2)
    {
        // V2 has a terminating device of type zero instead of a count.
        while (count < LOG_DEVICES && 32 + (count + 1) * 16 <= table_end && le32(h + 32 + count * 16)) count++;
    }
    if (count > LOG_DEVICES || (count && 32 + count * 16 > table_end)) return false;
    if (!count && !add_device(l, YM2608, 7987200, 0, false)) return false;
    for (unsigned i = 0; i < count; i++)
    {
        const uint8_t *p = h + 32 + 16 * i;
        uint32_t type = le32(p), clock = le32(p + 4);
        if (type >= sizeof(chips) || (type && chips[type] == LOG_UNUSED)) return false;
        // S98 specifies the external clock with the YM2149 divider active.
        if (type == 1) clock /= 2;
        if (!add_device(l, chips[type], clock, p[8], type == 1)) return false;
    }
    if (tag)
    {
        if (tag >= n || tag == l->start) return false;
        if (tag > l->start) l->stop = tag;
        s98_tags(info, h + tag, (tag < l->start ? l->start : n) - tag, version);
    }
    return !l->loop || (l->loop >= l->start && l->loop < l->stop);
}

static bool s98_command(const log_input_t *l, log_cursor_t *s, log_output_t *out, uint32_t *delay)
{
    const uint8_t *p = l->data;
    unsigned op = p[s->pos++];
    if (op == 0xfd) { s->pos = l->stop; s->bank = 1; return true; }
    if (op == 0xff) { *delay = 1; return true; }
    if (op == 0xfe)
    {
        uint32_t ticks = 0;
        for (unsigned shift = 0; shift <= 28 && s->pos < l->stop; shift += 7)
        {
            unsigned b = p[s->pos++];
            if (shift == 28 && b > 15) return false;
            ticks |= (uint32_t)(b & 127) << shift;
            if (!(b & 128))
            {
                if (ticks > UINT32_MAX - 2) return false;
                *delay = ticks + 2;
                return true;
            }
        }
        return false;
    }
    if (op / 2 >= l->count || l->stop - s->pos < 2) return false;
    const log_device_t *dev = l->device + op / 2;
    unsigned reg = p[s->pos++], value = p[s->pos++];
    if (dev->chip == LOG_UNUSED) return true;
    if ((op & 1) && dev->chip != YM2608 && dev->chip != YM2612 && dev->chip != YMF262) return false;
    if (dev->chip == SN76489 && reg)
    {
        if (reg != 1) return false;
        if (dev->pan & 1) value &= 0x0f;
        if (dev->pan & 2) value &= 0xf0;
    }
    logs_write(out, dev, op & 1, reg, value);
    return true;
}

// --- DOSBox and id Software ----------------------------------------------

static bool dro_header(log_input_t *l, uint32_t n)
{
    const uint8_t *h = l->data;
    if (n < 21 || memcmp(h, "DBRAWOPL", 8) || h[20] > 2) return false;
    uint32_t version = le32(h + 8);
    if (version == 1 || version == 0x10000)
    {
        l->dro_version = 1;
        l->hardware = h[20] ? 3 - h[20] : 0;     // Normalize to the v2 numbering
        uint32_t length = le32(h + 16);
        l->start = n >= 24 && length <= n - 24 && !h[21] && !h[22] && !h[23] ? 24 : 21;
        if (!length || length > n - l->start) return false;
        l->stop = l->start + length;
    }
    else if (version == 2)
    {
        if (n < 26 || h[21] || h[22] || h[23] == h[24] || h[25] > 128) return false;
        l->dro_version = 2;
        l->hardware = h[20];
        l->start = 26u + h[25];
        uint32_t pairs = le32(h + 12);
        if (!pairs || l->start > n || pairs > (n - l->start) / 2) return false;
        l->stop = l->start + 2 * pairs;
    }
    else return false;
    l->denominator = 1000;
    if (l->hardware == 2) return add_device(l, YMF262, 14318180, 0, false);
    if (l->hardware == 1)
        return add_device(l, YM3812, 3579545, 2, false) && add_device(l, YM3812, 3579545, 1, false);
    return add_device(l, YM3812, 3579545, 0, false);
}

static bool dro_command(const log_input_t *l, log_cursor_t *s, log_output_t *out, uint32_t *delay)
{
    const uint8_t *h = l->data;
    unsigned op = h[s->pos++], bank = s->bank, reg, value;
    if (l->dro_version == 2)
    {
        if (s->pos == l->stop) return false;
        value = h[s->pos++];
        if (op == h[23] || op == h[24])
        {
            *delay = (value + 1) << (op == h[24] ? 8 : 0);
            return true;
        }
        bank = op >> 7;
        if ((op & 127) >= h[25]) return false;
        reg = h[26 + (op & 127)];
    }
    else
    {
        if (op == 2 || op == 3) { s->bank = op & 1; return true; }
        if (s->pos == l->stop) return false;
        if (!op) { *delay = h[s->pos++] + 1; return true; }
        if ((op == 1 || op == 4) && l->stop - s->pos < 2) return false;
        if (op == 1) { *delay = le16(h + s->pos) + 1; s->pos += 2; return true; }
        reg = op == 4 ? h[s->pos++] : op;
        value = h[s->pos++];
    }
    // DOSBox may save the other bank's power-on state even on single OPL2.
    if (!bank || l->hardware)
        logs_write(out, l->device + (bank && l->hardware == 1), bank && l->hardware == 2, reg, value);
    return true;
}

static bool imf_data(const uint8_t *p, uint32_t n)
{
    if (!n || n % 4) return false;
    unsigned bad = 0;
    bool key = false;
    for (uint32_t i = 0; i < n; i += 4)
    {
        if (!(i & 0x3fff) && !decoder_continue()) return false;
        unsigned reg = p[i], data = p[i + 1];
        if ((reg >= 0xb0 && reg < 0xb9 && (data & 32)) || (reg == 0xbd && (data & 32) && (data & 31))) key = true;
        if (reg > 8 && !(reg >= 0x20 && reg < 0xa0) && !(reg >= 0xa0 && reg < 0xa9) &&
            !(reg >= 0xb0 && reg < 0xb9) && reg != 0xbd && !(reg >= 0xc0 && reg < 0xc9) &&
            !(reg >= 0xe0 && reg < 0xf6)) bad++;
    }
    return key && bad <= n / 32;
}

static bool imf_header(log_input_t *l, track_info_t *info, uint32_t n)
{
    const uint8_t *p = l->data;
    if (n < 4 || (n >= 64 && !memcmp(p + 60, "IM10", 4))) return false;
    uint32_t bytes = le16(p);
    if (bytes && bytes <= n - 2 && imf_data(p + 2, bytes))
    {
        l->start = 2;
        l->stop = 2 + bytes;
        if (l->stop < n && p[l->stop] == 0x1a)
        {
            uint32_t tag = l->stop + 1;
            strings(info, p, n, &tag, 2, 256, TEXT_LEGACY);
        }
        else if (n - l->stop == 88) logs_text(info, "TITLE", p + l->stop + 2, 16, TEXT_LEGACY);
    }
    else if (!imf_data(p, n)) return false;
    l->denominator = l->kind == LOG_WLF ? 700 : 560;
    return add_device(l, YM3812, 3579545, 0, false);
}

// --- AY / YM2149 dumps ---------------------------------------------------

static bool psg_header(log_input_t *l, uint32_t n)
{
    const uint8_t *h = l->data;
    if (n < 5 || memcmp(h, "PSG\x1a", 4)) return false;
    // Some early writers start the interrupt markers at byte four.
    l->start = h[4] >= 0xfe ? 4 : 16;
    if (l->start >= n) return false;
    l->denominator = l->start == 16 && h[4] >= 10 && h[5] ? h[5] : 50;
    return add_device(l, AY8910, 1773400, 0, false);
}

static bool psg_command(const log_input_t *l, log_cursor_t *s, log_output_t *out, uint32_t *delay)
{
    const uint8_t *p = l->data;
    unsigned op = p[s->pos++];
    if (op == 0xfd) { s->pos = l->stop; return true; }
    if (op == 0xff || op == 0xfe)
    {
        // FF starts a frame. Defer that frame's wait until the next marker
        // so all its writes share the same instant. FE skips 4*n empty frames.
        *delay = s->bank;
        s->bank = op == 0xff;
        if (op == 0xfe)
        {
            if (s->pos == l->stop) return false;
            *delay += 4 * p[s->pos++];
        }
        return true;
    }
    if (s->pos == l->stop) return false;
    unsigned data = p[s->pos++];
    if (op < 14) logs_write(out, l->device, 0, op, data);
    return true;                        // MSX I/O and other devices
}

static bool frame_dump(log_input_t *l, const uint8_t *data, uint32_t frames, uint32_t loop,
                       uint32_t clock, uint32_t rate, bool ym, unsigned pan)
{
    if (!frames || !rate || rate > 1000) return false;
    if (loop == UINT32_MAX) loop = 0;
    if (loop >= frames) return false;
    l->data = data;
    l->start = 1;
    l->stop = frames + 1;
    l->loop = loop ? loop + 1 : 0;
    l->denominator = rate;
    return add_device(l, AY8910, clock, pan, ym);
}

static bool ym_header(log_input_t *l, track_info_t *info, uint32_t n)
{
    const uint8_t *h = l->data;
    if (n < 4) return false;
    bool looped = !memcmp(h, "YM3b", 4);
    if (looped || !memcmp(h, "YM3!", 4) || !memcmp(h, "YM2!", 4))
    {
        uint32_t skip = looped ? 8 : 4;
        if (n < skip || (n - skip) % 14) return false;
        uint32_t frames = (n - skip) / 14;
        uint32_t loop = looped ? be32(h + n - 4) : 0;
        if (looped && loop >= frames) loop = le32(h + n - 4);
        return frame_dump(l, h + 4, frames, loop, 2000000, 50, true, 0);
    }
    if (n < 34 || (memcmp(h, "YM5!", 4) && memcmp(h, "YM6!", 4)) || memcmp(h + 4, "LeOnArD!", 8))
        return false;
    uint32_t frames = be32(h + 12), pos = 34 + be16(h + 32);
    if (pos > n || frames > (n - pos) / 16) return false;
    uint32_t before = n - frames * 16;
    for (uint32_t i = 0, count = be16(h + 20); i < count; i++)
    {
        if (!(i & 1023) && !decoder_continue()) return false;
        if (before - pos < 4) return false;
        uint32_t bytes = be32(h + pos);
        pos += 4;
        if (bytes > before - pos) return false;
        pos += bytes;                    // No Atari timer-driven sample effects
    }
    if (!strings(info, h, before, &pos, 3, 65536, TEXT_SJIS)) return false;
    if (before != pos && (before - pos != 4 || memcmp(h + n - 4, "End!", 4))) return false;
    l->stride = be32(h + 16) & 1 ? 0 : 16;
    return frame_dump(l, h + pos, frames, be32(h + 28), be32(h + 22), be16(h + 26), true, 0);
}

static bool vtx_header(log_input_t *l, track_info_t *info, decoder_t *d, uint8_t **file, uint32_t *size, uint32_t limit)
{
    const uint8_t *h = *file;
    if (*size < 21 || (memcmp(h, "ay", 2) && memcmp(h, "ym", 2))) return false;
    unsigned stereo = h[2] & 7;
    uint32_t pos = 16, full = le32(h + 12);
    if (stereo > 6 || !full || full % 14 || full > limit) return false;
    if (!strings(info, h, *size, &pos, 5, 255, TEXT_SJIS)) return false;
    // Stereo order: L, centre, R. Each pair of set bits mutes an output.
    static const uint8_t pan[] = {0, 2 | 1 << 4, 2 | 1 << 2, 2 << 2 | 1 << 4,
                                  2 << 2 | 1, 2 << 4 | 1 << 2, 2 << 4 | 1};
    if (!frame_dump(l, NULL, full / 14, le16(h + 3), le32(h + 5), h[9], h[0] == 'y', pan[stereo])) return false;
    if (!logs_unpack(d, file, size, limit, pos, full)) return false;
    l->data = *file;
    return true;
}

static void ay_frame(const log_input_t *l, log_cursor_t *s, log_output_t *out)
{
    uint32_t frame = s->pos++ - 1;
    const uint8_t *p = l->data + (l->stride ? frame * l->stride : frame);
    uint32_t step = l->stride ? 1 : l->stop - 1;
    for (unsigned i = 0; i < 14; i++)
    {
        uint8_t value = p[i * step];
        if (i == 13 && value == 255) continue;        // Keep the envelope running
        logs_write(out, l->device, 0, i, value);
    }
}

// --- Shared timing and playback -----------------------------------------

static bool next(const log_input_t *l, log_cursor_t *s, log_output_t *out, uint32_t *delay)
{
    *delay = 0;
    switch (l->kind)
    {
    case LOG_S98: return s98_command(l, s, out, delay);
    case LOG_DRO: return dro_command(l, s, out, delay);
    case LOG_WLF: case LOG_IMF:
    {
        const uint8_t *p = l->data + s->pos;
        logs_write(out, l->device, 0, p[0], p[1]);
        *delay = le16(p + 2);
        s->pos += 4;
        return true;
    }
    case LOG_PSG: return psg_command(l, s, out, delay);
    case LOG_YM: case LOG_VTX: ay_frame(l, s, out); *delay = 1; return true;
    case LOG_CMF: return logs_cmf_event(l, s, out, delay);
    default: return false;
    }
}

static bool scan(log_input_t *l, void *owner, uint64_t *frames)
{
    log_cursor_t s = {.pos = l->start};
    log_output_t out = {.owner = owner, .scan = true};
    uint64_t ticks = 0, mark = UINT64_MAX;
    if (l->kind == LOG_YM || l->kind == LOG_VTX)
    {
        // All addresses in a frame dump follow from the validated dimensions.
        ticks = l->stop - 1;
        if (l->loop) mark = l->loop - 1;
        logs_write(&out, l->device, 0, 0, 0);
    }
    else
    {
        uint32_t commands = 0, burst = 0, upload = 0;
        uint32_t window_ticks = l->denominator / 200u / l->numerator + 1;
        uint64_t window = 0;
        while (s.pos < l->stop)
        {
            if (!(commands++ & 1023) && !decoder_continue()) return false;
            if (l->loop && s.pos == l->loop) mark = ticks;
            uint32_t delay;
            out.ram_byte = false;
            if (!next(l, &s, &out, &delay)) return false;
            // Bound the amount of work that a single render call can inherit.
            // At t=0 an OPNA may receive its entire 256 KiB ADPCM RAM image.
            if (out.ram_byte && !ticks && mark == UINT64_MAX)
            {
                if (++upload > 2 * 0x40000) return false;
                if (upload > 512) l->preload = true;
            }
            else if (++burst > (l->kind == LOG_CMF ? 512u : 8192u)) return false;
            ticks += delay;
            if (delay && ticks - window >= window_ticks)
                window = ticks, burst = 0;
        }
        if (l->kind == LOG_S98 && !s.bank) return false;
        if (l->kind == LOG_PSG) ticks += s.bank;
    }
    if (!ticks || !out.wrote) return false;
    uint64_t max = 43200ull * l->denominator / l->numerator;
    if (ticks > max) return false;
    if (l->loop)
    {
        if (mark >= ticks || (ticks - mark) * l->numerator * 1000 < l->denominator) return false;
        ticks += (ticks - mark) * (SYNTH_LOOPS - 1);
        if (ticks > max) return false;
    }
    // The duration limit keeps the frame count below 2^31 at either rate.
    // Even the largest possible 32-bit denominator fits the exact product.
    *frames = (ticks * l->numerator * SYNTH_RATE + l->denominator - 1) / l->denominator;
    uint64_t rate = (uint64_t)l->numerator * SYNTH_RATE;
    uint64_t fraction = (rate % l->denominator) << STEP_TIME;
    l->step = ((rate / l->denominator) << STEP_TIME) + fraction / l->denominator;
    l->substep = ((fraction % l->denominator) << 32) / l->denominator;
    return l->step != 0;
}

bool logs_open(log_input_t *l, log_kind_t kind, decoder_t *d, track_info_t *info, uint8_t **file, uint32_t *size,
               uint32_t limit, void *owner, uint64_t *frames)
{
    if (kind == LOG_YM && *size >= 7 && !memcmp(*file + 2, "-lh", 3) &&
        !logs_unpack(d, file, size, limit, 0, 0)) return false;
    l->data = *file;
    l->kind = kind;
    l->stop = *size;
    l->numerator = 1;
    bool ok;
    switch (kind)
    {
    case LOG_S98: ok = s98_header(l, info, *size); break;
    case LOG_DRO: ok = dro_header(l, *size); break;
    case LOG_IMF: case LOG_WLF: ok = imf_header(l, info, *size); break;
    case LOG_PSG: ok = psg_header(l, *size); break;
    case LOG_YM: ok = ym_header(l, info, *size); break;
    case LOG_VTX: ok = vtx_header(l, info, d, file, size, limit); break;
    case LOG_CMF: ok = logs_cmf_header(l, info, *size) && add_device(l, YM3812, 3579545, 0, false); break;
    default: return false;
    }
    if (!ok || !l->denominator || !scan(l, owner, frames))
    {
        if (!d->error[0]) snprintf(d->error, sizeof(d->error), "Invalid or unsupported %s data", names[kind]);
        return false;
    }
    snprintf(info->codec, sizeof(info->codec), "%s", names[kind]);
    return true;
}

void logs_start(const log_input_t *l, log_cursor_t *s, void *owner)
{
    log_output_t out = {.owner = owner};
    s->pos = l->start;
    if (l->kind == LOG_CMF) logs_cmf_init(s, &out, l->device);
    for (unsigned i = 0; i < l->count; i++)
    {
        const log_device_t *dev = l->device + i;
        if (!dev->pan) continue;
        if (dev->chip == AY8910 || dev->chip == YM2203)
            logs_write(&out, dev, 1, 0, ~dev->pan & 63);
        if (dev->chip == SN76489)
            logs_write(&out, dev, 0, 1, (dev->pan & 1 ? 0 : 0xf0) | (dev->pan & 2 ? 0 : 15));
    }
}

bool logs_run(const log_input_t *l, log_cursor_t *s, void *owner, uint64_t base, uint64_t end, bool sound)
{
    log_output_t out = {.owner = owner, .sound = sound};
    unsigned pending = 0;
    while (s->time < end)
    {
        if (s->pos >= l->stop)
        {
            if (!l->loop) { s->time = UINT64_MAX; return true; }
            s->pos = l->loop;
        }
        if (!s->time && l->preload && !(pending++ & 1023) && !decoder_continue()) return false;
        out.at = s->time > base ? s->time - base : 0;
        uint32_t delay;
        if (!next(l, s, &out, &delay)) return false;
        if (delay)
        {
            uint64_t sub = s->fraction + (uint64_t)delay * l->substep;
            s->fraction = sub;
            s->time += l->step * delay + (sub >> 32);
        }
    }
    return true;
}
