"""Synthetic, single-chip STP and ASC modules and their expected AY register events."""
import gzip
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np

import test_stream
from common import DECODE, HERE, SAN, WORK, check, decode, fuzz, info, stress
from test_vgm import Vgm, save


def hx(data):
    return bytes.fromhex(data) if isinstance(data, str) else data


def streams(data, patterns, stop, rest):
    offsets = []
    for pattern in patterns:
        for part in pattern if isinstance(pattern, tuple) else (pattern, rest, rest):
            offsets.append(len(data))
            data += hx(part) + bytes([stop])
    return offsets


def stp(*patterns, order=((0, 0),), loop=0, speed=5, title=None, version=1,
        samples=("00 01 8f 01 00 00",), ornaments=("00 01 00",)):
    data = bytearray(10)
    if title:
        data += b"KSA SOFTWARE COMPILATION OF " if version == 1 else b"KSA SOFTWARE COMPILER V2.0  "
        data += title.ljust(25)
    tracks = streams(data, patterns, 0, "bf d0")
    pointers = []
    for bank, slots in ((ornaments, 16), (samples, 15)):
        for item in bank:
            pointers.append(len(data))
            data += hx(item)
        pointers.extend([0] * (slots - len(bank)))
    positions = len(data)
    data += bytes([len(order), loop])
    for index, transpose in order:
        data += struct.pack("Bb", 6 * index, transpose)
    table = len(data)
    words = tracks + pointers
    data += struct.pack(f"<{len(words)}H", *words)
    images = table + 2 * len(tracks)
    struct.pack_into("<B4HB", data, 0, speed, positions, table, images, images + 32, len(words))
    return data


def asc(*patterns, order=(0,), loop=0, speed=5, old=False, title=None, artist=b"Test bench",
        samples=("e0 00 f8",), ornaments=("e0 00",)):
    data = bytearray(8 if old else 9)
    data[0], data[1], data[-1] = speed, loop, len(order)
    data += bytes(order)
    if title:
        data += b"ASM COMPILATION OF " + title.ljust(20) + b" BY " + artist.ljust(20)
    table = len(data)
    data += bytes(6 * len(patterns))
    for i, offset in enumerate(streams(data, patterns, 255, "9f 5f")):
        struct.pack_into("<H", data, table + 2 * i, offset - table)

    def bank(items):
        start = len(data)
        data.extend(bytes(64))
        for i, item in enumerate(items):
            struct.pack_into("<H", data, start + 2 * i, len(data) - start)
            data.extend(hx(item))
        return start

    struct.pack_into("<3H", data, 1 if old else 2, table, bank(samples), bank(ornaments))
    return data


def fixtures():
    return {
        "steps.StP": stp("89 61 70 f1 2e", "89 61 70 f6 2e d0", loop=1, title=b"Shift markers",
                         order=((0, 0), (0, 0), (0, 12), (1, -12))),
        "level.AsC": asc("69 a0 c0 ef 2d", "69 f4 05 e7 39 5f", speed=10,
                         order=(0, 0, 1), loop=1, title=b"Row clock"),
        "spacing.asc": asc(("69 a0 c0 ef 2d", "6e a0 c0 ef 39", "9f 5f"),
                           ("2d 5f", "2d 5f", "9f 5f"), order=(0, 1), loop=1),
        "old.asc": asc("69 a0 c0 ef 2d 56 5f", old=True, speed=3),
        "shape.stp": stp("80 61 70 f1 f0 02 2e e0 71 f6 2e c8 2a 2e c8 2a 2e 70 62 2e d0",
                         speed=3, title=b"Gate", version=2, ornaments=("00 01 00", "00 02 0c f4"),
                         samples=("00 01 8f 01 00 00", "ff 02 8f 00 fe ff 89 01 02 00")),
        "one-shot.stp": stp("84 61 71 f1 2e d0", ornaments=("00 01 00", "ff 02 0c f4")),
        "release.asc": asc("60 a0 c0 ef 2d 5e f1 39 5f 5f", samples=("80 01 f8 40 02 a8 20 03 58",)),
        "glide.asc": asc("60 a0 c0 ef 2d f7 03 24 f9 03 2d f7 07 39 f7 03 2d f5 01 2d f6 02 2d 5f"),
        "hold.asc": asc("60 a0 c0 ef 2d f1 f2 39 f3 2d f2 39 5f",
                        samples=("e0 01 f8",), ornaments=("80 0c 60 f4",)),
        "envelope.asc": asc("60 a0 c0 f8 e0 2d 04 f8 2d 04 fa 2d fe ef 2d 5f", samples=("e1 00 fa",)),
        "gain.asc": asc("60 a0 c0 ef fb 02 2d 56 fb 3f 2d 5f 5f", samples=("e0 00 88",)),
        "trio.asc": asc(("64 a0 c0 ef 2d 5f", "64 a0 c1 eb 2d 5f", "64 a1 c0 e8 f0 04 2d 5f"),
                        samples=("e0 00 f8", "e1 00 f1"), ornaments=("e0 00", "80 0c 60 f4")),
        "trio.stp": stp(("80 61 70 f1 2e e0 2e e0 d0", "80 61 70 f6 3a e0 2e e0 d0",
                         "80 62 70 f1 2e e0 2e d0 d0"), samples=("00 01 8f 01 00 00", "00 01 1f 1a 00 00")),
    }


