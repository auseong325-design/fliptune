// Additional stream headers, private to stream.c. All offsets are relative
// to the enclosing file range until checked. See README.md for layout sources.

static bool inside(uint32_t size, uint32_t at, uint32_t bytes)
{
    return at <= size && bytes <= size - at;
}

static bool console_format(stream_t *s, code_t code, uint32_t channels, uint32_t rate)
{
    if (!channels || channels > 8 || rate < 4000 || rate > 96000) return false;
    s->code = code;
    s->rate = rate;
    s->in = channels;
    s->out = channels > 1 ? 2 : 1;
    s->ch[1].slot = 1;
    return true;
}

// Round the last partial ADPCM frame up. Returning zero means no usable data.
static uint32_t channel_bytes(const stream_t *s)
{
    uint32_t n = s->total;
    if (!n || n > 0x40000000) return 0;
    if (s->code == DSP) return (n + 13) / 14 * 8;
    if (s->code == PSX) return (n + 27) / 28 * 16;
    return s->code == PCM16 ? n * 2 : n;
}

// Equal channel sizes, including any padding. For the last pair, use the
// actual space per channel, never the nominal stride into the next chunk.
static bool console_data(stream_t *s, uint32_t base, uint32_t at, uint32_t bytes, uint32_t block)
{
    uint32_t frame = s->code == DSP ? 8 : s->code == PSX ? 16 : 2;
    uint32_t need = channel_bytes(s), part = bytes / s->in;
    if (!need || part < need || bytes % s->in || part % frame || block % frame || block > 0x1000000 ||
        !inside(s->limit - base, at, bytes)) return false;
    s->start = base + at;
    s->limit = s->start + bytes;
    if (block && !(s->code == PCM16 && s->in == 1))
    {
        s->block = block;
        s->last = (need - 1) / block;
        s->last_pad = least(block, part - s->last * block);
    }
    else
    {
        for (int c = 0; c < s->out; c++) s->ch[c].start = s->start + c * part;
    }
    return true;
}

static bool read_coefs(decoder_t *d, stream_t *s, uint32_t at, uint32_t stride)
{
    uint8_t raw[32];
    for (int c = 0; c < s->out; c++)
    {
        if (!grab(d, at + c * stride, raw, sizeof(raw))) return false;
        for (int k = 0; k < 16; k++) s->ch[c].coef[k] = (int16_t)u16(s, raw + 2 * k);
    }
    return true;
}

// Namco IDSP wraps a DSP header for each channel. Loop bounds in the
// container count samples, whereas those in the DSP records count nibbles.
static bool open_idsp(decoder_t *d, stream_t *s, uint32_t base, const uint8_t *h)
{
    if (be32(h + 4) || !console_format(s, DSP, be32(h + 8), be32(h + 12))) return false;
    s->big = true;
    s->total = be32(h + 0x10);
    s->loop_start = be32(h + 0x14);
    s->loop_end = be32(h + 0x18);
    uint32_t block = be32(h + 0x1c), head = be32(h + 0x20), stride = be32(h + 0x24);
    uint32_t audio = be32(h + 0x28), part = be32(h + 0x2c);
    if (head < 0x30 || stride < 0x60 || head > audio || stride > (audio - head) / s->in ||
        part > (s->limit - base) / s->in || !console_data(s, base, audio, part * s->in, block)) return false;
    for (int c = 0; c < s->out; c++)
    {
        uint8_t p[0x1c];
        uint32_t at = base + head + c * stride;
        if (!grab(d, at, p, sizeof(p)) || be32(p) < s->total || be32(p + 8) != s->rate ||
            be16(p + 12) > 1 || be16(p + 14) || nibble_samples(be32(p + 4)) < s->total ||
            !dsp_info(d, s, &s->ch[c], at + sizeof(p), true)) return false;
        s->loops |= be16(p + 12) != 0;
    }
    // Some writers trim the data without updating the internal loop state.
    // Capture the exact state at the outer header's loop point on first use.
    s->context = false;
    return true;
}

