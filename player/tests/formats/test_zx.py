"""Generated ZX tracker modules. Run with run.py zx or write fixtures with test_zx.py DIR."""
import gzip
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np

from common import DECODE, HERE, SAN, WORK, check, decode, fuzz, info, stress
from test_vgm import Vgm, save
import test_stream


def pro(version=3, *, tracks=None, order=None, loop=0, speed=5, table=2, minor=7,
        instruments=None, ornaments=None):
    """Assemble relative pointers after writing each record, independently of the loader."""
    if tracks is None:
        if version == 3:
            # The second pattern inherits the first one's line spacing.
            tracks = [(b"\xb1\x0a\xd1\x7d",), (b"\xd1\x7d\x71\xc0",)]
            loop = 1
        elif version == 2:
            tracks = [(b"\x29\xe1\x1f\xad\x70\xe0",)]
        else:
            tracks = [(b"\xba\x61\x71\xb0\x21\xa8\x90\x2d\x80",)]
    order = list(range(len(tracks))) if order is None else order
    if version == 3:
        header = bytearray(201)
        header[:99] = (f"ProTracker 3.{minor} compilation of " + "Cycle check".ljust(32) +
                       " by " + "Test bench".ljust(33)).encode()
        header[99:103] = bytes([table, speed, len(order) & 255, loop])
        ptr, sam, orn, scale = 103, 105, 169, 3
        blank = b"\xb1\x40\xc0"
        instruments = instruments or {1: b"\x00\x01\x01\x8f\x00\x00"}
        ornaments = ornaments or {0: b"\x00\x01\x00"}
    elif version == 2:
        header = bytearray(131)
        header[:3] = bytes([speed, len(order) & 255, loop])
        header[101:] = b"Level check".ljust(30)
        ptr, sam, orn, scale = 99, 3, 67, 1
        blank = b"\x5f\xe0"
        instruments = instruments or {1: b"\x01\x00\x01\xf0\x00"}
        ornaments = ornaments or {0: b"\x01\x00\x00"}
    else:
        header = bytearray(99)
        header[:3] = bytes([speed, len(order) & 255, loop])
        header[69:] = b"Deferred volume".ljust(30)
        ptr, sam, orn, scale = 67, 3, 35, 1
        blank = b"\xf0\x80"
        instruments = instruments or {1: b"\x01\x00\x0f\x80\x00"}
        ornaments = ornaments or {0: bytes(32), 1: bytes([12]) * 32}
    header.extend(i * scale for i in order)
    header.append(255)
    desc = len(header)
    struct.pack_into("<H", header, ptr, desc)
    header.extend(bytes(6 * len(tracks) + 2))

    def append(at, data):
        struct.pack_into("<H", header, at, len(header))
        header.extend(data)

    for number, channels in enumerate(tracks):
        for ch in range(3):
            stream = channels[ch] if ch < len(channels) else blank
            append(desc + 6 * number + 2 * ch, stream + (b"\xff" if version == 1 else b"\0"))
    for group, base in ((instruments, sam), (ornaments, orn)):
        for i, data in group.items():
            append(base + 2 * i, data)
    return bytes(header)


def stc():
    # Named sample, signed ornament and a transposed pattern.
    body = bytearray(27)
    body[0] = 5
    body[7:25] = b"Counter check".ljust(18)
    body += b"\x03" + b"\x0f\x80\x00" * 32 + bytes([8, 24])
    pos = len(body)
    body += bytes([0, 4, 2])
    orn = len(body)
    body += b"\x02" + bytes([254]) * 32
    patterns = len(body)
    body += b"\x04" + bytes(6) + b"\xff"
    for i, track in enumerate((b"\xaa\x63\x72\x2d\x81\x80", b"\xbe\x80", b"\xbe\x80")):
        struct.pack_into("<H", body, patterns + 1 + 2 * i, len(body))
        body += track + b"\xff"
    struct.pack_into("<HHH", body, 1, pos, orn, patterns)
    struct.pack_into("<H", body, 25, len(body))
    return bytes(body)


def effects():
    return pro(speed=4, tracks=[(bytes.fromhex(
        "b1 01 d1 01 7d 01 02 00 "       # Slide by 2 every tick
        "09 05 7d 02 01 06 "             # Two on, one off. Change speed to 6
        "02 71 01 00 00 40 00 "          # Portamento to a lower note
        "08 b9 01 00 7d 01 03 00 "       # Ramp the envelope period
        "b9 01 00 7d b9 01 00 7d "       # Two identical shape writes must retrigger
        "10 02 7d c0"),)], instruments={1: bytes.fromhex("00 01 00 8f 00 00")})