def event(ticks, period, level, mixer=8, other=None):
    regs = {0: period & 255, 1: period >> 8, 7: mixer, 8: level}
    if other:
        regs.update(other)
    return ticks, regs


def reference(events, intro):
    # Each event is a hand-authored register change. Repeating register 13
    # has a side effect even when the two values are equal.
    v = Vgm("ay")
    v.set(0x74, 1750000)
    state = dict.fromkeys(range(13), 0)
    time = 0
    for ticks, regs in events:
        if time == intro:
            v.mark()
        for reg, value in sorted(({**state, **regs} if time in (0, intro) else regs).items()):
            if time in (0, intro) or reg == 13 or state[reg] != value:
                v.cmd(0xa0, reg, value)
            if reg != 13:
                state[reg] = value
        v.wait(882 * ticks)
        time += ticks
    check(v.loop is not None, "bad test loop")
    return v.bytes()


def compare(name, events, intro=0, title="", artist="", seek=False):
    path = save(name, fixtures()[name], "asc")
    ref = save(name + ".vgm", reference(events, intro), "asc")
    pcm, fields = decode(path)
    expected, _ = decode(ref)
    probed = info(path, "probe")
    for key in ("codec", "frames", "rate", "channels", "artist", "title"):
        check(probed[key] == fields[key], f"{name} {key} differs at probe")
    check(fields["codec"] == name[-3:].upper() and fields["channels"] == "2", str(fields))
    check(fields["title"] == title and fields["artist"] == artist, str(fields))
    rate = int(fields["rate"])
    ticks = 2 * sum(n for n, _ in events) - intro
    frames = (ticks * rate + 49) // 50 + 8 * rate
    check(frames == int(fields["frames"]) == len(pcm) == len(expected), f"{name} expected {frames} frames")
    check(np.array_equal(pcm, expected), f"{name} differs from reference VGM")
    check(np.max(np.abs(pcm.astype("i8"))) > 10000000, f"{name} is silent")
    if seek:
        stats = stress(path, 18)
        check(stats["moved"] == 0 and stats["compared"] > 80000, str(stats))
        check(stats == stress(ref, 18), f"{name} differs from VGM on seek")
        check(stats["ratio"] < 0.005 and stats["worst"] < 0.04, str(stats))
    return frames


def stp_loop():
    # The loop restarts on the same note as the intro, after a silent row.
    events = [event(50, 284, 15, 62), event(50, 284, 15, 62), event(50, 142, 15, 62),
              event(50, 568, 10, 62), event(50, 568, 0, 63)]
    return f"{compare('steps.StP', events, 50, 'Shift markers', seek=True)} frames with seeks"


def asc_loop():
    events = [event(100, 283, 15), event(100, 283, 15), event(50, 141, 7), event(50, 141, 0, 0)]
    frames = compare("level.AsC", events, 100, "Row clock", "Test bench", seek=True)
    frames += compare("old.asc", [event(60, 283, 15), event(30, 283, 0, 0)])
    # The second pattern inherits A's spacing and five rows still pending on B.
    frames += compare("spacing.asc", [event(50, 283, 15, 24, {2: 141, 9: 15}), event(25, 283, 15, 24),
                                      event(25, 283, 15, 24, {2: 27, 3: 1}), event(50, 283, 0, 16)], 50)
    return f"{frames} frames, both headers and loop seeks"


