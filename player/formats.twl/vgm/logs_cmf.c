// Creative Music Format 1.0/1.1. The score has one MIDI event stream with
// a fixed tick rate. Patches are register pairs, played by our YM3812.
#include <string.h>
#include "logs.h"
#include "tags.h"

bool logs_cmf_header(log_input_t *l, track_info_t *info, uint32_t size)
{
    const uint8_t *h = l->data;
    if (size < 37 || memcmp(h, "CTMF", 4) || h[5] != 1 || h[4] > 1) return false;
    unsigned header = h[4] ? 40 : 37;
    if (size < header) return false;
    l->patches = le16(h + 6);
    l->start = le16(h + 8);
    l->denominator = le16(h + 12);
    l->patch_count = h[4] ? le16(h + 36) : h[36];
    if (l->start < header || l->start >= size || !l->denominator) return false;
    if (l->patch_count && (l->patches < header || l->patches + 16u * l->patch_count > l->start)) return false;
    for (unsigned i = 0; i < 2; i++)
    {
        unsigned at = le16(h + 14 + 2 * i);
        if (at < header || at >= size) continue;
        const uint8_t *end = memchr(h + at, 0, size - at < 1024 ? size - at : 1024);
        if (end) logs_text(info, i ? "ARTIST" : "TITLE", h + at, end - (h + at), TEXT_LEGACY);
    }
    return true;
}

typedef struct {
    log_output_t *out;
    const log_input_t *input;
    log_cmf_t *state;
} synth_t;

static void reg(synth_t *c, unsigned address, unsigned value)
{
    logs_write(c->out, c->input->device, 0, address, value);
}

void logs_cmf_init(log_cursor_t *s, log_output_t *out, const log_device_t *dev)
{
    memset(s->cmf.volume, 127, sizeof(s->cmf.volume));
    s->cmf.rhythm = 0xc0;
    logs_write(out, dev, 0, 1, 0x20);        // Waveform selection
    logs_write(out, dev, 0, 0xbd, 0xc0);     // Deep tremolo and vibrato
}

// Own fallback sounds for programs that refer to the driver's resident bank.
static const uint8_t *patch(const synth_t *c, unsigned channel)
{
    static const uint8_t fallback[][11] = {
        {0x21, 0x21, 0x28, 0x06, 0xf3, 0xe4, 0x66, 0x47, 0, 0, 4},
        {0x22, 0x21, 0x16, 0x08, 0xe9, 0xf4, 0x78, 0x35, 1, 0, 6},
        {0x01, 0x21, 0x21, 0x05, 0xf6, 0xa3, 0x52, 0x64, 0, 2, 2},
        {0x03, 0x01, 0x1c, 0x04, 0xfa, 0xf7, 0x87, 0x76, 2, 0, 8}
    };
    unsigned number = c->state->program[channel];
    if (number < c->input->patch_count) return c->input->data + c->input->patches + 16 * number;
    return fallback[number & 3];
}

// Frequency numbers at block 4 in Q12, B3 through C5. A4 = 440 Hz,
// chip frequency = 3579545 / 72. Interpolate the two transpose controllers.
static unsigned pitch(unsigned note, int shift)
{
    static const int32_t f[] = {
        1333334, 1412618, 1496617, 1585610, 1679895, 1779787, 1885619,
        1997743, 2116536, 2242391, 2375731, 2516999, 2666668, 2825236
    };
    int i = 1 + note % 12;
    int value = f[i] + (shift >= 0 ? (f[i + 1] - f[i]) * shift : (f[i] - f[i - 1]) * shift) / 128;
    int block = (int)(note / 12) - 1;
    if (block < 0) value >>= 1, block = 0;
    if (block > 7) value <<= block - 7, block = 7;
    value = (value + 2048) >> 12;
    return (block << 10) | (value > 1023 ? 1023 : value);
}

static void cell(synth_t *c, unsigned slot, const uint8_t *p, unsigned attenuation)
{
    unsigned level = (p[2] & 63) + attenuation;
    reg(c, 0x20 + slot, p[0]);
    reg(c, 0x40 + slot, (p[2] & 0xc0) | (level < 63 ? level : 63));
    reg(c, 0x60 + slot, p[4]);
    reg(c, 0x80 + slot, p[6]);
    reg(c, 0xe0 + slot, p[8] & 3);
}

static void release(synth_t *c, unsigned i)
{
    log_voice_t *voice = c->state->voice + i;
    if (voice->high) reg(c, 0xb0 + i, voice->high & 31);
    voice->high = 0;
}

