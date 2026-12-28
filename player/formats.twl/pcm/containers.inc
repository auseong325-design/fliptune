// Westwood AUD has no file signature. Only try it under its own extension.
static bool open_aud(decoder_t *d, pcm_t *s, const uint8_t *h)
{
    s->rate = le16(h);
    s->bytes = le32(h + 2);
    pcm_cursor_t first = {0};
    if (s->bytes == d->file_size - 8 && !h[6] && h[7] == 1)
    {
        // Early SND1 has no total sample count. Bound the header walk during
        // library scans and poll between packets, including on slow cards.
        if (s->bytes > 8 * 1024 * 1024) return false;
        s->start = 8;
        s->code = AUD_SND1;
        s->in = s->block = 1;
        s->valid = 8;
        for (unsigned packets = 0; first.at < s->bytes; packets++)
        {
            uint8_t packet[8];
            if (packets >= 65536 || !decoder_continue() || dio_seek(d, s->start + first.at, SEEK_SET) ||
                dio_read(d, packet, 8) != 8 || !aud_header(s, &first, packet)) return false;
            first.frame += first.remaining;
            first.at += first.packed;
        }
        s->frames = first.frame;
        return true;
    }
    unsigned flags = h[10], type = h[11];
    uint32_t out = le32(h + 6);
    if (flags > 3 || !out || s->bytes != d->file_size - 12) return false;
    s->in = 1 + (flags & 1);
    s->valid = flags & 2 ? 16 : 8;
    s->block = s->in * (s->valid / 8);
    s->start = 12;
    if (out % s->block) return false;
    s->frames = out / s->block;
    if (!type && s->bytes == out) return integer(s, s->valid, false);
    if (!type) s->code = AUD_PCM;
    else if (type == 1 && !flags) s->code = AUD_SND1;
    else if (type == 99 && s->valid == 16) s->code = AUD_IMA;
    else return fail(d, "Unsupported AUD coding");
    unsigned ratio = type == 1 ? 64 : type == 99 ? 4 : 1;
    return s->bytes >= 9 && out <= (uint64_t)(s->bytes - 8) * ratio && aud_header(s, &first, h + 12);
}

static bool open_hcom(decoder_t *d, pcm_t *s, bool wrapped)
{
    uint8_t h[22];
    uint32_t bytes = d->file_size;
    if (wrapped)
    {
        // MacBinary pads the data fork, then may append a resource fork.
        if (dio_seek(d, 65, SEEK_SET) || dio_read(d, h, 22) != 22 || memcmp(h, "FSSD", 4)) return false;
        bytes = be32(h + 18);
        if (d->file_size < 128 || bytes > d->file_size - 128) return false;
    }
    if (dio_seek(d, wrapped ? 128 : 0, SEEK_SET) || dio_read(d, h, 22) != 22 || memcmp(h, "HCOM", 4))
        return false;
    uint32_t type = be32(h + 12), divisor = be32(h + 16), nodes = be16(h + 20);
    uint32_t head = 24 + 4 * nodes;
    if (type > 1 || !divisor || divisor > 4 || !nodes || nodes > 511 || bytes < head) return false;
    s->frames = be32(h + 4);
    s->start = (wrapped ? 128 : 0) + head;
    s->bytes = bytes - head;
    if (!s->frames || (s->bytes & 3) || (nodes == 1 && s->frames > 1) ||
        s->frames - 1 > (uint64_t)s->bytes * 8 || s->bytes / 4 > s->frames - 1) return false;
    s->code = type ? HCOM_DELTA : HCOM;
    s->rate = 22050 / divisor;
    s->in = 1;
    s->valid = 8;
    pcm_stream_t *e = s->stream = calloc(1, sizeof(*e) + nodes * sizeof(e->tree[0]));
    if (!e) return fail(d, "Out of memory");
    e->cursor.sum = be32(h + 8);
    const uint8_t *p = dio_view(d, 4 * nodes + 2, e->scratch);
    if (!p) return false;
    // Reuse the unused output buffer as a temporary parent table. A tree
    // has exactly one incoming edge per non-root entry, in any node order.
    int16_t *parent = e->samples;
    for (unsigned i = 0; i < nodes; i++, p += 4)
    {
        e->tree[i][0] = be16(p);
        e->tree[i][1] = be16(p + 2);
        if (e->tree[i][0] >= 0x8000)
        {
            if (e->tree[i][1] > 255) return false;
            continue;
        }
        for (unsigned k = 0; k < 2; k++)
        {
            unsigned child = e->tree[i][k];
            if (!child || child >= nodes || parent[child]) return false;
            parent[child] = i + 1;
        }
    }
    for (unsigned i = 1; i < nodes; i++)
    {
        unsigned v = i;
        for (unsigned depth = 0; v; depth++)
        {
            if (!parent[v] || depth >= HCOM_DEPTH) return false;
            v = parent[v] - 1;
        }
    }
    e->cursor.value[0] = p[1];       // Pad, then one uncoded sample
    return true;
}

