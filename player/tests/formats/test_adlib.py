"""Synthetic AdLib test signals. Run with run.py adlib, or give a directory
to this script to export the five one-tone fixtures without invoking a player."""
import struct
import subprocess
import sys
from functools import partial
from pathlib import Path

import numpy as np

from common import DECODE, SAN, WORK, check, decode, fuzz, info, stress

PIT = 1193182
CLOCK = 3579545
# A sustained, almost unmodulated sine, with fast attack and release.
PATCH = bytes([0x21, 0x21, 0, 63, 0xf0, 0xf0, 15, 15, 0, 0, 0])
RAD = b"RAD by REALiTY!!"
TONE = bytes([0x21, 0, 0xf0, 15, 0])
MOD = bytes([0x21, 63, 0xf0, 15, 0])


def le(value):
    return struct.pack("<H", value)


def rad(patterns=None, orders=(0,), speed=5):
    # Pattern 0 uses instrument 17, with its high bit stored in the note byte.
    if patterns is None:
        patterns = [[0, 0x88, 0xc9, 0x10, 0x8a, 0x88, 15, 13, 0]]
    head = RAD + bytes([0x10, 128 | speed]) + b"Tone\x03test\x01ignored\0"
    head += bytes([17]) + PATCH + bytes([0, len(orders), *orders])
    table = bytearray(64)
    body = bytearray()
    for i, p in enumerate(patterns):
        if p:
            struct.pack_into("<H", table, 2 * i, len(head) + 64 + len(body))
            body.extend(p)
    return head + table + body


def rad2(algorithm=0, pattern=None):
    if pattern is None:
        pattern = [0, 0xe8, 0x49, 127, 0x8a, 0xd8, 15, 13, 0]
    head = RAD + bytes([0x21, 32 | 4]) + le(100) + b"Tone 2\0"
    ins = bytes([127, 3]) + b"Sin" + bytes([algorithm, 0, 0, 64]) + TONE + MOD + bytes(10)
    return head + ins + bytes([0, 1, 99, 99]) + le(len(pattern)) + bytes(pattern) + b"\xff\xff"


def hsc(events=None, orders=(0,), channel=8):
    if events is None:
        events = [(0, 57, 0), (10, 127, 1)]
    bank = bytearray(1536)
    bank[12 * channel:12 * channel + 11] = PATCH
    bank[12 * 127:12 * 127 + 11] = PATCH
    pattern = bytearray(1152)
    for row, key, effect in events:
        struct.pack_into("BB", pattern, row * 18 + channel * 2, key, effect)
    return bytes(bank) + bytes(orders).ljust(51, b"\xff") + pattern


def rix(events=None, drums=False):
    if events is None:
        # The first delay ends between ticks. The next two consume its remainder.
        events = [0x9800, 0xb87f, 0xc845, 1, 337, 642, 0xc800, 98]
    header = struct.pack("<HB5xH2xH6x", 0x55aa, int(drums), 20, 84)

    def operator(tl):
        return struct.pack("<13H", 0, 1, 0, 15, 0, 1, 0, 15, tl, 0, 0, 0, 1)

    patch = operator(0 if drums else 63) + operator(0) + bytes(12)
    return header + patch + b"".join(map(le, [*events, 0x8000]))


def lds(events=None, period=17045, speed=6, delay=0, transpose=0, effects=b"", rows=16):
    if events is None:
        events = [0x4500, 0x8008, 0xfb00, 0xfc00]
    header = struct.pack("<BHBB8xBBH", 0, period, speed, rows, delay, 0, 1)
    patch = (TONE + MOD + bytes([0]) + effects).ljust(46, b"\0")  # LDS stores gain, not TL
    empty = struct.pack("<HB", 2 * len(events), 0)
    order = empty * 8 + struct.pack("<HB", 0, transpose)
    return header + patch + le(1) + order + le(0) + b"".join(map(le, [*events, 0x80ff]))


def fixtures():
    return {"Adlib-1.rad": rad(), "Adlib-2.RAD": rad2(), "Adlib.hsc": hsc(), "Adlib.rix": rix(), "Adlib.lds": lds()}


def save(name, data):
    path = WORK / "adlib" / name
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)
    return path


