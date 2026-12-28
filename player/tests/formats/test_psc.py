"""Synthetic ZX AY modules. Run with run.py psc or test_psc.py OUTPUT_DIR."""
import gzip
import hashlib
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np

import test_stream
from common import DECODE, HERE, SAN, WORK, check, decode, fuzz, info, stress
from test_vgm import Vgm, save


def word(data, at):
    return struct.unpack_from("<H", data, at)[0]


def put(data, at, value):
    struct.pack_into("<H", data, at, value)


def psc(*, minor=7, speed=5, tracks=None, loop=1, samples=None, ornaments=None, order_first=False):
    # Most compilers include a decompiler ID before each sample and each
    # ornament. Their directory entries point just past those bytes.
    if tracks is None:
        tracks = [(10, bytes.fromhex("80 a0 66 2d c9")), (30, bytes.fromhex("2d c9 21 c9 7c c9"))]
    samples = samples or [bytes.fromhex("00 00 00 0f 28 00")]
    ornaments = ornaments or [b"\x20\0"]
    buf = bytearray((f"PSC V1.0{minor} COMPILATION OF " + "Gate check".ljust(20) +
                     " BY " + "Lab".ljust(20)).encode())
    assert len(buf) == 69
    orn = 76 + 2 * len(samples)
    buf += struct.pack("<HHBH", orn + 2 * len(ornaments), 0, speed, orn)
    buf += bytes(2 * (len(samples) + len(ornaments)))
    for table, seq in ((76, samples), (orn, ornaments)):
        for i, part in enumerate(seq):
            buf.append(i)
            put(buf, table + 2 * i, len(buf) - (table if minor >= 4 else 0))
            buf += part
        buf.append(255)
    order = bytearray()
    music = bytearray()
    size = 8 * len(tracks) + 4
    for i, (rows, *channels) in enumerate(tracks):
        order += bytes([i & 255, rows])
        music += bytes([rows, i & 255])
        for ch in range(3):
            at = len(buf) + len(music) + (size if order_first else 0)
            order += struct.pack("<H", at)
            music += channels[ch] if ch < len(channels) else bytes([0x7c, 0xbf + rows])
            music.append(0xfe)
    music.append(255)
    table = len(buf) if order_first else len(buf) + len(music)
    put(buf, 71, table)
    order += struct.pack("<BBH", loop, 255, table + 8 * loop)
    return bytes(buf + (order + music if order_first else music + order))


def sqt(*, base=0x6200, patterns=None, order=None, loop=1, samples=None, ornaments=None):
    # Directory indices start at one. The first directory overlaps the
    # loop field at index zero. Orders always list channels C, B and A.
    samples = samples or [b"\x00\x20" + bytes.fromhex("0f 40 00") * 32]
    ornaments = ornaments or [b"\x00\x20" + bytes(32)]
    if patterns is None:
        patterns = [bytes.fromhex(r) for r in (
            "0a 6f a8", "0a 2b 82 a8", "1e 6f af ac", "1e 2d 82 a8 21 82 a8 6f a8")]
    if order is None:
        order = [(1, 0, 1, 0, 2, 0x20, 5), (3, 0, 3, 0, 4, 0, 5)]
    orn = 10 + 2 * len(samples)
    table = orn + 2 * len(ornaments)
    pos = table + 2 + 2 * len(patterns)
    buf = bytearray(pos)
    struct.pack_into("<5H", buf, 2, *(base + x for x in (10, orn, table, pos, pos + 7 * loop)))
    for item in order:
        buf += bytes(item)
    buf.append(0)
    for start, seq in ((10, samples), (orn, ornaments), (table, patterns)):
        for i, part in enumerate(seq, 1):
            put(buf, start + 2 * i, base + len(buf))
            buf += part
    put(buf, 0, len(buf))
    return bytes(buf)