// Capcom MADP. The data size excludes the cue table and coefficient records.
// In v5 the field immediately preceding the cue table locates the audio.
static bool open_mca(decoder_t *d, stream_t *s, uint32_t base, const uint8_t *h)
{
    uint32_t version = le16(h + 4), size = s->limit - base, bytes = le32(h + 0x20);
    if (version < 3 || version > 5 || bytes > size || !console_format(s, DSP, le16(h + 8), le32(h + 16))) return false;
    s->big = false;
    uint32_t head = version == 3 ? size - bytes : le32(h + 0x1c);
    uint32_t cues = version == 3 ? 0 : le16(h + 0x28), records = 0x30 * s->in;
    if (head > size || head < 0x2c + records + (version == 5 ? 4 : 0)) return false;
    uint32_t table = head - records, audio = version == 5 ? word(d, s, base + table - 4) : size - bytes;
    uint32_t block = le16(h + 10);
    if (audio > size || audio % 4 || !inside(audio, head, 0x14 * cues) || (!block && s->in > 1)) return false;
    s->total = le32(h + 12);
    s->loop_start = le32(h + 0x14);
    s->loop_end = least(s->total, le32(h + 0x18));
    s->loops = s->loop_end > s->loop_start && le32(h + 0x18) != UINT32_MAX;
    return console_data(s, base, audio, bytes, block) && read_coefs(d, s, base + table + 0x14 * cues, 0x30);
}

static bool open_ktss(decoder_t *d, stream_t *s, uint32_t base, const uint8_t *h)
{
    uint32_t size = s->limit - base, version = h[0x22], tracks = h[0x28], channels = h[0x29];
    if (size < 0x40 || h[0x20] != 2 || h[0x21] || (version != 1 && version != 3))
        return fail(d, "Unsupported KTSS coding");
    if (!console_format(s, DSP, tracks * channels, le32(h + 0x2c))) return false;
    if (channels == 1) s->out = 1;
    s->big = false;
    uint32_t audio = le32(h + 0x24);
    if (audio > size - 0x20) return false;
    audio += 0x20;
    uint32_t coef = version == 1 ? 0x40 : 0x5c, stride = version == 1 ? 0x2e : 0x60;
    if (!inside(audio, coef, (s->in - 1) * stride + 32)) return false;
    s->total = le32(h + 0x30);
    s->loop_start = le32(h + 0x34);
    uint32_t length = le32(h + 0x38);
    s->loops = length && inside(s->total, s->loop_start, length);
    if (s->loops) s->loop_end = s->loop_start + length;
    uint32_t need = channel_bytes(s);
    return need <= (size - audio) / s->in && console_data(s, base, audio, need * s->in, 8) &&
           read_coefs(d, s, base + coef, stride);
}