static void note(synth_t *c, unsigned channel, unsigned key, unsigned velocity)
{
    static const uint8_t slot[] = {0, 1, 2, 8, 9, 10, 16, 17, 18};
    log_cmf_t *s = c->state;
    const uint8_t *p = patch(c, channel);
    unsigned tone = pitch(key, s->shift[channel]);
    unsigned level = (127 - (velocity * s->volume[channel] + 63) / 127) / 2;
    bool rhythm = s->rhythm & 32;
    unsigned i;
    if (rhythm && channel >= 11)
    {
        static const uint8_t drum[] = {6, 7, 8, 8, 7};
        unsigned which = channel - 11, mask = 16 >> which;
        i = drum[which];
        s->rhythm &= ~mask;
        reg(c, 0xbd, s->rhythm);
        if (!velocity) return;
        // Bass drum uses both cells. The other four sounds use the patch's
        // modulator, including the two routed to a hardware carrier.
        if (!which)
        {
            cell(c, slot[i], p, p[10] & 1 ? level : 0);
            cell(c, slot[i] + 3, p + 1, level);
        }
        else cell(c, slot[i] + (which == 1 || which == 3 ? 3 : 0), p, level);
        reg(c, 0xc0 + i, p[10] & 15);
        reg(c, 0xa0 + i, tone & 255);
        reg(c, 0xb0 + i, tone >> 8);
        s->rhythm |= mask;
        reg(c, 0xbd, s->rhythm);
        return;
    }
    unsigned count = rhythm ? 6 : 9;
    for (i = 0; i < count; i++)
        if (s->voice[i].high && s->voice[i].channel == channel && s->voice[i].key == key) break;
    if (i < count) release(c, i);
    if (!velocity) return;
    if (i == count) for (i = 0; i < count && s->voice[i].high; i++) {}
    if (i == count)
    {
        if (s->steal >= count) s->steal = 0;
        i = s->steal++;
        release(c, i);
    }
    cell(c, slot[i], p, p[10] & 1 ? level : 0);
    cell(c, slot[i] + 3, p + 1, level);
    reg(c, 0xc0 + i, p[10] & 15);
    reg(c, 0xa0 + i, tone & 255);
    reg(c, 0xb0 + i, (tone >> 8) | 32);
    s->voice[i] = (log_voice_t){channel, key, (tone >> 8) | 32};
}

static void control(synth_t *c, unsigned channel, unsigned id, unsigned value)
{
    log_cmf_t *s = c->state;
    switch (id)
    {
    case 7: s->volume[channel] = value; break;
    case 0x63:
        s->rhythm = (s->rhythm & 63) | ((value & 3) << 6);
        reg(c, 0xbd, s->rhythm);
        break;
    case 0x67:
        if (!!(s->rhythm & 32) == !!value) break;
        for (int i = 6; i < 9; i++) release(c, i);
        s->rhythm = (s->rhythm & 0xc0) | (value ? 32 : 0);
        reg(c, 0xbd, s->rhythm);
        break;
    case 0x68: s->shift[channel] = value; break;
    case 0x69: s->shift[channel] = -(int)value; break;
    case 120: case 123:
        for (int i = 0; i < 9; i++) if (s->voice[i].channel == channel) release(c, i);
        if (channel >= 11 && (s->rhythm & 32)) note(c, channel, 0, 0);
        break;
    }
}

static bool vlq(const log_input_t *l, log_cursor_t *s, uint32_t *value)
{
    *value = 0;
    for (int i = 0; i < 4 && s->pos < l->stop; i++)
    {
        uint8_t b = l->data[s->pos++];
        *value = (*value << 7) | (b & 127);
        if (!(b & 128)) return true;
    }
    return false;
}

bool logs_cmf_event(const log_input_t *l, log_cursor_t *s, log_output_t *out, uint32_t *delay)
{
    // The first delay precedes the first event. After it, read the next
    // delay together with the event so a snapshot always lands on a status.
    if (!s->bank)
    {
        s->bank = 1;
        return vlq(l, s, delay) && s->pos < l->stop;
    }
    const uint8_t *p = l->data;
    uint8_t status = p[s->pos];
    if (status & 128) s->pos++;
    else status = s->cmf.status;
    if (status < 128) return false;
    if (status >= 0xf0)
    {
        s->cmf.status = 0;
        if (status != 0xff && status != 0xf0 && status != 0xf7 && status != 0xfc) return false;
        if (status == 0xff && s->pos == l->stop) return false;
        unsigned type = status == 0xff ? p[s->pos++] : 0;
        uint32_t length = 0;
        if (status != 0xfc && (!vlq(l, s, &length) || length > l->stop - s->pos)) return false;
        if (status == 0xfc || type == 0x2f)
        {
            if (length) return false;
            s->pos = l->stop;
            return true;
        }
        s->pos += length;
    }
    else
    {
        s->cmf.status = status;
        unsigned channel = status & 15, event = status >> 4, bytes = event == 12 || event == 13 ? 1 : 2;
        if (bytes > l->stop - s->pos) return false;
        unsigned a = p[s->pos++], b = bytes == 2 ? p[s->pos++] : 0;
        if ((a | b) & 128) return false;
        if (out->scan)
        {
            if (event == 9 && b) logs_write(out, l->device, 0, 0, 0);
        }
        else
        {
            synth_t c = {out, l, &s->cmf};
            if (event == 8 || event == 9) note(&c, channel, a, event == 8 ? 0 : b);
            if (event == 11) control(&c, channel, a, b);
            if (event == 12) s->cmf.program[channel] = a;
        }
    }
    return vlq(l, s, delay) && s->pos < l->stop;
}
