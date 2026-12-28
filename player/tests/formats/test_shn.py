"""Synthetic Shorten streams from https://fileformats.org/audio/lossless/shn/.

Choose the PCM first, then encode its prediction errors. Only the host tests
use ffmpeg, as a second check on the wire format and the expected samples.
"""
import os
import struct
import subprocess

import numpy as np

from common import DECODE, SAN, WORK, check, decode, fuzz, info, reference, stress


DIFF0, DIFF1, DIFF2, DIFF3, QUIT, BLOCKSIZE, BITSHIFT, QLPC, ZERO, VERBATIM = range(10)


def uvar(value, k):
    return "0" * (value >> k) + bin((1 << k) | (value & ((1 << k) - 1)))[2:]


def svar(value, k):
    return uvar(2 * value if value >= 0 else -2 * value - 1, k + 1)


def ulong(value):
    n = value.bit_length()
    return uvar(n, 2) + uvar(value, n)


def wave(frames, channels=1, rate=44100, bits=16, tag=1):
    align = channels * (bits // 8)
    size = frames * align
    return struct.pack("<4sI8sIHHIIHH4sI", b"RIFF", 36 + size + (size & 1), b"WAVEfmt ", 16,
                       tag, channels, rate, rate * align, align, bits, b"data", size)


def verbatim(data):
    return uvar(VERBATIM, 2) + uvar(len(data), 5) + "".join(uvar(v, 8) for v in data)


def header(kind=5, channels=1, block=256, lpc=0, means=0):
    return "".join(map(ulong, (kind, channels, block, lpc, means, 0)))


def pack(version, body):
    bits = body + uvar(QUIT, 2) + "1"
    bits += "0" * (-len(bits) % 32)
    return b"ajkg" + bytes([version]) + int(bits, 2).to_bytes(len(bits) // 8, "big")


def average(values, version):
    # All versions divide towards zero, even for a negative sum.
    n = len(values)
    total = sum(values) + (n // 2 if version >= 2 else 0)
    return total // n if total >= 0 else -(-total // n)


def encode(pcm, rate, version, block, means, bits, schedule, taps=()):
    """Schedule entries are (predictor, shift), staggered across channels."""
    frames, channels = pcm.shape
    center = 128 if bits == 8 else 0
    history = [np.zeros(max(3, len(taps)), dtype="i4") for _ in range(channels)]
    levels = [[center] * means for _ in range(channels)]
    parts = [header(2 if bits == 8 else 5, channels, block, len(taps), means),
             verbatim(wave(frames, channels, rate, bits))]
    shift = 0
    for i, start in enumerate(range(0, frames, block)):
        chunk = pcm[start:start + block]
        if len(chunk) < block:
            parts.append(uvar(BLOCKSIZE, 2) + ulong(len(chunk)))
        for c, lane in enumerate(chunk.T):
            cmd, scale = schedule[(i + c) % len(schedule)]
            if shift != scale:
                shift = scale
                parts.append(uvar(BITSHIFT, 2) + uvar(shift, 2))
            parts.append(uvar(cmd, 2))
            x = lane >> shift
            assert np.array_equal(x << shift, lane)
            samples = np.concatenate((history[c], x))
            mean = average(levels[c], version) if means else center
            if means and version >= 2:
                mean >>= shift
            if cmd == ZERO:
                assert not x.any()
            else:
                if cmd == DIFF0:
                    residual = x - mean
                elif cmd == QLPC:
                    # Convolution places taps[0] on the most recent sample.
                    past = samples[-len(x) - len(taps):-1] - mean
                    residual = x - mean - (version >= 2) - (np.convolve(past, taps, "valid") >> 5)
                else:
                    residual = np.diff(samples, n=cmd)[-len(x):]
                values = residual.tolist()
                k = (sum(map(abs, values)) // len(values)).bit_length()
                parts.append(uvar(k, 3))
                if cmd == QLPC:
                    parts.append(uvar(len(taps), 2) + "".join(svar(t, 5) for t in taps))
                parts.append("".join(svar(v, k) for v in values))
            history[c] = samples[-len(history[c]):]
            if means:
                level = average(x.tolist(), version)
                levels[c] = levels[c][1:] + [level << shift if version >= 2 else level]
    if frames * channels * (bits // 8) & 1:
        parts.append(verbatim(b"\0"))
    return pack(version, "".join(parts))


def tone(frames):
    t = np.arange(frames)
    fade = np.minimum(np.minimum(t, frames - 1 - t) / 441, 1)
    phase = t[:, None] * (2 * np.pi / 44100) * [330, 440]
    return np.rint(11000 * fade[:, None] * np.sin(phase)).astype("i4")


def fixture(frames=441000) -> bytes:
    """Ten seconds of independent left and right test tones for the ROM."""
    return encode(tone(frames), 44100, 2, 256, 4, 16,
                  [(DIFF2, 0), (DIFF3, 0), (QLPC, 0)], (64, -32))


def mixed(version, channels, rate, bits, block, means, frames):
    schedule = [(DIFF0, 0), (QLPC, 2), (DIFF1, 2), (DIFF2, 0), (DIFF3, 1),
                (ZERO, 1), (DIFF0, 1), (QLPC, 0), (DIFF3, 0), (DIFF0, 0)]
    taps = (27, -11, 6, 3, -2, 1, -1, 0, 3, 1, -1, -2, 1, 0, -1, 2)
    pcm = np.random.default_rng(719).integers(0, 1 << bits, (frames, channels), dtype="i4")
    pcm[:5, 0] = [0, 1 << (bits - 1), (1 << bits) - 1, 1, (1 << (bits - 1)) - 1]
    if bits == 16:
        pcm -= 32768
    for i, start in enumerate(range(0, frames, block)):
        for c, lane in enumerate(pcm[start:start + block].T):
            cmd, shift = schedule[(i + c) % len(schedule)]
            lane &= 0 if cmd == ZERO else -(1 << shift)
    raw = encode(pcm, rate, version, block, means, bits, schedule, taps)
    return raw, (pcm - (128 if bits == 8 else 0)) << (32 - bits)


def order_zero(version):
    # Constant 96 establishes the mean. With no taps or residuals the next
    # block is 96 in v1 and 97 in v2/3. FFmpeg instead uses mean + (mean >> 5).
    body = header(block=32, lpc=1, means=1) + verbatim(wave(64))
    body += uvar(DIFF0, 2) + uvar(6, 3) + svar(96, 6) * 32
    body += uvar(QLPC, 2) + uvar(0, 3) + uvar(0, 2) + svar(0, 0) * 32
    expected = np.repeat([96, 96 + (version >= 2)], 32).astype("i4")[:, None] << 16
    return pack(version, body), expected


def verify(name, raw, expected, rate, use_ffmpeg=True):
    path = WORK / f"shn-{name}.shn"
    path.write_bytes(raw)
    if use_ffmpeg:
        check(np.array_equal(reference(path), expected), f"{name} ffmpeg disagreement")
    pcm, fields = decode(path)
    for meta in (fields, info(path, "probe")):
        check(meta["codec"] == "SHN" and int(meta["rate"]) == rate and int(meta["bits"]) == 16, str(meta))
        check((int(meta["frames"]), int(meta["channels"])) == expected.shape, str(meta))
    for result in (pcm, decode(path, DECODE)[0]):
        check(result.shape == expected.shape, f"{name} {result.shape} vs {expected.shape}")
        check(np.array_equal(result, expected), f"{name} first difference {np.argwhere(result != expected)[:1]}")
    state = stress(path, (len(expected) + rate - 1) // rate)
    check(state["frames"] == len(expected) and state["compared"] > 0 and
          state["moved"] == state["worst"] == 0, f"{name} seek {state}")
    # Seek from a fresh open across the final BLOCKSIZE and read past EOF.
    at = max(0, len(expected) - 515)
    out = path.with_suffix(".raw")
    run = subprocess.run([SAN, "exact", path, str(at), "1024", out], capture_output=True, timeout=15)
    check(run.returncode == 0 and b"bad_frames=" not in run.stderr and
          out.read_bytes() == expected[at:].astype("<i4").tobytes(),
          f"{name} seek to {at} {run.stderr}")
    out.unlink()


def playback():
    verify("tone", fixture(), tone(441000) << 16, 44100)
    return "441000 stereo frames, exact PCM and seeks"


def vectors():
    # v1 can mark a silent block with a shift of 32 instead of ZERO.
    pcm = np.array([-32768, 0] * 16 + [0] * 32 + list(range(1, 33)), "i4")[:, None]
    raw = encode(pcm, 44100, 1, 32, 0, 16, [(DIFF0, 15), (DIFF0, 32), (DIFF1, 0)])
    yield "shift32", raw, pcm << 16, 44100
    for version, channels, rate, bits, block, means, frames in [
        (1, 1, 8000, 16, 32, 3, 32 * 129 + 1),
        (1, 2, 8000, 8, 33, 8, 33 * 51 + 1),
        (2, 2, 48000, 16, 2048, 8, 2048 * 37 + 7),
        (3, 1, 22050, 16, 257, 0, 257 * 23),
        (2, 1, 11025, 8, 128, 4, 128 * 47 + 1),
        (3, 2, 32000, 8, 256, 0, 256 * 41 + 11),
    ]:
        raw, expected = mixed(version, channels, rate, bits, block, means, frames)
        yield f"v{version}-{bits}-{channels}", raw, expected, rate


def predictors():
    for vector in vectors():
        verify(*vector)
    return "v1-3, signed 16 and unsigned 8, all predictors, mean, bit shifts and short tails"


def no_taps():
    for version in (1, 2, 3):
        verify(f"order0-{version}", *order_zero(version), 44100, use_ffmpeg=False)
    return "order-zero QLPC with a nonzero mean"


def boundaries():
    # The first residual spans four input buffers. Split both the RIFF
    # signature and the size fields and include an odd-length padded chunk.
    frames = 256 * 7
    h = wave(frames)
    extra = b"JUNK" + struct.pack("<I", 3) + b"odd\0"
    h = h[:4] + struct.pack("<I", len(h) - 8 + frames * 2 + len(extra)) + h[8:12] + extra + h[12:]
    lead = header() + "".join(verbatim(h[i:i + 3]) for i in range(0, len(h), 3))
    samples = np.zeros((frames, 1), dtype="i4")
    samples[::256, 0] = -32768
    body = uvar(DIFF0, 2) + uvar(0, 3) + svar(-32768, 0) + svar(0, 0) * 255
    verify("split", pack(2, lead + body * 7 + verbatim(b"trailing")), samples << 16, 44100, use_ffmpeg=False)
    # A suffix of 31 bits can straddle any byte in the input word.
    body = uvar(DIFF0, 2) + uvar(30, 3) + svar(-32768, 30) + svar(0, 30) * 255
    verify("wide", pack(2, lead + body * 7), samples << 16, 44100, use_ffmpeg=False)
    return "split RIFF, odd padding, long unary runs, 31-bit suffixes and trailing bytes"


def damaged():
    path = WORK / "shn-reject.shn"
    wav = wave(256)
    zero = uvar(ZERO, 2)

    def silent(head=header(), data=wav, channels=1, version=2):
        return pack(version, head + verbatim(data) + zero * channels)

    clean = silent()
    verify("zero", clean, np.zeros((256, 1), dtype="i4"), 44100)
    bad = {
        "magic": b"xxxx" + clean[4:],
        "version 0": silent(uvar(5, 4) + uvar(1, 0), version=0),
        "version 4": silent(version=4),
        "big endian": silent(header(kind=3)),
        "three channels": silent(header(channels=3), wave(256, 3), 3),
        "block too small": silent(header(block=31), wave(31)),
        "block too large": silent(header(block=2049), wave(2049)),
        "LPC order": silent(header(lpc=17)),
        "mean count": silent(header(means=9)),
        "low rate": silent(data=wave(256, rate=7999)),
        "high rate": silent(data=wave(256, rate=48001)),
        "first command": pack(2, header() + uvar(BITSHIFT, 2) + uvar(0, 2) + verbatim(wav) + zero),
        "missing RIFF": silent(data=b"FORM" + wav[4:]),
        "missing fmt": silent(data=wav.replace(b"fmt ", b"JUNK")),
        "missing data": silent(data=wav[:-8]),
        "non-PCM": silent(data=wave(256, tag=3)),
        "wrong channels": silent(data=wave(256, 2)),
        "wrong width": silent(data=wave(256, bits=8)),
        "truncated header": clean[:29],
    }
    for reason, raw in bad.items():
        path.write_bytes(raw)
        for mode in ("info", "probe"):
            run = subprocess.run([SAN, mode, path], capture_output=True, timeout=10)
            check(run.returncode == 2, f"{mode} {reason} {run.stdout} {run.stderr}")
    problems = {
        "unknown command": uvar(10, 2) + zero,
        "larger block": uvar(BLOCKSIZE, 2) + ulong(257) + zero,
        "bad shift": uvar(BITSHIFT, 2) + uvar(33, 2) + zero,
        "bad energy": uvar(DIFF1, 2) + uvar(31, 3),
        "bad order": uvar(QLPC, 2) + uvar(1, 3) + uvar(17, 2),
        "short residuals": uvar(DIFF0, 2) + uvar(0, 3) + svar(0, 0) * 24,
    }
    for reason, problem in problems.items():
        path.write_bytes(pack(2, header() + verbatim(wav) + problem))
        run = subprocess.run([SAN, "raw", path, os.devnull], capture_output=True, timeout=10)
        check(run.returncode == 2 or (run.returncode == 0 and b"bad_frames=" in run.stderr),
              f"accepted {reason} {run.stdout} {run.stderr}")
    path.write_bytes(fixture(8193))
    fuzz(path, 24, 256)
    return f"{len(bad)} unsupported headers, {len(problems)} stream errors and mutations"


def cases():
    return [("stereo tone", playback), ("predictors", predictors), ("QLPC order 0", no_taps),
            ("input boundaries", boundaries), ("unsupported and damaged", damaged)]
