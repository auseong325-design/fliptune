"""Small, generated X68000 MDX scores. No music or sample files required."""
import argparse
import os
import struct
import subprocess
from functools import lru_cache
from pathlib import Path
from unittest.mock import patch

import numpy as np

from common import DECODE, SAN, WORK, check, decode, fuzz, info, stress
from test_vgm import OKI_MOVE, Vgm, oki_encode, sine8

END = b"\xf1\0"
PATCH = bytes([0, 7, 8] + [1] * 4 + [127, 127, 127, 8] + [31] * 4 + [0] * 8 + [15] * 4)
INIT = b"\xfd\0\xfb\x80"
TITLE = "試験信号"
CLOCK = 215


def note(key=54, clocks=48):
    """One timer test tone. Key 54 is A4."""
    return bytes((0x80 + key, clocks - 1))


def rest(clocks):
    return bytes((clocks - 1,))


def repeat(count, block, tail=b""):
    if tail:
        block += b"\xf4" + struct.pack(">H", len(tail) + 1) + tail
    return bytes((0xf6, count, 0)) + block + b"\xf5" + struct.pack(">h", -len(block) - 3)


def loop(block):
    return block + b"\xf1" + struct.pack(">h", -len(block) - 3)


def score(parts, bank="", title=TITLE, patches=PATCH, expanded=False, voices_first=False):
    """parts maps channel numbers to complete command streams including F1."""
    n = 16 if expanded else 9
    table = bytearray((n + 1) * 2)
    if voices_first:
        struct.pack_into(">H", table, 0, len(table))
        table += patches
    offsets = {}
    for i in range(n):
        data = parts.get(i, END)
        if data not in offsets:
            offsets[data] = len(table)       # Unused parts often share their F1.
            table += data
        struct.pack_into(">H", table, 2 + i * 2, offsets[data])
    if not voices_first:
        struct.pack_into(">H", table, 0, len(table))
        table += patches
    return title.encode("shift_jis") + b"\r\n\x1a" + bank.encode("shift_jis") + b"\0" + table


def save(name, data):
    path = WORK / "mdx" / name
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)
    return path


def ticks(*sections):
    # X68000 OPM timer B, rounded once over all changes of tempo.
    total = sum(count * (256 - value) for count, value in sections)
    return (total * 1024 * 44100 + 2000000) // 4000000


def play(path, expected, title=TITLE, fade=0):
    pcm, fields = decode(path)
    rate = int(fields["rate"])
    frames = (expected * rate + 44099) // 44100 + fade * rate
    check(len(pcm) == int(fields["frames"]) == frames, f"{path.name}: length {len(pcm)} expected {frames}")
    check(fields["codec"] == "MDX" and fields["title"] == title, f"{path.name}: {fields}")
    check(fields["channels"] == "2" and fields["bits"] == "16", f"{path.name}: format {fields}")
    for probe in (info(path, "probe"), info(path, tool=DECODE)):
        for key in ("codec", "title", "channels", "frames", "bits", "rate"):
            check(fields[key] == probe[key], f"{path.name} {key}: {fields[key]} vs {probe[key]}")
    return pcm.astype("f8") / 65536, rate


def frequency(part, rate):
    n = 1 << 18
    spectrum = np.fft.rfft((part - part.mean()) * np.hanning(len(part)), n)
    return np.argmax(np.abs(spectrum)) * rate / n


def tone(pcm, rate, begin, end, side, hz, threshold=100):
    part = pcm[int(begin * rate):int(end * rate), side]
    strength = np.std(part)
    if not hz:
        # After a hard ADPCM stop only the rack's DC filter may ring down.
        residue = np.diff(part) + part[:-1] / 2048
        check(np.max(np.abs(part)) < 512 and np.max(np.abs(residue)) < 1.01,
              f"{begin:.3f}s, side {side}: signal after stop, RMS {strength:.1f}")
        return
    measured = frequency(part, rate)
    check(strength > threshold and abs(measured / hz - 1) < .004,
          f"{begin:.3f}s, side {side}: {measured:.2f} Hz, expected {hz:.2f}, RMS {strength:.1f}")


def seeking(path, seconds=4, tolerance=1e-3):
    result = stress(path, seconds)
    check(result["compared"] > 1000 and result["moved"] == 0 and result["ratio"] < tolerance, f"{path.name}: {result}")
    return f"seek ratio {result['ratio']:.1e}"


