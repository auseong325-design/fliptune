// SAP: music of the Atari XL and XE. The types B and C follow Sap_Emu of
// Game_Music_Emu 0.6.6, Copyright (C) 2006 Shay Green, LGPL 2.1 or later
// (LICENSE). D, R, S and COVOX follow the SAP format description at
// https://asap.sourceforge.net/sap-format.html (see README.md for M).
#include <new>
#include <string.h>
#include "Nes_Cpu.h"
#include "machine.h"
#include "synth.h"

enum {
    PAGE = Nes_Cpu::page_size, LINE = 114,
    IO = 0xd000,                            // To $D7FF. The bytes behind it are free for:
    DRIVER = 0xd200, IDLE = 0xd7f0,
    PLAY_LIMIT = 60,                        // Frames that an init may take
    REGISTERS = 9,                          // One POKEY in a type R recording
};

typedef struct {
    int32_t init, player, music;            // Addresses, or -1
    uint32_t data;                          // Start of the memory blocks or register rows
    uint16_t lines, frame;                  // Between two calls of the player, and of a picture
    char type;
    bool stereo, covox;
} head_t;
static_assert(sizeof(head_t) <= sizeof(((machine_t *)0)->head), "head");

// Type R snapshots need only a file cursor and the clocks to the next row.
struct dump_t { uint32_t at, wait; };

struct sap_t : Nes_Cpu {
    uint8_t high[0x10000 - PAGE + 8];       // Right after low_mem
    machine_t *m;
    const head_t *h;
    int32_t next_play;
    uint32_t begin;                         // Clock in the picture at time 0
    uint8_t stage;                          // Calls of the init so far

    uint8_t *at(unsigned addr) { return addr < PAGE ? low_mem + addr : high + (addr - PAGE); }
    void push(unsigned v) { low_mem[0x100 + r.sp--] = v; }
    void call(unsigned addr);
    int io_read(nes_addr_t addr) override;
    void io_write(nes_addr_t addr, int data) override;
};

void sap_t::call(unsigned addr)
{
    r.pc = addr;
    // Some routines return with RTI.
    if (r.sp == 0xfe && low_mem[0x1ff] == (IDLE - 1) >> 8) r.sp = 0xff;
    push((IDLE - 1) >> 8);
    push((IDLE - 1) >> 8);
    push((IDLE - 1) & 255);
}

int sap_t::io_read(nes_addr_t addr)
{
    uint32_t now = begin + time();
    switch (addr & 0x0f0f)
    {
    case 0x20a: return (now * 0x9e3779b1u ^ now >> 5) >> 13 & 255;  // RANDOM
    case 0x40b: return now / LINE % h->frame >> 1;                  // VCOUNT
    }
    return 255;
}

void sap_t::io_write(nes_addr_t addr, int data)
{
    if (addr >> 8 == 0xd2)
    {
        machine_write(m, h->stereo && addr & 16 ? 1 : 0, time(), 0, addr & 15, data);
        return;
    }
    if (addr >> 8 == 0xd6 && h->covox)
    {
        machine_write(m, 1 + h->stereo, time(), 0, addr & 3, data);
        return;
    }
    // WSYNC waits for the end of the line.
    if (addr == 0xd40a) adjust_time(LINE - (begin + time()) % LINE);
}

// --- The header -------------------------------------------------------------------------

static bool word(const char *line, uint32_t n, const char *key, uint32_t *used)
{
    uint32_t k = strlen(key);
    if (n < k || memcmp(line, key, k) || (n > k && line[k] != ' ')) return false;
    while (k < n && line[k] == ' ') k++;
    *used = k;
    return true;
}

// Number of n digits at most, or -1.
static int32_t number(const char *t, uint32_t n, unsigned base, bool *bad = NULL)
{
    int32_t v = 0;
    uint32_t i = 0;
    for (; i < n && i < 7; i++)
    {
        unsigned c = t[i], d = c - '0' < 10 ? c - '0' : (c | 32) - 'a' < 6 ? (c | 32) - 'a' + 10 : 99;
        if (d >= base) break;
        v = v * base + d;
    }
    if (bad && (!i || i != n)) *bad = true;
    return i ? v : -1;
}

