"""Synthetic PCM inputs. Run with run.py more_pcm or export with --fixtures DIR."""
import argparse
import os
import struct
import subprocess
from functools import partial
from pathlib import Path

import numpy as np

from common import DECODE, SAN, WORK, check, decode, fuzz, info, reference, stress


def noise_bytes(n, seed=731):
    return np.random.default_rng(seed).integers(0, 256, n, dtype="u1").tobytes()


def q31(data, width, channels, big=False, unsigned=False):
    a = np.frombuffer(data, "u1").reshape(-1, width).astype("i4")
    if big:
        a = a[:, ::-1]
    out = sum(a[:, k] << (8 * (4 - width + k)) for k in range(width))
    if unsigned:
        out ^= np.int32(-2147483648)
    return out.reshape(-1, channels)


def chunk(tag, data):
    return tag + struct.pack(">I", len(data)) + data + bytes(len(data) & 1)


def form(kind, chunks):
    return b"FORM" + struct.pack(">I", 4 + len(chunks)) + kind + chunks


def svx(fib, channel=2, octaves=1):
    data = noise_bytes(36101)
    frames = len(data)
    if fib:
        # IFF 85, Appendix C: high nibble first, byte wrap, no seed frame.
        steps = [-34, -21, -13, -8, -5, -3, -2, -1, 0, 1, 2, 3, 5, 8, 13, 21]
        changes = [steps[x] for v in data for x in (v >> 4, v & 15)]
        expected = (np.cumsum(changes[:-1], dtype="i4") + 118)[:, None] << 24
        frames = len(expected)  # last low nibble is unused
        data = bytes([0, 118]) + data
    else:
        expected = q31(data, 1, 1)
    head = struct.pack(">IIIHBBI", frames - 7, 7, 0, 11025, octaves, int(fib), 65536)
    file = form(b"8SVX", chunk(b"VHDR", head) + chunk(b"CHAN", struct.pack(">I", channel)) +
                chunk(b"NAME", b"Pulse") + chunk(b"AUTH", b"Unit") + chunk(b"BODY", data))
    return file, expected


