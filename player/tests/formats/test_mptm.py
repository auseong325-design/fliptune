"""Generated, sample-only OpenMPT module with an independently packed directory."""
import struct
import subprocess

import numpy as np

from common import SAN, WORK, check, decode, fuzz, info, stress
from test_xmp import Sample, it, sine, song


def adaptive(n, width=None):
    if width is None:
        width = next(w for w in (1, 2, 4, 8) if n < 1 << (8 * w - 2))
    return ((n << 2) + width.bit_length() - 1).to_bytes(width, "little")


def ssb(kind, pairs):
    header = b"228" + bytes([len(kind)]) + kind + b"\x1f\x08\0\x01" + adaptive(0x01320000) + b"\x01"
    header += adaptive(len(pairs), 2)
    body = bytearray()
    directory = bytearray()
    for name, value in pairs:
        directory += bytes([len(name) * 2]) + name + adaptive(len(header) + 8 + len(body)) + adaptive(len(value))
        body += value
    return header + adaptive(len(header) + 8 + len(body), 8) + body + directory


def it_tone():
    raw = sine(period=24, count=48)
    return it(song({(0, 0): (60, 1, 64, 0, 0)}, title="Copper"),
              [Sample(raw, rate=10560, loop=(0, len(raw)))])


def fixture(version=0x891, orders=(0, 65535), speed=6, tempo=1250000, count=1, extra=(), timing=b"", restart=0):
    base = bytearray(it_tone())
    struct.pack_into("<HH", base, 40, version, 0x888)
    base += b"STPM...C\x02\0\x04\0" + timing
    entry = [(b"u", b"\1"), (b"n", b"\0\0\0\0"), (b"l", struct.pack("<H", len(orders))),
             (b"a", struct.pack(f"<{len(orders)}H", *orders)), (b"t", struct.pack("<I", tempo)),
             (b"s", struct.pack("<I", speed))]
    if restart:
        entry.append((b"r", struct.pack("<H", restart)))
    seq = ssb(b"mptSeq", entry)
    seqs = ssb(b"mptSeqC", [(b"n", bytes([count])), (b"c", b"\0"), (b"\0", seq)])
    return base + ssb(b"mptm", [*extra, (b"mptSeqC", seqs)]) + struct.pack("<I", len(base))


def playback():
    ref = WORK / "mptm-tone.it"
    ref.write_bytes(it_tone())
    original, _ = decode(ref)
    check(np.std(original) > 10000, "silent reference")
    for ver in range(0x88e, 0x892):
        path = WORK / f"tone-{ver}.MPTM"
        path.write_bytes(fixture(ver))
        pcm, meta = decode(path)
        check(np.array_equal(pcm, original), "order or timing changed")
        for m in (meta, info(path, "probe")):
            check(m["codec"] == "MPTM" and m["title"] == "Copper", m)
        result = stress(path, 5)
        check(result["moved"] == 0 and result["worst"] < 0.003, result)
    return f"four version markers, {len(original)} frames identical to IT"


def bad():
    data = fixture()
    path = WORK / "bad-openmpt.mptm"
    files = [it_tone(), data[:-1], data[:-4] + b"\xff" * 4, fixture(0x88d), fixture(0x892),
             fixture(count=2), fixture(speed=3), fixture(tempo=1250100), fixture(orders=(1, 65535)),
             fixture(orders=(0, 0, 0)), fixture(restart=1), fixture(timing=b"..MT\1\0\2"),
             fixture(timing=b"SWNG\1\0\1"), fixture(timing=b"SnhC\2\0\3\4")]
    for key in (b"UTF8Tuning", b"0", b"1", b"2", b"mptPc"):
        files.append(fixture(extra=[(key, b"unused")]))
    for i in (34, 44, data.index(b"IMPS") + 46, data.index(b"228"), data.index(b"mptSeqC"),
              data.index(b"STPM"), len(data) - 5):
        copy = bytearray(data)
        copy[i] |= 0x80 if i != 44 else 4
        files.append(copy)
    for i, raw in enumerate(files):
        path.write_bytes(raw)
        for mode in ("info", "probe"):
            result = subprocess.run([SAN, mode, path], capture_output=True, timeout=10)
            check(result.returncode == 2, f"bad file {i}: {mode} {result.returncode} {result.stderr[-120:]}")
    path.write_bytes(data)
    fuzz(path, 64, len(data))
    return f"{len(files)} unsupported or incomplete modules, 64 mutations"


def cases():
    return [("sample mode", playback), ("unsupported", bad)]