def stp_effects():
    events = [event(1, n, 15, 62) for n in range(286, 298, 2)]
    events += [event(1, n, 10, 62) for n in (142, 568, 142)]
    events += [event(3, 284, 26, 62, {11: 42, 13: 8})] * 2
    events += [event(1, 282, 10, 62), event(1, 286, 4, 62), event(4, 286, 0, 63)]
    frames = compare("shape.stp", events, title="Gate")
    events = [event(1, 142, 15, 62), event(1, 568, 15, 62), event(23, 284, 15, 62), event(25, 284, 0, 63)]
    return f"{frames + compare('one-shot.stp', events)} frames"


def asc_effects():
    attack = zip((284, 286, 287, 289, 290, 292, 295), (15, 10, 15, 10, 15, 10, 5))
    frames = compare("release.asc", [event(1, p, v) for p, v in attack] + [event(18, 295, 0, 0)])
    periods = [283] * 5 + [284, 348, 412, 476, 476, 475, 411, 347, 283, 283,
                           282, 262, 242, 222, 201, 181, 215, 249, 283, 283,
                           283, 282, 281, 280, 279, 283, 285, 287, 289, 291]
    frames += compare("glide.asc", [event(1, p, 15) for p in periods] + [event(5, 291, 0, 0)])
    held = [142, 285, 144, 287, 146, 147, 78, 149, 80, 151, 152, 295, 154, 297, 156, 142, 73, 144, 75, 146]
    frames += compare("hold.asc", [event(1, p, 15) for p in held] + [event(5, 146, 0, 0)])
    gain = [8, 9, 9] + [10] * 7 + [7, 6, 5, 4, 3]
    frames += compare("gain.asc", [event(1, 283, v) for v in gain] + [event(10, 283, 0, 0)])
    shapes = {0: 8, 5: 8, 10: 10}
    env = [5, 6, 7, 8, 9] * 2 + [255, 0, 1, 2, 3, 4, 5, 6, 7, 8]
    events = [event(1, 283, 31 if i < 15 else 15, 8, {11: n, 13: shapes[i]} if i in shapes else {11: n})
              for i, n in enumerate(env)]
    frames += compare("envelope.asc", events + [event(5, 283, 0, 0)])
    return f"{frames} frames"


def ensemble():
    events = []
    for i in range(25):
        b = 283 if i & 1 else 141
        events.append(event(1, 283, 15, 28, {2: b & 255, 3: b >> 8, 4: 27, 5: 1, 6: 5 + i, 9: 11, 10: 8}))
    frames = compare("trio.asc", events + [event(25, 283, 0, 0, {9: 0, 10: 0})])
    frames += compare("trio.stp", [event(10, 284, 15, 28, {2: 142, 4: 28, 5: 1, 6: 13, 9: 10, 10: 15}),
                                   event(5, 284, 15, 28, {2: 28, 3: 1}), event(5, 284, 15, 60, {10: 0}),
                                   event(5, 284, 0, 63, {9: 0})])
    for ext in ("asc", "stp"):
        name = "trio." + ext
        data = fixtures()[name]
        plain = save("plain-" + name, data, "asc")
        packed = save("packed-" + name, gzip.compress(data, mtime=0), "asc")
        check(np.array_equal(decode(plain)[0], decode(packed, DECODE)[0]), f"{ext} gzip / optimized")
    return f"{frames} frames, noise, three voices and gzip"


def dense():
    # 179,520 ticks fit the time budget, but the register changes would
    # expand this 182-byte module to more than 5 MiB of commands.
    return asc(("9f a0 c0 ef 00",) * 3, order=(0,) * 11, speed=255,
               samples=("80 00 f1 60 00 88",), ornaments=("80 30 60 d0",))