def ensemble():
    return pro(speed=6, tracks=[(
        bytes.fromhex("b1 02 03 04 f1 02 7d 01 01 d0 c0"),
        bytes.fromhex("b1 02 27 d2 c9 71 d0 c0"),
        bytes.fromhex("b1 02 1a 00 68 06 65 b0 d0 c0"),
    )], instruments={
        1: bytes.fromhex("01 03 01 8f 00 00 81 c9 01 00 c1 8a ff ff"),
        2: bytes.fromhex("00 02 03 3f 00 00 07 1c 01 00"),
        3: bytes.fromhex("00 02 02 a8 00 00 3e a8 00 00"),
    }, ornaments={0: b"\x00\x01\x00", 1: bytes.fromhex("01 03 00 0c f4")})


def ramp(step):
    sample = bytes([0, 1, (step & 31) << 1, 0xaf, 0, 0])
    return pro(tracks=[(bytes.fromhex("b1 0a d1 b9 01 00 7d c0"),)], instruments={1: sample})


def slides():
    return pro(2, tracks=[(bytes.fromhex("20 e1 1f 0e fc ad 0c 70 ad 0d dc 00 00 b9 70 e0"),)])


def pair(a, b):
    return a + b + struct.pack("<4sH4sH4s", b"PT3!", len(a), b"PT3!", len(b), b"02TS")


def dual(mirror=False):
    # One order of introduction and one order of alternating six-channel tones.
    def patterns(interval, first, second):
        def bank(notes, end):
            return tuple(bytes([0xb1, interval, 0xd1, n]) + end for n in notes)
        return [bank(first, b""), bank(second, b"\xc0")]

    a = patterns(10, (0x7d, 0x71, 0x71), (0x71, 0x7d, 0x7d))
    b = patterns(10 if mirror else 5, (0x71, 0x7d, 0x71), (0x7d, 0x7d, 0x71))
    if not mirror:
        return pair(pro(tracks=a, loop=1), pro(tracks=b, loop=1, speed=10))
    raw = bytearray(pro(tracks=b + [()] * 44 + a[::-1], order=[47, 46], loop=1))
    raw[98] = 48
    return bytes(raw)


def fixtures():
    return {"tone.pt3": pro(), "effects.pt3": effects(), "voices.pt3": ensemble(),
            "ramp.pt3": ramp(-3), "paired.pt3": dual(), "mirrored.pt3": dual(True),
            "tone.pt2": pro(2), "slides.pt2": slides(), "tone.pt1": pro(1), "tone.stc": stc()}


def fixture(name, data):
    return save(name, data, "zx")


def expected(events, intro=0):
    """Write an AY log straight from the expected physical register settings."""
    v = Vgm("ay")
    v.set(0x74, 1750000)
    time = 0
    old = {}
    for ticks, period, volume, *env in events:
        if time == intro:
            v.mark()
            old.clear()
        regs = {0: period & 255, 1: period >> 8, 7: 8 if volume else 0, 8: volume}
        if not old:
            regs = {**dict.fromkeys(range(13), 0), **regs}
        if env:
            regs.update({11: env[0] & 255, 12: env[0] >> 8})
            if len(env) > 1:
                regs[13] = env[1]
        for reg, value in regs.items():
            if reg == 13 or old.get(reg) != value:
                v.cmd(0xa0, reg, value)
                old[reg] = value
        v.wait(882 * ticks)
        time += ticks
    return v.bytes()


def compare(name, data, events, title, intro=0):
    path = fixture(name, data)
    vgm = fixture(name + ".vgm", expected(events, intro))
    pcm, fields = decode(path)
    ref, _ = decode(vgm)
    probed = info(path, "probe")
    for k in ("title", "artist", "frames", "codec", "channels", "rate"):
        check(probed[k] == fields[k], f"{name}: probe and open disagree on {k}")
    check(fields["title"] == title and int(fields["channels"]) == 2, str(fields))
    check(fields["codec"] == path.suffix[1:].upper(), str(fields))
    if path.suffix.lower() == ".pt3":
        check(fields["artist"] == "Test bench", "PT3 author")
    ticks = 2 * sum(e[0] for e in events) - intro
    rate = int(fields["rate"])
    frames = (ticks * rate + 49) // 50 + 8 * rate
    check(frames == int(fields["frames"]) == len(pcm) == len(ref), f"{name}: length {len(pcm)} vs {frames}")
    check(np.array_equal(pcm, ref), f"{name}: first mismatch at frame {np.flatnonzero((pcm != ref).any(1))[:1]}")
    check(np.abs(pcm.astype("i8")).max() > 10000000, f"{name}: silent")
    seek = stress(path, 18)
    check(seek["moved"] == 0 and seek["compared"] > 80000, str(seek))
    check(seek == stress(vgm, 18), f"{name}: seeking differs from the native log")
    check(seek["ratio"] < 0.005 and seek["worst"] < 0.04, str(seek))
    return f"{len(pcm)} frames match reference VGM, seek ratio {seek['ratio']:.1e}"


