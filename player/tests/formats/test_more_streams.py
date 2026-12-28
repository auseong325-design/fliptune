"""Synthetic console streams. Run with the real host engine via run.py more_streams.

No external recordings. Pack the containers here from seeded noise and use the
independent Python DSP and PS ADPCM models in test_stream for the expected PCM.
"""
import struct
import subprocess
from functools import partial

import numpy as np

from common import SAN, WORK, check, info, reference
from test_stream import (COEF, adpcm_info, arm_equal, arm_program, dsp, dsp_head, interleave, material, nibble,
                         noise_dsp, played, psx, verify)

RATE = 24000
SAMPLES = 40007


def align(raw, size, fill=0):
    return raw + bytes([fill]) * (-len(raw) % size)


def idsp(channels=2, block=16, pad=16, loop=(3011, 38003)):
    parts, pcm, coefs = material(2, True, channels, SAMPLES, 171)
    data = interleave(parts, block or len(parts[0]), pad)
    top = struct.pack(">4s11I", b"IDSP", 0, channels, RATE, SAMPLES, *(loop or (0, 0)), block, 64, 96,
                      64 + 96 * channels, len(data) // channels)
    heads = b"".join(dsp_head(p, c, SAMPLES, RATE, loop) for p, c in zip(parts, coefs))
    return top.ljust(64, b"\0") + heads + data, pcm[:, :2], loop


def mca(version, channels=2, cues=0, samples=SAMPLES):
    parts, pcm, coefs = material(2, False, channels, samples, 172)
    data = interleave(parts, 256, 256 if version == 3 else 8)
    loop = None if version == 3 else (1103, samples - 28)
    records = b"".join(struct.pack("<16h", *coef) + bytes(16) for coef in coefs)
    head = 0x2c if version == 3 else 0x34
    top = bytearray(head)
    struct.pack_into("<4s4H6IfH", top, 0, b"MADP", version, 0, channels, 256, samples, RATE, *(loop or (0, 0)),
                     0 if version == 3 else head + len(records), len(data), samples / RATE, cues)
    table = bytes([0xab]) * (20 * cues) + records
    if version == 5:
        table = align(table, 256)
        struct.pack_into("<I", top, head - 4, head + len(table))
    return bytes(top) + table + data, pcm, loop


def ktss(version, tracks=1, channels=2):
    parts, pcm, coefs = material(2, False, tracks * channels, SAMPLES, 173)
    audio = interleave(parts, 8)
    start, stride = (0x40, 0x2e) if version == 1 else (0x5c, 0x60)
    header = bytearray(start + stride * len(parts))
    loop = (1507, SAMPLES - 5)
    for i, coef in enumerate(coefs):
        struct.pack_into("<16h", header, start + stride * i, *coef)
    header = bytearray(align(bytes(header), 32))
    struct.pack_into("<4sI", header, 0, b"KTSS", len(header) + len(audio))
    struct.pack_into("<4BIBBH4I", header, 0x20, 2, 0, version, version, len(header) - 0x20, tracks, channels,
                     0, RATE, SAMPLES, loop[0], loop[1] - loop[0])
    return bytes(header) + audio, pcm[:, :channels], loop


def wave_pair(bns=False, codec=2, channels=2, label=False, reverse=False):
    parts, pcm, coefs = material(codec, True, channels, SAMPLES, 174)
    loop = (5091, SAMPLES)
    audio, locations = b"", []
    for p in parts:
        locations.append(len(audio))
        audio += align(p, 32, 0xa9)
    # Each offset is relative to the wave record. Put extra alignment between
    # the channel table and its records to catch hard-coded stereo offsets.
    table, stride = (24, 12) if bns else (28, 28)
    entries = table + 4 * channels + 4
    co = entries + stride * channels
    wave = bytearray(co)
    units = (lambda x: x) if bns or codec != 2 else nibble
    struct.pack_into(">4BH2x3I", wave, 0, 0 if bns else codec, 1, channels, 0, RATE, units(loop[0]),
                     units(SAMPLES), table)
    for i, pos in enumerate(locations):
        struct.pack_into(">I", wave, table + i * 4, entries + stride * i)
        struct.pack_into(">II", wave, entries + stride * i, pos, co + 48 * i if codec == 2 else 0)
        if codec == 2:
            wave += adpcm_info(">", parts[i], coefs[i], loop, True)[:48]

    def section(name, body):
        return name + struct.pack(">I", 8 + len(body)) + body

    if bns:
        a, b = section(b"INFO", wave), section(b"DATA", audio)
        if reverse:
            a, b = b, a
        magic, version, tail = b"BNS ", 0x100, b""
    else:
        a = section(b"DATA", bytes(24))
        b = section(b"WAVE", struct.pack(">II", 1, 16) + wave)
        magic, version = b"RWSD", 0x102
        tail = (section(b"LABL", bytes(56)) if label else b"") + audio
    top = struct.pack(">4sHHIHH4I", magic, 0xfeff, version, 32 + len(a) + len(b), 32, 2,
                      32, len(a), 32 + len(a), len(b))
    return top + a + b + tail, pcm, loop


def hps(channels=2, sizes=(59024, 7211, 8127), back=1):
    """Generate separately seeded blocks, each with its own nonzero state."""
    top = bytearray(0x80)
    struct.pack_into(">8sII", top, 0, b" HALPST\0", RATE, channels)
    samples = sum(sizes)
    for c in range(channels):
        struct.pack_into(">4I16h", top, 16 + c * 56, 0x10000, 2, nibble(samples - 1), 2, 0, 0, *COEF[c][2:])
    starts, pcm, data = [], [], bytearray()
    for i, n in enumerate(sizes):
        starts.append(len(top) + len(data))
        header, block, lines = bytearray(32), b"", []
        for c in range(channels):
            coef = [0, 0, *COEF[c][2:]]
            # Prefix a frame of predictor 0 only in the model to prime history.
            warm = bytes(7) + bytes([0x49 + c + i % 3])
            initial = dsp(warm, coef, 14)
            part = b"\x20" + noise_dsp(180 + 2 * i + c, n)[1:]
            struct.pack_into(">HhhH", header, 12 + 8 * c, part[0], initial[-1], initial[-2], 0)
            lines.append(dsp(warm + part, coef, n + 14)[14:])
            block += align(part, 32, 0x6d)
        next_at = starts[-1] + len(header) + len(block)
        if i + 1 == len(sizes):
            next_at = starts[back] if back is not None else 0xffffffff
        struct.pack_into(">III", header, 0, len(block), nibble(n - 1), next_at)
        data += header + block
        pcm.append(np.array(lines).T)
    loop = (sum(sizes[:back]), samples) if back is not None else None
    return bytes(top + data), np.concatenate(pcm), loop


def playstation(channels, frames=1043, tagged=False):
    parts, pcm = [], []
    for c in range(channels):
        rng = np.random.default_rng(190 + c)
        data = rng.integers(0, 256, (frames, 16), dtype="u1")
        data[:, 0] = (rng.integers(0, 5, frames) << 4) | rng.integers(1, 13, frames)
        data[:, 1] = 0
        pcm.append(psx(data.tobytes()))
        if tagged:
            data[:, 1] = c
            data[-1, 1] |= 0x80
        parts.append(data.tobytes())
    return parts, np.array(pcm[:2]).T


def ads(codec, channels=2, block=0x800, sector=False, units=0):
    if codec in (2, 16):
        parts, pcm = playstation(channels)
    else:
        parts, pcm, _ = material(1, False, channels, 34816, 191)
    data = interleave(parts, block or len(parts[0]))
    start, end, loop = 0xffffffff, 0xffffffff, None
    if units == 1:
        start, end = loop = (2023, len(pcm) - 301)
    elif units:
        end = len(data) // units
        start = end // 3
        if codec in (2, 16):
            start -= start % (16 * channels // min(units, 16 * channels))
        loop = (start * units // channels // 16 * 28 if codec in (2, 16) else start * units // channels // 2, len(pcm))
    top = struct.pack("<4s7I4sI", b"SShd", 24, codec, RATE, channels, block, start, end, b"SSbd", len(data))
    return top.ljust(0x800 if sector else 0x28, b"\0") + data, pcm, loop


def vgs(channels, short=False):
    parts, pcm = playstation(channels, tagged=True)
    if short:
        part = bytearray(parts[1][:-16])
        part[-15] |= 0x80
        parts[1], pcm = bytes(part), pcm[:-28]
    top = b"VgS!" + struct.pack("<I", 2) + b"".join(struct.pack("<II", RATE, len(p) // 16) for p in parts)
    return top.ljust(0x80, b"\0") + interleave(parts, 16), pcm, None


def msf(codec, channels=2, looped=True):
    if codec == 3:
        parts, pcm = playstation(channels)
        unit, step = 16, 28
    else:
        parts, pcm, _ = material(1, codec == 0, channels, SAMPLES, 192)
        unit, step = 2, 1
    data = interleave(parts, unit)
    start, length = 199, len(pcm) // step - 211
    head = struct.pack(">4s7I", b"MSFC", codec, channels, len(data), RATE, int(looped),
                       start * unit * channels, length * unit * channels)
    loop = (start * step, (start + length) * step) if looped else None
    return head.ljust(64, b"\xff") + data, pcm, loop


def xvag(big, factor, extended=False):
    parts, pcm = playstation(2)
    data = interleave(parts, factor * 16)
    e = ">" if big else "<"
    fmt = struct.pack(e + "7I", 2, 6, len(pcm) - 9, len(pcm) - 9, factor, RATE, len(data))
    if extended:
        fmt += struct.pack(e + "II", 1, 1)
    head = struct.pack(e + "4sIB2xB", b"XVAG", 128, big, 0x61 if extended else 0x60)
    head = head.ljust(32, b"\0") + b"fmat" + struct.pack(e + "I", len(fmt)) + fmt
    return head.ljust(128, b"\0") + data, pcm[:-9], None


def samples():
    return [
        ("namco.idsp", idsp),
        ("planar.idsp", partial(idsp, 2, 0, None, None)),
        ("compact.idsp", partial(idsp, 2, 4096, 8)),
        ("multi.idsp", partial(idsp, 4, 256, 256)),
        ("one.idsp", partial(idsp, 1, 8, 8, None)),
        ("v3.mca", partial(mca, 3, 1)),
        ("v4.mca", partial(mca, 4, 2, 3)),
        ("v5.mca", partial(mca, 5, 2, 4)),
        ("mono.bns", partial(wave_pair, True, 2, 1)),
        ("reversed.bns", partial(wave_pair, True, reverse=True)),
        ("one.rwsd", partial(wave_pair, False, 2, 1)),
        ("label.brwsd", partial(wave_pair, label=True)),
        ("signed8.rwsd", partial(wave_pair, False, 0, 2)),
        ("signed16.brwsd", partial(wave_pair, False, 1, 2, True)),
        ("blocks.hps", hps),
        ("end.hps", partial(hps, 1, (207, 583, 4731), None)),
        ("sparse.hps", partial(hps, 2, (31,) * 521, 329)),
        ("self.hps", partial(hps, 2, (3011,), 0)),
        ("v1.ktss", partial(ktss, 1)),
        ("v3.ktss", partial(ktss, 3, 2)),
        ("first.ktss", partial(ktss, 1, 3, 1)),
        ("stereo.ads", partial(ads, 16, 2, 2048, True, 32)),
        ("sample.ss2", partial(ads, 16, 2, 16, False, 1)),
        ("capcom.ads", partial(ads, 2, 2, 256, False, 16)),
        ("mono.ss2", partial(ads, 16, 1, 0)),
        ("linear.ads", partial(ads, 1, 2, 2, True, 1)),
        ("sector.ss2", partial(ads, 0x80000001, 2, 512, False, 512)),
        ("units.ads", partial(ads, 1, 2, 256, False, 16)),
        ("single.vgs", partial(vgs, 1)),
        ("stems.vgs", partial(vgs, 6)),
        ("tail.vgs", partial(vgs, 4, True)),
        ("big.msf", partial(msf, 0)),
        ("single.msf", partial(msf, 1, 1)),
        ("little.msf", partial(msf, 1, 2, False)),
        ("adpcm.msf", partial(msf, 3)),
        ("le.xvag", partial(xvag, False, 1)),
        ("be.xvag", partial(xvag, True, 128, True)),
    ]


def valid(name, make):
    path = WORK / f"more-{name}"
    raw, pcm, loop = make()
    path.write_bytes(raw)
    ext = path.suffix[1:]
    codec = {"brwsd": "RWSD", "ss2": "ADS"}.get(ext, ext.upper())
    fields = info(path, "probe")
    check(fields["codec"] == codec and fields["gapless"] == "1", str(fields))
    result = verify(path, pcm, RATE, loop, rounds=16)
    # The first seek after opening has no state from a previous linear read.
    start = loop[1] + 3 if loop else len(pcm) - 23
    out = path.with_suffix(path.suffix + ".seek")
    run = subprocess.run([SAN, "seek", path, str(start), "13", out], capture_output=True, text=True, timeout=15)
    check(run.returncode == 0 and f"seek reached {start}" in run.stderr, run.stderr[-500:])
    actual = np.fromfile(out, "<i4").reshape(-1, pcm.shape[1])
    out.unlink()
    src = loop[0] + 3 if loop else start
    check(np.array_equal(actual, pcm[src:src+13].astype("i4") << 16), f"first seek to {start}")
    return result


def malformed():
    """Reject bad lengths, forged offsets, broken block chains and other codings."""
    tests = [
        ("idsp", idsp, [(4, ">I", 1), (8, ">I", 0x102), (0x1c, ">I", 23), (0x20, ">I", 0xfffffffc),
                         (0x24, ">I", 48), (0x2c, ">I", 0x80000000), (0x4e, ">H", 1)]),
        ("hps", partial(hps, 2, (237, 81), 0),
         [(4, "B", 0), (0x50, ">I", 38), (0x80, ">I", 1), (0x84, ">I", 0xfffffff0),
          (0x88, ">I", 0x84), (0x88, ">I", 0xffffffff), (0x88, ">I", 0xf0000000),
          (0xa0 + 2 * 160 + 8, ">I", 0x81)]),
        ("bns", partial(wave_pair, True), [(12, ">H", 16), (0x18, ">I", 0x20), (0x28, "B", 1),
                                           (0x38, ">I", 0xfffffff0), (0x40, ">I", 0xfffffff8),
                                           (0x50, ">I", 0xfffffff0), (0x58, ">I", 0)]),
        ("mca", partial(mca, 5, 2, 4), [(4, "<H", 6), (8, "<H", 0x102), (10, "<H", 0),
                                        (0x1c, "<I", 1), (0x28, "<H", 0xffff), (0x30, "<I", 0xfffffff0)]),
        ("rwsd", partial(wave_pair, label=True), [(6, ">H", 0x103), (0x48, ">I", 2), (0x4c, ">I", 0xffffffff),
                                                  (0x50, "B", 3), (0x64, ">I", 0xffffffff)]),
        ("ads", partial(ads, 16), [(8, "<I", 3), (16, "<I", 0x101), (20, "<I", 15),
                                    (0x20, "B", 0), (0x24, "<I", 0xffffff00)]),
        ("ss2", partial(ads, 1, 2, 512), [(12, "<I", 12000), (20, "<I", 0)]),
        ("ads", partial(ads, 16, sector=True), [(0x28, "<I", 0x1000)]),
        ("vgs", partial(vgs, 3), [(4, "<I", 3), (16, "<I", RATE // 2), (20, "<I", 123),
                                   (0x91, "B", 0), (0x81, "B", 255)]),
        ("msf", partial(msf, 3), [(4, ">I", i) for i in (2, 4, 5, 6, 7)] + [(12, ">I", 0xfffffffe)]),
        ("xvag", partial(xvag, False, 1, True), [(4, "<I", 0x20), (0x24, "<I", 33), (0x2c, "<I", 7),
                                                  (0x2c, "<I", 8), (0x2c, "<I", 9), (0x38, "<I", 0x10000001),
                                                  (0x44, "<I", 2), (0x48, "<I", 2)]),
        ("ktss", partial(ktss, 1), [(0x20, "B", 9), (0x22, "B", 2), (0x24, "<I", 0xfffffff0),
                                    (0x28, "B", 0), (0x29, "B", 0xff)]),
    ]
    total = 0
    for ext, build, edits in tests:
        path = WORK / f"more-damaged.{ext}"
        valid_data = build()[0]
        for change in [None, *edits]:
            data = bytearray(valid_data)
            if change:
                off, fmt, value = change
                struct.pack_into(fmt, data, off, value)
            else:
                # An RWSD bank may end in 31 bytes of alignment padding.
                del data[-(32 if ext == "rwsd" else 1):]
            path.write_bytes(data)
            for mode in ("info", "probe"):
                run = subprocess.run([SAN, mode, path], capture_output=True, text=True, timeout=10)
                check(run.returncode == 2 and "Unsupported file type" not in run.stderr,
                      f"{mode} {ext} {change}: {run.stdout[:100]} {run.stderr[-500:]}")
            total += 1
        path.unlink()
    return f"{total} damaged or unsupported streams rejected on open and probe"


def hps_limit():
    """Hit the last sparse interval, then exceed the supported block count."""
    path, out = WORK / "more-index.hps", WORK / "more-index.raw"
    for count in (65536, 65537):
        data = bytearray(128)
        struct.pack_into(">8s6I", data, 0, b" HALPST\0", RATE, 1, 8, 2, nibble(count - 1), 2)
        for i in range(count):
            # A single sample per block. Loop from the last block to a
            # header after the last stored index entry.
            target = i + 1 if i + 1 < count else count - 17
            data += struct.pack(">3I20xBB6x", 8, 2, 128 + 40 * target, 0, (i % 8) << 4)
        path.write_bytes(data)
        run = subprocess.run([SAN, "seek", path, str(count - 8), "18", out], capture_output=True, timeout=15)
        if count == 65536:
            check(run.returncode == 0, run.stderr[-500:])
            expected = np.r_[count-8:count, count-17:count-7] % 8
            check(np.array_equal(np.fromfile(out, "<i4") >> 16, expected), "last sparse interval")
            out.unlink()
        else:
            check(run.returncode == 2, f"excessive block count: {run.returncode}")
    path.unlink()
    return "65,536 blocks seek and loop, 65,537 rejected"


def ffmpeg():
    # ffmpeg truncates the predictor where the console rounds. Keep its
    # model separate from the one used for all engine comparisons above.
    parts, _ = playstation(2)
    ps = np.array([psx(p, exact=False) for p in parts]).T
    n = 14 * 32 * 90
    parts, _, coefs = material(2, False, 2, n, 172)
    gc = np.array([dsp(p, c, n, half=0) for p, c in zip(parts, coefs)]).T
    tests = [(f"v{v}.mca", mca(v, samples=n), gc) for v in (3, 4, 5)]
    tests += [("le.xvag", xvag(False, 1), ps), ("be.xvag", xvag(True, 1), ps),
              ("ps.ss2", ads(16, block=16), ps), ("pcm.ss2", ads(1), None),
              ("ps.msf", msf(3), ps), ("be.msf", msf(0), None), ("le.msf", msf(1), None)]
    for name, (raw, pcm, _), model in tests:
        path = WORK / f"more-ff-{name}"
        path.write_bytes(raw)
        actual = reference(path) >> 16
        expect = pcm if model is None else model
        # ffmpeg may report the final ADPCM frame with or without padding.
        count = min(len(actual), len(expect))
        check(abs(len(actual) - len(expect)) < 28 and np.array_equal(actual[:count], expect[:count]),
              f"ffmpeg {name}: {len(actual)} vs {len(expect)} frames")
        path.unlink()
    return f"{len(tests)} reference decodes equal"


def arm():
    program = arm_program("more-streams", "stream_ops", ["stream"])
    if not program:
        return "no qemu-arm or ARM compiler, skipped"
    total = 0
    for name, make in samples():
        path = WORK / f"more-arm-{name}"
        path.write_bytes(make()[0])
        total += arm_equal(program, path)
        path.unlink()
    return f"{total} samples equal"


def embedded():
    """A nonzero base and an early end, with the missing bytes still in the file."""
    wrapper = r"""
#include "stream.h"
static bool open_slice(decoder_t *d, track_info_t *info)
{
    return stream_open_at(d, info, 37, d->file_size - 37 - 137 - d->song);
}
const decoder_ops_t slice_ops = { .open = open_slice };
"""
    program = arm_program("stream-slice", "slice_ops", ["stream"], wrapper)
    if not program:
        return "no qemu-arm or ARM compiler, skipped"
    path, out = WORK / "more-range.bin", WORK / "more-range.raw"
    seen = set()
    for name, make in samples():
        ext = name.split(".")[-1]
        if ext in seen:
            continue
        seen.add(ext)
        raw, pcm, loop = make()
        path.write_bytes(bytes([0xbe]) * 37 + raw + bytes([0xee]) * 137)
        for cut in (0, 32 if ext in ("rwsd", "brwsd") else 1):
            run = subprocess.run([*program, path, out, str(cut)], capture_output=True, timeout=15)
            check(run.returncode == (2 if cut else 0), f"slice {name}, cut {cut}: {run.stderr[-200:]}")
            if not cut:
                ref = played(pcm, RATE, loop) >> 16
                check(np.array_equal(np.fromfile(out, "<i2"), ref.ravel()), f"slice {name}")
                out.unlink()
    path.unlink()
    return f"{len(seen)} embedded streams, exact output and truncated range rejection"


def cases():
    return [(name, partial(valid, name, make)) for name, make in samples()] + [
        ("bad containers", malformed), ("HPS index", hps_limit), ("ffmpeg", ffmpeg),
        ("ARM code", arm), ("bounded input", embedded),
    ]
