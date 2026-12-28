#!/usr/bin/env python3
"""Cold boot one generated track at a time and measure the actual ROM output.
Run from an empty scratch folder containing the matching run and ds[i]_music.nds:
  python3 .../audio_formats.py ARTIFACTS/music ds|sd|slot FILE...
For additional sidecars put the track and its auxiliary files in a directory
with the suffix .bundle. The first argument must be the main file in that folder.
"""
import json
import os
import shutil
import sys
import traceback
import zlib
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np


def volume(pcm):
    samples = np.asarray(pcm, dtype=np.float32).reshape(-1)
    if len(samples) < 1024:
        return 0
    chunks = samples[:len(samples) // 1024 * 1024].reshape(-1, 1024)
    return int(np.max(np.std(chunks, axis=1)))


def copy_track(file, to):
    if file.parent.suffix == ".bundle":
        shutil.copytree(file.parent, to, dirs_exist_ok=True)
    else:
        shutil.copyfile(file, to / file.name)


def ds(file):
    from test_ntr import A, Boot, Seq
    key = file.name.replace(" ", "_")
    sd = Path.cwd() / key / "sd" / "M"
    sd.mkdir(parents=True)
    copy_track(file, sd)
    s = Seq()
    s.wait(165)
    s.files()
    s.press(A)
    s.wait(28)
    s.press(A)
    s.mark("play")
    s.wait(frames)
    s.mark("end")
    s.wait(3)
    b = Boot(Path.cwd(), key, "playback", s)
    row = b.mark("end")
    audio = b.pcm[b.frames[s.marks["play"] + 22]:b.frames[s.marks["end"]]]
    rows = [r for r in b.between(*[s.marks[k] for k in ("play", "end")]) if r["state"] == 2]
    stats = [r for r in rows if r["level"] > 45000] or rows[-3:]
    cpu = round(sum(r["cpu_dec"] for r in stats) / max(1, len(stats)) / 10, 1)
    return dict(rms=volume(audio), playing=len(rows), dec=cpu,
                heap=max(r["heap_used"] for r in b.rows) // 1024, open_ms=row["max_open_us"] // 1000,
                gaps=row["underruns"], errors=row["open_failures"] + row["decode_errors"])


def twl(file):
    from test_rom import A, Y, Card, Sequence
    from analyze_log import parse
    c = Card(mode, file.name.replace(" ", "_"), song=file)
    (c.root / "A.flac").unlink()
    copy_track(file, c.root)
    if small:
        shutil.copytree(Path(__file__).resolve().parents[2] / "assets/lang", c.data / "lang")
    cfg = f"english=1\neffects=0\nvolume=-7\npath={c.label}:/{file.name}\nstart_sound=0\n".encode()
    (c.root / "_dsimusic.cfg").write_bytes(b"#DSM1 %08X %08X\n" % (len(cfg), zlib.crc32(cfg)) + cfg)
    start = 157
    end = start + frames
    s = Sequence(end + 189)
    s.press(start, A)
    # The log exporter is only in the menu of the diagnostic view.
    s.press(start + 97, Y)
    s.press(start + 140, Y)
    s.log_playback(end)
    c.run("audio", s, {}, capture=[start + 85])
    rows = parse((c.data / "Play-0001.csv").read_bytes())
    audio = c.pcm[c.frames[start+22]:c.frames[end]]
    return dict(rms=volume(audio), playing=sum(r["state"] == 1 for r in rows),
                dec=round(max(r["decode_permille"] for r in rows) / 10, 1),
                stack=min(r["stack_free_bytes"] for r in rows),
                gaps=max(r["underruns"] + r["late"] for r in rows),
                errors=max(r["io_errors"] + r["bad_frames"] for r in rows),
                codec=rows[-1]["codec"])


def run(file):
    try:
        result = (ds if mode == "ds" else twl)(file)
        ok = (result["rms"] > 8 and result["playing"] and not result["errors"] and
              not result["gaps"] and result.get("stack", 2048) >= 1024)
        row = dict(file=file.name, ok=bool(ok), **result)
    except Exception:
        row = dict(file=file.name, ok=False, exception=traceback.format_exc()[-625:])
    print(json.dumps(row, ensure_ascii=False), flush=True)
    return row


if __name__ == "__main__":
    base = Path(__file__).resolve().parents[2]
    sys.path[:0] = [str(base.parent / "scripts"), str(base / "tests"), str(base / "ntr/tests")]
    mode = sys.argv[2]
    assert mode in ("ds", "sd", "slot")
    if mode == "ds":
        import test_ntr
    else:
        import test_rom
        small = not int.from_bytes(test_rom.ROM.read_bytes()[0x4c:0x50], "little")
    frames = max(190, int(os.environ.get("AUDIO_FRAMES", "320")))
    files = list(map(lambda f: Path(f).resolve(), sys.argv[3:]))
    assert files and len({f.name.replace(" ", "_").lower() for f in files}) == len(files)
    with ThreadPoolExecutor(max_workers=int(os.environ.get("AUDIO_JOBS", 5))) as pool:
        rows = list(pool.map(run, files))
    Path("audio.json").write_text(json.dumps(rows, indent=2))
    passed = sum(r["ok"] for r in rows)
    print(mode, passed, "/", len(rows), "cold boots passed")
    sys.exit(passed != len(rows))