def pt3_case():
    # First loop tick repeats the intro note. The loop must write it again after the rest.
    return compare("loop.Pt3", pro(), [(50, 249, 15), (50, 249, 15), (50, 497, 15), (50, 497, 0)],
                   "Cycle check", 50)


def tuning_case():
    # The early and current revisions differ at octave boundaries and in
    # the product of a channel level of 12 and a sample level of 12.
    periods = (
        ((3105, 822, 259, 230, 102, 12), (3106, 823, 259, 231, 103, 12)),
        ((3832, 1021, 318, 284, 126, 15),) * 2,
        ((3390, 898, 283, 252, 112, 14), (3344, 886, 279, 249, 111, 13)),
        ((3290, 871, 275, 245, 109, 13), (3290, 871, 274, 245, 109, 13)),
    )
    for table, revisions in enumerate(periods):
        for i, pitches in enumerate(revisions):
            version = 3 if not i else 7
            name = f"tuning-{table}-{version}"
            src = pro(minor=version, speed=4, table=table, tracks=[(bytes.fromhex("b1 01 d1 cc 50 67 7b 7d 8b af c0"),)],
                      instruments={1: bytes.fromhex("00 01 01 8c 00 00")})
            events = [(4, pitch, 9 + i) for pitch in pitches] + [(4, pitches[-1], 0)]
            pcm, _ = decode(fixture(name + ".pt3", src))
            ref, _ = decode(fixture(name + ".vgm", expected(events)))
            check(np.array_equal(pcm, ref), name)
    return "four pitch tables with PT3.3 and PT3.7 volume laws"


def spacing_case():
    # B still has five lines to wait at the start of the second pattern.
    src = pro(tracks=[(b"\xb1\x0a\xd1\x7d", b"\xb1\x0f\xd1\x71"),
                      (b"\x71\xc0", b"\xb1\x0a\x7d\xc0")], loop=1)
    v = Vgm("ay")
    v.set(0x74, 1750000)
    for i, (ticks, a, b, va, vb) in enumerate(((50, 249, 497, 15, 15), (25, 497, 497, 15, 15),
                                              (25, 497, 249, 15, 15), (25, 497, 249, 0, 15),
                                              (25, 497, 249, 0, 0))):
        if i == 1:
            v.mark()
        mixer = (8 if va else 0) | (16 if vb else 0)
        for reg, val in enumerate((a & 255, a >> 8, b & 255, b >> 8, 0, 0, 0, mixer, va, vb)):
            v.cmd(0xa0, reg, val)
        v.wait(882 * ticks)
    ref, _ = decode(fixture("spacing.vgm", v.bytes()))
    pcm, _ = decode(fixture("spacing.pt3", src))
    check(np.array_equal(pcm, ref), "line spacing at a pattern boundary")
    return f"{len(pcm)} frames match across an unfinished pause"


def pt2_case():
    return compare("level.pt2", pro(2), [(100, 284, 15), (50, 284, 0)], "Level check")


def slides_case():
    events = [(1, period, 15) for period in (284, 280, 276, 272, 268)]
    events += [(5, 264, 15), (6, 284, 15), (1, 248, 15), (1, 212, 15), (1, 176, 15),
               (6, 142, 15), (5, 142, 0)]
    return compare("signed.pt2", slides(), events, "Level check")


def pt1_case():
    return compare("deferred.pt1", pro(1), [(100, 284, 15), (50, 142, 7), (50, 142, 0)], "Deferred volume")


def stc_case():
    return compare("counts.stc", stc(), [(100, 284, 15), (50, 284, 0)], "Counter check")