def ftc(*, minor=7, tuning=1, base=0, speed=5, patterns=None, order=None, loop=1,
        samples=None, ornaments=None):
    if patterns is None:
        patterns = [(bytes.fromhex("00 cc 2f 8d 48"), b"\x30\x48", b"\x30\x48"),
                    (bytes.fromhex("8d 48 81 48 30 48"), b"\x30\x5c", b"\x30\x5c")]
    samples = samples or [bytes.fromhex("00 00 00 40 00 00 0f 00")]
    ornaments = ornaments or [bytes(5)]
    order = order or [(i, 0) for i in range(len(patterns))]
    buf = bytearray(("Module: " + "Period check".ljust(42) + f";Fast Tracker v1.{minor:02}").encode())
    assert len(buf) == 69
    if minor >= 7:
        buf[50] = tuning
    buf += bytes([speed, loop]) + bytes(212 - 71)
    for i, shift in order:
        buf += struct.pack("<Bb", i, shift)
    buf.append(255)
    directory = len(buf)
    put(buf, 75, directory)
    buf += bytes(6 * len(patterns)) + b"\xff\xff"
    for i, parts in enumerate(patterns):
        for k, track in enumerate(parts):
            put(buf, directory + 6 * i + 2 * k, base + len(buf))
            buf += track + b"\xff"
    for offset, seq in ((82, samples), (146, ornaments)):
        for i, part in enumerate(seq):
            put(buf, offset + 2 * i, base + len(buf))
            buf += part
    return bytes(buf)


def psc_fx():
    # Active-low loop start, loop end and stop. Release the loop to play
    # the tail. Change the envelope on B and issue a tempo command on C.
    return psc(speed=4, loop=0, tracks=[(12,
        bytes.fromhex("80 a0 66 21 c1 6b 02 c0 6d 10 2d c1 70 7e c1 7d 71 00 c2 7c c1"),
        bytes.fromhex("81 57 7a 08 40 01 21 c1 7a 08 40 01 21 c2 7c c6"),
        bytes.fromhex("82 62 7b 03 1c c1 6e 05 c1 6c 01 c2 6f 00 c1 7c c2"))],
        samples=[bytes.fromhex("01 00 00 0e e8 00 01 00 00 0c 68 00 ff ff 00 0d ac 00 00 00 00 06 c8 00"),
                 bytes.fromhex("00 00 ff 00 28 00"), bytes.fromhex("00 00 01 0c 21 00")],
        ornaments=[bytes.fromhex("60 01 a0 ff c0 00")])


def sqt_fx():
    noise = bytes.fromhex("1d e0 02 8f 71 02")
    sample = bytes.fromhex("0c 40 00 00 40 00")
    return sqt(loop=0, patterns=[bytes.fromhex(x) for x in (
        "0c 24 c2 11 02 81 92 62 ff b1 67 03 68 02 65 04 66 ff 6f a0",
        "0c 21 c4 09 54 a4 6a 21 a3 6f",
        "0c 2b 82 a1 63 03 64 01 c2 a3 6f a0")],
        order=[(0x81, 0x90, 2, 0x12, 0x83, 0, 5)],
        samples=[b"\x02\x02" + noise * 16, b"\x00\x02" + sample * 16],
        ornaments=[b"\x00\x02" + b"\0\x0c" * 16])


def ftc_fx():
    return ftc(loop=0, minor=8, tuning=2, base=0x8100, speed=5, patterns=[(
        bytes.fromhex("00 cd 2f ed 02 00 8d 40 ee 12 81 f0 03 8d 40 30"),
        bytes.fromhex("01 cc 38 00 01 80 40 ef fe 40 38 00 01 7f 3f 40 30"),
        bytes.fromhex("02 2b ef 03 77 42 29 40 30")
    )], order=[(0, -2)],
        samples=[bytes.fromhex("00 00 01 40 02 80 29 00 40 ff bf 3c 00"),
                 bytes.fromhex("00 00 00 40 00 00 c0 ff"), bytes.fromhex("00 00 00 81 00 40 0f 00")],
        ornaments=[bytes(5), bytes.fromhex("00 00 01 40 02 c0 fe")])


def psc_glide():
    # A glide overshoots the target on tick four. A new slide with no
    # intervening note uses that residual even after an idle row.
    return psc(speed=4, loop=0, tracks=[(5, bytes.fromhex("66 2d c0 6d 05 2e c1 6b 01 c0 7c c0"))])


def psc_limits():
    # The ornament crosses the signed-byte boundary in both directions.
    # The high volume-change byte would spuriously raise the level at tick 190.
    return psc(loop=0, tracks=[(40, bytes.fromhex("80 a0 5f 70 be 2d e7"))],
               ornaments=[bytes.fromhex("60 55 a0 88")])