def vgm(total, start, stop, fnum):
    """An independent YM3812 log. All five fixtures use channel 8."""
    head = bytearray(256)
    head[:4] = b"Vgm "
    for offset, value in ((8, 0x171), (0x18, total), (0x34, 204), (0x50, CLOCK)):
        struct.pack_into("<I", head, offset, value)
    body = bytearray()

    def wait(n):
        while n:
            span = min(n, 65535)
            body.extend(b"\x61" + le(span))
            n -= span

    wait(start)
    for reg, value in [(1, 32), (0x32, 0x21), (0x35, 0x21), (0x52, 63), (0x55, 0),
                       (0x72, 0xf0), (0x75, 0xf0), (0x92, 15), (0x95, 15), (0xc8, 0),
                       (0xa8, fnum & 255), (0xb8, 0x30 | (fnum >> 8))]:
        body.extend([0x5a, reg, value])
    wait(stop - start)
    body.extend([0x5a, 0xb8, 0x10 | (fnum >> 8)])
    wait(total - stop)
    body.append(0x66)
    struct.pack_into("<I", head, 4, len(head) + len(body) - 4)
    return bytes(head + body)


def pit(ticks, period=65536):
    return ticks * 44100 * period // PIT


def signal(name):
    data = fixtures()[name]
    path = save(name, data)
    total, start, stop, fnum = 48510, 0, 44100, 577
    if path.suffix == ".hsc":
        total, stop = pit(22), pit(20)
    elif path.suffix == ".rix":
        fnum = 579
    elif path.suffix == ".lds":
        total, start, stop = [pit(t, 17045) for t in (80, 3, 73)]
    pcm, meta = decode(path)
    probed = info(path, "probe")
    rate = int(meta["rate"])
    frames = (total * rate + 44099) // 44100
    check(int(meta["frames"]) == frames == len(pcm), f"duration {meta} vs {frames}")
    check(meta["channels"] == "2" and meta["bits"] == "16", f"format {meta}")
    check(all(meta[k] == probed[k] for k in ("frames", "rate", "channels", "codec", "title")), "probe mismatch")
    if name == "Adlib-1.rad":
        check(meta["title"] == "Tone   test", f"RAD title: {meta['title']!r}")
    ref, _ = decode(save(name + ".vgm", vgm(total, start, stop, fnum)), DECODE)
    check(np.array_equal(ref, pcm), f"direct register log differs at {np.count_nonzero(pcm != ref)} samples")
    mid = pcm[rate // 5:rate * 4 // 5, 0].astype(float)
    check(mid.std() > 1e7, "silent output")
    n = 1 << 18
    hz = np.argmax(abs(np.fft.rfft(mid * np.hanning(len(mid)), n))) * rate / n
    want = CLOCK * fnum / (72 * 65536)
    check(abs(hz - want) < 0.65, f"pitch {hz:.2f} vs {want:.2f}")
    tail = pcm[-rate // 25:, 0].astype(float)
    check(tail.std() < mid.std() / 50, "missing key-off")
    result = stress(path, 2)
    check(result["moved"] == 0 and result["ratio"] < 1e-3 and result["compared"] > 0, f"seek {result}")
    fuzz(path, 24, len(data))
    return f"{frames} frames, {hz:.2f} Hz, direct VGM identical, seek {result['ratio']:.1e}, 24 mutations"


def rendered(name, data, ticks=None):
    path = save(name, data)
    pcm, meta = decode(path)
    check(len(pcm) == int(meta["frames"]) and pcm[:, 0].astype(float).std() > 1e6, f"{name}: empty or short")
    rate = int(meta["rate"])
    if ticks is not None:
        check(len(pcm) == (ticks * rate + 44099) // 44100, f"{name}: got {len(pcm)} at {rate} Hz")
    return pcm[:, 0].astype(float), rate


def effects():
    # Pitch slides and portamento on a held note. Stop partway through the
    # pattern, then skip the first 5 rows (and an instrument event) in the next.
    track = rad([[0, 0x80, 0xc9, 0x10, 2, 0x80, 0, 1, 6, 4, 0x80, 0x49, 3, 6,
                  6, 0x80, 0, 10, 4, 0x87, 0x80, 0, 13, 5],
                 [0, 0x80, 15, 0, 6, 0x80, 0, 12, 64, 0x88, 0x80, 15, 13, 0]], (0, 1))
    pcm, rate = rendered("effects.rad", track, 12 * 4410)
    quiet = pcm[rate * 8 // 10:rate * 9 // 10].std()
    loud = pcm[rate:rate * 108 // 100].std()
    check(quiet < loud / 3, "RAD volume slide or pattern break")
    slow = rad([[0, 0x80, 0xc9, 0x10, 1, 0x80, 0, 15, 2, 0x83, 0x80, 15, 13, 0]], speed=0x43)
    rendered("slow.rad", slow, pit(9))
    # Last instrument, speed change, carrier attenuation, one-tick bend and jump.
    events = [(0, 128, 127), (1, 57, 0xf2), (3, 0, 0x17), (5, 0, 0x27),
              (6, 0, 0xaf), (8, 0, 0xa0), (10, 127, 1)]
    pcm, rate = rendered("effects.hsc", hsc(events, channel=0), pit(32))
    check(pcm[rate:rate * 12 // 10].std() * 8 < pcm[rate // 4:rate // 2].std(), "HSC attenuation")
    # Bend up one semitone, then reduce volume and turn the key off.
    pcm, rate = rendered("effects.rix", rix([0x9000, 0xc045, 420, 0xa0ff, 420, 0xb010, 420, 0xc000, 140]), 63000)

    def peak(x):
        return np.argmax(abs(np.fft.rfft(x * np.hanning(len(x)), 1 << 17))) * rate / (1 << 17)

    a = peak(pcm[rate // 20:rate * 2 // 5])
    b = peak(pcm[rate // 2:rate * 4 // 5])
    check(438 < a < 441 and 462 < b < 467, f"RIX pitch bend {a:.1f} to {b:.1f}")
    check(pcm[rate:rate * 12 // 10].std() * 8 < pcm[:rate // 3].std(), "RIX attenuation")
    kit = [word for ch in range(6, 11) for word in (0x9000 | ch << 8, 0xc03c | ch << 8, 140, 0xc000 | ch << 8, 14)]
    rendered("drums.rix", rix(kit, drums=True), 55 * 630)
    mod = bytes([0, 3, 0, 2, 0x44, 3, 0, 0x48, 0, 0x12, 0, 1])
    words = [0x4400, 0x8002, 0xfe04, 0xf606, 0x4500, 0x8003, 0xfb00, 0xfc00]
    delayed = lds(words, speed=5, delay=4, transpose=1, effects=mod)
    pcm, rate = rendered("effects.lds", delayed, pit(3 + 4 * 6 + 8 * 5, 17045))
    check(np.max(abs(pcm[:rate // 12])) == 0, "LDS channel delay")
    return "row timing, pitch/level, RIX drums, LDS delay and modulation"


def loops():
    # Only an explicit repeated order loops. The engine repeats the section
    # twice, then fades for eight seconds. Test a nonzero intro as well.
    intro = [0, 0x80, 0xc9, 0x10, 0x82, 0x80, 15, 13, 0]
    body = [0, 0x80, 0xc9, 0x10, 0x84, 0x80, 15, 13, 0]
    alternate = [0, 0x80, 0xc9, 0x1d, 4, 0x84, 0x80, 0xc9, 0x1d, 0]
    paths = [
        ("loop.rad", rad([intro, body], (0, 1, 0x81)), (3 + 2 * 5) * 4410),
        ("break-loop.rad", rad([alternate], (0, 0x80)), 2 * 2 * 4410),
        ("loop.hsc", hsc([(0, 57, 0), (3, 127, 1)], (0, 0x80)), 2 * pit(8)),
        ("loop.lds", lds([0x4500, 0x8003, 0xfb00, 0xf900]), 2 * pit(3 + 7 * 7, 17045) - pit(3, 17045)),
    ]
    for name, data, ticks in paths:
        p = save(name, data)
        m = info(p)
        rate = int(m["rate"])
        check(int(m["frames"]) == (ticks * rate + 44099) // 44100 + 8 * rate, f"{name}: bad loop length {m}")
        result = stress(p, 3)
        check(result["moved"] == 0 and result["ratio"] < 1e-3, f"{name}: {result}")
    return "4 explicit loops, intro, duration, fade and random seeks"


def changed(data, at, value):
    edit = bytearray(data)
    edit[at:at + len(value)] = value
    return bytes(edit)


def damaged():
    minimal = rad()
    # 64 rows, nine simultaneous slides, 128 orders. Expanded commands
    # exceed both file limits even though the source fits in three KiB.
    dense = bytearray()
    for row in range(64):
        dense.append(row | (128 if row == 63 else 0))
        for ch in range(9):
            dense.extend([ch | (128 if ch == 8 else 0), 0xc9, 0x11, 1])
    bad = {
        "signature.rad": changed(minimal, 0, b"Bad"),
        "version.rad": changed(minimal, 16, b"\x20"),
        "text.rad": minimal[:18] + b"no terminator" * 700,
        "header.rad": changed(minimal, len(minimal) - 9 - 64, le(1)),
        "channel.rad": rad([[0x80, 0x89, 0xc9, 0x10]]),
        "dup.rad": rad([[0x80, 0, 0xc9, 0x10, 0x80, 0xc9, 0x10]]),
        "missing.rad": rad([[0x80, 0x80, 0x49, 0x10]]),
        "unsorted.rad": rad([[1, 0x80, 0xc9, 0x10, 0x80, 0x80, 15, 0]]),
        "effect.rad": rad([[0x80, 0x80, 0xc9, 0x1f, 0]]),
        "cycle.rad": rad(orders=(0x81, 0x80)),
        "expansion.rad": rad([dense], (0,) * 128, 17),
        "bpm.rad": changed(rad2(), 18, le(0)),
        "four-op.rad": rad2(2),
        "riff.rad": rad2(128),
        "midi.rad": rad2(7),
        "rows.rad": rad2(pattern=[0xc0, 0xe0, 0x49, 127]),
        "bank.rad": rad2(pattern=[0x80, 0xe0, 0x49, 255]),
        "empty.hsc": bytes(2739),
        "order.hsc": hsc(orders=(1,)),
        "cycle.hsc": hsc(orders=(0x80,)),
        "key.hsc": hsc([(0, 57, 0), (1, 97, 0)]),
        "patch.hsc": hsc([(0, 128, 255), (1, 57, 0)]),
        "header.rix": changed(rix(), 8, le(19)),
        "offset.rix": changed(rix(), 12, le(0xfffe)),
        "patch.rix": rix([0x9001, 0xc045, 100]),
        "mode.rix": rix([0x9900, 0xc945, 100]),
        "unloaded.rix": rix([0xc045, 140]),
        "late.rix": rix([140, 0x9000, 0xc045]),
        "eof.rix": rix()[:-2],
        "trailing.rix": rix() + b"\0\0",
        "burst.rix": rix([0x9000, 0xc045] + [0xb000, 0xb07f] * 300 + [140]),
        "long.rix": rix([0x9000, 0xc045] + [65535] * 60),
        "tempo.lds": lds(period=0),
        "bank.lds": changed(lds(), 15, le(65535)),
        "odd.lds": changed(lds(), 65, le(1)),
        "offset.lds": changed(lds(), 65, le(0xfffe)),
        "sample.lds": changed(lds(), 92, le(1)),
        "patch.lds": lds([0x4501, 0xfc00]),
        "level.lds": lds([0x4500, 0xff7f, 0xfc00]),
        "jump.lds": lds([0x4500, 0xf901]),
        "arpeggio.lds": lds(effects=bytes(9) + b"\x0f"),
    }
    for name, data in fixtures().items():
        for count in (1, 16, len(data) // 2, len(data) - 1):
            bad[f"cut-{count}-{name}"] = data[:count]
    for name, data in bad.items():
        path = save("bad/" + name, data)
        for mode in ("info", "probe"):
            out = subprocess.run([SAN, mode, str(path)], capture_output=True, timeout=5)
            check(out.returncode == 2 and b"failed" in out.stderr, f"{mode} {name}: {out.returncode} {out.stderr[-240:]}")
    return f"{len(bad)} rejected at both probe and open"


def cases():
    return [(name, partial(signal, name)) for name in fixtures()] + [
        ("effects", effects), ("order loops", loops), ("bad files", damaged)]


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit("usage: python3 test_adlib.py OUTPUT_DIRECTORY")
    out = Path(sys.argv[1])
    out.mkdir(parents=True, exist_ok=True)
    for filename, blob in fixtures().items():
        with (out / filename).open("xb") as stream:
            stream.write(blob)