def effects_case():
    events = [(1, n, 15) for n in (249, 251, 253, 255)]
    events += [(1, 249, v) for v in (15, 15, 0, 15, 15, 0)]
    events += [(1, n, 15) for n in (249, 313, 377, 441, 497, 497)]
    events += [(1, 249, 31, 256, 8)] + [(1, 249, 31, 256 + 3 * i) for i in range(1, 6)]
    events += [(6, 249, 31, 256, 8)] * 2 + [(6, 249, 15), (6, 249, 0)]
    return compare("commands.pt3", effects(), events, "Cycle check")


def ramp_case():
    # Cross both limits of an 8-bit signed accumulator without retriggering.
    results = []
    for step in (-3, 3):
        events = [(1, 249, 31, 256 + step, 8)]
        events += [(1, 249, 31, 256 + i * step) for i in range(2, 51)]
        events += [(50, 249, 0)]
        results.append(compare(f"ramp{step}.pt3", ramp(step), events, "Cycle check"))
    return ", ".join(results)


def dual_case():
    v = Vgm("ay+")
    v.set(0x74, 1750000 | 0x40000000)
    for i, pair_notes in enumerate((((249, 497, 497), (497, 249, 497)),
                                    ((497, 249, 249), (249, 249, 497)))):
        if i:
            v.mark()
        for chip, pitches in enumerate(pair_notes):
            base = chip << 7
            v.cmd(0xa0, base + 7, 56)
            for ch, pitch in enumerate(pitches):
                v.cmd(0xa0, base + ch * 2, pitch & 255)
                v.cmd(0xa0, base + ch * 2 + 1, pitch >> 8)
                v.cmd(0xa0, base + ch + 8, 15)
        v.wait(44100)
    for chip in (0, 128):
        for reg in range(7, 11):
            v.cmd(0xa0, chip + reg, 0)
    v.wait(44100)
    vgm = fixture("six.vgm", v.bytes())
    ref, fields = decode(vgm)
    expected_seek = stress(vgm, 14)
    for mirrored in (False, True):
        path = fixture(f"six-{mirrored}.pt3", dual(mirrored))
        pcm, meta = decode(path)
        check(np.array_equal(pcm, ref), f"two-chip PCM {path}")
        check(meta["frames"] == fields["frames"] == info(path, "probe")["frames"], str(meta))
        check(stress(path, 14) == expected_seek and not expected_seek["moved"], str(expected_seek))
    return f"two PT3 layouts, {len(ref)} frames each match dual AY VGM"


def ensemble_case():
    path = fixture("mix.pt3", ensemble())
    pcm, fields = decode(path)
    check(np.array_equal(pcm, decode(path, DECODE)[0]), "sanitized and optimized versions differ")
    check(len(pcm) == int(fields["frames"]), "ensemble length")
    seek = stress(path, 14)
    # The native AY engine skips noise generator steps while seeking.
    check(seek["moved"] == 0 and seek["compared"] > 80000 and seek["ratio"] < 0.2, str(seek))
    packed = fixture("mix-gzip.pt3", gzip.compress(ensemble(), mtime=0))
    check(np.array_equal(pcm, decode(packed)[0]), "gzip through dio_load")
    return f"three voices, two offsets, noise and envelope, seek ratio {seek['ratio']:.1e}"


def dispatch_case():
    # The first 30 bytes are arbitrary in a Vortex-style PT3. Even a credible
    # VGM length field in the title must not bypass the tracker during probe.
    data = bytearray(pro())
    data[:30] = bytes(30)
    struct.pack_into("<4sII", data, 0, b"Vgm ", len(data) - 4, 0x151)
    struct.pack_into("<I", data, 24, 8820)
    path = fixture("header.PT3", data)
    probe = info(path, "probe")
    check(probe["codec"] == "PT3" and probe["title"] == "Cycle check", str(probe))
    check(probe["frames"] == info(path)["frames"], str(probe))
    for prefix in (b"GYMX", b"\0\0\0\0"):
        data[:4] = prefix
        peer = fixture("prefix.pt3", data)
        check(info(peer, "probe")["frames"] == probe["frames"] == info(peer)["frames"], str(prefix))
    return "three title prefixes select the tracker on probe and open"


