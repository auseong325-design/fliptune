"""Synthetic DOS sequence tests. Run via run.py dos or write a small set of
original diagnostic pulses with python3 test_dos.py DIRECTORY. No game data.
"""
import struct
import subprocess
import sys
from pathlib import Path

import numpy as np

from common import DECODE, SAN, WORK, check, decode, fuzz, info, stress
from test_midi import (PLAIN, bend, cc, hurt_range, meta, off, on, program, smf,
                       soundfont, sysex, tempo, tone, track, varint)

END = meta(0x2f, b"")


def mus(data, instruments=(16, 136)):
    table = b"".join(struct.pack("<H", i) for i in instruments)
    return struct.pack("<4s6H", b"MUS\x1a", len(data), 16 + len(table), 1, 0, len(instruments), 0) + table + data


def iff(tag, data):
    return tag + struct.pack(">I", len(data)) + data + bytes(len(data) & 1)


def xmid(data, extra=b""):
    return iff(b"FORM", b"XMID" + extra + iff(b"EVNT", data))


def catalog(*forms):
    return (iff(b"FORM", b"XDIR" + iff(b"INFO", struct.pack("<H", len(forms))))
            + iff(b"CAT ", b"XMID" + b"".join(forms)))


def hmi(*tracks, rate=120, table=0x172):
    head = bytearray(table + 4 * len(tracks))
    head[:18] = b"HMI-MIDISONG061595"
    struct.pack_into("<H", head, 0xd4, rate)
    struct.pack_into("<II", head, 0xe4, len(tracks), table)
    for i, data in enumerate(tracks):
        struct.pack_into("<I", head, table + i * 4, len(head))
        header = bytearray(0x68)
        header[:13] = b"HMI-MIDITRACK"
        struct.pack_into("<II", header, 0x57, len(header), len(header))
        head += header + data
    return bytes(head)


def hmp(*tracks, revised=False, rate=120):
    head = bytearray(0x388 if revised else 0x308)
    signature = b"HMIMIDIP013195" if revised else b"HMIMIDIP"
    head[:len(signature)] = signature
    struct.pack_into("<III", head, 0x30, len(tracks), 480, rate)
    for i, data in enumerate(tracks):
        head += struct.pack("<III", i, len(data) + 12, i) + data
    struct.pack_into("<I", head, 0x20, len(head))
    return bytes(head)


def hd(n):
    """HMP ticks. Only the last byte has its high bit set."""
    data = bytearray()
    while n > 127:
        data.append(n & 127)
        n >>= 7
    return bytes(data) + bytes([n | 128])


# Isolated test pulses. Expected MIDI events below are specified independently.
MUS_DATA = (b"\x40\x00\x10\x40\x03\x5a\x40\x06\x00\x40\x04\x14"
            b"\x10\xbc\x69\x9f\xa4\x50\x23\xa0\xc1\x23\x0f\x24\x80\x3c"
            + varint(140) + b"\x50\x20\x80\x90\x3c\x46\x00\x3c\x30\x0e\x60")
X1 = (meta(3, b"Gate A") + tempo(1000000) + cc(114, 0) + program(16)
      + on(60, 101) + varint(180) + b"\x3c" + on(60, 85) + varint(180)
      + on(36, 80, 9) + varint(30) + b"\x7f\x7f\x2e" + on(60, 85) + varint(60) + END)
X2 = meta(3, b"Gate B") + cc(10, 100) + b"\x1e" + on(67, 90) + varint(120) + END
HMI_A = b"\x00" + meta(3, b"SOS gates") + varint(60) + tempo(1000000) + b"\x00" + END
HMI_B = (b"\x00\xfe\x10\x00\x00\x03abc" + bytes(5) + b"\x00\xfe\x15" + bytes(6)
         + b"\x00\xfe\x12\x00\x00\x00" + program(16) + b"\x00" + on(60, 83)
         + varint(180) + varint(60) + bytes([67, 99, 60]) + b"\x00" + END)
HMP_A = hd(0) + meta(3, b"SOS deltas") + hd(96) + on(36, 83, 9) + hd(45) + off(36, 9) + hd(0) + END
HMP_B = (hd(0) + sysex(0x7e, 0x7f, 9, 1) + hd(0) + program(16) + hd(0) + on(60, 91)
         + hd(255) + bytes([60, 0]) + hd(129) + on(60, 91) + hd(48) + off(60) + hd(0) + END)


