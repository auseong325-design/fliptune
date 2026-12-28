"""Record twice without leaving the page, including a failed first start.
Only the temporary core's devices and the legacy fixture's copy of AppFlags
change. The WAV files are read back from the emulated SD or DLDI card.
"""
import os
import struct
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

import numpy as np

from test_drawer import Tour, home
from test_rom import A, B, Y, Card, make_stress
from test_toys import bench
from toy_moves import pinwheel_blow as blow

# The number is mic_ring_t.mode while recording (voice_ipc.h).
PROFILES = {
    "cdc": (0, ()),
    "irq": (1, ("FLIPTUNE_LOCKED",)),
    "tsc": (2, ("FLIPTUNE_TSC",)),
    "retry": (1, ("FLIPTUNE_MIC_RETRY",)),
}


def record(mode, profile, expected):
    card = Card(mode, "mic-" + profile, song="drawer.flac")
    t = Tour(330)
    t.press(100, Y)
    t.press(140, A)
    home(t).tap(127, 143, 60).shot("empty")
    if profile == "retry":
        # No FIFO for the first tap. The core restores it at frame 670,
        # well after both capture attempts, before a second tap on Record.
        t.tap(60, 122, 76).shot("failed")
        assert len(t.frames) < 670
        t.wait(110)
    checkpoints = []
    for i in range(2):
        t.tap(60, 122, 134).shot(f"recording{i}")
        checkpoints.append(len(t.frames) - 1)
        t.wait(47).tap(127, 132, 80).shot(f"recorded{i}")
    t.key(B, 90).key(B, 120).shot("player")
    (card.path / "memory.txt").write_text(" ".join(map(str, checkpoints)))
    card.run("mic", t, t.shots)
    for frame in checkpoints:
        # Check the live control words too. A tone alone would not tell
        # us if an IRQ fallback had silently replaced the normal DMA path.
        image = card.path / f"memory-{frame}.bin"
        state = struct.pack("<9I", expected, 55, 0, 0, 0, 0, 0, 0, 2)
        assert image.read_bytes().count(state) == 1, (profile, mode, frame)
        image.unlink()
    waves = sorted((card.root / "Drawer").rglob("*.wav"))
    assert len(waves) == 2, (profile, mode, waves)
    for wave in waves:
        raw = subprocess.check_output(["ffmpeg", "-v", "error", "-i", wave,
                                      "-ac", "1", "-ar", "16000", "-f", "s16le", "-"])
        samples = np.frombuffer(raw, "<i2").astype(float)
        assert 2.1 < len(samples) / 16000 < 3.4, (profile, mode, len(samples))
        power = abs(np.fft.rfft(samples * np.hanning(len(samples))))
        hz = power.argmax() * 16000 / len(samples)
        assert abs(hz - 625) < 4 and (power > power.max() / 4).sum() < 20, (profile, mode, hz)
    print(f"{mode} mic {profile} PASS: two recordings, 625 Hz, no abandoned file")


def pinwheel(mode, profile):
    bench(mode, blow.TOY, blow.moves, label="wind-" + profile, mic=blow.mic, check=blow.check)


if __name__ == "__main__":
    make_stress("drawer.flac", 60)
    with ThreadPoolExecutor(4) as pool:
        for name in sys.argv[3:] or PROFILES:
            wanted, flags = PROFILES[name]
            for _, env in PROFILES.values():
                for key in env:
                    os.environ.pop(key, None)
            os.environ.update(dict.fromkeys(flags, "1"))
            jobs = [pool.submit(record, mode, name, wanted) for mode in ("sd", "slot")]
            if name != "retry":
                jobs += [pool.submit(pinwheel, mode, name) for mode in ("sd", "slot")]
            for job in jobs:
                job.result()
