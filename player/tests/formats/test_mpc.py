"""Musepack SV7/SV8. Set MPPENC / MPCENC to the two host encoders, or use PATH."""
import os
import shutil
import struct
import subprocess
import wave
import zlib
from functools import partial

import numpy as np

import lossless
from common import DECODE, SAN, WORK, check, decode, ff, fuzz, info, reference, snr, source, stress

DELAY = 481
FRAME = 1152


def encoder(version):
    name = "mppenc" if version == 7 else "mpcenc"
    return os.environ.get(name.upper()) or shutil.which(name)


def clip(version, label, rate=44100, channels=2, frames=181824, options=(), noise=False):
    """A pair of distinct tones with a sweep, or common.py's seeded tone mix."""
    path = WORK / f"mpc_{version}_{label}.mpc"
    wav = path.with_suffix(".wav")
    if noise:
        ff("-i", source(rate, 6, channels), "-af", f"atrim=end_sample={frames}", "-c:a", "pcm_s16le", wav)
    else:
        t = np.arange(frames) / rate
        left = 0.35 * np.sin(2*np.pi*263*t) + 0.19 * np.sin(t*(500 + 71*t))
        right = 0.26 * np.sin(2*np.pi*811*t) + 0.17 * np.cos(t*(1700 + 90*t))
        with wave.open(str(wav), "wb") as out:
            out.setparams((channels, 2, rate, frames, "NONE", ""))
            out.writeframes((np.column_stack((left, right))[:, :channels] * 32767).astype("<i2").tobytes())
    run = subprocess.run([encoder(version), "--silent", "--overwrite", *options, str(wav), str(path)],
                         capture_output=True, timeout=30)
    check(run.returncode == 0 and path.exists(), f"SV{version} encoder: {run.stderr[-400:]!r}")
    return path


def exact(path, pcm):
    """Check a fresh seek as well as the index built during linear playback."""
    result = stress(path, 8)
    check(result["frames"] == len(pcm) and result["compared"] > 0 and
          result["moved"] == result["worst"] == 0, str(result))
    out = path.with_suffix(".seek")
    for at in (0, FRAME - DELAY, 64 * FRAME - DELAY, len(pcm) - 5, len(pcm) + 17):
        reached = min(at, len(pcm))
        run = subprocess.run([SAN, "exact", str(path), str(at), "2173", str(out)], capture_output=True, timeout=20)
        check(run.returncode == 0 and f"seek reached {reached}\n".encode() in run.stderr, repr(run.stderr[-500:]))
        check(out.read_bytes() == pcm[reached:reached + 2173].tobytes(), f"seek to {at}")
        out.unlink()


def compare(version, label, rate, channels=2, options=(), ext="mpc", noise=False):
    frames = rate * 4 + 1061
    path = clip(version, label, rate, channels, frames, options, noise)
    # FFmpeg emits delay/padding and can omit SV7's final flush frame.
    # PNS uses a different noise sequence, so compare those against the input.
    ref = reference(path.with_suffix(".wav")) if noise else reference(path)[DELAY:]
    if ext != "mpc":
        path = path.replace(path.with_suffix("." + ext))
    pcm, meta = decode(path)
    for fields in (meta, info(path, "probe")):
        check(fields["codec"] == "MPC" and fields["rate"] == str(rate) and fields["gapless"] == "1"
              and fields["vbr"] == "1" and fields["bits"] == "16" and int(fields["frames"]) == frames, str(fields))
    check(pcm.shape == (frames, 2 if version == 7 else channels), f"PCM shape {pcm.shape}")
    check(len(ref) >= frames - FRAME, f"short reference {len(ref)}")
    ratio = snr(pcm, ref)
    check(ratio > (8 if noise else 68), f"SNR {ratio:.2f} dB")
    check(np.array_equal(pcm, decode(path, DECODE)[0]), "optimized decode differs")
    exact(path, pcm)
    fuzz(path, 12)
    return f"{frames} frames, {ratio:.1f} dB against {'input' if noise else 'ffmpeg'}"


def tagged(version):
    path = clip(version, "tags")
    pcm, _ = decode(path)
    lossless.tagged(path)
    for mode in ("info", "probe"):
        lossless.has_tags(info(path, mode))
    tagged_pcm, _ = decode(path)
    check(np.array_equal(pcm, tagged_pcm), "ID3/APE changed the decoded samples")
    exact(path, pcm)


def varint(n):
    out = [n & 127]
    while n > 127:
        n >>= 7
        out.append((n & 127) | 128)
    return bytes(reversed(out))


def stream_header(body):
    return b"MPCKSH" + bytes([len(body) + 7]) + struct.pack(">I", zlib.crc32(body)) + body


def trimmed():
    """SV8 can start partway through an audio packet. No optional seek table."""
    path = clip(8, "trim", options=("--no_st", "--no_ei"))
    pcm, _ = decode(path)
    data = path.read_bytes()
    end = 4 + data[6]
    skip = FRAME * 71 + 593
    body = b"\x08" + varint(len(pcm)) + varint(skip) + data[end - 2:end]
    path.write_bytes(stream_header(body) + data[end:])
    cut, fields = decode(path)
    check(len(cut) == int(fields["frames"]) and np.array_equal(cut, pcm[skip:]), "SV8 leading trim")
    exact(path, cut)