def reference_fm():
    # Independent VGM with an OPM patch, 4 MHz, KC G4 plus five fine steps.
    duration = ticks((96, 200))
    v = Vgm("opm")
    v.set(0x30, 4000000)
    v.cmd(0x54, 0x20, 0xc7)
    for slot in range(4):
        for base, val in ((0x40, 1), (0x60, 8 if slot == 3 else 127), (0x80, 31), (0xa0, 0), (0xc0, 0), (0xe0, 15)):
            v.cmd(0x54, base + slot * 8, val)
    v.cmd(0x54, 0x28, 0x48).cmd(0x54, 0x30, 20).cmd(0x54, 8, 64).wait(duration).cmd(0x54, 8, 0)
    want = decode(save("reference.vgm", v.bytes()))[0]
    titles = ((False, TITLE), (True, "Vgm header collision"), (False, "GYMX header collision"))
    for i, (first, title) in enumerate(titles):
        path = save(f"reference-{i}.MdX", score({0: INIT + note(54, 96) + END}, title=title, voices_first=first))
        pcm, rate = play(path, duration, title)
        check(np.array_equal(pcm * 65536, want), "MDX and direct YM2151 register writes differ")
        tone(pcm, rate, .05, .95, 0, 440, 3000)
        check(np.array_equal(pcm[:, 0], pcm[:, 1]), "default pan")
    # A stream can instead drive the OPM directly, with no patch table.
    raw = bytes.fromhex("fe 20 c7 fe 58 01 fe 78 08 fe 98 1f fe f8 0f fe 28 48 fe 30 14 fe 08 40")
    direct = save("registers.mdx", score({0: raw + rest(96) + END}, patches=b""))
    check(np.array_equal(decode(direct)[0], want), "raw OPM register path")
    return f"{len(want)} exact stereo frames, {seeking(path)}"


def timing():
    a = bytes((0xff, CLOCK, 0xfc, 1, 0xf0, 12, 0xf8, 4, 0xf3, 0, 64)) + INIT + note(53, 96)
    a += rest(16) + bytes((0xfe, 0x12, 193, 0xf0, 0, 0xfc, 2, 0xf8, 232)) + note(53, 64) + END
    path = save("timing.mdx", score({0: a}))
    pcm, rate = play(path, ticks((112, CLOCK), (64, 193)))
    tone(pcm, rate, .02, .1, 0, 0)
    tone(pcm, rate, .17, .45, 0, 440)
    tone(pcm, rate, .17, .45, 1, 0)
    tone(pcm, rate, .62, 1.1, 0, 0)
    tone(pcm, rate, 1.25, 1.7, 0, 0)
    tone(pcm, rate, 1.25, 1.7, 1, 440)
    tone(pcm, rate, 1.95, 2.15, 1, 0)
    return seeking(path)


def long_waits():
    # A 256-clock note at timer B=0 needs multiple 65535-sample VGM waits.
    # Follow it with a sweep of single clocks to catch per-event rounding.
    a = INIT + b"\xff\0" + note(54, 256)
    a += b"".join(bytes((0xff, t, 0)) for t in range(256))
    path = save("long.mdx", score({0: a + END}))
    duration = ticks((256, 0), *((1, t) for t in range(256)))
    pcm, rate = play(path, duration)
    tone(pcm, rate, 14, 15, 0, 440)
    tone(pcm, rate, 19, 20, 0, 0)
    return f"{duration} VGM samples, {seeking(path, 26)}"


