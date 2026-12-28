"""Static QOA generated from slice values. No external encoder or media."""
import random
import struct
import subprocess

import numpy as np

from common import SAN, WORK, check, decode, fuzz, info, reference, stress


def fixture(samples=5 * 5120 + 133, channels=2, rate=44100):
    rng = random.Random(811)
    data = bytearray(struct.pack(">4sI", b"qoaf", samples))
    while samples:
        count = min(samples, 5120)
        slices = (count + 19) // 20
        samples -= count
        size = 8 + (16 + slices * 8) * channels
        data += struct.pack(">IHH", channels << 24 | rate, count, size)
        for c in range(channels):
            data += struct.pack(">8h", -10, 0, 2, 3, 24, 0, -952, 2164 + c)
        for i in range(slices):
            for c in range(channels):
                n = min(20, count - i * 20)
                scale = (i + c * 3) % 16
                bits = (scale << 60) | (rng.getrandbits(n * 3) << (60 - 3 * n))
                data += struct.pack(">Q", bits)
    return data


def verify():
    for channels, count in [(1, 5120), (2, 5 * 5120 + 133), (1, 11), (2, 5121)]:
        path = WORK / f"slices-{channels}-{count}.qoa"
        raw = fixture(count, channels)
        path.write_bytes(raw)
        pcm, meta = decode(path)
        check(len(pcm) == count and meta["codec"] == "QOA", "QOA length")
        check(np.array_equal(pcm, reference(path)), f"reference mismatch in {path}")
        state = stress(path)
        check(state["moved"] == state["worst"] == 0 and state["compared"], "seek")
        raw[4:8] = bytes(4)
        path.write_bytes(raw)
        check(np.array_equal(pcm, decode(path)[0]), "unknown length")
    return "exact PCM, partial slices, stereo, seek and unspecified length"


def damaged():
    path = WORK / "broken.qoa"
    raw = fixture()
    for cut in [1, 5, 39, 100, len(raw) - 1]:
        path.write_bytes(raw[:cut])
        check(subprocess.run([SAN, "info", path], capture_output=True).returncode == 2, "truncated accepted")
    path.write_bytes(raw)
    check(info(path, "probe")["codec"] == "QOA", "probe")
    fuzz(path)
    return "truncation and damaged frames"


def cases():
    return [("slice prediction", verify), ("damage", damaged)]