// Wii BNS and standalone RWSD 1.02 have a relative channel table like
// RWAV. In RWSD the wave bank follows the metadata (and optional LABL).
// Accept just one embedded wave, never a set of references to another file.
static bool open_wave_pair(decoder_t *d, stream_t *s, uint32_t base, const uint8_t *h, bool bns)
{
    uint32_t size = s->limit - base, meta = be32(h + 8), head = be16(h + 12);
    if (be32(h + 4) != (bns ? 0xfeff0100u : 0xfeff0102u) || head < 32 || head > meta ||
        meta > size || be16(h + 14) != 2) return false;
    uint32_t info = 0, info_size = 0, data = 0, data_size = 0;
    uint8_t p[28];
    for (int k = 0; k < 2; k++)
    {
        uint32_t at = be32(h + 16 + 8*k), n = be32(h + 20 + 8*k);
        if (at < head || n < 8 || !inside(meta, at, n) || !grab(d, base + at, p, 8) || be32(p + 4) != n)
            return false;
        if (!memcmp(p, bns ? "INFO" : "WAVE", 4)) info = at, info_size = n;
        else if (!memcmp(p, "DATA", 4)) data = at, data_size = n;
        else return false;
    }
    if (!info || !data || (info < data ? info + info_size > data : data + data_size > info)) return false;
    if (bns)
    {
        info += 8, info_size -= 8;
        data += 8, data_size -= 8;
    }
    else
    {
        if (info_size < 16 || !grab(d, base + info + 8, p, 8) || be32(p) != 1) return false;
        uint32_t wave = be32(p + 4);
        if (wave < 16 || wave > info_size) return false;
        info += wave, info_size -= wave;
        data = meta;
        if (!inside(size, data, 8) || !grab(d, base + data, p, 8)) return false;
        if (!memcmp(p, "LABL", 4))
        {
            uint32_t n = be32(p + 4);
            if (n < 8 || !inside(size, data, n)) return false;
            data += n;
        }
        data_size = size - data;
    }
    s->big = true;
    uint32_t fixed = bns ? 24 : 28;
    if (info_size < fixed || !grab(d, base + info, p, fixed) || p[1] > 1 || p[2] > 2 ||
        (bns ? p[0] || p[3] || be16(p + 6) : p[0] > 2 || p[6])) return false;
    if (!console_format(s, bns || p[0] == 2 ? DSP : p[0] == 1 ? PCM16 : PCM8, p[2], (p[3] << 16) | be16(p + 4)))
        return false;
    s->loops = p[1];
    s->loop_start = be32(p + 8);
    s->total = be32(p + 12);
    if (!bns && s->code == DSP)
    {
        s->loop_start = nibble_samples(s->loop_start);
        s->total = nibble_samples(s->total);
    }
    s->loop_end = s->total;
    uint32_t list = be32(p + 16), start = bns ? 0 : be32(p + 20), need = channel_bytes(s);
    if (!need || list < fixed || !inside(info_size, list, 4 * s->in) || start > data_size) return false;
    s->limit = base + data + data_size;
    for (int c = 0; c < s->out; c++)
    {
        uint32_t entry = word(d, s, base + info + list + 4*c);
        if (entry < list + 4 * s->in || !inside(info_size, entry, bns ? 12 : 28) ||
            !grab(d, base + info + entry, p, 8)) return false;
        uint32_t offset = be32(p), dsp = be32(p + 4);
        if (!inside(data_size - start, offset, need)) return false;
        s->ch[c].start = base + data + start + offset;
        if (s->code == DSP && (dsp < entry + (bns ? 12 : 28) || !inside(info_size, dsp, 48) ||
            !dsp_info(d, s, &s->ch[c], base + info + dsp, true))) return false;
    }
    if (s->out == 2 && s->ch[0].start + need > s->ch[1].start && s->ch[1].start + need > s->ch[0].start)
        return false;
    return true;
}

// HALPST includes a DSP state per block. The last nibble numbers in both
// headers are inclusive. The physical channel spans may include alignment.
typedef struct {
    uint32_t end, next, span;
    stream_hist_t hist[2];
} hps_block_t;

static bool hps_block(decoder_t *d, const stream_t *s, hps_key_t key, hps_block_t *b)
{
    uint8_t p[32];
    if (!inside(s->limit, key.at, sizeof(p)) || !grab(d, key.at, p, sizeof(p))) return false;
    uint32_t bytes = be32(p), last = be32(p + 4), link = be32(p + 8);
    if (!bytes || bytes % (8 * s->in) || bytes > s->limit - key.at - 32) return false;
    b->span = bytes / s->in;
    if (last / 2 >= b->span || last % 16 < 2) return false;
    uint32_t samples = nibble_samples(last) + 1;
    if (!inside(s->total, key.sample, samples)) return false;
    b->end = key.sample + samples;
    b->next = 0;
    if (link != UINT32_MAX)
    {
        uint32_t base = s->start - 0x80;
        if (link < 0x80 || !inside(s->limit - base, link, 32)) return false;
        b->next = base + link;
        if (b->next > key.at && b->next < key.at + 32 + bytes) return false;
    }
    for (int c = 0; c < s->out; c++)
        b->hist[c] = (stream_hist_t){(int16_t)be16(p + 14 + 8*c), (int16_t)be16(p + 16 + 8*c)};
    return true;
}