static bool decimal(const char *p, uint32_t *value)
{
    if (*p == '+') p++;
    if (!*p) return false;
    uint32_t n = 0;
    for (; *p; p++)
    {
        unsigned digit = (unsigned)(*p - '0');
        if (digit > 9 || n > (UINT32_MAX - digit) / 10) return false;
        n = 10 * n + digit;
    }
    *value = n;
    return true;
}

// NIST SPHERE. Only whole, uncompressed coding names qualify. In particular
// "pcm,embedded-shorten-..." must never reach the ordinary PCM reader.
static bool sphere_fields(pcm_t *s, char *line, char *end)
{
    static const char *const keys[] = {"channel_count", "sample_count", "sample_rate",
        "sample_n_bytes", "sample_byte_format", "sample_coding"};
    uint32_t field[4] = {0}, order_size = 0;
    unsigned seen = 0;
    const char *order = NULL, *coding = "pcm";
    for (;;)
    {
        char *next = memchr(line, '\n', end - line);
        if (!next || memchr(line, 0, next - line)) return false;
        *next++ = 0;
        char *tail = strchr(line, ';');
        if (tail) *tail = 0;
        else tail = next - 1;
        while (tail > line && (tail[-1] == ' ' || tail[-1] == '\r' || tail[-1] == '\t')) *--tail = 0;
        if (!strcmp(line, "end_head")) break;
        char *key = line;
        line = next;
        if (!*key) continue;
        char *type = strchr(key, ' ');
        if (!type) return false;
        *type++ = 0;
        unsigned k;
        for (k = 0; k < 6 && strcmp(key, keys[k]); k++) {}
        if (k == 6) continue;
        if (seen & (1u << k)) return false;
        seen |= 1u << k;
        while (*type == ' ') type++;
        char *value = strchr(type, ' ');
        if (!value) return false;
        *value++ = 0;
        while (*value == ' ') value++;
        if (k < 4)
        {
            // libsndfile 1.2.2 writes a string for the one-byte G.711 width.
            bool one = k == 3 && !strcmp(type, "-s1") && !strcmp(value, "1");
            if ((!one && strcmp(type, "-i")) || !decimal(value, field + k)) return false;
        }
        else
        {
            uint32_t length;
            if (strncmp(type, "-s", 2) || !decimal(type + 2, &length)) return false;
            if (k == 4) order = value, order_size = length;
            else if (length == strlen(value)) coding = value;
            else return false;
        }
    }
    unsigned width = field[3];
    if (!field[0] || field[0] > MAX_CHANNELS || !field[1] || !field[2] || !width || width > 4)
        return false;
    s->in = field[0];
    s->rate = field[2];
    if (field[1] > s->bytes / (s->in * width)) return false;
    s->bytes = field[1] * s->in * width;
    if (order)
    {
        size_t len = strlen(order);
        // Some 24/32-bit writers declare the sample width on a two-digit order.
        if (len != order_size && !(len == 2 && order_size == width)) return false;
        if (width == 1)
        {
            if (strcmp(order, "1") && strcmp(order, "0")) return false;
        }
        else
        {
            if (len != 2 && len != width) return false;
            s->big = order[0] != '0';
            for (unsigned i = 0; i < len; i++)
                if (order[i] != '0' + (s->big ? len - 1 - i : i)) return false;
        }
    }
    if (!strcasecmp(coding, "pcm")) return integer(s, width * 8, true);
    if (width != 1) return false;
    if (!strcasecmp(coding, "ulaw") || !strcasecmp(coding, "mulaw")) s->code = ULAW;
    else if (!strcasecmp(coding, "alaw")) s->code = ALAW;
    else return false;
    s->valid = 16;
    return true;
}

static bool open_sphere(decoder_t *d, pcm_t *s, uint8_t *h)
{
    if (h[15] != '\n' || memchr(h + 8, 0, 7)) return false;
    h[15] = 0;
    char *p = (char *)h + 8;
    while (*p == ' ') p++;
    if (!decimal(p, &s->start) || !s->start || s->start % 1024 || s->start > 16384 ||
        s->start >= d->file_size) return false;
    s->bytes = d->file_size - s->start;
    unsigned n = s->start - 16;
    char *text = malloc(n);
    if (!text) return fail(d, "Out of memory");
    bool ok = !dio_seek(d, 16, SEEK_SET) && dio_read(d, text, n) == n && sphere_fields(s, text, text + n);
    free(text);
    return ok;
}
