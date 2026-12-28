"""Synthetic PCM modules for the DS and DSi xmp_ops loaders.

Run "python3 test_more_xmp.py DIR" to write the fixtures without running tests.
Run "python3 run.py more_xmp" for the real decoder and sanitizer checks.
"""
import gzip
import struct
import subprocess
import sys
import zlib
from functools import partial
from pathlib import Path

import numpy as np

from common import DECODE, SAN, WORK, check, decode, fuzz, info, stress

TITLE = b"Loop test"
# A periodic calibration signal. The two deltas can also be coded with a
# two-leaf X-Tracker tree. Every edge corresponds to an integer sample.
DELTAS = ([8] * 8 + [-8] * 16 + [8] * 8) * 16
WAVE = np.cumsum(DELTAS).astype("i1").tobytes()
UNSIGNED = bytes(v ^ 128 for v in WAVE)
WIDE = (np.frombuffer(WAVE, "i1").astype("<i2") * 256).astype("<i2").tobytes()
LENGTH = len(WAVE)


def chunk(tag, data, endian="<", full=False, pad=False):
    return (tag + struct.pack(endian + "I", len(data) + (8 if full else 0)) + data +
            bytes(len(data) % 2 if pad else 0))


def ims():
    h = bytearray(1084)
    h[:len(TITLE)] = TITLE
    struct.pack_into(">HBBHH", h, 42, LENGTH // 2, 0, 64, 0, LENGTH // 2)
    h[950] = 1
    struct.pack_into(">I", h, 1080, len(h) + 768)
    return h + bytes([24, 16, 0]) + bytes([63, 0, 0]) * 255 + WAVE


def digi(packed=False, channels=4, fine=0):
    h = bytearray(1572)
    h[:19] = b"DIGI Booster module"
    h[20:27] = b"V1.7" + bytes([0x17, channels, packed])
    struct.pack_into(">I", h, 176, LENGTH)
    struct.pack_into(">I", h, 424, LENGTH)
    h[548] = 64
    h[579] = fine
    h[610:610+len(TITLE)] = TITLE
    # The last channel cuts in at half volume at row 32. Unpacked data
    # is stored by channel, but the masks in a packed pattern run by row.
    events = {(0, 0): b"\x01\xac\x10\x00", (32, channels-1): b"\x01\xac\x1c\x20"}
    if packed:
        masks = bytearray(64)
        for row, ch in events:
            masks[row] |= 128 >> ch
        body = masks + b"".join(events.values())
        pattern = struct.pack(">H", len(body)) + body
    else:
        pattern = b"".join(events.get((r, c), bytes(4)) for c in range(channels) for r in range(64))
    return h + pattern + WAVE


def dtm(mod=False, stereo=False):
    def dt(tag, data):
        return chunk(tag, data, ">")

    header = struct.pack(">HBBHHHI", 0, 255, 8, 0, 6, 125, 8400) + TITLE + b"\0"
    orders = struct.pack(">HHI", 1, 0, 0) + bytes(128)
    pat = struct.pack(">HH", 4, 1) + (bytes(4) if mod else b"2.04")
    if stereo:
        sample = np.repeat(np.frombuffer(WIDE, "<i2"), 2).astype(">i2").tobytes()
    else:
        sample = WAVE
    inst = struct.pack(">HIIBBII22sBBHHI", 1, 0, len(sample), 0, 64, 0, len(sample), b"Pulse",
                       stereo, 16 if stereo else 8, 48, 0, 8363)
    note = b"\x01\xac\x10\0" if mod else b"\x41\x00\x10\0"
    pattern = struct.pack(">IHH", 0xffffffff, 0, 64) + note + bytes(255 * 4)
    return (dt(b"D.T.", header) + dt(b"S.Q.", orders) + dt(b"PATT", pat) +
            dt(b"INST", inst) + dt(b"DAPT", pattern) + dt(b"DAIT", bytes(2) + sample))


def plm(reversed_order=False):
    h = bytearray(96)
    h[:6] = b"PLM\x1a\x60\x10"
    h[6:6+len(TITLE)] = TITLE
    h[54] = 2
    h[57:62] = bytes([64, 125, 6, 4, 12])
    struct.pack_into("<BBH", h, 92, 1, 1, 2)
    # Two overlapping clips extending across row 64.
    order = struct.pack("<HBBHBB", 0, 0, 0, 48, 1, 0)
    if reversed_order:
        order = order[4:] + order[:4]
    notes = bytearray(bytes([0x40, 1, 64, 0, 0]) + bytes([0, 0, 255, 0, 0]) * 79)
    notes[68 * 5:69 * 5] = bytes([0x40, 1, 32, 0, 0])
    pattern = struct.pack("<IBB26x", 32 + len(notes), 80, 1) + notes
    positions = struct.pack("<II", 112, 112 + len(pattern))
    sample = bytearray(71)
    sample[:6] = b"PLS\x1a\x47\x10"
    struct.pack_into("<BBBH", sample, 50, 255, 64, 0, 8363)
    struct.pack_into("<III", sample, 59, 0, LENGTH, LENGTH)
    return h + order + positions + pattern + sample + UNSIGNED


def c67():
    h = bytearray(2978)
    h[0] = 6
    struct.pack_into("<III", h, 422, LENGTH, 0, LENGTH)
    h[1699:1954] = bytes([255]) * 255
    body = bytearray()
    for i in range(128):
        pattern = (bytes([0, 0x20, 15]) if not i else b"") + bytes([0x40, 64, 0x60])
        struct.pack_into("<I", h, 1954 + i * 4, len(body))
        struct.pack_into("<I", h, 2466 + i * 4, len(pattern))
        body += pattern
    return h + body + UNSIGNED


def dmf(packed=False):
    h = bytearray(66)
    h[:5] = b"DDMF\x0a"
    h[13:13+len(TITLE)] = TITLE
    order = struct.pack("<HHH", 0, 0, 0)
    # Each row has a global column followed by one sample column.
    data = bytes([0x80, 63, 0xe0, 63, 1, 37])
    pat = struct.pack("<HBBBHI", 1, 1, 1, 0x40, 64, len(data)) + data
    smp = struct.pack("<BBIIIHBB14x", 1, 0, LENGTH, 0, LENGTH, 8363, 255, 1 | (4 if packed else 0))
    if packed:
        # Preorder, LSB first. A sign of 1 complements the leaf delta.
        bits = 384 | (7 << 9) | (8 << 18)
        for i, delta in enumerate(DELTAS):
            bits |= (2 if delta > 0 else 1) << (27 + 2 * i)
        pcm = bits.to_bytes((27 + 2 * LENGTH + 7) // 8, "little")
    else:
        pcm = WAVE
    return h + chunk(b"SEQU", order) + chunk(b"PATT", pat) + chunk(b"SMPI", smp) + chunk(
        b"SMPD", struct.pack("<I", len(pcm)) + pcm)


def ams(packed=False):
    h = b"Extreme" + struct.pack("<BBBBHHBH", 3, 1, 0, 1, 1, 1, 0, 0)
    header = struct.pack("<IIIBHBB", LENGTH, 0, LENGTH, 0, 8363, 127, packed)
    names = bytes([len(TITLE)]) + TITLE + bytes(3)
    pattern = bytes([128, 36, 1]) + bytes([255]) * 63
    data = WAVE
    if packed:
        packed_data = bytearray()
        for plane in range(8):
            for group in range(0, LENGTH, 8):
                x = 0
                for k, d in enumerate(DELTAS[group:group+8]):
                    if (128 + d if d > 0 else -d) & (128 >> plane):
                        x |= 128 >> ((plane + k) & 7)
                packed_data.append(x)
        # Run-length encode each long run. Escape single instances of the marker.
        marker = 0
        rle = bytearray()
        i = 0
        while i < LENGTH:
            j = i + 1
            while j < min(i + 255, LENGTH) and packed_data[j] == packed_data[i]:
                j += 1
            if j - i >= 3:
                rle += bytes([marker, j - i, packed_data[i]])
            else:
                rle += (b"\0\0" if packed_data[i] == marker else packed_data[i:i+1]) * (j - i)
            i = j
        data = struct.pack("<IIB", LENGTH, len(rle), marker) + rle
    return h + header + names + struct.pack("<HHI", 0, 0, len(pattern)) + pattern + data


def gt2(newer=False):
    def gt(tag, data):
        return chunk(tag, data, ">", full=True)

    h = bytearray(236)
    h[:4] = b"GT2\x05"
    struct.pack_into(">I", h, 4, len(h))
    h[8:8+len(TITLE)] = TITLE
    struct.pack_into(">H", h, 202, 1999)
    struct.pack_into(">HHH", h, 228, 6, 125, 1024)
    pat = struct.pack(">H16xHHH", 0, 0, 64, 1) + bytes([48, 1, 0, 0, 0]) + bytes(5 * 63)
    sample = bytearray(78 if newer else 56)
    struct.pack_into(">H", sample, 0, 1)
    if newer:
        struct.pack_into(">HHHHHHHH", sample, 30, 0, 16, 1, 1, 2048, 256, 0, 1)
        struct.pack_into(">IIII", sample, 54, 8363, LENGTH, 0, LENGTH)
        struct.pack_into(">I", sample, 74, 86)
        sound = gt(b"SAM2", sample + WIDE)
    else:
        struct.pack_into(">HHHIIIH", sample, 32, 2048, 8, 8363, LENGTH, 0, LENGTH, 256)
        sound = gt(b"SAMP", sample + WAVE)
    return (h + gt(b"PATS", struct.pack(">H", 1)) + gt(b"SONG", struct.pack(">HHH", 1, 0, 0)) +
            gt(b"PATD", pat) + sound + gt(b"ENDC", b""))


def muse(body, newer=False):
    packed = zlib.compress(body)
    return b"MUSE" + struct.pack("<IIIII", 0xbebaadde if newer else 0xafbeadde, len(packed) + 24,
                                zlib.crc32(packed), len(packed), len(body)) + packed


def j2b(newer=False, packed=True):
    def riff(tag, data):
        return chunk(tag, data, pad=newer)

    main = struct.pack("<64sBBBBIBB", TITLE, 1, 1, 6, 125, 0, 64, 64 if newer else 32)
    notes = b"\x40\x01\x3d" + bytes(64)
    pattern = struct.pack("<BIB", 0, 1 + len(notes), 63) + notes
    if newer:
        header = bytearray(326)
        struct.pack_into("<I", header, 0, 322)
        struct.pack_into("<H", header, 324, 1)
        smp = struct.pack("<I32xHHHHIIII", 56, 16384, 32768, 8, 0, LENGTH, 0, LENGTH, 8363)
        inner = riff(b"RIFF", b"AS  " + riff(b"SAMP", smp + WAVE))
        inst = riff(b"RIFF", b"AI  " + riff(b"INST", header) + inner)
    else:
        header = bytearray(225)
        header[30] = 1
        smp = struct.pack("<28xBBHIIII8x", 32, 64, 8, LENGTH, 0, LENGTH, 8363)
        inst = riff(b"INST", header + riff(b"SAMP", smp + WAVE))
    raw = (b"AM  " if newer else b"AMFF") + riff(b"INIT" if newer else b"MAIN", main)
    body = riff(b"RIFF", raw + riff(b"ORDR", bytes(2)) + riff(b"PATT", pattern) + inst)
    return muse(body, newer) if packed else body


def symmod(packed=False, wide=False):
    def number(key, value):
        return struct.pack(">iI", -key, value)

    def block(key, data):
        return number(key, len(data)) + data

    song = b"SymM\0\0\0\1" + number(1, 2) + number(2, 64) + number(5, 4) + number(6, 100)
    pattern = bytes([0, 36, 100, 0]) + bytes([0, 255, 0, 0]) * 127
    inst = bytearray(256)
    inst[:4] = b"Tone"
    inst[128:131] = bytes([4, 0, 100])
    inst[134] = 100
    inst[140] = 16
    pos = struct.pack(">4xH2xHHHHh14x", 1, 0, 0, 64, 6, 0)
    seq = struct.pack(">HH12x", 0, 1)
    if wide:
        # 4096-byte delta coding block and one untransformed short tail.
        raw = bytearray(np.tile(np.frombuffer(WIDE, "<i2"), 4).astype(">i2").tobytes() + np.frombuffer(WIDE[:64], "<i2").astype(">i2").tobytes())
        raw[:4] = b"16BT"
        if packed:
            planes = raw[1:4096:2] + raw[:4096:2]
            raw[:4096] = bytes((x - y) & 255 for x, y in zip(planes, b"\0" + planes))
        sound = block(18 if packed else 11, raw)
    elif packed:
        data = bytes(d & 255 for d in DELTAS)
        # Each row is a literal byte run. Also encode the repeated empty cells
        # of the pattern with PACK's four-byte repeat command.
        payload = b"PACK\xff\xff" + struct.pack(">I", LENGTH)
        payload += b"".join(bytes([0, 128]) + data[i:i+128] for i in range(0, LENGTH, 128))
        sound = block(17, payload + b"\xff")
        pattern = b"PACK\xff\xff" + struct.pack(">I", len(pattern)) + b"\0\4" + pattern[:4] + b"\1\x7f" + pattern[4:8] + b"\xff"
    else:
        sound = block(11, WAVE)
    return song + block(14, inst) + sound + block(15, seq) + block(10, pos) + block(13, pattern)


WRITERS = dict(ims=ims, digi=digi, dtm=dtm, plm=plm, c67=c67, dmf=dmf, ams=ams, gt2=gt2, j2b=j2b, symmod=symmod)
VARIANTS = {"digi-packed": partial(digi, True), "digi-eight": partial(digi, True, 8),
            "digi-tuned": partial(digi, fine=8), "dtm-mod": partial(dtm, True), "dtm-stereo": partial(dtm, stereo=True),
            "plm-reversed": partial(plm, True), "dmf-packed": partial(dmf, True), "ams-packed": partial(ams, True), "gt2-sam2": partial(gt2, True),
            "j2b-am": partial(j2b, True), "j2b-amff-raw": partial(j2b, False, False),
            "j2b-am-raw": partial(j2b, True, False), "symmod-packed": partial(symmod, True),
            "symmod-wide": partial(symmod, wide=True), "symmod-delta16": partial(symmod, True, True)}
ALL = WRITERS | VARIANTS


def fixture(name, root=WORK, prefix="more", data=None):
    root.mkdir(parents=True, exist_ok=True)
    path = root / f"{prefix}-{name}.{name.split('-')[0]}"
    path.write_bytes(ALL[name]() if data is None else data)
    return path


def generate(directory):
    for name in ALL:
        fixture(name, directory)


def frequency(pcm, rate):
    # A little over a second includes many full turns of the loop. Interpolate
    # the spectral peak so a one-semitone or one-finetune error is visible.
    part = pcm[rate // 4:rate * 2].mean(1)
    check(len(part) > rate and np.std(part) > 0.001, "silent or missing loop")
    size = 1 << 18
    spec = np.log(np.abs(np.fft.rfft(part * np.hanning(len(part)), size)) + 1e-12)
    i = np.argmax(spec[8:-1]) + 8
    a, b, c = spec[i-1:i+2]
    return (i + (a - c) * 0.5 / (a - 2 * b + c)) * rate / size


def playback(name):
    path = fixture(name)
    kind = name.split("-")[0]
    pcm, fields = decode(path)
    rate = int(fields["rate"])
    title = "" if kind in ("c67", "symmod") else TITLE.decode()
    for mode, meta in (("probe", info(path, "probe")), ("open", fields)):
        check((meta["codec"], meta["channels"], meta["bits"]) == (kind.upper(), "2", "24"), f"{mode}: {meta}")
        check(rate in (32728, 47605) and int(meta["rate"]) == rate, f"{mode}: {meta}")
        # The MUSE title is inside the compressed payload. The library only
        # reads its outer header when listing files.
        if mode == "probe" and kind == "j2b" and not name.endswith("-raw"):
            check(not meta["title"], f"compressed probe: {meta}")
        else:
            check(meta["title"] == title, f"{mode}: {meta}")
    check(int(fields["frames"]) == len(pcm), f"short decode: {fields}")
    seconds = {"plm": 15.36, "c67": 64 * 15 / 143, "dmf": 8, "symmod": 64 * 15 / 124}.get(kind, 7.68)
    check(abs(len(pcm) / rate - seconds) < 0.001, f"duration {len(pcm) / rate}, expected {seconds}")
    got = frequency(pcm.astype("f8") / (1 << 31), rate)
    expected = {"ims": 8287, "digi": 8287, "c67": 8290, "symmod": 40460}.get(kind, 8363)
    if name == "dtm-mod":
        expected = 8400
    if name == "digi-tuned":
        expected *= 2 ** (-1 / 12)
    check(abs(1200 * np.log2(got * 32 / expected)) < 1.0, f"pitch {got}, expected {expected / 32}")
    result = stress(path, 18)
    check(result["compared"] > 70000 and result["moved"] == 0 and result["worst"] < 1e-6, str(result))
    return f"{len(pcm)} frames, {got:.2f} Hz, {result['compared']:.0f} frames after seeks"


def equivalent(first, second):
    a, _ = decode(fixture(first, prefix="compare-" + second), DECODE)
    b, _ = decode(fixture(second, prefix="compare-" + first))
    check(np.array_equal(a, b), f"{first} and {second} differ")


def dtm_vibrato():
    # E4x selects the waveform for subsequent 4xy vibrato. Digital Tracker
    # maps both 2 and 3 to square and ignores the continuous-waveform bit.
    def render(wave):
        data = bytearray(dtm())
        at = data.index(b"DAPT") + 16
        data[at+2:at+4] = bytes([0x1e, 0x40 | wave])
        for row in range(1, 9):
            offset = at + row * 16
            data[offset+2:offset+4] = bytes([4, 0x47])
        pcm, _ = decode(fixture("dtm", prefix=f"wave-{wave}", data=data))
        return pcm

    square = render(2)
    check(not np.array_equal(render(0), square), "E42 ignored, still playing a sine vibrato")
    for wave in (3, 6):
        check(np.array_equal(render(wave), square), f"E4{wave} differs from E42")


def wrapped():
    # For compressed samples and for MUSE this also exercises memory-backed
    # reads instead of a second copy through the file buffer.
    for name in ("ims", "dmf-packed", "ams-packed", "j2b-am", "j2b-am-raw", "symmod-packed"):
        raw = ALL[name]()
        ref, _ = decode(fixture(name, prefix="plain"), DECODE)
        got, _ = decode(fixture(name, prefix="gzip", data=gzip.compress(raw, mtime=0)))
        check(np.array_equal(ref, got), f"gzip changed {name}")


def broken():
    # Bad values still have the right signature. Reject them at open time.
    def change(name, at, value):
        data = bytearray(ALL[name]())
        data[at:at + len(value)] = value
        return name, data

    yield change("ims", 1080, bytes(4))
    yield change("ims", 951, b"\x02")
    yield change("digi", 25, b"\x09")
    yield change("digi-packed", 1572, b"\0\x40")
    yield change("dtm", dtm().index(b"DAIT") + 8, b"\0\1")
    yield change("dtm", dtm().index(b"DAPT") + 4, b"\0\0\0\x08")
    yield change("dtm", dtm().index(b"2.04"), b"2.06")
    yield change("plm", 98, b"\x02")
    yield change("plm", 104, b"\xff" * 4)
    yield change("c67", 2466, b"\xff" * 4)
    yield change("c67", 2978, b"\x04")  # FM event
    yield change("dmf", dmf().index(b"SEQU") + 12, b"\1\0")
    yield change("dmf-packed", dmf(True).index(b"SMPD") + 12, bytes(4))
    yield change("ams", 8, b"\x02")
    yield change("ams-packed", 18, b"\xff" * 4)
    yield change("gt2", gt2().index(b"SAMP") + 4, b"\xff" * 4)
    yield change("gt2-sam2", gt2(True).index(b"SAM2") + 82, b"\0" * 4)
    yield change("j2b", 12, bytes(4))  # CRC
    yield change("j2b", 20, b"\xff" * 4)
    yield change("j2b-amff-raw", j2b(False, False).index(b"PATT") + 9, b"\xff" * 4)
    yield change("symmod", 12, bytes(4))
    yield change("symmod-packed", symmod(True).index(b"PACK") + 6, b"\xff" * 4)
    for name, writer in ALL.items():
        data = writer()
        yield name, data[:len(data) // 2]


def reject():
    count = 0
    for name, data in broken():
        path = fixture(name, prefix=f"reject-{count}", data=data)
        run = subprocess.run([SAN, "info", str(path)], capture_output=True, timeout=10)
        check(run.returncode == 2 and b"open failed:" in run.stderr, f"{path}: {run.returncode} {run.stderr[-500:]}")
        count += 1
    return f"{count} refused"


def damage(name):
    path = fixture(name, prefix="damage")
    fuzz(path, rounds=24, head=min(160, path.stat().st_size))
    fuzz(fixture(name, prefix="body"), rounds=12, head=path.stat().st_size)
    return "36 damaged copies"


def limits():
    """Exercise the actual engine's per-platform limits and its 16-to-8 retry."""
    rate = int(info(fixture("gt2", prefix="budget-check"))["rate"])
    samples, unpacked = (1400, 700) if rate == 32728 else (3300, 2000)
    wide = bytearray(gt2(True))
    at = wide.index(b"SAM2")
    # One KiB beyond the normal sample limit. Every low byte is zero,
    # so the 8-bit retry should retain every bit that was audible.
    large = WIDE * (samples + 1)
    struct.pack_into(">I", wide, at + 4, 86 + len(large))
    struct.pack_into(">I", wide, at + 8 + 58, len(large) // 2)
    wide[at+86:at+86+len(WIDE)] = large
    a, _ = decode(fixture("gt2", prefix="budget-ref"))
    b, _ = decode(fixture("gt2-sam2", prefix="budget-wide", data=wide))
    check(np.array_equal(a, b), "16-to-8-bit retry changed PCM")

    def refused(kind, label, data):
        path = fixture(kind, prefix="budget-" + label, data=data)
        result = subprocess.run([SAN, "info", str(path)], capture_output=True, timeout=10)
        check(result.returncode == 2 and b"open failed:" in result.stderr,
              f"limit {label}: {result.returncode} {result.stderr[-500:]}")

    # A byte above the limit cannot be recovered by shrinking 8-bit samples.
    data = bytearray(digi())
    struct.pack_into(">I", data, 176, samples * 1024 + 1)
    data += bytes(samples * 1024 + 1 - LENGTH)
    refused("digi", "too-large", data)
    raw = j2b(packed=False)
    for extra in (0, 1):
        padded = bytearray(raw + chunk(b"JUNK", bytes(unpacked * 1024 + extra - len(raw) - 8)))
        struct.pack_into("<I", padded, 4, len(padded) - 8)
        if extra:
            refused("j2b", "expanded", muse(padded))
        else:
            check(info(fixture("j2b", prefix="budget-full", data=muse(padded)))["codec"] == "J2B", "exact limit")
    return f"samples {samples} KiB, expanded module {unpacked} KiB"


def sniff():
    """Weak IMS and C67 detectors cannot steal another format's extension."""
    for kind, alias in (("ims", "mod"), ("c67", "mod"), ("digi", "ims"), ("dtm", "c67")):
        path = WORK / f"more-recognize-{kind}.{alias}"
        path.write_bytes(WRITERS[kind]())
        for mode in ("probe", "info"):
            check(info(path, mode)["codec"] == kind.upper(), f"{mode}: {path}")


def comparison():
    """Render only our synthetic tones with the same reference as test_xmp.py."""
    from common import FF
    worst = 0
    for name in ALL:
        path = fixture(name, prefix="reference")
        raw = subprocess.check_output([*FF, "-f", "libopenmpt", "-sample_rate", "47605", "-i", str(path),
                                       "-t", "2", "-f", "f32le", "-"])
        reference = frequency(np.frombuffer(raw, "<f4").reshape(-1, 2), 47605)
        pcm, meta = decode(path, DECODE)
        test = frequency(pcm.astype("f8") / (1 << 31), int(meta["rate"]))
        cents = abs(1200 * np.log2(test / reference))
        check(cents < 1.5, f"{name} differs by {cents:.3f} cents")
        worst = max(worst, cents)
    return f"{len(ALL)} synthetic loops, worst {worst:.2f} cents"


def cases():
    pairs = [("digi", "digi-packed"), ("dtm", "dtm-stereo"), ("dmf", "dmf-packed"),
             ("ams", "ams-packed"), ("gt2", "gt2-sam2"), ("j2b", "j2b-amff-raw"),
             ("j2b-am", "j2b-am-raw"), ("symmod", "symmod-packed"),
             ("plm", "plm-reversed"), ("symmod-wide", "symmod-delta16")]
    return ([(f"play and seek {name}", partial(playback, name)) for name in ALL] +
            [(f"{a} equals {b}", partial(equivalent, a, b)) for a, b in pairs] +
            [("DTM vibrato waveforms", dtm_vibrato), ("gzip", wrapped),
             ("invalid headers and lengths", reject), ("memory budgets", limits),
             ("renamed modules", sniff), ("pitch against libopenmpt", comparison)] +
            [(f"damage {name}", partial(damage, name)) for name in ALL])


if __name__ == "__main__":
    generate(Path(sys.argv[1]) if len(sys.argv) == 2 else WORK)