// Resolve a sample for playback, or a backward file link for the loop.
// The sparse index is ordered by both keys and every forward step advances.
static bool hps_find(decoder_t *d, stream_t *s, uint32_t target, bool link, hps_key_t *key, hps_block_t *b)
{
    hps_t *m = s->hps;
    uint32_t first = 0, past = m->count;
    while (past - first > 1)
    {
        uint32_t mid = (first + past) / 2;
        if ((link ? m->key[mid].at : m->key[mid].sample) > target) past = mid;
        else first = mid;
    }
    *key = m->key[first];
    for (unsigned n = 0; n < 256; n++)
    {
        if (!hps_block(d, s, *key, b)) return false;
        if (link ? key->at == target : target < b->end) return true;
        if (b->next <= key->at || (link && b->next > target)) return false;
        if (!(n & 15) && !decoder_continue()) return false;
        *key = (hps_key_t){b->end, b->next};
    }
    return false;
}

static bool hps_move(decoder_t *d, stream_t *s, uint32_t sample)
{
    hps_t *m = s->hps;
    hps_key_t key;
    hps_block_t b;
    if (sample == m->end && m->next)
    {
        key = (hps_key_t){sample, m->next};
        if (!hps_block(d, s, key, &b)) return false;
    }
    else if (!hps_find(d, s, sample, false, &key, &b)) return false;
    m->first = key.sample;
    m->end = b.end;
    m->next = b.next;
    m->span = b.span;
    for (int c = 0; c < s->out; c++)
    {
        s->ch[c].start = key.at + 32 + c * b.span;
        s->ch[c].now = b.hist[c];
        s->ch[c].held = 0;
    }
    return true;
}

static bool hps_index(decoder_t *d, stream_t *s)
{
    hps_t *m = s->hps;
    hps_key_t key = {0, s->start};
    hps_block_t b;
    // Retain every second index entry when the table fills. At most 2 KiB
    // of keys and 256 lookups between keys, even for a very long stream.
    uint32_t stride = 1;
    for (uint32_t n = 0; n < MARKS * 256; n++)
    {
        if (!decoder_continue()) return false;
        if (!(n & (stride - 1)) && m->count == MARKS)
        {
            m->count /= 2;
            for (unsigned k = 1; k < m->count; k++) m->key[k] = m->key[2 * k];
            stride *= 2;
        }
        if (!(n & (stride - 1))) m->key[m->count++] = key;
        if (!hps_block(d, s, key, &b)) return false;
        if (b.next <= key.at)
        {
            if (b.end != s->total) return false;
            if (!b.next) return true;
            if (!hps_find(d, s, b.next, true, &key, &b)) return false;
            s->loops = true;
            s->loop_start = key.sample;
            return true;
        }
        key = (hps_key_t){b.end, b.next};
    }
    return false;
}

static bool open_hps(decoder_t *d, stream_t *s, uint32_t base, const uint8_t *h)
{
    if (s->limit - base < 0xa0 || be32(h + 12) > 2 || !console_format(s, DSP, be32(h + 12), be32(h + 8)))
        return false;
    s->big = true;
    s->start = base + 0x80;
    uint32_t last = be32(h + 0x18);
    if (last % 16 < 2 || (s->in == 2 && word(d, s, base + 0x50) != last) ||
        !read_coefs(d, s, base + 0x20, 0x38)) return false;
    s->total = s->loop_end = nibble_samples(last) + 1;
    if (s->total > 0x40000000) return false;
    s->hps = calloc(1, sizeof(*s->hps));
    if (!s->hps) return fail(d, "Out of memory");
    // A 32-byte header typically precedes 64 KiB of audio. During the
    // index walk, refill just one sector instead of prefetching audio.
    uint32_t capacity = d->capacity;
    d->capacity = least(capacity, 512);
    bool ok = hps_index(d, s);
    d->capacity = capacity;
    return ok;
}

