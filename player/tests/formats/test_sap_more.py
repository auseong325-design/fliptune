"""Synthetic SAP register dumps, SoftSynth timers, legacy M calls and COVOX.

Run with python3 run.py sap_more. Inputs are left in FORMAT_WORK/sap_more.
The only 6502 code used here is assembled below or by test_gme's fixture writer.
"""
import struct
import subprocess

import numpy as np

from common import DECODE, SAN, WORK, check, decode, fuzz, info, stress
from test_gme import asm, pitch, pokey, sap, song

PAL, NTSC, LINE = 1773447, 1789773, 114


def save(name, data):
    path = WORK / "sap_more" / (name + ".sap")
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)
    return path


def render(path):
    """Compare metadata through the short probe, open and the actual PCM."""
    pcm, tags = decode(path)
    probe = info(path, "probe")
    check(probe["codec"] == tags["codec"] == "SAP" and probe["frames"] == tags["frames"], f"{path}: {probe} vs {tags}")
    check(int(tags["frames"]) == len(pcm) and pcm.shape[1] == 2, f"{path}: {tags} vs {pcm.shape}")
    check(np.array_equal(pcm, decode(path, DECODE)[0]), f"{path}: optimized and sanitizer builds disagree")
    return pcm.astype("f8") / 65536, int(tags["rate"])


def tone(signal, rate, expected, rms):
    got, level = pitch(signal, rate), np.std(signal)
    check(abs(got - expected) < max(0.12, 0.002 * expected), f"pitch {got:.3f}, expected {expected:.3f}")
    check(abs(level / rms - 1) < 0.05, f"RMS {level:.1f}, expected about {rms}")
    check(np.max(np.abs(signal)) < 32767, "clipping")
    return f"{got:.2f} Hz"


def seeks(path, seconds=5):
    r = stress(path, seconds)
    check(r["moved"] == 0 and r["compared"] > 50000 and r["ratio"] < 0.002, f"{path}: seek {r}")
    return r["ratio"]


def row(divisor, channel=0, volume=15):
    data = bytearray(9)
    data[2 * channel:2 * channel + 2] = bytes((divisor - 1, 0xa0 | volume))
    return bytes(data)


def dump(data, *tags, eol=b"\r\n", marker=None):
    header = ["SAP", 'AUTHOR "Test Source"', 'NAME "Registers"', "TYPE R", *tags]
    return eol.join(t.encode() for t in header) + eol + (eol if marker is None else marker) + data