def bad_inputs():
    bad = []

    def damage(name, src, at, data):
        b = bytearray(src)
        b[at:at + len(data)] = data
        bad.append((name, b))

    pt3 = pro()
    pt2 = pro(2)
    for item, data in (("pt3", pt3), ("pt2", pt2), ("pt1", pro(1)), ("stc", stc())):
        for n in (0, 15, 47, len(data) - 5):
            if item == "pt1" and n == len(data) - 5:
                n -= 32
            bad.append((f"truncated-{n}.{item}", data[:n]))
    damage("tempo.pt3", pt3, 100, b"\0")
    damage("loop.pt3", pt3, 102, b"\x02")
    damage("order.pt3", pt3, 201, b"\x02")
    damage("no-end.pt3", pt3, 203, b"\x03")
    damage("wave.pt3", pt3, 107, b"\xff\xff")
    damage("ornament.pt3", pt3, 169, b"\xff\xff")
    damage("loop-start.pt3", pt3, struct.unpack_from("<H", pt3, 107)[0], b"\x01")
    damage("track.pt3", pt3, 204, b"\xff\xff")
    damage("mirror.pt3", pt3, 98, b"\x30")
    damage("mirror-order.pt3", dual(True), 201, b"\x90")
    damage("pair-size.pt3", dual(), -12, b"\xff\xff")
    damage("pair-type.pt3", dual(), -10, b"PT2!")
    damage("pair-count.pt3", dual(), -3, b"3")
    bad.append(("pair-loop.pt3", pair(pt3, pt3[:102] + b"\0" + pt3[103:])))
    bad.append(("pair-end.pt3", pair(pro(), pro(tracks=[(b"\xb1\x0a\xd1\x7d",), (b"\xb1\x0a\x71",)], loop=1))))
    bad.append(("nested.pt3", pair(dual(True), pt3)))
    damage("order.pt2", pt2, 131, b"\xfc")
    damage("pointer.pt2", pt2, 99, b"\x01\0")
    damage("sample.pt2", pt2, 5, b"\xff\xff")
    damage("sample.pt1", pro(1), 5, b"\xff\xff")
    damage("ornament.pt1", pro(1), 37, b"\xff\xff")
    damage("order.stc", stc(), 1, b"\xff\xff")
    damage("instrument.stc", stc(), 27, b"\x09")
    for i, row in enumerate((b"\x7d\x06\x71", b"\xb1\x00\x7d", b"\x09\x7d\x00", b"\x03\x7d\x01",
                             b"\x04\x7d\x01", b"\x10\x41\x7d", b"\x01" * 17 + b"\x7d", b"\x20" * 80 + b"\x7d")):
        bad.append((f"command-{i}.pt3", pro(tracks=[(row,)])))
    # Route A to a complete row with incomplete trailing effect arguments.
    broken = bytearray(pt3)
    struct.pack_into("<H", broken, 204, len(broken))
    bad.append(("short-effect.pt3", broken + b"\x02\x7d\x01\x00"))
    bad.append(("excessive.pt3", pro(speed=255, tracks=[(b"\xb1\xff\x7d\xd0\xd0",)])))
    # 153,600 ticks stay within the time limit, but changing both bytes of
    # six divisors at every tick would exceed even the DSi VGM budget.
    dense = pro(speed=150, order=[0] * 256, tracks=[(b"\xb1\x04\xd1\x7d",) * 3],
                instruments={1: bytes.fromhex("00 01 01 cf 01 01")})
    bad.append(("expanded.pt3", pair(dense, dense)))
    for name, raw in bad:
        path = fixture(name, raw)
        for mode in ("info", "probe"):
            run = subprocess.run([SAN, mode, str(path)], capture_output=True, timeout=10)
            check(run.returncode == 2, f"{mode} {name}: {run.returncode}, {run.stderr[-500:]}")
    return f"{len(bad)} malformed modules rejected by both open and probe"


def mutations():
    for name, data in fixtures().items():
        fuzz(fixture("mutate-" + name, data), rounds=40, head=len(data))
    return f"{40 * len(fixtures())} deterministic mutations, open/read/seek/close"