def sqt_cycles():
    return sqt(base=0, loop=0, patterns=[bytes.fromhex(x) for x in
               ("0a 2d c2 10 a8", "0a 2a 84 a8", "0a 6f a8")],
               order=[(3, 0, 2, 0, 1, 0, 5)],
               samples=[b"\x04\x02" + b"\x0f\x40\x00" * 32, b"\x20\x01" + b"\x0a\x40\x00" * 32],
               ornaments=[b"\x20\x00" + bytes([0, 0, 0, 0, 12, 0]) + bytes(26)])


def ftc_wrap():
    # An ornament below the first octave wraps the note-table byte index.
    return ftc(speed=4, loop=0, patterns=[(b"\x00\xcc\x60\x30", b"\x30\x40", b"\x30\x40")],
               ornaments=[bytes.fromhex("00 00 03 00 ff 00 f9 00 fd 00 00")])


def fixtures():
    return {"tone.psc": psc(), "old.psc": psc(minor=3, order_first=True), "loops.psc": psc_fx(),
            "tone.sqt": sqt(), "commands.sqt": sqt_fx(), "tone.ftc": ftc(),
            "effects.ftc": ftc_fx(), "early.ftc": ftc(minor=0, base=0x8000),
            "glide.psc": psc_glide(), "cycles.sqt": sqt_cycles(), "wrap.ftc": ftc_wrap(),
            "limits.psc": psc_limits()}


def fixture(name, data):
    return save(name, data, "psc")


def plain_log(kind):
    """AY register values without a tracker parser. The loop enters on a held pitch."""
    v = Vgm("ay")
    v.set(0x74, 1750000)
    registers = [0] * 13
    if kind == "psc":
        for k in range(13):
            v.cmd(0xa0, k, 0)
        v.wait(2 * 882)
    elif kind == "ftc":
        registers[2:6] = [248, 14, 248, 14]
    pitch, low = {"psc": (283, 566), "sqt": (254, 508), "ftc": (284, 568)}[kind]
    for i, (period, volume) in enumerate(((pitch, 15), (pitch, 15), (low, 15), (low, 0))):
        if i == 1:
            v.mark()
        registers[:2] = [period & 255, period >> 8]
        registers[7] = (8 if volume else 0) if kind == "psc" else (62 if volume else 63)
        registers[8] = volume
        for k, value in enumerate(registers):
            v.cmd(0xa0, k, value)
        v.wait(50 * 882)
    return v.bytes()


def compare_tone(kind):
    data = fixtures()["tone." + kind]
    path = fixture("probe." + kind.title(), data)
    native = fixture("expected-" + kind + ".vgm", plain_log(kind))
    pcm, fields = decode(path)
    probe = info(path, "probe")
    for key in ("title", "artist", "frames", "codec", "channels", "rate"):
        check(fields[key] == probe[key], f"{kind} probe vs open for {key}")
    check(fields["codec"] == kind.upper() and int(fields["channels"]) == 2, str(fields))
    if kind == "psc":
        check((fields["title"], fields["artist"]) == ("Gate check", "Lab"), str(fields))
    if kind == "ftc":
        check(fields["title"] == "Period check", str(fields))
    ticks = 352 if kind == "psc" else 350
    rate = int(fields["rate"])
    count = (ticks * rate + 49) // 50 + rate * 8
    check(len(pcm) == count == int(fields["frames"]), f"{kind} length {len(pcm)} vs {count}")
    check(np.array_equal(pcm, decode(native)[0]), f"{kind} PCM differs from independent AY log")
    check(np.abs(pcm.astype("i8")).max() > 10_000_000, f"{kind} no sound")
    report = stress(path, 18)
    check(report == stress(native, 18), f"{kind} seeking differs from native VGM")
    check(report["moved"] == 0 and report["compared"] > 80000 and report["ratio"] < .005, str(report))
    return f"{count} stereo frames identical to AY log, seek ratio {report['ratio']:.2g}"


def effects():
    total = 0
    for name, data in fixtures().items():
        if name.startswith("tone."):
            continue
        path = fixture(name, data)
        pcm, fields = decode(path)
        check(len(pcm) == int(fields["frames"]) and np.any(pcm), f"{name} length or silence")
        packed = fixture("packed-" + name, gzip.compress(data, mtime=0))
        check(np.array_equal(pcm, decode(packed, DECODE)[0]), f"{name} optimized gzip vs sanitized")
        report = stress(path, 16)
        check(report["moved"] == 0 and report["compared"] > 80000, f"{name} {report}")
        total += len(pcm)
    return f"{total} stereo frames, gzip, command and seek checks"


