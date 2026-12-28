"""Ogg Speex v4. Host-encoded synthetic tones and common.source() signals."""
import base64
from functools import partial
import os
import random
import shutil
import struct
import subprocess

import numpy as np

from common import DECODE, SAN, WORK, check, decode, ff, fuzz, info, noise, reference, source, stress
from test_ogg import crc, pages


def encode(name, rate=16000, channels=2, group=1, seconds=6, options=("-cbr_quality", 8)):
    path = WORK / f"spx-{name}.spx"
    ff("-i", source(rate, seconds, channels), "-c:a", "libspeex",
       "-frames_per_packet", group, *options, "-f", "ogg", path)
    return path


def exact(path, pcm, offset, count=777, mode="exact"):
    out = WORK / f"spx-seek-{os.getpid()}.raw"
    fields = info(path, mode, extra=(offset, count, out))
    got = np.fromfile(out, "<i4").reshape(-1, pcm.shape[1])
    out.unlink()
    want = pcm[offset:offset + count]
    check(int(fields["frames"]) == len(got) and got.shape == want.shape, f"{mode} {offset} {fields}")
    if mode == "exact":
        check(np.array_equal(got, want), f"exact seek {offset} differs")
    elif len(got):
        check(np.max(abs(got.astype("i8") - want)) < 0.003 * 2**31, f"cold seek {offset} differs")