def loader_case():
    # Exercise ownership at byte budgets the high-level decoder never passes.
    wrapper = r"""
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include "zx.h"
#include "tags.h"
static unsigned polls, stop, fail;
static bool poll(void) { return ++polls != stop; }
bool (*decoder_poll)(void) = poll;
void format_tag(track_info_t *info, const char *key, int enc, const void *data, uint32_t n) {}
void *__real_malloc(size_t);
void *__real_calloc(size_t, size_t);
void *__wrap_malloc(size_t n) { return fail == 1 ? NULL : __real_malloc(n); }
void *__wrap_calloc(size_t n, size_t s) { return fail == 2 ? NULL : __real_calloc(n, s); }

int main(int argc, char **argv)
{
    uint8_t data[4096], zero[16] = {0};
    uint32_t size = fread(data, 1, sizeof(data), stdin), need = 1200 * 1024, half = 0;
    assert(size && size < sizeof(data));
    for (unsigned i = 0; i < 7; i++)
    {
        decoder_t d = {.path = argv[1]};
        track_info_t info = {0};
        uint8_t *p = malloc(size), *original = p;
        memcpy(p, data, size);
        uint32_t n = size, limit = need - (i == 2);
        polls = 0;
        stop = i == 3 ? 1 : i == 4 ? half + 1 : 0;
        fail = i >= 5 ? i - 4 : 0;
        bool ok = zx_load(&d, &info, &p, &n, limit);
        fail = 0;
        assert(ok == (i < 2));
        if (ok)
        {
            assert(n >= 129 && n + 16 <= limit && !memcmp(p, "Vgm ", 4));
            assert(p[n - 1] == 0x66 && !memcmp(p + n, zero, 16));
            assert(le32(p + 4) == n - 4 && (le32(p + 0x74) & 0x3fffffff) == 1750000);
            assert(le32(p + 0x18) && le32(p + 0x18) % 882 == 0);
            assert(le32(p + 0x1c) + 0x1c < n && le32(p + 0x20) <= le32(p + 0x18));
            assert(info.codec[0] && polls >= 2 && !(polls & 1));
            if (i) assert(n + 16 == limit);
            else { need = n + 16; half = polls / 2; }
        }
        else
        {
            assert(p == original && n == size && !memcmp(p, data, size));
            assert(d.error[0] && !info.codec[0]);
        }
        free(p);
    }
}
"""
    player = HERE.parents[1]
    vgm = player / "formats.twl/vgm"
    with tempfile.TemporaryDirectory(prefix="zx-loader-", dir=WORK) as tmp:
        exe = Path(tmp) / "loader"
        cmd = ["gcc", "-std=gnu11", "-O1", "-g", "-fsanitize=address,undefined",
               "-fno-sanitize-recover=all", "-fno-omit-frame-pointer", "-Wl,--wrap=calloc,--wrap=malloc",
               f"-I{vgm}", f"-I{vgm.parent}/common", f"-I{player}/engine", f"-I{player}/codecs/helix",
               f"-I{player}/common", str(vgm / "zx.c"), "-x", "c", "-", "-o", str(exe)]
        subprocess.run(cmd, input=wrapper, text=True, check=True)
        for name, data in fixtures().items():
            run = subprocess.run([exe, name], input=data, capture_output=True, timeout=10)
            check(run.returncode == 0, f"{name}: {run.stderr[-900:]}")
    return "exact cap, short cap, padding, cancel either pass, allocation failures"


def arm():
    # Same bare ARM harness as test_vgm. The fixtures here are uncompressed.
    split = """
size_t music_inflate_work(void) { return 0; }
size_t music_inflate(void *w, const uint8_t *s, size_t n, uint8_t *d, size_t c, bool z) { return 0; }
uint8_t *dio_load(decoder_t *d, uint32_t max, uint32_t *size)
{
    if (d->file_size > max) return NULL;
    uint8_t *p = calloc(1, d->file_size + 16);
    d->io_pos = 0;
    if (p) *size = dio_read(d, p, d->file_size);
    return p;
}
"""
    program = test_stream.arm_program("zx", "vgm_ops", ["vgm"], split)
    if not program:
        return "skipped, no ARM compiler or qemu-arm"
    n = sum(test_stream.arm_equal(program, fixture("arm-" + name, data)) for name, data in fixtures().items())
    return f"{n} ARM and host samples equal"


def cases():
    return [("PT3 timing and loop", pt3_case), ("PT2", pt2_case), ("PT1", pt1_case), ("STC", stc_case),
            ("PT3 tuning", tuning_case), ("PT3 spacing", spacing_case),
            ("PT2 slides", slides_case), ("PT3 commands", effects_case), ("PT3 signed envelope", ramp_case),
            ("TurboSound", dual_case), ("channels and gzip", ensemble_case), ("probe", dispatch_case),
            ("invalid", bad_inputs), ("loader", loader_case),
            ("mutations", mutations), ("ARM", arm)]


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit("usage: python3 test_zx.py OUTPUT_DIR")
    target = Path(sys.argv[1])
    target.mkdir(exist_ok=True, parents=True)
    for name, data in fixtures().items():
        (target / name).write_bytes(data)