def samples():
    return {
        "pulse.mus": mus(MUS_DATA),
        "gates.xmi": catalog(xmid(X1, iff(b"TIMB", b"\x01\0\x10\0") + iff(b"JUNK", b"odd")), xmid(X2)),
        "tracks.hmi": hmi(HMI_A, HMI_B),
        "original.hmp": hmp(HMP_A, HMP_B, rate=192),
        "revised.hmp": hmp(HMP_A, HMP_B, revised=True, rate=192),
    }


def write(name, data):
    path = WORK / ("dos-" + name)
    path.write_bytes(data)
    return path


def equivalent(path, name, events, division, codec):
    """Exercise both builds of the real engine. Check every sample and the tail."""
    reference = smf("dos-" + name, track(events), division=division)
    expected, _ = decode(reference, tool=DECODE)
    actual, fields = decode(path)
    check(fields["codec"] == codec and int(fields["frames"]) == len(actual), f"{name} metadata {fields}")
    check(np.any(actual) and np.array_equal(actual, expected), f"{name} PCM differs, {len(actual)} vs {len(expected)}")
    return fields


def doom():
    path = write("pulse.mus", mus(MUS_DATA))
    events = [(0, program(16)), (0, cc(7, 90)), (0, cc(91, 0)), (0, cc(10, 20)),
              (0, on(60, 105)), (0, on(36, 80, 9)), (35, bend(4160)), (70, off(36, 9)),
              (70, off(60)), (210, bend(0)), (210, on(60, 105)), (280, off(60)), (280, cc(121, 0))]
    fields = equivalent(path, "mus", events, 70, "MUS")
    check(int(info(path, "probe")["frames"]) == 4 * int(fields["rate"]), "MUS 140 Hz")
    return "140 Hz, velocity memory, bend, percussion, controller map"


def xmidi():
    path = write("gates.xmi", samples()["gates.xmi"])
    fields = info(path, "probe")
    check(fields["songs"] == "2" and fields["track"] == "1", f"catalog {fields}")
    first = [(0, cc(0, 0)), (0, program(16)), (0, on(60, 101)), (60, off(60)), (60, on(60, 85)),
             (60, on(36, 80, 9)), (90, off(36, 9)), (240, off(60)), (360, on(60, 85)), (420, off(60))]
    second = [(0, cc(10, 100)), (30, on(67, 90)), (150, off(67))]
    a = equivalent(path, "xmi-a", first, 60, "XMI")
    b = equivalent(str(path) + "*2", "xmi-b", second, 60, "XMI")
    check(a["title"] == "Gate A" and b["title"] == "Gate B" and b["track"] == "2", "XMI song tags")
    equivalent(write("single.xmi", xmid(X1)), "xmi-single", first, 60, "XMI")
    equivalent(write("cat.xmi", iff(b"CAT ", b"XMID" + xmid(X2))), "xmi-cat", second, 60, "XMI")
    return "XDIR, CAT, bare FORM, additive delays, retrigger and 120 Hz despite tempo"


def large_catalog():
    # Larger than the MIDI probe window and the DS per-score memory budget.
    data = catalog(xmid(X1, iff(b"JUNK", bytes(600001))), xmid(X2))
    path = write("large.xmi", data)
    check(info(path, "probe")["songs"] == "2", "large catalogue hidden in library")
    check(info(str(path) + "*2")["title"] == "Gate B", "large catalogue selection")
    check(info(str(path) + "*1")["title"] == "Gate A", "large catalogue first track")
    setup = write("setup.xmi", catalog(xmid(program(16) + END), xmid(X2)))
    check(info(setup, "probe")["songs"] == "2", "setup-only first sequence hid other songs")
    rejected(str(setup) + "*1")
    check(info(str(setup) + "*2")["title"] == "Gate B", "song after setup sequence")
    return "skipped 600001-byte padded chunk, catalogue with setup-only first sequence"


def interfaces():
    events = [(0, program(16)), (0, on(60, 83)), (60, tempo(1000000)), (60, on(67, 99)),
              (120, off(67)), (180, off(60))]
    for table in (0, 0x172, 0x188):
        data = hmi(HMI_A, HMI_B, table=table or 0x172)
        path = write(f"tracks{table}.hmi", data if table else replace(data, 0xe8, bytes(4)))
        fields = equivalent(path, f"hmi-{table}", events, 60, "HMI")
        check(fields["title"] == "SOS gates", "HMI track name")
    return "offset table, FE records, running status, tempo across durations and EOT"


