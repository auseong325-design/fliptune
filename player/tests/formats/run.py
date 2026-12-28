#!/usr/bin/env python3
"""Format tests on the host. usage: run.py [NAME...]
Each test_NAME.py has cases() -> [(label, function)]. A function returns a
line to print, or raises. Cases run in parallel."""
import importlib
import os
import subprocess
import sys
import traceback
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import common  # noqa: E402


def one(job):
    name, i = job
    label, call = importlib.import_module(f"test_{name}").cases()[i]
    try:
        result = str(call() or "ok")
        # Only a whole-case skip counts. A decoder skipping a padded chunk or
        # a CPU test omitting some individual vectors still ran its assertions.
        status = result.lower()
        skipped = status.startswith(("skip,", "skipped,")) or status.endswith(", skipped")
        return None if skipped else True, f"{name}: {label}: {result}"
    except common.Failure as e:
        return False, f"FAIL {name}: {label}: {e}"
    except Exception:
        return False, f"FAIL {name}: {label}: {traceback.format_exc()[-1500:]}"


def main():
    names = sys.argv[1:] or sorted(p.stem[5:] for p in HERE.glob("test_*.py"))
    common.WORK.mkdir(parents=True, exist_ok=True)
    for tool in (common.DECODE, common.SAN):
        assert os.path.exists(tool), f"{tool} is missing: make -C {HERE}"
    target = subprocess.check_output([common.DECODE, "--target"], text=True).strip()
    assert target in ("twl", "ntr")
    assert subprocess.check_output([common.SAN, "--target"], text=True).strip() == target, "mixed DS and DSi builds"
    os.environ["FORMAT_TEST_TARGET"] = common.TARGET = target
    common.SYNTH_RATE = 32728 if target == "ntr" else 47605
    if target == "ntr" and "psf" in names:
        print("DSi-only PSF suite omitted for DS")
        names.remove("psf")
    print(f"Decoder target {target}, synth rate {common.SYNTH_RATE} Hz", flush=True)
    jobs = [(n, i) for n in names for i in range(len(importlib.import_module(f"test_{n}").cases()))]
    bad = skipped = 0
    workers = max(1, int(os.environ.get("FORMAT_JOBS", os.cpu_count() or 1)))
    with ProcessPoolExecutor(max_workers=workers) as pool:
        for ok, text in pool.map(one, jobs):
            bad += ok is False
            skipped += ok is None
            print(text, flush=True)
    print(f"{len(jobs) - bad - skipped} passed, {bad} failed, {skipped} skipped")
    sys.exit(bad > 0)


if __name__ == "__main__":
    main()