// For new executable types require complete blocks and a loaded entry point.
// The probe may have just the first 4096 bytes. Only the block headers need to be read.
static bool executable(machine_t *m, const head_t *h)
{
    int entry = h->type == 'C' ? h->player + 3 : h->init;
    if (entry < 0 || (entry >= IO && entry < IO + PAGE)) return false;
    bool loaded = false;
    for (uint32_t at = h->data + 2; at < m->whole;)
    {
        if (!machine_has(m, at, 4)) return false;
        if (le16(m->file + at) == 0xffff)
        {
            at += 2;
            if (!machine_has(m, at, 4)) return false;
        }
        int from = le16(m->file + at), to = le16(m->file + at + 2);
        at += 4;
        if (from == 0xffff || to < from || (uint32_t)(to - from) >= m->whole - at) return false;
        if (from <= entry && entry <= to) loaded = true;
        at += to - from + 1;
    }
    return loaded;
}

static const char *sap_open(machine_t *m, track_info_t *info)
{
    head_t *h = (head_t *)m->head;
    memset(h, 0, sizeof(*h));
    h->init = h->player = h->music = -1;
    h->type = 'B';
    h->frame = 312;
    m->songs = 1;
    m->clock = 1773447;
    uint32_t first = 0, name = 0, named = 0, lines = 0, header = m->size;
    bool bad = false, fast = false, custom_dump = false;
    int times = 0;
    // The song has to be known for its length, and a default comes last.
    for (int pass = 0; pass < 2; pass++)
    {
        for (uint32_t at = m->file[3] == '\n' ? 4 : 5; at < header;)
        {
            if (at + 1 < header && le16(m->file + at) == 0xffff)
            {
                header = at;
                h->data = at + (h->type == 'R' ? 2 : 0);
                break;
            }
            const char *line = (const char *)m->file + at;
            uint32_t n = 0, k = 0;
            while (at + n < header && line[n] != '\r' && line[n] != '\n') n++;
            uint32_t text = at;
            at += n;
            if (at < header && m->file[at] == '\r') at++;
            if (at < header && m->file[at] == '\n') at++;
            // An empty line ends a type R header. Even CR, LF or FF FF after it are data.
            if (!pass && !n && h->type == 'R')
            {
                header = text;
                h->data = at;
                break;
            }
            while (n && line[n - 1] == ' ') n--;
            if (pass)
            {
                if (!word(line, n, "TIME", &k) || times++ != m->song) continue;
                int32_t minutes = number(line + k, n - k, 10), seconds, part = 0, unit = 100;
                while (k < n && line[k] != ':') k++;
                seconds = k + 1 < n ? number(line + k + 1, n - k - 1, 10) : -1;
                if (minutes < 0 || minutes > 600 || seconds < 0 || seconds > 59) continue;
                while (k < n && line[k] != '.' && line[k] != ' ') k++;
                if (k < n && line[k] == '.') for (k++; k < n && line[k] >= '0' && line[k] <= '9'; k++, unit /= 10) part += (line[k] - '0') * unit;
                bool loop = n - k >= 5 && !memcmp(line + n - 4, "LOOP", 4);
                if (loop && h->type == 'R') continue;  // No loop position in a dump
                m->length = (minutes * 60 + seconds) * 1000 + part;
                if (loop) m->length *= SYNTH_LOOPS;
                else m->fade = 0;
                continue;
            }
            if (word(line, n, "INIT", &k)) h->init = number(line + k, n - k, 16, &bad);
            else if (word(line, n, "PLAYER", &k)) h->player = number(line + k, n - k, 16, &bad);
            else if (word(line, n, "MUSIC", &k)) h->music = number(line + k, n - k, 16, &bad);
            else if (word(line, n, "SONGS", &k)) m->songs = number(line + k, n - k, 10, &bad);
            else if (word(line, n, "DEFSONG", &k)) first = number(line + k, n - k, 10, &bad);
            else if (word(line, n, "FASTPLAY", &k)) lines = number(line + k, n - k, 10, &bad), fast = true;
            else if (word(line, n, "TYPE", &k)) h->type = k < n ? line[k] : 0, bad |= n - k != 1;
            else if (word(line, n, "STEREO", &k)) h->stereo = true, bad |= k != n;
            else if (word(line, n, "NTSC", &k)) h->frame = 262, m->clock = 1789773, bad |= k != n;
            else if (word(line, n, "COVOX", &k))
            {
                if (n - k != 4 || number(line + k, n - k, 16) != 0xd600) return "Unsupported SAP COVOX address";
                h->covox = true;
            }
            else if (word(line, n, "AUDCTL", &k) || word(line, n, "COMPRESSION", &k)) custom_dump = true;
            else
            {
                static const char *const keys[3][2] = {{"NAME", "TITLE"}, {"AUTHOR", "ARTIST"}, {"DATE", "DATE"}};
                for (int i = 0; i < 3; i++)
                {
                    if (!word(line, n, keys[i][0], &k) || k >= n || line[k] != '"') continue;
                    uint32_t end = ++k;
                    while (end < n && line[end] != '"') end++;
                    if (i) machine_tag(m, info, keys[i][1], text + k, end - k);
                    else name = text + k, named = end - k;
                }
            }
        }
        if (!h->data) return "Damaged SAP file";
        if (m->songs < 1 || m->songs > 256) m->songs = 1, bad = true;
        if (m->song < 0) m->song = first < (uint32_t)m->songs ? first : 0;
    }
    if (named) machine_tag(m, info, "TITLE", name, named);
    if (!h->type || !strchr("BCDMRS", h->type)) return "Unknown type of SAP file";
    if (strchr("MRS", h->type) || h->covox)
    {
        if (bad || first >= (uint32_t)m->songs || (fast && (!lines || lines > 32767)) ||
            h->init > 0xffff || h->player > 0xffff || h->music > 0xffff) return "Damaged SAP file";
    }
    h->lines = lines && lines < 0x8000 ? lines : h->type == 'S' ? 78 : h->frame;
    if (h->type == 'R')
    {
        if (custom_dump || m->songs != 1 || h->init >= 0 || h->player >= 0 || h->music >= 0 || h->covox)
            return "Unsupported SAP register dump";
        if (!machine_has(m, h->data, 1)) return "Damaged SAP register dump";
        uint32_t bytes = m->whole - h->data, stride = REGISTERS * (1 + h->stereo);
        if (!bytes || bytes % stride) return "Damaged SAP register dump";
        uint64_t clocks = (uint64_t)(bytes / stride) * h->lines * LINE;
        if (clocks > (uint64_t)UINT32_MAX * m->clock / m->rate) return "SAP register dump too long";
        m->recorded_frames = clocks * m->rate / m->clock;
        m->state_size = sizeof(dump_t);
    }
    else
    {
        if ((h->type == 'M' || h->type == 'S') && h->music >= 0) return "Damaged SAP file";
        if ((h->type == 'M' || h->type == 'S' || h->covox) && !executable(m, h)) return "Damaged SAP file";
        if (h->type == 'M') h->type = 'B';     // Legacy name for the same calling convention
        if (h->type == 'C' ? h->player < 0 || h->music < 0 : h->init < 0) return "Damaged SAP file";
        if (h->type == 'B' && h->player < 0) return "Damaged SAP file";
        m->state_size = sizeof(sap_t);
        m->extra_size = PAGE + 8;
    }
    // extra: the side it is on, 1 or 2.
    for (int i = 0; i <= h->stereo; i++)
    {
        int chip = machine_chip(m, &pokey_ops, m->clock, 0, 65536 * 3 / 2);
        if (h->stereo) m->part[chip].setup.extra = i + 1;
    }
    if (h->covox) machine_chip(m, &covox_ops, m->clock, 0, 65536);
    return NULL;
}