# Check the public loader contract separately from the engine's large cap.
# The ASan-instrumented helper also exports the intermediate log for comparison.
CONTRACT = r"""
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include "psc.h"

static decoder_t d;
static track_info_t info;
static int budget, fail_state, fail_log;
static unsigned n;
static uint8_t original[65536];

void *__real_malloc(size_t n);
void *__real_calloc(size_t count, size_t n);
void *__wrap_malloc(size_t n) { return fail_log ? NULL : __real_malloc(n); }
void *__wrap_calloc(size_t k, size_t n) { return fail_state ? NULL : __real_calloc(k, n); }

static bool poll(void) { return budget-- > 0; }
bool (*decoder_poll)(void) = poll;
void format_tag(track_info_t *i, const char *k, int e, const void *s, uint32_t l) {}

static unsigned attempt(unsigned cap, int polls, const char *failure, int save)
{
    unsigned length = n;
    uint8_t *file = __real_malloc(n);
    assert(file);
    memcpy(file, original, n);
    uint8_t *old = file;
    d.error[0] = 0;
    budget = polls;
    bool ok = psc_load(&d, &info, &file, &length, cap);
    if (failure)
    {
        assert(!ok && !strcmp(d.error, failure));
        assert(old == file && length == n && !memcmp(original, file, n));
    }
    else
    {
        assert(ok && length + 16 <= cap);
        for (unsigned k = 0; k < 16; k++) assert(file[length + k] == 0);
        if (save) assert(fwrite(file, 1, length, stdout) == length);
    }
    free(file);
    return length;
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    d.path = argv[1];
    FILE *f = fopen(d.path, "rb");
    assert(f);
    n = fread(original, 1, sizeof(original), f);
    fclose(f);
    unsigned cap = attempt(1200 << 10, 100000, NULL, 1) + 16;
    int pass = (100000 - budget) / 2;
    assert(pass && attempt(cap, 100000, NULL, 0) == cap - 16);
    attempt(cap - 1, 100000, "File too large", 0);
    attempt(0, 100000, "File too large", 0);
    attempt(cap, 0, "Canceled", 0);
    attempt(cap, pass, "Canceled", 0);
    fail_state = 1;
    attempt(cap, 100000, "Out of memory", 0);
    fail_state = 0;
    fail_log = 1;
    attempt(cap, 100000, "Out of memory", 0);
    return 0;
}
"""


