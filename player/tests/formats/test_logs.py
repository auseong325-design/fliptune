"""Synthetic register logs. Run with run.py logs, or generate a small card set
with python3 test_logs.py /tmp/tones --seconds 8. No external music or tools.
"""
import argparse
import itertools
import struct
import subprocess
from pathlib import Path

import numpy as np

from common import DECODE, SAN, WORK, check, decode, fuzz, info, stress

BOM = b"\xef\xbb\xbf"
TITLE, ARTIST, ALBUM = "하늘 青空", "유리 ゆり", "기록 試験"
JP = "青い空"
PSG_CLOCK = 1773400
OPL_CLOCK = 3579545


def ay(clock=PSG_CLOCK, hz=440, ch=0):
    period = round(clock / (16 * hz))
    return [(2 * ch, period & 255), (2 * ch + 1, period >> 8), (7, 63 ^ (1 << ch)), (8 + ch, 15)]


def opl(hz=440, pan=0x30):
    value = round(hz * 65536 * 72 / OPL_CLOCK)
    return [(1, 32), (0x20, 0x21), (0x23, 0x21), (0x40, 63), (0x43, 4), (0x60, 0xf0), (0x63, 0xf0),
            (0x80, 15), (0x83, 15), (0xc0, pan), (0xa0, value & 255), (0xb0, 0x30 | value >> 8)]


def varint(n, little=False):
    v = [n & 127]
    while n >= 128:
        n >>= 7
        v.append(n & 127)
    if not little:
        v.reverse()
    return bytes(b | 128 for b in v[:-1]) + bytes(v[-1:])


def wait(n):
    return b"\xff" if n == 1 else b"\xfe" + varint(n - 2, True)


def writes(items, command=0):
    return b"".join(bytes((command, r, d)) for r, d in items)


def s98(body, devices=(), version=3, loop=None, tick=(1, 1000), tags=b"", prefix=False):
    table = b"".join(struct.pack("<4I", *dev, 0) for dev in devices)
    if version == 2:
        table += bytes(16)
    tag_at = 32 + len(table)
    start = tag_at + (len(tags) if prefix else 0)
    if not prefix:
        tag_at = start + len(body) + 1
    header = struct.pack("<4s7I", f"S98{version}".encode(), *tick, 0, tag_at if tags else 0, start,
                         start + loop if loop is not None else 0, len(devices) if version == 3 else 0)
    return header + table + (tags if prefix else b"") + body + b"\xfd" + (b"" if prefix else tags)