def packed():
    events = [(0, sysex(0x7e, 0x7f, 9, 1)), (0, program(16)), (0, on(60, 91)),
              (96, on(36, 83, 9)), (141, off(36, 9)), (255, off(60)), (384, on(60, 91)), (432, off(60))]
    for name in ("original.hmp", "revised.hmp"):
        path = write(name, samples()[name])
        fields = equivalent(path, name, events, 96, "HMP")
        check(fields["title"] == "SOS deltas", "HMP track name")
    return "both headers, reverse deltas, interleaved tracks, SysEx and velocity-zero release"


def loops():
    path = write("count.xmi", xmid(cc(116, 2) + on(60) + varint(60) + b"\x78" + cc(117, 127) + END))
    events = [(0, cc(116, 2)), (0, on(60)), (60, off(60)), (120, cc(117, 127))]
    equivalent(path, "count", events, 60, "XMI")
    marker = hd(0) + b"\xb0\x6e\xff" + hd(120) + b"\xb0\x6f\x80" + hd(0) + END
    notes = hd(0) + on(60) + hd(60) + off(60) + hd(0) + END
    path = write("loop.hmp", hmp(marker, notes))
    fields = info(path)
    check(int(fields["frames"]) == 10 * int(fields["rate"]), "HMP loop plus fade")
    return "XMIDI counted section, HMP loop markers with high-bit values"


def boundaries():
    # At the limit, an end marker alone releases the last held note. Opening
    # should not have to render hours of silent blocks to discover this.
    for ext, data in (("mus", mus(b"\x90\xbc\x60" + varint(7200 * 140) + b"\x60")),
                      ("hmp", hmp(hd(0) + on(60) + hd(7200 * 120) + END))):
        path = write(f"limit.{ext}", data)
        fields = info(path, "probe")
        rate = int(fields["rate"])
        check(int(fields["frames"]) == rate * 7202, f"{ext} finish time {fields}")
        check(int(info(path)["frames"]) >= rate * 7200, f"{ext} lost held note")
    # Force an input and a sequence that separately approach the small DS
    # budget. A long unselected track or an unknown chunk is tested above.
    large = write("capacity.xmi", xmid(meta(1, bytes(512 * 1024)) + X2))
    dense = write("dense.xmi", xmid((on(60, 90) + b"\x01\x02") * 70000 + END))
    if rate == 32728:
        rejected(large)
        rejected(dense)
    else:
        check(info(large)["title"] == "Gate B", "DSi large score")
        check(int(info(dense)["frames"]) > rate * 1166, "DSi expanded score")
    return "two-hour hold, input and event-stream caps"


def seeking():
    pulses = 9
    m = (b"\x90\xbc\x60\x46\x80\x3c\x46" * pulses) + b"\x60"
    x = (on(60, 96) + b"\x3c\x78") * pulses + END
    h = b"\0" + (on(60, 96) + b"\x3c\x78") * pulses + END
    p = hd(0) + (on(60, 96) + hd(60) + off(60) + hd(60)) * pulses + END

    def seek(path, suffix=""):
        song = str(path) + suffix
        rate = int(info(song)["rate"])
        soundfont(path.with_suffix(".sf2"), [(tone(), rate, 60, 0, 4000)],
                  [[[PLAIN, (54, 1), (53, 0)]]], [(0, 0, [[(41, 0)]])])
        return stress(song, pulses)

    # The synth warms a short interval of its reverb history on seek. Compare
    # wet errors against SMF, then check the dry signal against linear play.
    events = [(120 * i + t, event) for i in range(pulses) for t, event in ((0, on(60, 96)), (60, off(60)))]
    baseline = seek(smf("dos-seek", track(events, last=pulses * 120), division=60))
    worst = 0
    for dry in (False, True):
        prefix = cc(91, 0) if dry else b""
        inputs = (("mus", mus((b"\x40\x06\0" if dry else b"") + m)),
                  ("xmi", catalog(xmid(X2), xmid(prefix + x))),
                  ("hmi", hmi((b"\0" + prefix if dry else b"") + h)),
                  ("hmp", hmp((hd(0) + prefix if dry else b"") + p)))
        for ext, data in inputs:
            path = write(f"seek-{dry}.{ext}", data)
            r = seek(path, "*2" if ext == "xmi" else "")
            check(r["moved"] == 0 and r["compared"] > 50000, f"{ext} seek {r}")
            if dry:
                check(r["worst"] <= 2e-4, f"{ext} dry seek {r}")
                worst = max(worst, r["worst"])
            else:
                check(r == baseline, f"{ext} seek {r} differs from MIDI {baseline}")
    return f"192 seeks, dry worst {worst:.2e}, wet matches SMF ({baseline['worst']:.2e})"