def aifc(code, channels):
    # Cross a 128 KiB cache part. For CBD2, force a distant seek without
    # any absolute code near its target, so checkpoint replay is required.
    data = noise_bytes(70013 * channels, 21)
    if code == "CBD2":
        data = data[:-1200 * channels] + bytes([5, 251][:channels]) * 1200
    head = struct.pack(">hIhhH6x", channels, len(data) // channels, 16, 16397, 44100)
    file = form(b"AIFC", chunk(b"FVER", struct.pack(">I", 0xa2805140)) +
                chunk(b"COMM", head + code.encode() + b"\0\0") +
                chunk(b"SSND", struct.pack(">II", 3, 0) + b"abc" + data))
    return file, None  # ffmpeg decodes these independently


def aud(flags, kind, packets):
    data = b"".join(struct.pack("<HHI", len(body), out, 0xdeaf) + body for body, out in packets)
    return struct.pack("<HIIBB", 22050, len(data), sum(n for _, n in packets), flags, kind) + data


def aud_pcm(flags, plain):
    width, channels = 1 + (flags >> 1), 1 + (flags & 1)
    parts = [noise_bytes(n * width * channels, n) for n in (1, 15501, 513, 29, 4111, 7103)]
    raw = b"".join(parts)
    file = (struct.pack("<HIIBB", 22050, len(raw), len(raw), flags, 0) + raw if plain else
            aud(flags, 0, [(p, len(p)) for p in parts]))
    return file, q31(raw, width, channels, unsigned=width == 1)


def snd1(early=False):
    # 2-bit deltas, 4-bit deltas, signed 5-bit deltas, literal runs,
    # saturation at both ends, then long runs split across decoder reads.
    a = bytes([0x00, 0xe4, 0x40, 0xfa, 0xb0, 0xaf, 0xbf, 0x82, 2, 240, 255,
               0x40, 0x0f, 0xff, 0x80, 0, 0x00, 0xc0, 0xc1])
    b = bytes([126, 125, 125, 126, 128, 136, 120, 135, 134, 2, 240, 255,
               255, 246]) + bytes([246]) * 64 + bytes([0, 0, 0, 0, 1, 1, 1])
    # Each subsequent repetition begins with a literal to reset the predictor.
    body = a + (bytes([0x80, 128]) + a) * 119
    out = b + (bytes([128]) + b) * 119
    full = (bytes([0x3f]) + bytes([0xaa]) * 64 + bytes([0x7f]) + bytes([0x88]) * 64 +
            bytes([0x9f]) + bytes(range(32)) + bytes([0xff]))
    expanded = bytes([128]) * 384 + bytes(range(32)) + bytes([31]) * 64
    raw = noise_bytes(889)
    file = aud(0, 1, [(body, len(out)), (raw, len(raw)), (full, len(expanded)), (body, len(out))])
    if early:
        file = file[:6] + file[10:]
    return file, q31(out + raw + expanded + out, 1, 1, unsigned=True)


def westwood_ima(channels):
    parts = [noise_bytes(n * channels, n) for n in (19, 512, 8137, 256, 1203, 511, 7121, 10)]
    return aud(channels + 1, 99, [(p, len(p) * 4) for p in parts]), None


def sphere(coding, width, big, channels, size=1024, libsnd=False):
    count = 16393
    order = "1" if width == 1 else "0123"[:width][::(-1 if big else 1)]
    byte_count = "-s1 1" if libsnd and width == 1 else f"-i {width}"
    fields = [f"NIST_1A\n{size:7d}", "database_id -s5 LOCAL",
              f"sample_count -i {count}", f"channel_count -i {channels}",
              f"sample_n_bytes {byte_count}", "sample_rate -i 16000 ; test"]
    if coding == "pcm":
        fields += ["; unused"]
    if coding:
        fields += [f"sample_coding -s{len(coding)} {coding}"]
    if not (libsnd and width == 1):
        if libsnd:
            order = "10" if big else "01"
        fields += [f"sample_byte_format -s{width} {order}"]
    fields += ["end_head", ""]
    head = "\n".join(fields).encode().ljust(size, b" ")
    raw = noise_bytes(count * width * channels)
    return head + raw, q31(raw, width, channels, big) if coding in ("", "pcm") else None


def hcom(delta, wrapped):
    # Five leaves of two different lengths. Codes cross both word and read boundaries.
    tree = [(1, 4), (2, 3), (-1, 0), (-1, 255), (5, 6), (-1, 1), (7, 8), (-1, 17), (-1, 210)]
    symbols = [(0, "00"), (255, "01"), (1, "10"), (17, "110"), (210, "111")]
    seq = [symbols[x % len(symbols)] for x in noise_bytes(74021)]
    bits = "".join(code for _, code in seq)
    words = int(bits + "0" * (-len(bits) % 32), 2).to_bytes(((len(bits) + 31) // 32) * 4, "big")
    checksum = int(np.frombuffer(words, ">u4").sum()) & 0xffffffff
    first = 129
    samples = np.array([first] + [v for v, _ in seq], "i4")
    if delta:
        samples = np.cumsum(samples, dtype="i4")
    fork = (b"HCOM" + struct.pack(">IIIIH", len(samples), checksum, int(delta), 2, len(tree)) +
            b"".join(struct.pack(">hh", *x) for x in tree) + bytes([0, first]) + words)
    if wrapped:
        mac = bytearray(128)
        mac[1:6], mac[65:69] = b"\x04Test", b"FSSD"
        struct.pack_into(">II", mac, 83, len(fork), 128)
        fork = bytes(mac) + fork + bytes(-len(fork) % 128) + bytes([255]) * 128
    return fork, ((samples - 128) << 24)[:, None]


def fixtures():
    # output path, source rate, output bit depth, generator and its arguments
    return [
        ("mono.8svx", 11025, 8, svx, False),
        ("fibonacci.8svx", 11025, 8, svx, True),
        *((f"{code}-{ch}.aifc", 22050, 16, aifc, code, ch) for code in ("SDX2", "CBD2") for ch in (1, 2)),
        ("u8.aud", 22050, 8, aud_pcm, 0, False),
        ("s16-stereo.aud", 22050, 16, aud_pcm, 3, False),
        ("linear.aud", 22050, 16, aud_pcm, 2, True),
        ("snd1.aud", 22050, 8, snd1),
        ("early.aud", 22050, 8, snd1, True),
        ("ima-mono.aud", 22050, 16, westwood_ima, 1),
        ("ima-stereo.aud", 22050, 16, westwood_ima, 2),
        ("timit.sph", 16000, 16, sphere, "", 2, False, 1),
        ("byte.nist", 16000, 8, sphere, "pcm", 1, False, 1),
        ("be16.nist", 16000, 16, sphere, "pcm", 2, True, 2, 2048),
        ("le24.sph", 16000, 24, sphere, "pcm", 3, False, 2),
        ("be32.nist", 16000, 32, sphere, "pcm", 4, True, 1),
        ("short-order.sph", 16000, 24, sphere, "pcm", 3, True, 1, 1024, True),
        ("ulaw.sph", 16000, 16, sphere, "ulaw", 1, False, 1),
        ("alaw.nist", 16000, 16, sphere, "alaw", 1, False, 2, 1024, True),
        ("sample.hcom", 11025, 8, hcom, False, False),
        ("delta.hcom", 11025, 8, hcom, True, True),
    ]


def compare(name, rate, bits, create, *args):
    path = WORK / name
    file, expected = create(*args)
    path.write_bytes(file)
    if expected is None:
        # Some wsaud versions log a read error on the clean packet boundary at EOF.
        expected = reference(path, before=("-v", "fatal"))
    elif name in ("mono.8svx", "snd1.aud"):
        check(np.array_equal(expected, reference(path, before=("-v", "fatal"))), "ffmpeg disagreement")
    pcm, meta = decode(path)
    for fields in (meta, info(path, "probe")):
        check((int(fields["frames"]), int(fields["channels"])) == expected.shape, str(fields))
        check((int(fields["rate"]), int(fields["bits"])) == (rate, bits), str(fields))
        if path.suffix == ".8svx":
            check(fields["title"] == "Pulse" and fields["artist"] == "Unit", str(fields))
    for result in (pcm, decode(path, DECODE)[0]):
        check(result.shape == expected.shape, f"length {len(result)} vs {len(expected)}")
        check(np.array_equal(result, expected), f"first difference {np.argwhere(result != expected)[:1]}")
    seek = stress(path, 9)
    check(seek["moved"] == seek["worst"] == 0 and seek["compared"] > 0, str(seek))
    # Seek before the first read, without an index learned during playback.
    out = WORK / f"seek-{os.getpid()}.raw"
    at = len(pcm) - 515
    run = subprocess.run([SAN, "exact", str(path), str(at), "1024", str(out)], capture_output=True, timeout=15)
    check(run.returncode == 0 and out.read_bytes() == expected[at:].astype("<i4").tobytes(), str(run.stderr))
    out.unlink()
    fuzz(path, 24, 256)
    return f'{len(pcm)} frames, {meta["codec"]}'


def tiny():
    """A single frame, odd nibbles, a three-byte BODY and a wordless HCOM fork."""
    vhdr = struct.pack(">IIIHBBI", 1, 0, 0, 8000, 1, 1, 65536)
    first = b"HCOM" + struct.pack(">IIIIHhhBB", 1, 0, 0, 4, 1, -1, 0, 0, 255)
    files = [
        ("single.8svx", form(b"8SVX", chunk(b"VHDR", vhdr) + chunk(b"BODY", b"\0\x7e\xaf")), [-32768]),
        ("single.hcom", first, [32512]),
        ("single.AUD", struct.pack("<HIIBBB", 22050, 1, 1, 0, 0, 0), [-32768]),
        ("repeat.aud", aud(0, 1, [(b"\xc3", 4)]), [0] * 4),
        ("odd-mono.aud", aud(2, 99, [(b"\x71", 2)]), [2]),
        ("odd-pair.aud", aud(3, 99, [(b"\x71\x09", 4)]), [2, -2]),
    ]
    for name, data, expected in files:
        path = WORK / name
        path.write_bytes(data)
        pcm, fields = decode(path)
        check(len(pcm) == int(fields["frames"]) and
              np.array_equal(pcm.ravel(), np.array(expected, "i4") << 16), name)
    return f"{len(files)} short streams"


def damaged():
    sv = svx(True)[0]
    ai = aifc("CBD2", 2)[0]
    raw = westwood_ima(2)[0]
    sp = sphere("pcm", 2, True, 1)[0]
    hc = hcom(True, False)[0]
    corrupt = {
        "8svx": [sv[:-3], svx(True, channel=6)[0], svx(False, octaves=2)[0],
                 sv.replace(b"BODY", b"BADD"), sv.replace(b"VHDR", b"NONE")],
        "aifc": [ai[:-1], ai.replace(b"CBD2", b"BAD!"), ai.replace(b"\0\0\0\x03\0\0\0\0abc", b"\xff" * 11)],
        "aud": [raw[:-1], raw[:10] + b"\xff" + raw[11:], raw[:16] + bytes(4) + raw[20:],
                raw[:12] + bytes(2) + raw[14:], aud(1, 1, [(b"\xc7", 8)]), aud(2, 99, [(b"\x00", 10)]),
                snd1(True)[0].replace(struct.pack("<I", 0xdeaf), b"????")],
        "sph": [sp[:-1], sp.replace(b"end_head", b"end_nope"), sp.replace(b"-s2 10", b"-s2 99"),
                sp.replace(b"16393", b"-1234"), sp.replace(b"  1024\n", b"  1025\n"),
                sp.replace(b"; unused", b"sample_count -i 1"), sphere("pcm,embedded-shorten-v2.00", 2, True, 1)[0]],
        "hcom": [hc[:-1], hc[:16] + bytes(4) + hc[20:], hc[:20] + b"\xff\xff" + hc[22:],
                 hc[:22] + bytes(2) + hc[24:], hc[:24] + hc[22:24] + hc[26:], hc[:24] + b"\x7f\xff" + hc[26:]],
    }
    for ext, files in corrupt.items():
        path = WORK / f"reject.{ext}"
        for i, data in enumerate(files):
            path.write_bytes(data)
            for mode in ("probe", "info"):
                run = subprocess.run([SAN, mode, str(path)], capture_output=True, timeout=10)
                check(run.returncode == 2 and b"Unsupported file type" not in run.stderr,
                      f"{mode} {ext} {i} {run.stdout} {run.stderr}")
    # Data faults discovered after a valid header must stop the stream.
    for name, data in [("checksum.hcom", hc[:8] + bytes([hc[8] ^ 1]) + hc[9:]),
                       ("short.hcom", hc[:-4]),
                       ("overrun.aud", aud(0, 1, [(b"\xff", 63)])),
                       ("short.aud", aud(0, 1, [(b"\x9f", 32)])),
                       ("trailing.aud", aud(0, 1, [(b"\xc2\xc1", 3)])),
                       ("packet.aud", aud(0, 1, [(b"\xc1", 2), (b"\xc1", 2)])[:-5] + bytes(5))]:
        path = WORK / name
        path.write_bytes(data)
        run = subprocess.run([SAN, "raw", str(path), os.devnull], capture_output=True, timeout=10)
        check(run.returncode == 0 and b"bad_frames=1" in run.stderr, f"{name} {run.stderr}")


def cases():
    return [(spec[0], partial(compare, *spec)) for spec in fixtures()] + [("tiny", tiny), ("damaged", damaged)]


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--fixtures", type=Path, required=True)
    folder = parser.parse_args().fixtures
    folder.mkdir(exist_ok=True, parents=True)
    for name, _, _, create, *args in fixtures():
        (folder / name).write_bytes(create(*args)[0])