// Sony byte counts include every channel. Do not round across an incomplete
// group, or use an unaligned marker as the start of a PS ADPCM frame.
static uint32_t sony_samples(const stream_t *s, uint32_t bytes)
{
    uint32_t unit = s->in * (s->code == PSX ? 16 : 2);
    if (bytes % unit) return 0;
    uint32_t frames = bytes / unit;
    if (s->code == PSX) return frames <= 0x40000000 / 28 ? frames * 28 : 0;
    return frames;
}

static void byte_loop(stream_t *s, uint32_t from, uint32_t to)
{
    s->loop_start = sony_samples(s, from);
    s->loop_end = sony_samples(s, to);
    s->loops = (!from || s->loop_start) && s->loop_start < s->loop_end && s->loop_end <= s->total;
}

static bool open_ads(decoder_t *d, stream_t *s, uint32_t base, const uint8_t *h)
{
    uint32_t head = le32(h + 4), type = le32(h + 8), block = le32(h + 20);
    uint32_t size = s->limit - base, bytes = le32(h + 0x24);
    if ((head != 0x18 && head != 0x20) || memcmp(h + 0x20, "SSbd", 4) || !bytes || bytes > size - 0x28)
        return false;
    bool ps = type == 0x10 || type == 2;
    if ((!ps && type != 1 && type != 0x80000001u) ||
        (!ps && le32(h + 12) == 12000 && block == 0x200)) // also used for DVI IMA
        return fail(d, "Unsupported ADS coding");
    if (!console_format(s, ps ? PSX : PCM16, le32(h + 16), le32(h + 12)) || (type == 2 && s->in != 2) ||
        (!block && s->in > 1)) return false;
    s->big = false;
    s->total = sony_samples(s, bytes);
    uint32_t extra = size - bytes, at = 0x28;
    if (extra != 0x28 && extra != 0x800 && size % 0x800) return false;
    if (extra >= 0x800)
    {
        // A sector header is padded with zeroes. Do not play an ADSC
        // container or a second stream as part of a plain SSbd chunk.
        if (extra >= 0x1000) return false;
        uint8_t pad[128];
        while (at < 0x800)
        {
            uint32_t n = least(0x800 - at, sizeof(pad));
            if (!grab(d, base + at, pad, n)) return false;
            for (unsigned i = 0; i < n; i++) if (pad[i]) return false;
            at += n;
        }
    }
    if (!console_data(s, base, at, bytes, block)) return false;
    uint32_t from = le32(h + 0x18), to = le32(h + 0x1c);
    if (from == UINT32_MAX || !to || from >= to) return true;
    // Several unrelated marker units occur in ADS. Only infer a block
    // unit when the end marker accounts for the complete body.
    if (to == UINT32_MAX)
    {
        if (type == 2 && bytes > 512 && from < (bytes - 512) / 16) byte_loop(s, from * 16, bytes);
        else if (ps && type == 0x10 && at == 0x800 && from && !(from % 0x800) && from - at < bytes)
            byte_loop(s, from - at, bytes);
        return true;
    }
    if (bytes % to == 0)
    {
        uint32_t unit = bytes / to;
        if (unit == 16 || unit == 32 || (!ps && (unit == 0x70 || unit == 0x200)))
        {
            byte_loop(s, from * unit, bytes);
            return true;
        }
    }
    if (to == s->total || (to < s->total && to > bytes / 16))
    {
        s->loops = true;
        s->loop_start = from;
        s->loop_end = to;
    }
    return true;
}