def bad_inputs():
    bad = []

    def change(ext, data, offset, replacement):
        tmp = data.copy()
        tmp[offset:offset + len(replacement)] = replacement
        bad.append((ext, tmp))

    for ext, data in (("asc", asc("69 a0 c0 ef 2d")), ("stp", stp("89 61 70 f1 2e"))):
        bad.extend((ext, data[:n]) for n in (0, 1, 8, 9, 10, 20, len(data) - 1))
        bad.append((ext, data.ljust(65537, b"\0")))
        bad.append((ext, Vgm("ay").wait(882).bytes()))
        change(ext, data, 0, b"\0")
        if ext == "asc":
            table, samples, images = struct.unpack_from("<3H", data, 2)
            change(ext, data, 1, b"\1")                        # no such loop
            change(ext, data, 9, b"\x20")                     # pattern 32
            change(ext, data, 2, b"\xff\xff")
            change(ext, data, table, b"\1\0")                  # stream in directory
            change(ext, data, table + 11, b"\x56")            # no A delimiter
            change(ext, data, samples, b"\xff\xff")
            change(ext, data, samples + 64, b"\xc0")          # missing final step
            change(ext, data, images, b"\x3f\0")
            change(ext, data, images + 64, b"\0")
        else:
            pos, table, images, samples = struct.unpack_from("<4H", data, 1)
            change(ext, data, 9, b"\xff")                     # relocation span
            change(ext, data, pos + 1, b"\1")
            change(ext, data, pos + 2, b"\x01")               # unaligned pattern
            change(ext, data, pos + 2, b"\x06")               # past last pattern
            change(ext, data, table, struct.pack("<H", pos))
            change(ext, data, table + 2, b"\xff\xff")
            change(ext, data, 15, b"\xe0")                    # no A delimiter
            change(ext, data, images, b"\xff\xff")
            change(ext, data, samples, b"\0\0")
            change(ext, data, struct.unpack_from("<H", data, samples)[0] + 1, b"\x21")

    for row in ("", "fd 2d", "f4 00 2d", "f7 00 2d", "a1 2d", "c1 2d", "e0 2d",
                "f6", "60 " * 64 + "2d", "9f 2d 56"):
        bad.append(("asc", asc(row)))
    for row in ("", "62 2e", "71 2e", "f0", "c8", "80 " * 64 + "2e", "bf 2e e0"):
        bad.append(("stp", stp(row)))
    # A malformed record must not borrow the next record's final step.
    bad.append(("asc", asc("a0 c0 ef 2d", samples=("80 00 f8", "e0 00 88"))))
    bad.append(("asc", asc("a0 c0 ef 2d", ornaments=("80 00", "e0 00"))))
    bad.append(("stp", stp("61 70 2e", samples=("00 02 8f 01 00 00", "00 01 8c 01 00 00"))))
    bad.append(("stp", stp("61 70 2e", ornaments=("00 02 00", "00 01 00"))))
    bad.append(("asc", asc("9f a0 c0 ef 2d", order=(0,) * 12, speed=255)))
    bad.append(("stp", stp("bf 61 70 f1 2e", order=((0, 0),) * 12, speed=255)))
    bad.append(("asc", dense()))
    for i, (ext, data) in enumerate(bad):
        path = save(f"reject-{i}.{ext}", data, "asc")
        for mode in ("probe", "info"):
            run = subprocess.run([SAN, mode, path], capture_output=True, timeout=10)
            check(run.returncode == 2, f"{path.name} {mode} exit {run.returncode} {run.stderr[-500:]}")
    return f"{len(bad)} invalid modules rejected on probe and open"


def mutations():
    for name, data in fixtures().items():
        fuzz(save("mutate-" + name, data, "asc"), rounds=40, head=len(data))
    return f"{40 * len(fixtures())} deterministic mutations"