def compare(path, rate, channels, fixed_quality=True):
    pcm, tags = decode(path)
    probe = info(path, "probe")
    for key in ("rate", "channels", "bits", "codec", "vbr", "frames", "kbps"):
        check(probe[key] == tags[key], f"probe {probe}, open {tags}")
    check(tags["codec"] == "Speex" and tags["bits"] == "16" and int(tags["kbps"]) > 0, tags)
    check(int(tags["rate"]) == rate and int(tags["channels"]) == channels, tags)
    end = struct.unpack_from("<Q", list(pages(path.read_bytes()))[-1], 6)[0]
    check(len(pcm) == int(tags["frames"]) == end and np.any(pcm), f"{len(pcm)} {end} {tags}")
    check(np.array_equal(pcm, decode(path, DECODE)[0]), "optimized and sanitized output differ")
    # Floating-point Speex uses a different comfort-noise generator. Compare
    # the deterministic CBR modes to libspeex, the others to our exact seeks.
    result = f"{len(pcm)} frames"
    if fixed_quality:
        ref = reference(path, before=("-c:a", "libspeex"))
        delay = {8000: 80, 16000: 223, 32000: 509}[rate]
        trim = min(len(ref) - end, delay)
        check(0 <= trim and len(ref) - end < rate // 25, f"reference length {len(ref)}, granule {end}")
        error = noise(pcm, ref[trim:])
        check(error < -48, f"reference {error:.1f} dBFS")
        result += f", error {error:.1f} dBFS"
    seek = stress(path, 8)
    check(seek["moved"] == 0 and seek["compared"] > 0, f"seek {seek}")
    check(seek["worst"] < (0.003 if fixed_quality else 0.04) and seek["ratio"] < 0.002, f"seek {seek}")
    for at in (0, len(pcm) // 2 + 1, len(pcm) - 5, len(pcm) + 10):
        exact(path, pcm, at)
    fuzz(path, 12, path.stat().st_size)
    return result + f", seek {seek['worst']:.6f}"


def standard(rate, channels, group, quality):
    path = encode(f"{rate}-{channels}-{group}", rate, channels, group, options=("-cbr_quality", quality))
    return compare(path, rate, channels)


def speech(name, rate, group, options):
    path = encode(name, rate, 2, group, 4, options)
    if name == "vbr":
        check(info(path)["vbr"] == "1", "VBR flag missing")
    return compare(path, rate, 2, False)


def ogg_page(serial, sequence, flags, position, laces, payload):
    check(len(laces) <= 255 and sum(laces) == len(payload), "bad test page")
    header = b"OggS\0" + struct.pack("<BqIIIB", flags, position, serial, sequence, 0, len(laces))
    return crc(bytearray(header + bytes(laces) + payload))


def lace(n):
    return [255] * (n // 255) + [n % 255]


def metadata():
    """A large comment, a continued extra header and packet boundaries inside pages."""
    path = encode("headers", 32000, 2, 8, 5, ("-cbr_quality", 10))
    clean = decode(path)[0]
    header, _, *audio = pages(path.read_bytes())
    serial = struct.unpack_from("<I", header, 14)[0]
    struct.pack_into("<I", header, 27 + header[26] + 68, 1)  # one extra header
    image = WORK / "spx-cover.png"
    ff("-f", "lavfi", "-i", "testsrc2=s=96x96:d=1", "-frames:v", 1, "-update", 1, image)
    raw = image.read_bytes()
    picture = struct.pack(">II", 3, 9) + b"image/png" + struct.pack(">6I", 0, 96, 96, 24, 0, len(raw)) + raw
    encoded = base64.b64encode(picture)
    first = 255 * 255
    # Split the encoded picture itself inside a base64 quartet.
    key = b"METADATA_BLOCK_PICTURE="
    padding = first - 8 - 4 - len(b"PADDING=") - 4 - len(key) - 101
    fields = [b"PADDING=" + bytes(padding), key + encoded,
              "TITLE=테스트 음성".encode(), b"artist=Speech", b"album=Synth", b"TRACKNUMBER=7",
              b"REPLAYGAIN_TRACK_GAIN=-5.50 dB"]
    comments = struct.pack("<II", 0, len(fields)) + b"".join(struct.pack("<I", len(v)) + v for v in fields)
    check(comments.index(encoded) + 101 == first < len(comments), "split cover")
    result = [crc(header),
              ogg_page(serial, 1, 0, -1, [255] * 255, comments[:first]),
              ogg_page(serial, 2, 1, 0, lace(len(comments) - first) + [255], comments[first:] + bytes(255))]
    for seq, p in enumerate(audio, 3):
        segments = list(p[27:27 + p[26]])
        body = p[27 + p[26]:]
        flags = p[5]
        if seq == 3:
            # Finish the extra header with a zero lace. Split the first audio
            # packet across this page and the next.
            check(segments.pop(0) == 255, "expected a large audio packet")
            result.append(ogg_page(serial, 3, 1, 0, [0, 255], body[:255]))
            body = body[255:]
            flags |= 1
        result.append(ogg_page(serial, seq + 1, flags, struct.unpack_from("<q", p, 6)[0], segments, body))
    alt = WORK / "spx-continued.SPX"
    alt.write_bytes(b"".join(result))
    for mode in ("info", "probe"):
        tags = info(alt, mode)
        check((tags["title"], tags["artist"], tags["album"], tags["track"]) ==
              ("테스트 음성", "Speech", "Synth", "7"), tags)
        check(tags["rg"].split(",")[:2] == ["1", "-550"] and int(tags["art"].split(",")[1]) > len(raw), tags)
    check(np.array_equal(decode(alt)[0], clean), "continued payload differs")
    art = WORK / "spx-cover.raw"
    info(alt, "art", extra=(art,))
    check(art.stat().st_size == 96 * 96 * 2, "cover")
    exact(alt, clean, len(clean) - 2000)
    check(stress(alt, 6)["moved"] == 0, "continued seek")
    return "UTF-8, ReplayGain, cover art, extra and continued packets"


def damaged():
    path = encode("good", 16000, 2, 1, 4)
    data = path.read_bytes()
    original = list(pages(data))
    bad = WORK / "spx-damaged.spx"

    def attempt(blob, reject):
        bad.write_bytes(blob)
        run = subprocess.run([SAN, "survive", bad], capture_output=True, timeout=15)
        check(run.returncode == 0, f"damaged file {run.returncode}: {run.stderr[-500:]}")
        if reject:
            run = subprocess.run([SAN, "info", bad], capture_output=True, timeout=15)
            check(run.returncode == 2, f"expected rejection {run.returncode}: {run.stderr[-500:]}")

    for offset, value in [(0, 0), (28, 2), (32, 79), (36, 0), (40, 3), (44, 99), (48, 0),
                          (48, 3), (56, 640), (64, 0), (64, 11), (68, 0xffffffff)]:
        h = original[0].copy()
        struct.pack_into("<I", h, 27 + h[26] + offset, value)
        attempt(crc(h) + b"".join(original[1:]), True)
    for idx, offset, value, fmt in [(1, 28, 0xffffffff, "I"), (2, 5, 1, "B"), (2, 18, 42, "I"),
                                     (-1, 5, 0, "B"), (-1, 6, 2**63 - 1, "Q")]:
        parts = original.copy()
        p = parts[idx] = parts[idx].copy()
        struct.pack_into("<" + fmt, p, offset, value)
        crc(p)
        attempt(b"".join(parts), True)
    second = []
    for p in pages(data):
        p[14] ^= 1
        second.append(crc(p))
    for blob in (data[:27], data[:-1], data + b"".join(second), data[:-1] + bytes([data[-1] ^ 1])):
        attempt(blob, True)

    # A duplicate serial and identical page numbering fool a header/tail
    # probe. The unexpected EOS must still stop sequential playback.
    attempt(data + data, False)
    run = subprocess.run([SAN, "raw", bad, os.devnull], capture_output=True, timeout=15)
    check(run.returncode == 0 and b"bad_frames=1" in run.stderr, "interior EOS went unnoticed")

    # Keep the page checksum valid, so damage reaches the bit reader.
    randomizer = random.Random(0x535058)
    for k in range(24):
        parts = original.copy()
        p = parts[2] = parts[2].copy()
        start = 27 + p[26]
        if k < 3:
            p[start:start + p[27]] = bytes([k * 127]) * p[27]
        else:
            for _ in range(9):
                p[randomizer.randrange(start, len(p))] = randomizer.randrange(256)
        crc(p)
        attempt(b"".join(parts), False)
    bad.unlink()
    return "22 damaged containers, 24 checksummed payload mutations"


def sustained():
    """Fixed-point pitch prediction must not amplify a quiet steady tone to full scale."""
    peaks = []
    for rate in (8000, 16000, 32000):
        path = WORK / f"spx-tone-{rate}.spx"
        ff("-f", "lavfi", "-i", f"sine=frequency=1000:sample_rate={rate}:duration=5",
           "-ac", 2, "-c:a", "libspeex", "-cbr_quality", 8, "-frames_per_packet", 4, "-f", "ogg", path)
        pcm, tags = decode(path)
        check(len(pcm) == int(tags["frames"]) and len(pcm) > 4 * rate, tags)
        check(np.array_equal(pcm, decode(path, DECODE)[0]), "tone differs with sanitizers")
        peak = np.abs(pcm.astype("i8")).max() / 2**31
        check(0.05 < peak < 0.25, f"{rate} Hz tone peak {peak}")
        exact(path, pcm, 3 * rate + 1)
        peaks.append(f"{peak:.3f}")
    return "1 kHz tone at all three rates, peaks " + ", ".join(peaks)


def distant():
    path = encode("long", 32000, 2, 4, 39, ("-cbr_quality", 10, "-page_duration", 180000))
    pcm, tags = decode(path)
    check(path.stat().st_size > 128 * 1024 and int(tags["frames"]) == len(pcm), tags)
    for sample in (1, len(pcm) // 3, len(pcm) - 3241):
        exact(path, pcm, sample, mode="seek")
    check(info(path, "seeks", extra=(40,))["lost"] == "0", "long seek")
    out = WORK / "spx-parts.raw"
    run = subprocess.run([SAN, "raw", path, out], env={**os.environ, "IN_PARTS": "1"},
                         capture_output=True, timeout=60)
    check(run.returncode == 0 and out.read_bytes() == pcm.tobytes(), f"cached decode {run.stderr[-300:]}")
    out.unlink()
    return f"{len(pcm)} frames, 40 random seeks, 3 cold seeks and USB parts"


def xiph():
    """Optional independent muxer, with final-packet padding and ten frames per packet."""
    tool = shutil.which("speexenc")
    if not tool:
        return "skipped, no speexenc"
    wav, path = WORK / "spx-xiph.wav", WORK / "spx-xiph.spx"
    ff("-i", source(16000, 4, 1), "-t", 3.147, "-c:a", "pcm_s16le", wav)
    subprocess.run([tool, "--nframes", "10", "--quality", "8", wav, path], check=True, capture_output=True)
    check(int(info(path)["frames"]) == 50352, "Xiph EOS trimming")
    return compare(path, 16000, 1)


def cases():
    cbr = [(8000, 1, 1, 8), (8000, 2, 4, 10), (16000, 1, 1, 6),
           (16000, 2, 8, 8), (32000, 1, 3, 8), (32000, 2, 8, 10)]
    out = [(f"{r} Hz {c} ch {g} per packet", partial(standard, r, c, g, q)) for r, c, g, q in cbr]
    out += [(name, partial(speech, name, rate, group, opts)) for name, rate, group, opts in
            [("vbr", 16000, 3, ("-q:a", 5)), ("dtx", 32000, 1, ("-vad", 1, "-dtx", 1)),
             ("vocoder", 8000, 1, ("-cbr_quality", 0))]]
    return out + [("continued", metadata), ("damaged", damaged), ("sustained", sustained),
                  ("distant seeks", distant), ("Xiph", xiph)]