static void sap_start(machine_t *m)
{
    const head_t *h = (const head_t *)m->head;
    if (h->type == 'R') { ((dump_t *)m->state)->at = h->data; return; }
    memset(m->extra, Nes_Cpu::bad_opcode, PAGE + 8);
    sap_t *s = new (m->state) sap_t;
    s->m = m;
    s->h = h;
    s->reset(m->extra);
    s->map_code(PAGE, 0x10000 - PAGE, s->high);
    s->io_pages = 1u << (IO / PAGE);
    s->ram_pages = ~s->io_pages;
    s->decimal = true;

    uint32_t at = h->data;
    while (machine_has(m, at, 5))
    {
        unsigned from = le16(m->file + at), to = le16(m->file + at + 2);
        if (from == 0xffff) { at += 2; continue; }
        at += 4;
        for (; from <= to && at < m->size; from++, at++) *s->at(from) = m->file[at];
        if (from <= to) break;
    }
    memset(s->at(IO), Nes_Cpu::bad_opcode, PAGE);
    if (h->type == 'D')
    {
        // An interrupt keeps all registers and calls the player.
        static const uint8_t driver[14] = {0x48, 0x8a, 0x48, 0x98, 0x48, 0x20, 0, 0, 0x68, 0xa8, 0x68, 0xaa, 0x68, 0x40};
        memcpy(s->at(DRIVER), driver, sizeof(driver));
        s->at(DRIVER)[6] = h->player;
        s->at(DRIVER)[7] = h->player >> 8;
    }
    s->r.pc = IDLE;
    s->next_play = PLAY_LIMIT * LINE * h->frame;
}