def loader():
    # The public decoder always uses a large fixed cap. Exercise tighter
    # budgets, cancellation and ownership directly with the same C reader.
    main = r"""
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include "asc.h"
#include "tags.h"

static int budget, fault;
static bool advance(void) { return --budget != 0; }
bool (*decoder_poll)(void) = advance;
void format_tag(track_info_t *t, const char *key, int enc, const void *text, uint32_t n) {}
void *__real_malloc(size_t);
void *__real_calloc(size_t, size_t);
void *__wrap_calloc(size_t n, size_t s) { return fault == 1 ? NULL : __real_calloc(n, s); }
void *__wrap_malloc(size_t n) { return fault == 2 ? NULL : __real_malloc(n); }

int main(int argc, char **argv)
{
    decoder_t d = {.path = argv[1]};
    track_info_t info = {0};
    uint8_t src[4096];
    uint32_t n = fread(src, 1, sizeof(src), stdin), bytes = n, cap = atoi(argv[2]);
    uint8_t *p = malloc(n), *saved = p;
    memcpy(p, src, n);
    budget = atoi(argv[3]);
    fault = atoi(argv[4]);
    bool ok = asc_load(&d, &info, &p, &bytes, cap);
    fault = 0;
    if (ok) {
        assert(bytes + 16 <= cap && info.codec[0]);
        fwrite(p, 1, bytes + 16, stdout);
    } else {
        assert(n == bytes && p == saved && memcmp(src, p, n) == 0);
        assert(!info.codec[0] && d.error[0]);
        fputs(d.error, stderr);
    }
    free(p);
    return ok ? 0 : 2;
}
"""
    player = HERE.parents[1]
    includes = ("engine", "common", "codecs/helix", "formats.twl/common", "formats.twl/vgm")
    with tempfile.TemporaryDirectory(prefix="asc-", dir=WORK) as tmp:
        exe = Path(tmp) / "read"
        subprocess.run(["gcc", "-O1", "-g", "-std=gnu11", "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                        "-Wl,--wrap=calloc,--wrap=malloc", *(f"-I{player / folder}" for folder in includes),
                        player / "formats.twl/vgm/asc.c", "-x", "c", "-", "-o", exe], input=main, text=True, check=True)

        def attempt(cap, poll=0, fault=0, error=None):
            run = subprocess.run([exe, name, str(cap), str(poll), str(fault)], input=data, capture_output=True, timeout=10)
            check(run.returncode == (2 if error else 0) and run.stderr == (error or b""),
                  f"{name} cap={cap} poll={poll} fault={fault} exit={run.returncode} {run.stderr[-500:]}")
            return run.stdout

        for name, data in fixtures().items():
            blob = attempt(1200 << 10)
            size = len(blob)

            def word(offset):
                return struct.unpack_from("<I", blob, offset)[0]

            check(blob[:4] == b"Vgm " and word(4) + 20 == size and blob[-17:] == b"\x66" + bytes(16), name)
            check(word(8) == 0x151 and word(0x74) == 1750000 and word(0x24) == 50, name)
            check(0 < word(0x20) <= word(0x18) and word(0x18) % 882 == 0, name)
            for off in (0x34, 0x1c):
                start = off + word(off)
                check(blob[start:start + 39:3] == b"\xa0" * 13 and
                      blob[start + 1:start + 39:3] == bytes(range(13)), name)
            check(attempt(size) == blob, name)
            attempt(size - 1, error=b"File too large")
            attempt(size, poll=1, error=b"Canceled")
            attempt(size, poll=1 + (word(0x18) // 882 + 31) // 32, error=b"Canceled")
            for fault in (1, 2):
                attempt(size, fault=fault, error=b"Out of memory")
        name, data = "dense.asc", dense()
        for cap in (1200 << 10, 3700 << 10):
            attempt(cap, fault=2, error=b"File too large")
    return "VGM headers and snapshots, exact cap, padding, two cancellation and allocation sites"


def arm():
    # test_stream provides a small newlib environment with file I/O.
    extra = """
size_t music_inflate_work(void) { return 0; }
size_t music_inflate(void *w, const uint8_t *s, size_t n, uint8_t *d, size_t c, bool z) { return 0; }
uint8_t *dio_load(decoder_t *d, uint32_t cap, uint32_t *size)
{
    if (d->file_size > cap) return NULL;
    uint8_t *p = calloc(1, d->file_size + 16);
    if (!p) return NULL;
    d->io_pos = 0;
    *size = dio_read(d, p, d->file_size);
    return p;
}
"""
    program = test_stream.arm_program("asc", "vgm_ops", ["vgm"], extra)
    if not program:
        return "skipped, ARM compiler or qemu-arm unavailable"
    count = sum(test_stream.arm_equal(program, save("arm-" + name, data, "asc")) for name, data in fixtures().items())
    return f"{count} ARM and host samples equal"


def cases():
    return [("STP loop and transpose", stp_loop), ("ASC timing", asc_loop),
            ("STP effects", stp_effects), ("ASC effects", asc_effects), ("trios and gzip", ensemble),
            ("malformed", bad_inputs), ("mutations", mutations), ("loader", loader), ("ARM", arm)]


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit("usage: python3 test_asc.py OUTPUT_DIR")
    folder = Path(sys.argv[1])
    folder.mkdir(exist_ok=True, parents=True)
    for name, data in fixtures().items():
        (folder / name).write_bytes(data)
