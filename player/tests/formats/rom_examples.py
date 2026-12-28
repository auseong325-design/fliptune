#!/usr/bin/env python3
"""Export synthetic audio files for the real ROM smoke tests.

Use a new empty output directory. Only host tools generate encoded inputs.
Set MPPENC (SV7) and MPCENC (SV8) to include both Musepack versions.
"""
import shutil
import sys
from pathlib import Path

import test_adlib as adlib
import test_asc as asc
import test_dos as dos
import test_hvl as hvl
import test_logs as logs
import test_mdx as mdx
import test_more_pcm as pcm
import test_more_streams as streams
import test_more_xmp as xmp
import test_psc as psc
import test_mpc as mpc
import test_mptm as mptm
import test_qoa as qoa
import test_sap_more as sap
import test_shn as shn
import test_speex as speex
import test_web as web
import test_zx as zx
from common import WORK, ff, source


def generate(out):
    out.mkdir(parents=True)
    WORK.mkdir(parents=True, exist_ok=True)
    for group in (logs.fixtures(), dos.samples(), adlib.fixtures(), zx.fixtures(), asc.fixtures(), psc.fixtures()):
        for name, data in group.items():
            assert not (out / name).exists(), name
            (out / name).write_bytes(data)
    hvl.samples(out)
    for speed in range(1, 5):
        channels = 16
        (out / f"filter-{speed}x-{channels}.hvl").write_bytes(hvl.wide(channels, speed, positions=16))
    (out / "tone.mptm").write_bytes(mptm.fixture())
    for name in xmp.WRITERS:
        xmp.fixture(name, out)
    (out / "synth.mdx").write_bytes(mdx.score({0: mdx.INIT + mdx.note(54, 104) * 18 + mdx.END}))
    folder = out / "pdx.bundle"
    folder.mkdir()
    (folder / "tones.PDX").write_bytes(mdx.bank({3: mdx.sample(512)}))
    pulse = bytes([0xed, 4]) + mdx.note(3, 112)
    (folder / "sample.mdx").write_bytes(mdx.score({8: pulse * 16 + mdx.END}, bank="tones", patches=b""))
    (out / "type-r.sap").write_bytes(sap.dump(sap.row(72) * 400))
    (out / "type-s.sap").write_bytes(sap.softsynth())
    for name, _, _, create, *args in pcm.fixtures():
        if name in ("fibonacci.8svx", "SDX2-2.aifc", "CBD2-2.aifc", "ima-stereo.aud",
                    "sample.hcom", "le24.sph", "be16.nist", "snd1.aud"):
            (out / name).write_bytes(create(*args)[0])
    seen = set()
    for name, make in streams.samples():
        suffix = Path(name).suffix
        if suffix not in seen:
            (out / name).write_bytes(make()[0])
            seen.add(suffix)
    for rate in (8000, 16000, 32000):
        shutil.copyfile(speex.encode(f"rom{rate}", rate, seconds=10), out / f"speech{rate}.spx")
    shutil.copyfile(out / "speech16000.spx", out / "speech.ogg")
    for version, ext in [(7, "mpp"), (8, "mpc"), (8, "mp+")]:
        if mpc.encoder(version):
            shutil.copyfile(mpc.clip(version, f"rom-{ext}", frames=441000), out / f"sv{version}.{ext}")
        else:
            print(f"SKIP .{ext} (no host encoder for SV{version})")
    for ext in ("weba", "mka"):
        for codec in ("vorbis", "opus"):
            web.music(out / f"{codec}.{ext}", codec, 10)
    _, header, packets = web.opus_data("rom-nx", seconds=9)
    for ext, data in web.wrappers(header, packets, 9 * 48000).items():
        (out / f"switch.{ext}").write_bytes(data)
    ff("-i", source(44100, 10), "-c:a", "alac", "-f", "ipod", out / "ring.m4r")
    for ext, container in (("m4a", "mp4"), ("caf", "caf")):
        ff("-i", source(48000, 10), "-c:a", "libopus", "-f", container, out / f"opus.{ext}")
    (out / "tone.shn").write_bytes(shn.fixture())
    (out / "slices.qoa").write_bytes(qoa.fixture(441000))
    print(len(list(out.iterdir())), "examples")


if __name__ == "__main__":
    generate(Path(sys.argv[1]))