def rejected(path):
    for mode in ("probe", "info"):
        run = subprocess.run([SAN, mode, str(path)], capture_output=True, timeout=10)
        check(run.returncode == 2, f"{path} {mode} exit {run.returncode} {run.stderr[-300:]!r}")


def replace(data, at, value):
    return data[:at] + value + data[at + len(value):]


def invalid():
    files = samples()
    m, x, h, p = (files[n] for n in ("pulse.mus", "gates.xmi", "tracks.hmi", "original.hmp"))
    bad = {
        "mus": [m[:-1], replace(m, 6, b"\0\0"), replace(m, 12, b"\xff\xff"),
                mus(b"\x10\xbc"), mus(b"\x90\xbc\x7f\xff\xff\xff\x7f\x60"),
                mus(b"\x10\xbc\x7f\x40\x7f\0\x60"), mus(MUS_DATA[:-1]), mus(b"\x60")],
        "xmi": [x[:-5], replace(x, 4, bytes([255]) * 4), replace(x, 20, b"\x03\0"),
                replace(x, x.index(b"EVNT") + 4, b"\x7f\xff\xff\xff"),
                xmid(on(60) + b"\x80" * 4 + END), xmid(on(60) + b"\x01" + END[:-1]),
                xmid(on(60) + b"\x01" + b"\xf0\x7f" + END), xmid(X1, iff(b"EVNT", X2)),
                xmid(on(60) + b"\x01" + cc(7, 5) * 513 + END), xmid(on(60) + varint(120 * 7200 + 1) + END),
                xmid(sysex(0x7e, 0xff, 9, 1) + X2),
                xmid(b"".join(on(i % 128, 80, i // 128) + b"\x40" for i in range(129)) + END)],
        "hmi": [h[:-2], replace(h, 0xe4, b"\xff\xff"), replace(h, 0xe8, b"\xff" * 4),
                replace(h, 0x176, h[0x172:0x176]), replace(h, 0x17a + 0x57, b"\xff" * 4),
                hmi(b"\0" + on(60) + b"\x20\0\xfe\x10\x00\x00\xff\0" + END),
                hmi(b"\0\x3c\x7f\x20\0" + END), hmi(b"\0" + on(60) + b"\x80")],
        "hmp": [p[:-1], replace(p, 0x30, b"\xff" * 4), replace(p, 0x30c, b"\xff" * 4),
                replace(p, 0x30c, b"\x0c\0\0\0"), replace(p, 8, b"123456"), hmp(HMP_B, rate=0),
                hmp(b"\1\1\1\1" + HMP_B), hmp(hd(0) + on(60) + hd(1) + b"\xff\x03\x40")],
    }
    for ext, damaged in bad.items():
        for i, data in enumerate(damaged):
            rejected(write(f"invalid-{i}.{ext}", data))
    rejected(str(write("invalid-song.xmi", x)) + "*3")
    return f"{sum(map(len, bad.values())) + 1} malformed scores or selectors refused on probe and open"


def damage():
    for name, data in samples().items():
        path = write("damage-" + name, data)
        fuzz(path, 32)
        # HMI/HMP headers dwarf these synthetic event streams.
        if name.endswith(("hmi", "hmp")):
            start = len(data) - (len(HMI_B) if name.endswith("hmi") else len(HMP_B))
            hurt_range(path, data, start, len(data) - start, 24, name)
    return "160 whole-file and 72 targeted mutations"


def cases():
    return [(case.__name__, case) for case in
            (doom, xmidi, large_catalog, interfaces, packed, loops, boundaries, seeking, invalid, damage)]


if __name__ == "__main__":
    destination = Path(sys.argv[1])
    destination.mkdir(parents=True, exist_ok=True)
    for filename, payload in samples().items():
        (destination / filename).write_bytes(payload)