def registers():
    """Switch dividers and voices. Both chips must update at the same scanline."""
    ticks, lines = 320, 39
    # Second chip uses the joined 1+2 channels in 1.79 MHz mode, word + 7 clocks.
    pair = struct.pack("9B", 0x5d, 0, 0x05, 0xaa, 0, 0, 0, 0, 0x50)
    body = (row(72) + pair) * ticks + (row(48, 3) + row(90, 2, 10)) * ticks
    path = save("r-stereo", dump(body, "NTSC", "STEREO", f"FASTPLAY {lines}"))
    pcm, rate = render(path)
    frames = 2 * ticks * LINE * lines * rate // NTSC
    check(len(pcm) == frames, f"{len(pcm)} vs {frames}")
    tags = info(path, "probe")
    check((tags["title"], tags["artist"], tags["songs"]) == ("Registers", "Test Source", "1"), f"{tags}")
    a, b = [p[rate // 8:-rate // 8] for p in np.array_split(pcm, 2)]
    got = [tone(a[:, 0], rate, NTSC / (56 * 72), 6132), tone(a[:, 1], rate, NTSC / (2 * (0x55d + 7)), 4088),
           tone(b[:, 0], rate, NTSC / (56 * 48), 6132), tone(b[:, 1], rate, NTSC / (56 * 90), 4088)]
    return f"{frames} frames, {', '.join(got)}, seek ratio {seeks(path):.1e}"


def timing():
    """Silence is data, including a gap well beyond the program player's silence limit."""
    silent = bytes(9)
    path = save("r-gaps", dump(silent * 24 + row(72) * 40 + silent * 330 + row(48, 1) * 40 + silent * 12))
    pcm, rate = render(path)

    def at(tick):
        return tick * 312 * LINE * rate // PAL

    check(len(pcm) == at(446), f"wrong end {len(pcm)} vs {at(446)}")
    start = np.flatnonzero(abs(pcm[:, 0]) > 1000)[0]
    check(at(24) <= start < at(24) + 16, f"wrong onset {start} vs {at(24)}")
    check(np.array_equal(pcm[:, 0], pcm[:, 1]) and abs(pcm[at(160):at(390)]).max() < 5, "mono or gap")
    tone(pcm[at(30):at(60), 0], rate, PAL / (56 * 72), 6132)
    tone(pcm[at(400):at(430), 0], rate, PAL / (56 * 48), 6132)
    # Both header terminators, LF-only lines, bytes that look like a terminator in the payload.
    data = (b"\r\n\xff\xff" + bytes(5)) + row(72) * 50
    for i, (eol, marker) in enumerate(((b"\n", None), (b"\r\n", b"\xff\xff"))):
        pcm, _ = render(save(f"r-boundary-{i}", dump(data, "NTSC", eol=eol, marker=marker)))
        check(len(pcm) == 51 * 262 * LINE * rate // NTSC, f"NTSC length {len(pcm)}")
        tone(pcm[rate // 4:, 0], rate, NTSC / (56 * 72), 6132)
    # A single interval can be much shorter than one millisecond.
    for lines in (1, 32767):
        pcm, _ = render(save(f"r-one-{lines}", dump(silent, f"FASTPLAY {lines}")))
        check(len(pcm) == lines * LINE * rate // PAL and not pcm.any(), f"one row {lines}: {len(pcm)}")
    return f"{at(446)} frames, first signal at {start}, seek ratio {seeks(path, 10):.1e}"


def limits():
    """A recording ends at its last row even with longer TIME and playlist metadata."""
    body = row(72) * 120
    for i, extra in enumerate(("TIME 0:00.375", "TIME 2:15", "TIME 0:00.2 LOOP")):
        pcm, rate = render(save(f"r-time-{i}", dump(body, extra)))
        expected = (375 * rate // 1000) if i == 0 else (120 * 312 * LINE * rate // PAL)
        check(len(pcm) == expected, f"{extra}: {len(pcm)} vs {expected}")
    path = save("r-playlist", dump(body))
    path.with_suffix(".m3u").write_text(f"{path.name}::SAP,1,Dump,4:00,,5\n")
    pcm, rate = render(path)
    check(len(pcm) == 120 * 312 * LINE * rate // PAL, f"playlist length {len(pcm)}")
    # A large capture must not inherit the default 150 second program limit.
    path = save("r-long", dump(row(64) * 9000))
    for mode in ("info", "probe"):
        check(int(info(path, mode)["frames"]) == 9000 * 312 * LINE * rate // PAL, f"long file {mode}")


def boundaries():
    """Split the last CRLF at the probe limit. Seek immediately on open, also at and past EOF."""
    padding = "REM " + "x" * (4097 - len(dump(b"", "REM ")))
    path = save("r-probe", dump(row(72) * 70, padding))
    pcm, rate = render(path)
    check(len(pcm) == 70 * 312 * LINE * rate // PAL, "split header terminator")
    out = path.with_suffix(".raw")
    for at in (rate // 2, len(pcm) - 19, len(pcm), len(pcm) + 1):
        r = subprocess.run([SAN, "seek", path, str(at), "1000", out], capture_output=True, timeout=10)
        reached = min(at, len(pcm))
        check(r.returncode == 0 and f"seek reached {reached}\n".encode() in r.stderr, f"seek {at}: {r.stderr[-300:]}")
        got = np.fromfile(out, "<i4").reshape(-1, 2) / 65536
        out.unlink()
        ref = pcm[reached:reached + 1000]
        check(got.shape == ref.shape and (not len(got) or np.std(got - ref) < 300), f"seek {at}: {got.shape} vs {ref.shape}")
    # A volume-only channel changes at scanline resolution, with many writes per output block.
    low, high = (bytes((71, control)) + bytes(7) for control in (0x10, 0x1f))
    rows = (low * 8 + high * 8) * 1024
    pcm, rate = render(save("r-fast", dump(rows, "FASTPLAY 1")))
    return tone(pcm[rate // 4:, 0], rate, PAL / (16 * LINE), 6132)


def block(address, data):
    return struct.pack("<HH", address, address + len(data) - 1) + data


def softsynth(divider=2, fast=None):
    """A running INIT. One POKEY reads the subsong, the other plays the low bit of $B07B.
    The countdown is reloaded only after it reaches zero. Calling PLAYER would mute the first chip.
    """
    code, labels = asm(0x2000,
                       0xaa, 0xbd, 0x00, 0x30, 0x8d, 0x00, 0xd2, 0xa9, 0xaf, 0x8d, 0x01, 0xd2,
                       0xa9, 255, 0x8d, 0x7b, 0xb0, 0xa9, divider, 0x85, 0x45,
                       ":loop", 0xad, 0x7b, 0xb0, 0x29, 1, 0x0a, 0x0a, 0x0a, 0x09, 0x10, 0x8d, 0x11, 0xd2,
                       0xa5, 0x45, 0xd0, "~wait", 0xa9, divider, 0x85, 0x45,
                       ":wait", 0x8d, 0x0a, 0xd4, 0x4c, "loop",
                       ":player", 0xa9, 0, 0x8d, 0x01, 0xd2, 0x60)
    tags = ["SAP", "TYPE S", "STEREO", "SONGS 2", "INIT 2000", "TIME 0:02", "TIME 0:02.500", "DEFSONG 1"]
    if fast is not None:
        tags += ["NTSC", f"FASTPLAY {fast}", f"PLAYER {labels['player']:04X}"]
    return ("\r\n".join(tags).encode() + b"\r\n\xff\xff" + block(0x2000, code) + b"\xff\xff" +
            block(0x3000, bytes((71, 47))))


def timer():
    results = []
    for divider, lines in ((2, None), (3, 39), (0, 1)):
        path = save(f"s-{divider}", softsynth(divider, lines))
        pcm, rate = render(path)
        clock = NTSC if lines else PAL
        check(len(pcm) == rate * 5 // 2 and info(path, "probe")["songs"] == "2", f"default song {len(pcm)}")
        tone(pcm[rate // 4:, 0], rate, clock / (56 * 48), 6132)
        hz = clock / (LINE * (lines or 78) * 2 * (divider or 256))
        results.append(tone(pcm[rate // 4:, 1], rate, hz, 3276))
        if lines is None:
            first, _ = render(f"{path}*1")
            check(len(first) == 2 * rate, "first subsong TIME")
            tone(first[rate // 4:, 0], rate, PAL / (56 * 72), 6132)
        results.append(f"seek {seeks(path):.1e}")
    return ", ".join(results)


def covox_data():
    """One line per sample. DACs 0 and 3 on the left, 1 and 2 on the right, including mirrors."""
    code, _ = asm(0x2000, 0xa2, 0, ":loop", 0xe8,
                  0x8a, 0x29, 8, 0x0a, 0x0a, 0x0a, 0x0a, 0x09, 64, 0x8d, 0x00, 0xd6, 0x8d, 0x07, 0xd6,
                  0x8a, 0x29, 16, 0x0a, 0x0a, 0x18, 0x69, 96, 0x8d, 0x01, 0xd6, 0x8d, 0xfe, 0xd6,
                  0x8d, 0x0a, 0xd4, 0x4c, "loop")
    return b"SAP\r\nTYPE D\r\nINIT 2000\r\nCOVOX D600\r\nTIME 0:02\r\n\xff\xff" + block(0x2000, code)


def covox():
    path = save("covox", covox_data())
    pcm, rate = render(path)
    left = tone(pcm[rate // 4:, 0], rate, PAL / LINE / 16, 8192)
    right = tone(pcm[rate // 4:, 1], rate, PAL / LINE / 32, 4096)
    other = save("covox-two", covox_data().replace(b"TYPE D", b"TYPE D\r\nSTEREO"))
    check(np.array_equal(pcm, render(other)[0]), "the second POKEY changed the DAC outputs")
    return f"{left}, {right}, seek ratio {seeks(path):.1e}"


def legacy():
    """The old M calling convention must give exactly the same samples as type B."""
    songs = [song(150, (1, pokey(440)), (80, pokey(660))), song(150, (1, pokey(330)))]
    paths = [save(f"legacy-{kind}", sap(songs, ("FASTPLAY 156", "TIME 0:02", "TIME 0:01"), kind)) for kind in "BM"]
    for suffix in ("", "*2"):
        (b, rate), (m, _) = [render(f"{p}{suffix}") for p in paths]
        check(np.array_equal(b, m) and np.std(m) > 5000 and len(m) == rate * (1 if suffix else 2), "M differs from B")
    return f"both songs identical, seek ratio {seeks(paths[1]):.1e}"


def damaged():
    data = row(72) * 4
    soft = softsynth()
    bad = [dump(b""), dump(data[:-1]), dump(data + b"x"), dump(row(70), "STEREO"), dump(data, "SONGS 2"),
           dump(data, "DEFSONG 1"), dump(data, "FASTPLAY 0"), dump(data, "FASTPLAY 32768"), dump(data, "FASTPLAY 1x"),
           dump(data, "INIT 1234"), dump(data, "AUDCTL 00"), dump(data, "COMPRESSION LZSS"), dump(data, "COVOX D600"),
           dump(data).replace(b"TYPE R", b"TYPE RAW"), soft[:-1], soft + b"\xff", soft + b"\xff\xff",
           soft.replace(b"INIT 2000", b"INIT 20000"), soft.replace(b"INIT 2000", b"INIT 4000"),
           soft.replace(b"INIT 2000", b"INIT D600"), soft.replace(b"INIT 2000", b""),
           soft.replace(b"TYPE S", b"TYPE M"), soft.replace(b"TYPE S", b"TYPE X"),
           soft.replace(b"\xff\xff\x00\x30\x01\x30", b"\xff\xff\x01\x30\x00\x30"), covox_data().replace(b"D600", b"D700"),
           covox_data()[:-1], dump(data, "STEREO 0"), dump(bytes(9 * 70000), "FASTPLAY 32767"), dump(bytes(9 * 350000))]
    for i, contents in enumerate(bad):
        path = save(f"bad-{i}", contents)
        for mode in ("probe", "info"):
            r = subprocess.run([SAN, mode, path], capture_output=True, timeout=10)
            check(r.returncode == 2 and b"failed" in r.stderr, f"bad {i} {mode}: {r.returncode} {r.stderr[-300:]}")
    for name, contents in (("r", dump(data * 30)), ("s", soft), ("covox", covox_data())):
        fuzz(save(f"mutate-{name}", contents), 32, 300)
    return f"{len(bad)} rejections at probe and open, 96 mutated files"


def cases():
    return [("R stereo", registers), ("R timing", timing), ("R lengths", limits), ("R boundaries", boundaries),
            ("S timer", timer), ("COVOX", covox), ("M calls", legacy), ("damage", damaged)]