static void sap_run(machine_t *m, uint32_t clocks)
{
    const head_t *h = (const head_t *)m->head;
    if (h->type == 'R')
    {
        dump_t *s = (dump_t *)m->state;
        while (s->wait < clocks)
        {
            if (s->at >= m->size) return;
            // All nine writes are simultaneous. Advance each POKEY only once per row.
            uint32_t t = machine_time(m, s->wait);
            for (int chip = 0; chip <= h->stereo; chip++)
            {
                unit_t *u = m->rack.units + chip;
                rack_sync(&m->rack, u, t, m->sound);
                for (int reg = 0; reg < REGISTERS; reg++)
                    u->ops->write(u->state, m->sound ? m->rack.mix : NULL, t, 0, reg, m->file[s->at++]);
            }
            s->wait += h->lines * LINE;
        }
        s->wait -= clocks;
        return;
    }
    sap_t *s = (sap_t *)m->state;
    int32_t stop = clocks;
    while (s->time() < stop)
    {
        int32_t end = s->next_play < stop ? s->next_play : stop;
        if (s->run(end))
        {
            if (s->r.pc != IDLE) s->r.pc++, s->adjust_time(16);     // Not an instruction
            else if (s->stage < 2)
            {
                // Type C has two calls, the others one.
                bool two = h->type == 'C', second = s->stage;
                s->stage = two && !second ? 1 : 2;
                s->r.a = two ? second ? 0 : 0x70 : m->song;
                s->r.x = two ? second ? m->song : h->music & 255 : 0;
                s->r.y = two ? h->music >> 8 : 0;
                s->call(two ? h->player + 3 : h->init);
                if (h->type == 'D' || h->type == 'S') s->next_play = s->time() + h->lines * LINE;
            }
            else if (s->stage == 2) s->stage = 3, s->next_play = s->time() + h->lines * LINE;
            else s->set_time(end);
        }
        if (s->time() < s->next_play) continue;
        s->next_play += h->lines * LINE;
        if (h->type == 'S')
        {
            // SoftSynth's INIT runs continuously. The timer only changes RAM, even with a PLAYER tag.
            if (!--s->low_mem[0x45]) ++*s->at(0xb07b);
        }
        else if (h->type == 'D')
        {
            if (h->player < 0) continue;
            s->push(s->r.pc >> 8);
            s->push(s->r.pc);
            s->push(s->r.status);
            s->r.pc = DRIVER;
        }
        else if (s->r.pc == IDLE) s->call(h->player + (h->type == 'C' ? 6 : 0));
    }
    s->next_play -= stop;
    s->adjust_time(-stop);
    s->begin = (s->begin + stop) % (uint32_t)(LINE * h->frame);
}

const machine_ops_t sap_machine = {"SAP", sap_open, sap_start, sap_run, NULL, NULL};