def trace(data):
    """AY register image for each interrupt, 255 for an unwritten shape."""
    def u32(pos):
        return struct.unpack_from("<I", data, pos)[0]

    check(data[:4] == b"Vgm " and u32(4) + 4 == len(data), "VGM length")
    check(u32(0x74) == 1750000 and u32(0x24) == 50, "clock")
    i, loop = 0x34 + u32(0x34), 0x1c + u32(0x1c)
    frames = bytearray()
    registers = bytearray(13) + b"\xff"
    intro = None
    while i < len(data) and data[i] != 0x66:
        if i == loop:
            intro = len(frames) // 14
        cmd = data[i]
        if cmd == 0xa0:
            registers[data[i + 1]] = data[i + 2]
            i += 3
        else:
            check(cmd in (0x61, 0x63), f"unexpected opcode {cmd:#x}")
            delay = 882 if cmd == 0x63 else word(data, i + 1)
            check(delay and not delay % 882, "fractional frame")
            for _ in range(delay // 882):
                frames += registers
                registers[13] = 255
            i += 1 if cmd == 0x63 else 3
    check(i == len(data) - 1 and intro is not None, "loop boundary or VGM end")
    ticks = len(frames) // 14
    check(u32(0x18) == ticks * 882 and u32(0x20) == (ticks - intro) * 882, "loop length")
    return ticks, intro, hashlib.sha256(frames).hexdigest()


def contract():
    # Obtained independently from the MIT QC players running these inputs
    # on a Z80. See psc.md for the reference and register normalization.
    expected = {
        "tone.psc": (202, 52, "0ca9dccecfa3f5620b08940567d49ae13007a7339872592f79912c415322dd73"),
        "tone.sqt": (200, 50, "05552cefd3f8553143d6c2d5a827b94587cb37f5bac833ef6346ebcfbe9de474"),
        "tone.ftc": (200, 50, "2c9ea4cfbb694787ad5cb9019c0eff5cc3d935774d178df15cc73d8e456ff2c2"),
        "loops.psc": (60, 2, "3158634e2f5fd1ec740d4651dd7ab92f9bee8cbd73565703eebea49131293632"),
        "commands.sqt": (53, 0, "e0eb97e6068c31f6f7ef349c36fc432abf603c38b279782968a715b42ed56955"),
        "effects.ftc": (24, 0, "5152ec0e7c2fadc76ebb9c115ff90c67a538f0ca8d172deda84c731e3f0bdaf2"),
        "glide.psc": (22, 2, "6e145a43b5eab0eef46ffd388af8287fcc23108c7d2aef55d02474081436cda4"),
        "limits.psc": (202, 2, "0f27b39f8f8f224fc35a8050d37c5c6a6cdab00d6539893281b6eb4a996bef75"),
        "cycles.sqt": (50, 0, "cd8bdc4c60232bbeef60ec65581df427bea49cb69797c0bd37b34a9c0a846d9e"),
        "wrap.ftc": (8, 0, "3dc082793ba1f3f4eef28af72c451c2fb3794b5e9fa14fc80146dd55022eddef"),
    }
    expected["old.psc"] = expected["tone.psc"]
    expected["early.ftc"] = expected["tone.ftc"]
    player = HERE.parents[1]
    vgm = player / "formats.twl/vgm"
    dirs = [vgm, player / "engine", player / "formats.twl/common", player / "common", player / "codecs/helix"]
    with tempfile.TemporaryDirectory(dir=WORK) as tmp:
        source, exe = Path(tmp) / "contract.c", Path(tmp) / "contract"
        source.write_text(CONTRACT)
        subprocess.run(["gcc", "-std=gnu11", "-O1", "-g", "-fsanitize=address,undefined",
                        "-fno-sanitize-recover=all", *[f"-I{d}" for d in dirs], source, vgm / "psc.c",
                        "-Wl,--wrap=malloc,--wrap=calloc", "-o", exe], check=True)
        for name, data in fixtures().items():
            path = fixture("check-" + name, data)
            v = subprocess.check_output([exe, path], timeout=10)
            got = trace(v)
            check(got == expected[name], f"{name} {got} vs {expected[name]}")
            if name in ("commands.sqt", "loops.psc", "effects.ftc"):
                # The AY noise phase on random seeks depends on the VGM
                # fast-forward path. Compare against the very same log.
                log = fixture("check-" + name + ".vgm", v)
                check(stress(path, 16) == stress(log, 16), f"{name} native seek")
    return f"{sum(x[0] for x in expected.values())} matched Z80 ticks, cap, padding, cancellation and allocation failure"


def bad_inputs():
    cases = []

    def edit(kind, data, at, patch):
        buf = bytearray(data)
        buf[at:at + len(patch)] = patch
        cases.append((kind, buf))

    for kind, data in (("psc", psc()), ("sqt", sqt()), ("ftc", ftc())):
        for size in (0, 5, 11, 25, 69, len(data) - 1):
            cases.append((kind, data[:size]))
        cases.append((kind, data.ljust(65537, b"\0")))
        cases.append((kind, data + b"02TS"))
        # A renamed VGM must follow the same path on probe and open.
        cases.append((kind, plain_log(kind)))

    a = psc()
    order = word(a, 71)
    # Overlap an ornament with a sample, then start a channel inside it.
    edit("psc", a, 78, struct.pack("<H", word(a, 76) + 76 - 78))
    edit("psc", a, order + 2, struct.pack("<H", word(a, 76) + 77))
    for at, patch in ((0, b"X"), (71, b"\xff\xff"), (73, b"\0"), (74, b"\x4c\0"),
                      (76, b"\xff\xff"), (78, b"\xff\xff"), (order + 1, b"\0"),
                      (order + 2, struct.pack("<H", order)), (order + 6, b"\xff\xff"),
                      (order + 18, struct.pack("<H", order + 1))):
        edit("psc", a, at, patch)
    for row in (b"\x67\x00\x00\xc0", b"\x9f\xc0", b"\xbf\xc0", b"\x6e\x00\xc0",
                b"\x7e\xc0", b"\x66" * 70 + b"\xc0"):
        cases.append(("psc", psc(loop=0, tracks=[(1, row)])))
    cases.append(("psc", psc(loop=0, tracks=[(1, b"\xc0", b"\x7a\x08")])))
    cases.append(("psc", psc(samples=[bytes.fromhex("00 00 00 0f e8 00")])))
    cases.append(("psc", psc(speed=255, loop=0, tracks=[(64, b"\x66\x2d\xff")] * 12)))

    b = sqt(base=0)
    pos = word(b, 8)
    edit("sqt", b, 14, struct.pack("<H", word(b, 12) + 1))
    edit("sqt", b, 16, struct.pack("<H", word(b, 12) + 2))
    for at, patch in ((2, b"\x09\0"), (4, b"\x01\0"), (6, b"\xff\xff"), (8, b"\xff\xff"),
                      (10, struct.pack("<H", pos + 1)), (12, b"\xff\xff"), (16, b"\xff\xff"),
                      (pos, b"\x7f"), (pos + 6, b"\0"), (pos + 14, b"\x01"),
                      (word(b, 12), b"\x1f\x02"), (word(b, 16), b"\x00")):
        edit("sqt", b, at, patch)
    for pattern in ("03 81 a1", "03 2d 82 67", "03 2d be a1", "03 c0 a1", "03 2d c2 f0 a1", "03 2d 70 01 a1"):
        cases.append(("sqt", sqt(patterns=[bytes.fromhex(pattern)], loop=0, order=[(1, 0, 1, 0, 1, 0, 5)])))
    cases.append(("sqt", sqt(patterns=[bytes.fromhex("40 2d 82 af af af ae")],
                             loop=0, order=[(1, 0, 1, 0, 1, 0, 255)] * 12)))

    c = ftc()
    table = word(c, 75)
    # A two-step sample fits the file only by consuming the next ornament.
    edit("ftc", c, word(c, 82) + 2, b"\x01")
    edit("ftc", c, 146, struct.pack("<H", word(c, 82)))
    edit("ftc", c, table + 8, struct.pack("<H", word(c, 82) + 3))
    for at, patch in ((0, b"X"), (51, b"x"), (69, b"\0"), (70, b"\x02"),
                      (75, b"\xff\xff"), (82, b"\xff\xff"), (146, b"\xff\xff"),
                      (212, b"\x80"), (216, b"\x03"), (table, b"\0\0"), (table + 12, b"\0\0"),
                      (word(c, 82) + 1, b"\x01"), (word(c, 146) + 2, b"\xff"),
                      (word(c, table + 2) - 1, b"\x40")):
        edit("ftc", c, at, patch)
    for row in (b"\x00\xf0\0\x80", b"\x00\x1f\x80", b"\x00\xec\x80", b"\xed\x01",
                b"\x00\x38", b"\x2f" * 70 + b"\x80", b"\x80"):
        cases.append(("ftc", ftc(loop=0, patterns=[(row, b"\x30", b"\x30")])))
    cases.append(("ftc", ftc(loop=0, speed=255, patterns=[(b"\x5f" * 23,) * 3])))
    for i, (ext, data) in enumerate(cases):
        path = fixture(f"broken-{i}.{ext}", data)
        for mode in ("info", "probe"):
            run = subprocess.run([SAN, mode, path], capture_output=True, timeout=10)
            check(run.returncode == 2, f"{mode} {path.name}: {run.returncode}, {run.stderr[-500:]}")
    return f"{len(cases)} malformed or unsupported files rejected by both open and probe"


def mutations():
    for name, data in fixtures().items():
        fuzz(fixture("mutation-" + name, data), rounds=40, head=len(data))
    return f"{40 * len(fixtures())} deterministic open/read/seek/close mutations"


def arm():
    # Only uncompressed input is used in the bare ARM decoder harness.
    split = r"""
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
    program = test_stream.arm_program("psc", "vgm_ops", ["vgm"], split)
    if not program:
        return "no ARM compiler or qemu-arm, skipped"
    count = sum(test_stream.arm_equal(program, fixture("arm-" + name, data)) for name, data in fixtures().items())
    return f"{count} ARM samples identical to host"


def cases():
    return [("PSC", lambda: compare_tone("psc")), ("SQT", lambda: compare_tone("sqt")),
            ("FTC", lambda: compare_tone("ftc")), ("effects", effects), ("Z80 and ownership", contract),
            ("invalid", bad_inputs), ("mutations", mutations), ("ARM", arm)]


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit("usage: python3 test_psc.py OUTPUT_DIR")
    target = Path(sys.argv[1])
    target.mkdir(parents=True, exist_ok=True)
    for name, data in fixtures().items():
        (target / name).write_bytes(data)