// VGS v2 has a table of rates and frame counts followed by 16-byte PS
// frames tagged with the channel number. Unequal rates are multiplexed
// differently. Reject them rather than folding another stem into the pair.
static bool open_vgs(decoder_t *d, stream_t *s, uint32_t base, const uint8_t *h)
{
    uint8_t p[0x80];
    if (le32(h + 4) != 2 || s->limit - base < 0x90 || !grab(d, base, p, sizeof(p))) return false;
    uint32_t rate = le32(p + 8), frames = UINT32_MAX, longest = 0, channels = 0;
    for (unsigned k = 8; k < sizeof(p); k += 8)
    {
        uint32_t hz = le32(p + k), count = le32(p + k + 4);
        if (!hz && !count) continue;
        if (hz != rate || !count || k != (channels + 1) * 8) return fail(d, "Unsupported VGS layout");
        frames = least(frames, count);
        if (count > longest) longest = count;
        channels++;
    }
    if (!console_format(s, PSX, channels, rate) || longest - frames > 1 || frames > 0x40000000 / 28 ||
        frames > (s->limit - base - 0x80) / (channels * 16)) return false;
    // One stem may finish a frame early. Verify the final incomplete
    // group by its tags and play only the groups shared by all stems.
    uint32_t group = channels * 16, tail = base + 0x80 + frames * group;
    for (unsigned c = 0; c < channels; c++)
    {
        if (le32(p + 12 + 8*c) == frames) continue;
        if (!inside(s->limit, tail, 16) || (byte_at(d, tail + 1) & 0x7f) != (int)c) return false;
        tail += 16;
    }
    s->total = frames * 28;
    if (!console_data(s, base, 0x80, frames * group, 16)) return false;
    s->vgs = true;
    for (int i = 0; i < 2; i++)
    {
        if (!grab(d, i ? s->limit - group : s->start, p, group)) return false;
        for (unsigned c = 0; c < channels; c++)
            if ((p[16*c + 1] & 0x7f) != c) return false;
    }
    return true;
}

static bool open_msf(decoder_t *d, stream_t *s, uint32_t base, const uint8_t *h)
{
    uint32_t size = s->limit - base, type = be32(h + 4), rate = be32(h + 16);
    if (size < 0x40 || (h[3] > 2 && h[3] != '0' && h[3] != '5' && h[3] != 'C')) return false;
    if (type != 0 && type != 1 && type != 3) return fail(d, "Unsupported MSF coding");
    if (!rate && h[3] == 1) rate = 48000;
    if (!console_format(s, type == 3 ? PSX : PCM16, be32(h + 8), rate)) return false;
    s->big = type == 0;
    uint32_t bytes = be32(h + 12), flags = be32(h + 0x14);
    if (bytes == UINT32_MAX) bytes = size - 0x40;
    s->total = sony_samples(s, bytes);
    if (!console_data(s, base, 0x40, bytes, type == 3 ? 16 : 2)) return false;
    if (flags != UINT32_MAX && (flags & 3))
    {
        uint32_t at = be32(h + 0x18), length = be32(h + 0x1c);
        if (inside(bytes, at, length)) byte_loop(s, at, at + length);
    }
    return true;
}

// The regular XVAG layout has fmat first. Codec 7 uses an extended predictor
// table, 8 and 9 require different codecs. No loop is implied by nonzero data.
static bool open_xvag(decoder_t *d, stream_t *s, uint32_t base, const uint8_t *h)
{
    s->big = (h[8] & 1) != 0;
    uint32_t size = s->limit - base, audio = u32(s, h + 4), n = u32(s, h + 0x24);
    if (audio > size || memcmp(h + 0x20, "fmat", 4) || n < 0x1c || !inside(audio, 0x28, n)) return false;
    uint8_t p[36];
    if (!grab(d, base + 0x28, p, least(n, sizeof(p)))) return false;
    if (u32(s, p + 4) != 6) return fail(d, "Unsupported XVAG coding");
    if (n > 0x1c && (n < sizeof(p) || u32(s, p + 28) != 1 || u32(s, p + 32) != 1))
        return fail(d, "Unsupported XVAG layout");
    if (!console_format(s, PSX, u32(s, p), u32(s, p + 20))) return false;
    uint32_t factor = u32(s, p + 16), bytes = u32(s, p + 24);
    if (!factor || factor > 0x100000) return false;
    s->total = u32(s, p + 8);
    return console_data(s, base, audio, bytes, factor * 16);
}