def dro(version=2, ms=1000, mode=0, short=False):
    # Hardware type in the v2 numbering. In dual mode pan each oscillator.
    pairs = [(0, r, v) for r, v in opl()]
    if mode == 1:
        pairs += [(1, r, v) for r, v in opl(660)]
    if mode == 2:
        pairs = [(1, 5, 1)] + [(1, r, v) for r, v in opl(440, 0x20)]
    if version == 1:
        data = bytearray()
        selected = 0
        for bank, reg, val in pairs:
            if bank != selected:
                data.append(2 + bank)
                selected = bank
            if reg <= 4:
                data.append(4)
            data.extend((reg, val))
        data += struct.pack("<BBBH", 0, 99, 1, ms - 101)
        return (b"DBRAWOPL" + struct.pack("<HHIIB", 0, 1, ms, len(data), (0, 2, 1)[mode])
                + (b"" if short else bytes(3)) + data)
    table = bytes(dict.fromkeys(r for _, r, _ in pairs))
    data = b"".join(bytes((table.index(r) | (b << 7), v)) for b, r, v in pairs)
    data += bytes((0x7f, ms // 256 - 1))
    if ms % 256:
        data += bytes((0x7e, ms % 256 - 1))
    return b"DBRAWOPL" + struct.pack("<III6B", 2, len(data) // 2, ms, mode, 0, 0, 0x7e, 0x7f, len(table)) + table + data


def imf(rate=560, seconds=1, chunk=True, tags=True):
    body = b"".join(struct.pack("<BBH", r, d, rate * seconds if r == 0xb0 else 0) for r, d in opl())
    if not chunk:
        return bytes(4) + body
    extra = b"\x1a" + BOM + TITLE.encode() + b"\0" + ARTIST.encode() + bytes(11) if tags else b""
    return struct.pack("<H", len(body)) + body + extra


def psg(seconds=1, rate=50, short=False):
    h = b"PSG\x1a" + (b"" if short else bytes([10, rate]) + bytes(10))
    body = b"\xff" + b"".join(bytes(pair) for pair in ay())
    frames = seconds * rate - 1
    while frames >= 4:
        n = min(255, frames // 4)
        body += bytes((254, n))
        frames -= 4 * n
    return h + body + b"\xff" * frames + b"\xfd"


def matrix(frames, clock=2000000, width=14, planar=True, envelope=False):
    regs = bytearray(width)
    for r, v in ay(clock):
        regs[r] = v
    regs[13] = 255
    if envelope:
        regs[8], regs[11], regs[12] = 16, 100, 1
    data = bytearray(regs * frames)
    if envelope:
        data[13] = 10
    return b"".join(data[r::width] for r in range(width)) if planar else bytes(data)


def ym(version="6", seconds=1, rate=50, loop=0, planar=True, envelope=False):
    if version in ("2", "3", "3b"):
        return (("YM" + version).ljust(4, "!").encode() + matrix(seconds * 50, envelope=envelope)
                + (struct.pack(">I", loop) if version == "3b" else b""))
    frames = seconds * rate
    h = f"YM{version}!LeOnArD!".encode() + struct.pack(">IIHIHIH", frames, int(planar), 1, 2000000, rate, loop, 2)
    tags = BOM + TITLE.encode() + b"\0" + ARTIST.encode() + b"\0Test\0"
    return h + b"\0\0" + struct.pack(">I", 3) + b"abc" + tags + matrix(frames, width=16, planar=planar,
                                                                      envelope=envelope) + b"End!"


def field(n, width):
    return format(n, f"0{width}b")


def flush(bits):
    bits += "0" * (-len(bits) % 8)
    return int(bits, 2).to_bytes(len(bits) // 8, "big")


def lh5_runs(data):
    """Singleton Huffman alphabets, one block per run."""
    blocks = []
    for b, run in itertools.groupby(data):
        count = len(list(run))
        blocks.append(field(count, 16) + "0" * 19 + field(b, 9) + "0" * 8)
    return flush("".join(blocks))


def lh5(data):
    """A real three-tree block. Test literals, overlapping 3-byte matches,
    nontrivial distances, the extra zeros after length 3 and bit alignment.
    """
    bits = []
    i = 0
    while i < len(data):
        for distance in (1, 5, 6, 7, 8):
            j = i - distance
            if j >= 0 and i + 3 <= len(data) and data[j:j+3] == data[i:i+3]:
                bits.append("1" * 9 + ("0" if distance == 1 else "1" + field(distance - 5, 2)))
                i += 3
                break
        else:
            bits.append("111111110" if data[i] == 255 else field(data[i], 8))
            i += 1
    # Lengths 8 and 9 use symbols 10,11. The first 255 literals are 8-bit
    # codes. Literal 255 and match symbol 256 complete the tree at length 9.
    pre = field(12, 5) + "000" * 3 + "11" + "000" * 4 + "001001"
    main = field(257, 9) + "0" * 255 + "11"
    pos = field(4, 4) + "001000000001"
    return flush(field(len(bits), 16) + pre + main + pos + "".join(bits))


def crc16(data):
    crc = 0
    for b in data:
        crc ^= b
        for _ in range(8):
            crc = (crc >> 1) ^ (0xa001 if crc & 1 else 0)
    return crc


def lha(data, level=0, store=False):
    packed = data if store else lh5(data)
    method = b"-lh0-" if store else b"-lh5-"
    h = bytearray(struct.pack("<H5sIIIBB", 0, method, len(packed), len(data), 0, 32, level))
    if level < 2:
        h += b"\x04t.ym"
    h += struct.pack("<H", crc16(data))
    if level == 1:
        h += b"M\0\0"
    if level == 2:
        h += b"M" + struct.pack("<HBHHB", 5, 0, 0, 7, 1) + b"t.ym\0\0"
    if level < 2:
        h[0], h[1] = len(h) - 2, sum(h[2:]) & 255
    else:
        struct.pack_into("<H", h, 0, len(h))
        struct.pack_into("<H", h, 27, crc16(h))
    return bytes(h) + packed + b"\0"


def vtx(seconds=1, chip=b"ay", stereo=0, loop=0, pack=lh5, rate=50):
    data = matrix(rate * seconds, clock=PSG_CLOCK)
    return (chip + struct.pack("<BHIBHI", stereo, loop, PSG_CLOCK, rate, 2026, len(data))
            + BOM + TITLE.encode() + b"\0" + ARTIST.encode() + b"\0source\0editor\0comment\0" + pack(data))


def cmf(seconds=1, version=1, events=None, embedded=True):
    text = BOM + TITLE.encode() + b"\0" + ARTIST.encode() + b"\0"
    patch = bytes([0x21, 0x21, 63, 4, 0xf0, 0xf0, 15, 15, 0, 0, 0]) + bytes(5) if embedded else b""
    start = 40 if version else 37
    offset = start + len(text)
    h = b"CTMF" + struct.pack("<BB7H", version, 1, offset, offset + len(patch), 120, 500, start,
                              start + len(BOM) + len(TITLE.encode()) + 1, 0)
    h += bytes([1] * 16) + (struct.pack("<HH", int(embedded), 120) if version else bytes([int(embedded)]))
    if events is None:
        events = b"\x00\xc0\x00\x00\x90\x45\x7f" + varint(500 * seconds) + b"\x45\x00\x00\xff\x2f\x00"
    return h + text + patch + events


def fixtures(seconds=8):
    """One continuous test oscillator per extension for emulator smoke tests."""
    tags = b"[S98]" + BOM + f"title={TITLE}\nartist={ARTIST}\ngame={ALBUM}\n".encode() + b"\0"
    return {
        "01-Tone.s98": s98(writes(ay()) + wait(seconds * 1000), [(15, PSG_CLOCK, 0)], tags=tags),
        "02-Tone.dro": dro(ms=seconds * 1000),
        "03-Tone.wlf": imf(700, seconds, chunk=False),
        "04-Tone.imf": imf(560, seconds),
        "05-Tone.psg": psg(seconds),
        "06-Tone.ym": lha(ym(seconds=seconds)),
        "07-Tone.vtx": vtx(seconds),
        "08-Tone.cmf": cmf(seconds),
    }


def save(name, data):
    out = WORK / "logs" / name
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(data)
    return out


def render(name, data, seconds=1, tags=False, hz=440, side=0, seek=False):
    path = save(name, data)
    pcm, meta = decode(path)
    rate = int(meta["rate"])
    check(rate in (32728, 47605) and meta["bits"] == "16" and pcm.shape[1] == 2, f"{name}: format {meta}")
    check(meta["codec"] == path.suffix[1:].upper(), f"{name}: codec {meta['codec']}")
    check(len(pcm) == int(meta["frames"]) and abs(len(pcm) - seconds * rate) < 1.01,
          f"{name}: length {len(pcm)} / {rate}, expected {seconds}")
    if tags:
        check((meta["title"], meta["artist"]) == (TITLE, ARTIST), f"{name}: tags {meta}")
    probe = info(path, mode="probe")
    for k in ("frames", "codec", "title", "artist", "album"):
        check(meta[k] == probe[k], f"{name}: probe {k}: {probe[k]} vs {meta[k]}")
    if hz:
        tone(pcm, rate, side, hz, name)
    if seek:
        result = stress(path, 12)
        check(result["moved"] == 0 and result["ratio"] < 0.012, f"{name}: seek {result}")
    return pcm, meta


def tone(pcm, rate, side, hz, name, start=0.1, stop=0.85):
    part = pcm[round(start * rate):round(stop * rate), side].astype("f8") / 65536
    check(len(part) and part.std() > 50, f"{name}: silent channel {side}")
    fft = np.abs(np.fft.rfft((part - part.mean()) * np.hanning(len(part)), 1 << 18))
    got = np.argmax(fft[100:]) + 100
    got *= rate / (1 << 18)
    check(abs(got / hz - 1) < 0.005, f"{name}: pitch {got:.2f} vs {hz}")


def silence(pcm, side):
    return np.max(np.abs(pcm[:, side].astype("i8"))) < 65536 * 4


def card():
    for name, data in fixtures(2).items():
        render(name, data, 2, tags=name.endswith(("s98", "imf", "ym", "vtx", "cmf")), seek=True)
        path = WORK / "logs" / name
        check(info(path, tool=DECODE)["frames"] == info(path)["frames"], f"optimized/sanitized {name}")
    return "8 extensions, pitch, length, probe, tags and random seeks"


def versions():
    opna = writes(ay(7987200 // 4)) + wait(1000)
    _, meta = render("v1.s98", s98(opna, version=1, tags=JP.encode("shift_jis") + bytes(4), prefix=True), seek=True)
    check(meta["title"] == JP, f"v1 title {meta}")
    render("v3-default.s98", s98(opna))
    render("v3-timer.s98", s98(writes(ay(7987200 // 4)) + wait(100), tick=(0, 0)))
    tags = b"[S98]" + BOM + f"TiTlE={TITLE}\r\nARTIST = {ARTIST}\r\ngame={ALBUM}\nGENRE=Test".encode()
    for v in (2, 3):
        devices = [(15, PSG_CLOCK, 2), (1, 4000000, 1)]
        body = writes(ay()) + writes(ay(2000000, 660), 2) + wait(999) + b"\xff"
        pcm, meta = render(f"dual-v{v}.S98", s98(body, devices, version=v, tags=tags), tags=True, seek=True)
        tone(pcm, int(meta["rate"]), 1, 660, "right PSG")
        check((meta["album"], meta["genre"]) == (ALBUM, "Test"), f"tags {meta}")
    sjis = b"[S98]title=" + JP.encode("shift_jis") + b"\n"
    _, meta = render("opn.s98", s98(writes(ay(1996800)) + wait(1000), [(2, 3993600, 0)], tags=sjis))
    check(meta["title"] == JP, f"v3 Shift-JIS {meta}")
    for encoding, value in [("shift_jis", JP), ("utf-8", TITLE)]:
        tags = (BOM if encoding == "utf-8" else b"") + (
            f"[S98]ＴｉＴｌＥ＝{value}\nＣＯＭＰＯＳＥＲ = {value}\n").encode(encoding)
        path = save(f"wide-{encoding}.s98", s98(opna, tags=tags, prefix=True))
        for mode in ("info", "probe"):
            meta = info(path, mode=mode)
            check(meta["title"] == value and meta["artist"] == value, f"full-width {encoding}: {meta}")
    return "v1, v2, v3, OPNA default, OPN and two AY clocks with opposite sides"


def translated(name, kind, clock):
    """Translate only locally generated test_vgm oscillators to S98 commands."""
    import test_vgm
    original = test_vgm.SONGS[name]()
    body = bytearray()
    for at, count in test_vgm.sizes(original.body):
        p = original.body[at:at+count]
        if p[0] == 0x61:
            body += wait(int.from_bytes(p[1:], "little"))
        elif p[0] == 0x50:
            body += bytes([0, 0, p[1]])
        elif p[0] == 0x67:
            check(p[2] == 0x81, "unexpected VGM data block")
            # Program a linear OPNA upload instead of giving it a ROM image.
            body += writes([(0, 0x60), (1, 2), (2, 0), (3, 0)], 1)
            body += writes(((8, value) for value in p[15:]), 1)
        else:
            check(count == 3, f"unexpected VGM command {p[0]}")
            body += bytes([int(p[0] in (0x53, 0x57, 0x5f)), p[1], p[2]])
    return original, s98(body, [(kind, clock, 0)], tick=(1, 44100))


def s98_chips():
    chips = [("ym2149", 1, 3579544), ("opn", 2, 3993600), ("opn2", 3, 7670454),
             ("opna", 4, 7987200), ("opna_b", 4, 7987200), ("opm", 5, OPL_CLOCK),
             ("opll", 6, OPL_CLOCK), ("opl", 7, OPL_CLOCK), ("opl2", 8, OPL_CLOCK),
             ("opl3", 9, 4 * OPL_CLOCK), ("ay", 15, 1789772), ("sn", 16, OPL_CLOCK)]
    worst = 0.0
    for name, kind, clock in chips:
        original, trace = translated(name, kind, clock)
        ref, _ = decode(save(f"source-{name}.vgm", original.bytes()))
        pcm, _ = render(f"s98-{name}.s98", trace, original.ticks / 44100, hz=None)
        error = np.sum((pcm.astype("f8") - ref) ** 2) / np.sum(ref.astype("f8") ** 2)
        check(error < 0.0001, f"{name}: VGM/S98 relative energy error {error}")
        if name == "opna_b":
            seeks = stress(WORK / "logs" / "s98-opna_b.s98", 3)
            check(seeks["moved"] == 0 and seeks["ratio"] < 0.02, f"RAM restore {seeks}")
        worst = max(worst, error)
    return f"11 device IDs, OPNA ADPCM upload and drums, worst VGM difference {worst:.2g}"


def loops():
    prefix = writes(ay()) + wait(500)
    body = prefix + writes(ay(PSG_CLOCK, 660)) + wait(500)
    pcm, meta = render("loop.s98", s98(body, [(15, PSG_CLOCK, 0)], loop=len(prefix)), 9.5, hz=None, seek=True)
    rate = int(meta["rate"])
    tone(pcm, rate, 0, 440, "intro", 0.1, 0.45)
    tone(pcm, rate, 0, 660, "loop", 1.1, 1.4)
    check(np.max(np.abs(pcm[-rate//10:].astype("i8"))) < 100 * 65536, "end fade")
    for name, data in [("3b.ym", ym("3b", loop=25)), ("ym6.ym", ym(loop=25)), ("loop.vtx", vtx(loop=25))]:
        render(name, data, 9.5, tags=name != "3b.ym", seek=True)
    return "intro, two passes, 8 s fade and backward seeks"


def timing():
    chips = [(15, PSG_CLOCK, 0)]
    for name, tick, waits, seconds in [
        ("12h", (1, 1000000), [3600000000] * 12, 43200),
        ("ratio", (0xffffffff, 0xffffffff), [2], 2),
        ("fraction", (1001, 60000), [599], 599 * 1001 / 60000),
        ("dense", (1, 44100), [1] * 44100, 1),
    ]:
        data = s98(writes(ay()) + b"".join(wait(n) for n in waits), chips, tick=tick)
        path = save(f"clock-{name}.s98", data)
        result = info(path)
        check(int(result["frames"]) == int(np.ceil(int(result["rate"]) * seconds)), f"timing {name}: {result}")
        check(info(path, mode="probe")["frames"] == result["frames"], f"timing probe {name}")
        if seconds <= 10:
            render(f"clock-{name}.s98", data, seconds, seek=True)
    return "12 hours, >32-bit tick totals, exact rational ceilings and 44100 delays/s"


def bounds():
    # For a clock of rate*64, one timer unit is exactly 2^17. A period
    # of 32768 used to wrap a plain 32-bit multiply all the way to zero.
    for rate in (32728, 47605):
        clock = rate * 64
        body = writes(ay(clock) + [(11, 0), (12, 128), (13, 10), (8, 16)]) + wait(1000)
        path = save(f"long-envelope-{rate}.s98", s98(body, [(15, clock, 0)]))
        result = subprocess.run([SAN, "survive", str(path)], timeout=8, capture_output=True)
        check(result.returncode == 0, f"long envelope {result.stderr[-500:]}")
        check(info(path)["codec"] == "S98", "timer test file was rejected")
    # A maximal initial upload with a live PSG following it. All samples
    # are synthesized, including the sample RAM contents.
    ram = writes([(0, 0x60), (1, 2), (2, 0), (3, 0)], 1) + b"\x01\x08\x80" * 0x40000
    ram += writes([(0, 1)], 1) + writes(ay(1996800)) + wait(1000)
    render("full-ram.s98", s98(ram), seek=True)
    return "AY timer bounds, 256 KiB OPNA startup upload and seeks"


def dos():
    ref = None
    for suffix, data in [("old.dro", dro(1, short=True)), ("v1.dro", dro(1)), ("v2.dro", dro(2)),
                         ("id0.imf", imf(chunk=False)), ("id1.imf", imf(tags=False)),
                         ("chunk.wlf", imf(700)), ("bare.WLF", imf(700, chunk=False))]:
        pcm, _ = render(suffix, data, seek=True)
        if ref is not None:
            check(np.array_equal(ref, pcm), f"{suffix} differs from identical OPL trace")
        ref = pcm
    for version in (1, 2):
        pcm, meta = render(f"dual-{version}.dro", dro(version, mode=1), seek=True)
        tone(pcm, int(meta["rate"]), 1, 660, "right OPL2")
        pcm, meta = render(f"opl3-{version}.dro", dro(version, mode=2), side=1, seek=True)
        check(silence(pcm, 0), f"OPL3 {version}: bank/pan")
    return "7 identical OPL2 renders, dual OPL2 and OPL3 on each version"


def dumps():
    a, _ = render("irq.psg", psg(1, 60))
    b, _ = render("short.psg", psg(short=True))
    check(np.array_equal(a, b), "PSG header/interrupt counting")
    ref = None
    for name, data in [("ym2.ym", ym("2")), ("ym3.ym", ym("3")), ("ym5.ym", ym("5", planar=False)),
                       ("ym6.ym", ym("6", rate=60)), ("stored.ym", lha(ym(), store=True))] + [
                       (f"lha{i}.ym", lha(ym(), level=i)) for i in range(3)]:
        pcm, meta = render(name, data, tags=name not in ("ym2.ym", "ym3.ym"))
        if ref is not None:
            check(np.array_equal(ref, pcm), f"register order {name}")
        ref = pcm
    a, _ = render("envelope.ym", ym("3", envelope=True), hz=None)
    b, _ = render("envelope6.ym", ym("6", planar=False, envelope=True), hz=None)
    check(np.array_equal(a, b) and a.std() > 1e6, "envelope sentinel")
    for i, pack in enumerate((lh5, lh5_runs)):
        pcm, _ = render(f"left{i}.vtx", vtx(stereo=1, pack=pack))
        check(silence(pcm, 1), "VTX ABC pan")
    pcm, _ = render("right.vtx", vtx(chip=b"ym", stereo=6), side=1)
    check(silence(pcm, 0), "VTX CBA pan")
    return "PSG, planar/packed YM2/3/5/6, LHA 0/1/2 and raw VTX LH5"


def creative():
    for v in (0, 1):
        render(f"v{v}.cmf", cmf(version=v), tags=True, seek=True)
    # One cue before the note, explicit volume/depth, a half-semitone up,
    # a channel outside OPL2's first nine and running status for note-off.
    song = b"\0\xff\x06\x03cue\0\xf0\x02\x01\xf7\0\xbf\x63\x03\0\x68\x40\0\x9f\x45\x7f"
    song += varint(500) + b"\x45\x00\x00\xfc"
    render("controllers.cmf", cmf(events=song), hz=440 * 2 ** (1/24), seek=True)
    song = b"\0\xb0\x67\x01\0\x9b\x45\x7f" + varint(500) + b"\x8b\x45\0\0\xff\x2f\0"
    pcm, _ = render("rhythm.cmf", cmf(events=song), hz=None)
    check(pcm.std() > 1e6, "CMF percussion silent")
    pcm, _ = render("builtin.cmf", cmf(embedded=False), hz=None)
    check(pcm.std() > 1e6, "fallback silent")
    return "1.0/1.1, running status, controllers, SysEx, rhythm and fallback"


def replaced(data, at, value, fmt="<I"):
    copy = bytearray(data)
    struct.pack_into(fmt, copy, at, value)
    return bytes(copy)


def invalid():
    body = writes(ay()) + wait(1000)
    devices = [(15, PSG_CLOCK, 0)]
    valid = s98(body, devices)
    bank = imf(chunk=False) + bytes(20)
    bad = {
        "s98": [
            b"S983", valid[:-1], valid[:-4] + b"\xfe\x80", s98(body, devices, loop=1),
            s98(body, devices, loop=len(body)), s98(b"\x02\x07\x00\xff", devices),
            s98(body, [(15, 0, 0)]), s98(body, devices * 3), s98(body, [(99, PSG_CLOCK, 0)]),
            s98(writes(ay()) + b"\xfe\xff\xff\xff\xff\x7f", devices),
            s98(writes(ay()) + wait(43200001), devices), replaced(valid, 12, 1),
            replaced(valid, 28, 65), replaced(valid, 20, 31), replaced(valid, 16, len(valid) + 1),
            s98(writes(ay()) + wait(2), devices, loop=0, tick=(1, 1000000000)),
            s98(writes([(8, 15)]) * 8193 + wait(1000), devices),
            s98(writes(ay()) + wait(1), [(4, 500000, 0)]),
        ],
        "dro": [dro()[:-1], dro(1)[:-5], replaced(dro(), 12, 0xffffffff), replaced(dro(), 21, 1, "B"),
                replaced(dro(), 22, 1, "B"), replaced(dro(), 25, 129, "B"), replaced(dro(), -2, 77, "B"),
                dro()[:12], b"DBRAWOPL" + bytes(40)],
        "imf": [bytes(64), imf(tags=False)[:-1], b"random" * 8, bank[:60] + b"IM10" + bank[64:]],
        "wlf": [bytes(12), b"abc"],
        "psg": [b"PSG\x1a", psg()[:-1] + b"\xfe", psg()[:-1] + b"\x08", b"PSG\x1a" + bytes(12) + b"\xff\xfd"],
        "ym": [ym()[:-5], ym("3")[:-1], replaced(ym(), 12, 0xffffffff, ">I"),
               replaced(ym(), 26, 0, ">H"), replaced(ym(), 36, 0xffffffff, ">I"),
               replaced(ym(), 28, 100, ">I"), lha(ym())[:-7], replaced(lha(ym()), 1, 0, "B"),
               replaced(lha(ym(), 2), 21, 0, "<H"), lha(ym()) + b"extra",
               replaced(lha(ym(), 2), 24, 0xffff, "<H"), replaced(lha(ym(), 2), 27, 0, "<H")],
        "vtx": [vtx()[:20], vtx()[:-3], replaced(vtx(), 12, 0x7ffffffe), replaced(vtx(), 9, 0, "B"),
                vtx(pack=lambda _: bytes(40)), vtx(pack=lambda _: b"\0\x01\xff\xff\xff"),
                vtx(pack=lambda _: flush("0" * 15 + "1" + field(5, 5) + "1" * 16))],
        "cmf": [cmf()[:-1], cmf(events=b"\x80" * 5), cmf(events=b"\0\x45\x7f"), cmf(events=b"\0\xff\x03\x7f"),
                replaced(cmf(), 36, 0xffff, "<H"), replaced(cmf(), 12, 0, "<H"), cmf(events=b"\0\x90\x45\xff")],
    }
    count = 0
    for ext, variants in bad.items():
        for i, data in enumerate(variants):
            path = save(f"invalid-{i}.{ext}", data)
            result = subprocess.run([SAN, "info", str(path)], capture_output=True, timeout=8)
            check(result.returncode == 2 and b"open failed:" in result.stderr,
                  f"{path.name}: {result.returncode} {result.stdout} {result.stderr[-500:]}")
            count += 1
    return f"{count} malformed inputs rejected"


def damaged():
    files = fixtures(1)
    files.update({"v1.dro": dro(1), "dual.dro": dro(mode=1), "plain.ym": ym(), "cmf0.cmf": cmf(version=0)})
    for name, data in files.items():
        fuzz(save("damage-" + name, data), 12)
    return f"{12 * len(files)} truncated and altered files under sanitizers"


def arm():
    from test_stream import arm_program, arm_equal
    shims = """
    size_t music_inflate_work(void) { return 0; }
    size_t music_inflate(void *w, const uint8_t *s, size_t n, uint8_t *d, size_t c, bool z) { return 0; }
    uint8_t *dio_load(decoder_t *d, uint32_t max, uint32_t *size)
    {
        uint8_t *p = calloc(1, d->file_size + 16);
        d->io_pos = 0;
        if (p) *size = dio_read(d, p, d->file_size);
        return p;
    }
    """
    program = arm_program("logs", "vgm_ops", ["vgm"], shims)
    if not program:
        return "SKIPPED, missing ARM compiler or qemu-arm"
    files = fixtures(1)
    files.update({"extra.s98": translated("opna_b", 4, 7987200)[1], "dual.dro": dro(1, mode=1),
                  "stereo.vtx": vtx(stereo=6), "opl3.dro": dro(mode=2)})
    count = sum(arm_equal(program, save("arm-" + name, data)) for name, data in files.items())
    return f"{len(files)} files and {count} samples identical on ARM and host"


def cases():
    return [("card", card), ("S98 versions", versions), ("S98 chips", s98_chips), ("loops", loops), ("timing", timing),
            ("bounds", bounds), ("OPL captures", dos), ("AY frames", dumps), ("CMF", creative), ("invalid", invalid),
            ("damaged", damaged), ("ARM", arm)]


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description="Generate single-oscillator DS and DSi register log fixtures")
    parser.add_argument("directory", type=Path)
    parser.add_argument("--seconds", type=int, choices=range(1, 61), default=8, metavar="1..60")
    args = parser.parse_args()
    args.directory.mkdir(parents=True, exist_ok=True)
    for name, data in fixtures(args.seconds).items():
        target = args.directory / name
        target.write_bytes(data)
        print(target)