def explicit_fade():
    path = save("fade.mdx", score({0: INIT + note(54, 24) + b"\xe7\1\1" + loop(note(54, 16))}))
    pcm, rate = play(path, ticks((88, 200)))
    first = np.std(pcm[rate // 10:rate // 4])
    middle = np.std(pcm[rate // 2:rate * 3 // 5])
    last = np.std(pcm[-rate // 10:])
    check(first > 3000 and 20 < middle < first / 4 and last < 3, f"fade levels {first} {middle} {last}")
    return seeking(path)


def channels():
    # Eight FM channels sound at once, with separately controlled sides.
    parts = {i: bytes((0xfd, 0, 0xfb, 0x8c, 0xfc, 1 + i % 2)) + note(54 + (i % 2) * 12, 60) + END for i in range(8)}
    path = save("eight.mdx", score(parts))
    pcm, rate = play(path, ticks((60, 200)))
    tone(pcm, rate, .1, .75, 0, 440)
    tone(pcm, rate, .1, .75, 1, 880)
    levels = np.std(pcm[rate // 10:rate * 3 // 4], axis=0)
    check(np.max(np.abs(pcm)) < 32767 and np.all((7600 < levels) & (levels < 8750)), f"eight-channel mix {levels}")
    return seeking(path)


def repeats():
    inner = repeat(3, note(54, 24), rest(8))
    # The inner F5 targets F6's counter, the outer one the first command.
    inner = inner[:-2] + struct.pack(">h", 2 - len(inner))
    path = save("nested.mdx", score({0: INIT + repeat(2, inner) + END}))
    pcm, rate = play(path, ticks((176, 200)))
    tone(pcm, rate, .06, .28, 0, 440)
    tone(pcm, rate, .40, .44, 0, 0)
    tone(pcm, rate, 1.29, 1.53, 0, 440)
    return seeking(path)


def loops():
    # Different periods, same introduction. The VGM rack plays two passes
    # followed by an eight-second fade. A loop never replays the introduction.
    a = INIT + b"\xfc\1" + rest(12) + loop(note(54, 36))
    b = INIT + b"\xfc\2" + rest(12) + loop(note(66, 12) + rest(6))
    path = save("loop.mdx", score({0: a, 1: b}))
    begin, end = ticks((12, 200)), ticks((48, 200))
    pcm, rate = play(path, 2 * end - begin, fade=8)
    tone(pcm, rate, .02, .13, 0, 0)
    tone(pcm, rate, .2, .43, 0, 440)
    tone(pcm, rate, .2, .32, 1, 880)
    tone(pcm, rate, .75, .82, 0, 440)
    tone(pcm, rate, .75, .82, 1, 880)
    check(np.std(pcm[-rate // 10:]) < 4, "loop fade")
    return seeking(path, 10)


def sync():
    a = INIT + b"\xfc\1\xee\xef\2" + note(54, 36) + END
    b = rest(12) + b"\xef\0" + END
    c = INIT + b"\xfc\2\xee" + note(66, 36) + END
    path = save("sync.mdx", score({0: a, 1: b, 2: c}))
    pcm, rate = play(path, ticks((48, 200)))
    for side, hz in enumerate((440, 880)):
        tone(pcm, rate, .03, .14, side, 0)
        tone(pcm, rate, .24, .61, side, hz)
    return seeking(path)


def bends():
    a = INIT + b"\xf7" + note(54, 16) + b"\xf2\x01\x00" + note(54, 64) + rest(12)
    a += bytes.fromhex("e9 06 ec 02 00 0c 00 80 eb 01 00 08 00 04") + note(54, 64)
    a += bytes.fromhex("ec 80 eb 80 ea 42 33 10 01 00 ea 80 ea 81 fb 0a fa f9 e6 02 0c") + note(54, 32) + END
    path = save("effects.mdx", score({0: a}))
    pcm, rate = play(path, ticks((188, 200)))
    low = frequency(pcm[int(.27 * rate):int(.43 * rate), 0], rate)
    high = frequency(pcm[int(.92 * rate):int(1.09 * rate), 0], rate)
    check(438 < low < 449 and 455 < high < 470, f"portamento {low} to {high}")
    tone(pcm, rate, 1.22, 1.30, 0, 0)
    check(np.std(pcm[int(1.45 * rate):int(2.1 * rate)]) > 500, "LFO muted the tone")
    tone(pcm, rate, 2.30, 2.62, 0, 880)
    return f"{low:.1f} to {high:.1f} Hz, {seeking(path)}"


def square_lfo():
    # A 24-clock half-cycle, +/- one semitone and +/- 12 TL units. The
    # high bit in a *step* is distinct from the single-byte off/on commands.
    a = INIT + bytes.fromhex("fb 90 ec 01 00 18 40 00 eb 01 00 18 f4 00") + note(54, 48)
    a += b"\xec\x80\xeb\x80" + note(54, 24) + b"\xec\x81\xeb\x81" + note(54, 48) + END
    path = save("square.mdx", score({0: a}))
    pcm, rate = play(path, ticks((120, 200)))
    levels = []
    for clock, shift in ((0, 1), (24, -1), (48, 0), (72, 1), (96, -1)):
        t = clock * 56 * 1024 / 4000000
        tone(pcm, rate, t + .05, t + .30, 0, 440 * 2 ** (shift / 12))
        levels.append(np.std(pcm[int((t + .05) * rate):int((t + .30) * rate), 0]))
    for i in (0, 3):
        check(2.6 < levels[i] / levels[2] < 3 and 2.6 < levels[2] / levels[i + 1] < 3,
              f"square wave amplitude {levels}")
    return seeking(path)


@lru_cache(None)
def sample(hz, n=8000):
    # The existing test writer outputs the high nibble first. The PDX
    # path on the X68000 reads the low nibble first.
    raw = oki_encode(sine8(n, 15625 / hz, 1000), OKI_MOVE, True)
    return bytes((x >> 4) | ((x & 15) << 4) for x in raw)


def bank(rows):
    """rows maps absolute sample numbers to generated OKI byte strings."""
    table = bytearray((max(rows) // 96 + 1) * 96 * 8)
    offsets = {}
    for i, data in rows.items():
        if data not in offsets:
            offsets[data] = len(table)
            table += data
        struct.pack_into(">II", table, i * 8, offsets[data], len(data))
    return table


def fixtures(seconds):
    """A short listening set. Repeat identical test pulses at measured frequencies."""
    clocks = round(seconds * 4000000 / (1024 * (256 - CLOCK)))

    def pulses(key):
        block = note(key, 32) + rest(8)
        count, left = divmod(clocks, 40)
        data = b""
        while count:
            n = min(count, 255)
            data += repeat(n, block) if n > 1 else block
            count -= n
        if left:
            data += note(key, min(left, 32))
            if left > 32:
                data += rest(left - 32)
        return data + END

    tempo = bytes((0xff, CLOCK))
    fm = {i: tempo + bytes((0xfd, 0, 0xfb, 0x8c, 0xfc, 1 + i % 2)) + pulses(54 + i % 2 * 12) for i in range(8)}
    both = {0: tempo + INIT + b"\xfc\1" + pulses(54), 8: b"\xfc\2" + pulses(1)}
    dual = {0: b"\xe8" + tempo + END, 8: b"\xfc\1" + pulses(1), 15: b"\xfc\2" + pulses(2)}
    return {"MDXTEST.PDX": bank({1: sample(512), 2: sample(896)}),
            "FM8.MDX": score(fm, title="MDX - eight FM channels"),
            "FMPCM.MDX": score(both, title="MDX - FM and ADPCM", bank="MDXTEST"),
            "PCM2.MDX": score(dual, title="MDX - dual ADPCM", bank="MDXTEST.PDX", expanded=True, patches=b"")}


def listening_set():
    files = fixtures(2)
    for name, data in files.items():
        save(f"tones/{name}", data)
    for name, pair in (("FM8.MDX", (440, 880)), ("FMPCM.MDX", (440, 512)), ("PCM2.MDX", (512, 896))):
        path = WORK / "mdx" / "tones" / name
        pcm, fields = decode(path)
        rate = int(fields["rate"])
        check(abs(len(pcm) / rate - 2) < .006, f"{name} duration")
        pcm = pcm.astype("f8") / 65536
        for side, hz in enumerate(pair):
            tone(pcm, rate, .04, .29, side, hz)
    return "FM8, FMPCM and PCM2"


def pdx_rates():
    # A large unreferenced row should neither count against the conversion
    # limit nor require loading this entire bank beside the MDX and the VGM.
    save("rates.PDX", bank({3: sample(512), 35: sample(512), 88: bytes(4 << 20)}))
    p = b"".join(bytes((0xed, mode, 0xfc, 1 + mode % 2)) + note(35 if mode & 1 else 3, 32) + rest(8)
                 for mode in range(5))
    path = save("rates.mdx", score({8: p + END}, bank="rates", patches=b""))
    pcm, rate = play(path, ticks((200, 200)))
    for mode, ratio in enumerate((1 / 4, 1 / 3, 1 / 2, 2 / 3, 1)):
        at = mode * 40 * 56 * 1024 / 4000000
        tone(pcm, rate, at + .04, at + .40, mode & 1, 512 * ratio)
        tone(pcm, rate, at + .04, at + .40, 1 - (mode & 1), 0)
        tone(pcm, rate, at + .48, at + .54, mode & 1, 0)
    return seeking(path)


def expanded():
    # The second byte of Shift-JIS ソ is 0x5c. Only examine path
    # separators after decoding the complete name.
    save("ソロ.pdx", bank({3: sample(512), 98: sample(896)}))
    a = b"\xe8" + INIT + rest(40) + note(54, 32) + END
    p = b"\xfc\1" + note(3, 32) + END
    w = b"\xfd\1\xfc\2" + note(2, 32) + END
    path = save("expanded.mdx", score({0: a, 8: p, 15: w}, bank="ソロ.PDX", expanded=True))
    pcm, rate = play(path, ticks((72, 200)))
    tone(pcm, rate, .05, .40, 0, 512)
    tone(pcm, rate, .05, .40, 1, 896)
    for side in range(2):
        tone(pcm, rate, .49, .54, side, 0)
        tone(pcm, rate, .62, .98, side, 440)
    return seeking(path)


def overlap():
    save("overlap.pdx", bank({0: sample(512, 6000), 1: sample(768), 2: sample(896)}))
    p = b"\xfc\1" + note(0, 16) + END
    q = b"\xfc\2" + note(1, 32) + END
    r = rest(8) + b"\xfc\1" + note(2, 32) + END
    path = save("overlap.mdx", score({0: b"\xe8" + END, 8: p, 9: q, 10: r}, bank="overlap.pdx",
                                     patches=b"", expanded=True))
    pcm, rate = play(path, ticks((40, 200)))
    tone(pcm, rate, .02, .10, 0, 512)
    # The old P note expires at .229 s. It must not turn off the new R note.
    tone(pcm, rate, .27, .42, 0, 896)
    tone(pcm, rate, .27, .42, 1, 768)
    return seeking(path)


def rejected(path, mode="info", **env):
    run = subprocess.run([SAN, mode, str(path)], env={**os.environ, **env}, capture_output=True,
                         timeout=10, text=True, errors="replace")
    check(run.returncode == 2 and ("open failed:" in run.stderr or "probe failed" in run.stderr),
          f"{path.name}: expected rejection, exit {run.returncode} {run.stderr[-400:]} {run.stdout[:120]}")


def sidecars():
    p = note(1, 32) + END
    fm = INIT + note(54, 32) + END
    expected = decode(save("alone.mdx", score({0: fm})))[0]
    valid = bank({1: sample(512)})
    save("outside.pdx", valid)
    for i, name in enumerate(("absent", "../outside", "..\\outside", "sd:/outside", "sub/../outside.pdx")):
        path = save(f"sub/missing-{i}.mdx", score({0: fm, 8: p}, bank=name))
        check(np.array_equal(expected, decode(path)[0]), f"FM-only fallback for {name}")
        rejected(save(f"sub/unsafe-{i}.mdx", score({8: p}, bank=name, patches=b"")))
    # Only a bank copied before USB takes the slot may be used from RAM.
    path = save("buffered.mdx", score({8: p}, bank="outside", patches=b""))
    check(int(info(path)["frames"]) > 1000, "ordinary PDX file")
    rejected(path, IN_PARTS="solo")
    with patch.dict(os.environ):
        os.environ.pop("IN_PARTS", None)
        disk = decode(path)[0]
        os.environ["IN_PARTS"] = "1"
        check(np.array_equal(disk, decode(path)[0]), "USB copy with the same PDX")
    bad = save("broken.mdx", score({8: p}, bank="bad", patches=b""))
    for off, n in ((0, 0), (1, 128), (767, 1), (768, 0xffffffff), (0xffffff80, 0xff), (len(valid) - 1, 2)):
        damaged = bytearray(valid)
        struct.pack_into(">II", damaged, 8, off, n)
        save("bad.pdx", damaged)
        rejected(bad)
    save("bad.pdx", valid[:700])
    rejected(bad)


def budget():
    # Use the actual chip player's limit. Two references would overflow it
    # if the converter copied the same PDX region once per name.
    rate = int(info(save("rate.mdx", score({0: INIT + note() + END})))["rate"])
    cap = (1200 if rate == 32728 else 3700) * 1024
    data = sample(512).ljust(cap // 2 + 1, b"\0")
    save("shared.pdx", bank({1: data, 2: data}))
    path = save("shared.mdx", score({8: note(1, 16) + note(2, 16) + END}, bank="shared", patches=b""))
    pcm, rate = play(path, ticks((32, 200)))
    tone(pcm, rate, .03, .18, 0, 512)
    tone(pcm, rate, .26, .42, 0, 512)
    # The same score with two distinct ranges must not write past the cap.
    save("distinct.pdx", bank({1: data, 2: data[:-1] + b"\1"}))
    bad = save("distinct.mdx", score({8: note(1, 16) + note(2, 16) + END}, bank="distinct", patches=b""))
    rejected(bad)
    rejected(bad, "probe")
    return f"{cap // 1024} KiB, shared accepted, distinct rejected"


def malformed():
    normal = score({0: INIT + note() + END})
    base = normal.index(b"\x1a\0") + 2
    files = [b"", b"not an MDX file", b"\r\n\x1a" + b"x" * 512, normal[:base + 19], normal[:-1]]
    for at, offset in ((0, 0xffff), (2, 19), (4, 0xffff), (6, 0)):
        damaged = bytearray(normal)
        struct.pack_into(">H", damaged, base + at, offset)
        files.append(damaged)
    for bad in (b"\xff", b"\xea\x01", b"\xec\x02\x01", b"\xe7\x04" + END,
                b"\xe0" + END, b"\xfd\x7f" + note() + END, b"\xf1\xff\xff",
                note() + b"\xf1\xff\xfc", loop(b"\xfc\x03"), b"\xef\x10" + END,
                b"\xee" + END, b"\xf5\xff\xfb" + END, b"\xf4\0\0" + END,
                b"\xf6\x02\0" + note() + b"\xf5\xfe\xfe" + END, b"\xf6\2\0" * 9 + note() + END,
                INIT * 64 + note() + END,
                repeat(255, repeat(255, b"\xfa")) + END,
                repeat(255, repeat(255, INIT + note(54, 1))) + END,
                repeat(255, repeat(255, rest(128))) + END):
        files.append(score({0: INIT + bad}))
    for i, data in enumerate(files):
        path = save(f"invalid/{i}.mdx", data)
        rejected(path)
        rejected(path, "probe")
    return f"{len(files)} damaged, oversized or non-progressing scores"


def damaged():
    # common.fuzz writes beside WORK itself. Put the generated bank there
    # too, so mutations that spare the name also exercise the stream path.
    (WORK / "mdx-fuzz.pdx").write_bytes(bank({1: sample(512)}))
    a = INIT + repeat(3, b"\xf2\1\0" + note(54, 28), rest(8)) + END
    p = b"\xfc\1" + note(1, 25) + rest(8) + note(1, 25) + END
    path = save("mutate.mdx", score({0: a, 8: p}, bank="mdx-fuzz", expanded=True))
    fuzz(path, 96)
    return "96 deterministic mutations"


def cases():
    return [("YM2151 registers and titles", reference_fm), ("tempo, gate, delay, detune and pan", timing),
            ("long waits and fractional time", long_waits), ("extended fade", explicit_fade),
            ("all eight FM parts", channels), ("nested repeats and last pass", repeats),
            ("loop and fade", loops), ("inter-channel sync", sync), ("portamento and LFO", bends),
            ("signed square LFO depth and restart", square_lfo),
            ("five PDX rates and alias rows", pdx_rates), ("EX-PCM and bank select", expanded),
            ("three PCM requests", overlap), ("PDX names, USB and invalid rows", sidecars),
            ("PDX memory budget", budget), ("bad input and expansion limits", malformed), ("mutations", damaged),
            ("listening set", listening_set)]


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description="Generate three MDX test signals and their shared PDX bank.")
    parser.add_argument("directory", type=Path)
    parser.add_argument("--seconds", type=int, default=8)
    args = parser.parse_args()
    if not 1 <= args.seconds <= 600:
        parser.error("duration must be between 1 and 600 seconds")
    args.directory.mkdir(parents=True, exist_ok=True)
    for name, data in fixtures(args.seconds).items():
        path = args.directory / name
        path.write_bytes(data)
        print(path)