def old_length():
    """SV7 without an exact last-frame count uses nominal length minus delay."""
    path = clip(7, "legacy")
    pcm, _ = decode(path)
    data = bytearray(path.read_bytes())
    n, = struct.unpack_from("<I", data, 4)
    data[23] &= 0x7f
    path.write_bytes(data)
    old, fields = decode(path)
    check(fields["gapless"] == "0" and len(old) == int(fields["frames"]) == n * FRAME - DELAY, str(fields))
    check(np.array_equal(old, pcm[:len(old)]), "non-gapless SV7")
    exact(path, old)


def edges(version):
    for frames in (1, FRAME - DELAY, FRAME - DELAY + 1, FRAME, FRAME + 1, 64 * FRAME - DELAY):
        path = clip(version, "tail", frames=frames)
        pcm, fields = decode(path)
        check(len(pcm) == frames == int(fields["frames"]), f"SV{version} length {frames}: {len(pcm)}")
        if frames > 10:
            exact(path, pcm)


def damage(version):
    path = clip(version, "cut", frames=245737)
    pcm, _ = decode(path)
    data = path.read_bytes()
    path.write_bytes(data[:len(data) * 3 // 5])
    short, _ = decode(path)
    check(0 < len(short) < len(pcm) and np.array_equal(short, pcm[:len(short)]), "cut stream lost its good prefix")
    path.write_bytes(data)
    fuzz(path, 48, len(data))


def refused():
    path = WORK / "mpc_refused.mpc"
    sv7 = b"MP+\x07" + struct.pack("<II", 1, 27 << 24) + bytes(16)
    body = b"\x08" + varint(1152) + b"\x00\x1b\x1b"
    sh = stream_header(body)
    invalid = [
        b"MP+\x06" + bytes(64), b"MPCK", b"MPCKAP\x04\0", b"MPCKSH" + b"\xff" * 32,
        sv7[:4] + b"\xff" * 4 + sv7[8:], sv7[:11] + b"\xff" + sv7[12:],
        sh[:7] + bytes(4) + sh[11:] + b"AP\x04\0", sh + b"AP\x02", sh + b"AP\x7f\0",
        sh + b"SE\x03", sh + b"AP" + b"\x81" * 9, sh + sh[4:] + b"AP\x04\0",
    ]
    for bad in (body[:-2] + b"\xfb\x1b", body[:-1] + b"\x2b", body[:-2] + b"\x1f\x1b",
                b"\x08\0\0\x1b\x1b", b"\x08\x01\x02\x1b\x1b", b"\x08" + b"\xff" * 6 + body[1:]):
        invalid.append(stream_header(bad) + b"AP\x04\0")
    for index, data in enumerate(invalid):
        path.write_bytes(data)
        for mode in ("probe", "info"):
            run = subprocess.run([SAN, mode, str(path)], capture_output=True, timeout=5)
            check(run.returncode == 2, f"{mode} bad header {index} exit {run.returncode} {run.stderr[-350:]!r}")
    return f"{len(invalid)} rejected headers"


def invalid_frames():
    """A plausible header can still precede an unusable first frame."""
    path = WORK / "mpc_invalid_audio.mpc"
    sv7 = b"MP+\x07" + struct.pack("<II", 1, 27 << 24) + bytes(32)
    sv8 = stream_header(b"\x08" + varint(FRAME) + b"\x00\x1b\x1b")
    for data in (sv7, sv7[:24] + b"\xff" * 20, sv8 + b"AP\x04\xff"):
        path.write_bytes(data)
        check(info(path, "probe")["codec"] == "MPC", "expected a readable stream header")
        run = subprocess.run([SAN, "info", str(path)], capture_output=True, timeout=5)
        check(run.returncode == 2 and b"Damaged Musepack frame" in run.stderr, repr(run.stderr[-350:]))


def cases():
    tests = [("invalid headers", refused), ("invalid first frames", invalid_frames)]
    for version in (7, 8):
        if not encoder(version):
            tests.append((f"SV{version}", partial(str, f"SKIP, no {'mppenc' if version == 7 else 'mpcenc'}")))
            continue
        for rate, channels, ext in ((32000, 2, "mpp"), (37800, 1, "mpc"), (44100, 2, "mp+"), (48000, 2, "MPC")):
            tests.append((f"SV{version} {rate} Hz .{ext}", partial(compare, version, str(rate), rate, channels, ext=ext)))
        tests += [
            (f"SV{version} PNS", partial(compare, version, "pns", 44100, options=("--radio", "--pns", "0.25"), noise=True)),
            (f"SV{version} ID3 and APE", partial(tagged, version)),
            (f"SV{version} last frame", partial(edges, version)),
            (f"SV{version} truncated and damaged", partial(damage, version)),
            ("SV7 without gapless", old_length) if version == 7 else ("SV8 leading trim", trimmed),
        ]
    if encoder(8):
        for power in (0, 1, 7):
            opts = ("--no_st", "--no_ei", "--num_frames", str(power))
            tests.append((f"SV8 {4**power} frames per packet", partial(compare, 8, f"ap{power}", 44100, options=opts)))
    return tests
