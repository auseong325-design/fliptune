"""AHX and HivelyTracker. Synthetic oscillator and effect tests only.

From player/tests/formats, run python3 test_hvl.py DIR to regenerate the
two playback fixtures. No third-party instrument or song data is needed.
"""
import os
import struct
import subprocess
import sys
import zlib
from pathlib import Path

import numpy as np

from common import DECODE, HERE, SAN, WORK, check, decode, fuzz, info, stress


def instrument(hvl, commands, length=3, speed=1, envelope=(1, 64, 1, 64, 255, 1, 64),
               vibrato=(0, 0, 0), width=(8, 48, 3), filt=(7, 54, 5)):
    """Command = (wave, base note, fx, value, fx2, value2, fixed)."""
    out = bytearray([64, length | ((filt[2] & 31) << 3), *envelope, 0, 0, 0,
                     filt[0] | ((filt[2] & 32) << 2), *vibrato, *width, filt[1], speed, len(commands)])
    for command in commands:
        wave, note, a, x, b, y, fixed = (*command, *([0] * (7 - len(command))))
        note |= fixed << 6
        if hvl:
            out.extend([a, (b << 3) | wave, note, x, y])
        else:
            code = {12: 6, 15: 7}
            out.extend([(code.get(b, b) << 5) | (code.get(a, a) << 2) | (wave >> 1),
                        ((wave & 1) << 7) | note, x, y])
    return out


def module(hvl, tracks, instruments, positions=None, subs=(), rows=8, speed=1,
           version=None, restart=0, skip_zero=True, title=b"Test oscillator", stereo=2, gain=76):
    """Track = {row: (note, instrument, fx, value, fx2, value2)}."""
    positions = positions or [[1, 0, 0, 0]]
    channels = len(positions[0])
    if version is None:
        version = 1 if hvl else 2
    head = bytearray(b"HVL" if hvl else b"THX")
    head.extend([version, 0, 0])
    head.extend(struct.pack(">HHBBBB", (skip_zero << 15) | ((speed - 1) << 13) | len(positions),
                            ((channels - 4) << 10) | restart, rows, len(tracks) - 1 + skip_zero,
                            len(instruments), len(subs)))
    if hvl:
        head.extend([gain, stereo])
    for pos in subs:
        head.extend(struct.pack(">H", pos))
    for position in positions:
        for index in position:
            track, transpose = index if isinstance(index, tuple) else (index, 0)
            head.extend([track, transpose & 255])
    for track in tracks:
        for i in range(rows):
            if hvl and i not in track:
                head.append(63)
                continue
            r = track.get(i, ())
            note, ins, a, x, b, y = (*r, *([0] * (6 - len(r))))
            if hvl:
                head.extend([note, ins, (a << 4) | b, x, y])
            else:
                head.extend([(note << 2) | (ins >> 4), ((ins & 15) << 4) | a, x])
    for ins in instruments:
        head.extend(ins)
    struct.pack_into(">H", head, 4, len(head))
    return bytes(head) + title + b"\0" + b"osc\0" * len(instruments)


def tone(hvl, **kwargs):
    events = {0: (37, 1), 7: (0, 0, 15, 0)}
    return module(hvl, [events], [instrument(hvl, [(1, 1)])], **kwargs)


def effects(hvl):
    """Independent fixed test tones, filter/pulse sweeps and noise."""
    tracks = [
        {0: (37, 1, 15, 5, 7, 128), 1: (0, 0, 10, 2), 2: (39, 0, 3, 3),
         3: (0, 0, 5, 16), 4: (0, 0, 14, 0x13), 6: (37, 1, 14, 0xd2),
         8: (0, 0, 4, 0x53), 10: (0, 0, 14, 0xc3), 12: (37, 1, 9, 0x19)},
        {0: (29, 2, 7, 127), 3: (0, 0, 1, 2), 4: (0, 0, 2, 2),
         6: (0, 0, 12, 38), 8: (0, 0, 14, 0x47), 11: (0, 0, 14, 0xb7)},
        {0: (25, 3), 5: (25, 3, 4, 19), 9: (25, 3, 14, 0xd1)},
        {0: (40, 4), 5: (40, 4, 12, 0xb0), 8: (40, 4, 14, 0x25)}]
    instruments = [
        instrument(hvl, [(3, 1, 3, 24, 4, 0x11), (0, 0, 0, 16)], length=4, vibrato=(2, 0xa4, 3)),
        instrument(hvl, [(2, 1, 0, 54), (0, 0, 1, 3), (0, 0, 2, 1), (0, 0, 5, 1)],
                   length=5, speed=3, envelope=(3, 64, 7, 38, 53, 8, 0)),
        instrument(hvl, [(4, 1, 0, 13, 4, 0x10)], length=2, envelope=(1, 35, 2, 18, 11, 8, 0)),
        instrument(hvl, [(1, 1, 7, 0x81, 9, 35), (0, 0, 8, 25), (0, 0, 7, 0), (0, 0, 5, 0)]
                   if hvl else [(1, 1, 12, 0x75), (2, 1, 15, 2), (0, 0, 5, 0)], speed=4)]
    return module(hvl, tracks, instruments, positions=[[1, 2, 3, 4], [(1, -2), 2, 3, 4]],
                  rows=16, speed=3, subs=(1,), title=b"AHX/HVL mix test")


def save(name, hvl, data, folder=WORK):
    path = folder / (f"hvl-{name}." + ("hvl" if hvl else "ahx"))
    path.write_bytes(data)
    return path


def samples(folder):
    folder.mkdir(parents=True, exist_ok=True)
    for hvl in (False, True):
        print(save("effects", hvl, effects(hvl), folder))


def versions():
    for hvl, version in ((False, 0), (False, 1), (False, 2), (True, 0), (True, 1)):
        speed = (version + 1) if not hvl else 4
        path = save(f"v{version}", hvl, tone(hvl, version=version, speed=speed))
        pcm, meta = decode(path)
        probe = info(path, "probe")
        rate = int(meta["rate"])
        check(rate in (32728, 47605), str(meta))
        check(meta["codec"] == ("HVL" if hvl else "AHX") and meta["title"] == "Test oscillator" and
              meta["channels"] == "2" and meta["bits"] == "16", str(meta))
        check(probe["songs"] == "1" and probe["frames"] == meta["frames"], str(probe))
        check(len(pcm) == int(meta["frames"]) == 42 * rate // (50 * speed), str(meta))
        # A 32-sample triangle with period 428, no effects, stopped by F00.
        phase = (np.arange(len(pcm), dtype="i8") * ((3546895 << 16) // (428 * rate)) >> 16) & 31
        tri = 128 - 16 * abs((phase & 15) - 8)
        tri = np.where(phase < 16, np.minimum(tri, 127), -tri)
        for channel, pan in enumerate((192, 64)):
            scale = int(255 * np.sin(np.pi * pan / 512))
            ref = ((((tri * 64 * scale) >> 7) * 194) >> 8) * 65536
            check(np.array_equal(pcm[:, channel], ref), f"triangle mismatch {path.name} channel {channel}")
    # Periods at which the DS must account for the upstream float rounding.
    for note, amount in ((23, 23), (11, 46), (11, 25)):
        data = module(True, [{0: (note, 1, 1, amount, 15, 1), 1: (0, 0, 15, 0)}],
                      [instrument(True, [(2, 1)], length=0)])
        pcm, meta = decode(save(f"period-{note}-{amount}", True, data))
        rate = int(meta["rate"])
        period = (960 if note == 23 else 1920) - amount
        step = int(float(np.float32((3546895 << 16) / period)) / rate)
        phase = (np.arange(rate // 50, dtype="i8") * step >> 16) & 3
        ref = ((((phase * 85 - 128) * 64 * 97) >> 7) * 194 >> 8) * 65536
        check(np.array_equal(pcm[:, 1], ref), f"period {period} rounding")
    return "AHX 0/1/2, HVL 0/1, all four tick rates, triangle and slide samples"


# CRCs of interleaved s16 samples from the upstream BSD replayer on effects().
# The reference calls hvl_play_irq and hvl_mixchunk with a carried fraction
# of a sample. No rounded-down frame duration or Fliptune fade in these CRCs.
REFERENCE = {
    (47605, False): (0xfb8d9e75, 0x7d5474ec), (32728, False): (0x8a70d261, 0x1f4707e9),
    (47605, True): (0x67b4e403, 0x381c7b42), (32728, True): (0xa1a3fbf1, 0xf03fd206),
}


def compare():
    for hvl in (False, True):
        path = save("compare", hvl, effects(hvl))
        check(info(path, "probe")["songs"] == "2", path.name)
        # Song 2 starts at position 1. Both songs restart at position 0.
        for index, ticks in enumerate((320, 240)):
            name = str(path) + (f"*{index+1}" if index else "")
            pcm, meta = decode(name)
            rate = int(meta["rate"])
            body = ticks * rate // 150
            check(meta["track"] == str(index + 1) and len(pcm) == int(meta["frames"]) == body + rate * 8, str(meta))
            crc = zlib.crc32((pcm[:body] >> 16).astype("<i2"))
            check(crc == REFERENCE[rate, hvl][index], f"{name} PCM differs from reference: {crc:08x}")
            check(abs(pcm[-rate // 30:]).max() <= 65536, f"{name}: fade did not finish")
            check(np.array_equal(pcm, decode(name, DECODE)[0]), f"{name}: optimized and sanitized decodes differ")
        result = stress(path, 16)
        check(result["worst"] == result["moved"] == 0 and result["compared"] > 50000, str(result))
    return "official PCM, both subsongs, loop/fade, 48 exact seeks"


def navigation():
    # A real track 0, break to row 2 of the next position, then a backwards Bxx.
    tracks = [{0: (37, 1, 15, 4), 1: (0, 0, 13, 2)}, {2: (37, 1, 7, 127), 3: (0, 0, 11, 1)}, {}]
    for hvl in (False, True):
        data = module(hvl, tracks, [instrument(hvl, [(2, 1)])], positions=[[0, 2, 2, 2], [1, 2, 2, 2]],
                      skip_zero=False, rows=6, speed=2)
        path = save("jumps", hvl, data)
        pcm, meta = decode(path)
        rate = int(meta["rate"])
        check(len(pcm) == 32 * rate // 100 + 8 * rate, str(meta))
        check(np.any(pcm[:rate // 14, 0]) and not np.any(pcm[rate // 10:, 0]), f"{path.name}: panning")
        check(stress(path, 10)["worst"] == 0, f"{path.name}: jump seek mismatch")
    # Hundreds digit, both effect columns, and a delay that changes the next tempo only.
    tracks = [{0: (37, 1, 0, 1, 11, 0)}, {0: (37, 1, 14, 0xd2, 15, 3), 2: (0, 0, 15, 0)}]
    positions = [[1, 0, 0, 0]] * 100 + [[2, 0, 0, 0]]
    path = save("hundreds", True, module(True, tracks, [instrument(True, [(1, 1)])], positions=positions))
    fields = info(path)
    check(int(fields["frames"]) == 15 * int(fields["rate"]) // 50, str(fields))
    return "explicit track 0, 0xx+Bxx, Dxx, EDx+Fxx, F00"


def wide(channels, speed, positions=1):
    ins = instrument(True, [(3, 1, 3, 32, 4, 0x11), (0, 0, 7, 35, 5, 1)],
                     length=5, filt=(1, 63, 0))
    events = {0: (37, 1)}
    if positions == 1:
        events[5] = (0, 0, 15, 0)
    return module(True, [events], [ins], positions=[[1] * channels] * positions, speed=speed)


def bounds():
    rate = int(info(save("rate", True, tone(True)))["rate"])
    for speed in range(1, 5):
        limit = 16
        path = save(f"max-{speed}", True, wide(limit, speed))
        pcm, meta = decode(path)
        check(len(pcm) == int(meta["frames"]) == 30 * rate // (50 * speed) and np.any(pcm), str(meta))
        path = save(f"over-{speed}", True, wide(limit + 1, speed))
        run = subprocess.run([SAN, "info", path], capture_output=True, text=True, timeout=5)
        check(run.returncode == 2, str(run))
    # Highest legal track and instrument numbers, largest transpose range.
    tracks = [{}] * 254 + [{0: (60, 64), 63: (0, 0, 15, 0)}]
    cmd = [(1, 60, 5, 254)] * 255
    instruments = [instrument(True, [])] * 63 + [instrument(True, cmd)]
    data = module(True, tracks, instruments, positions=[[(255, 127), (255, -128), 0, 0]], rows=64)
    path = save("limits", True, data)
    check(stress(path, 10)["worst"] == 0, "boundary seek")
    return "channel limits, 256 tracks, 64 instruments, 255 list entries"


def damaged():
    def reject(path):
        for mode in ("info", "probe"):
            run = subprocess.run([SAN, mode, str(path)], capture_output=True, text=True, timeout=5)
            check(run.returncode == 2, f"{path}, {mode} returned {run.returncode}: {run.stderr[-500:]}")

    rejected = 0
    for hvl in (False, True):
        data = tone(hvl)
        title = int.from_bytes(data[4:6], "big")
        track = 24 if hvl else 22
        ins = title - (27 if hvl else 26)
        cases = [data[:15], data[:title], data[:title + 4], bytes(81921), data + bytes(81921),
                 module(hvl, [{}], [instrument(hvl, [(1, 1)])]),
                 module(hvl, [{0: (37, 1)}], [instrument(hvl, [])]),
                 module(hvl, [{0: (37, 1, 11, 0x99)}], [instrument(hvl, [(1, 1)])]),
                 module(hvl, [{0: (37, 1, 15, 0)}], [instrument(hvl, [(1, 1)])]),
                 module(hvl, [{0: (37, 1, 15, 255)}], [instrument(hvl, [(1, 1)])],
                        positions=[[1, 0, 0, 0]] * 16, rows=64),
                 tone(hvl, subs=(1,)), tone(hvl, restart=1)]
        changes = [(0, 0), (3, 2 if hvl else 3), (4, 255), (5, title - 1), (7, 0), (10, 65), (10, 0),
                   (12, 65), (13, 255), (track - 8, 2), (track, 61 if hvl else 61 << 2),
                   (track + 1, 2 if hvl else 0x20), (ins + 1, 7), (ins + 3, 65), (ins + 21, 255),
                   (ins + (23 if hvl else 22), 7 if hvl else 3), (ins + (24 if hvl else 23), 61)]
        if hvl:
            changes.extend([(8, 252), (15, 5), (14, 0)])
        for at, value in changes:
            cases.append(data[:at] + bytes([value]) + data[at + 1:])
        for i, bad in enumerate(cases):
            reject(save(f"bad-{i}", hvl, bad))
        reject(str(save("missing-song", hvl, data)) + "*2")
        rejected += len(cases) + 1
        fuzz(save("mutate", hvl, effects(hvl)), rounds=64)
    return f"{rejected} damaged or invalid inputs refused in open and probe, 128 mutations"


DUAL = r"""
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include "decoder.h"

// Metadata is covered separately through the full Rust-linked tools.
void music_read_tag(music_tags_t *t, const char *k, uint32_t n, const uint8_t *p, uint32_t z, const uint16_t *cp) {}
static unsigned calls, fail_at;
void *__real_malloc(size_t);
void *__real_calloc(size_t, size_t);
void *__real_aligned_alloc(size_t, size_t);
void *__wrap_malloc(size_t n) { return ++calls == fail_at ? NULL : __real_malloc(n); }
void *__wrap_calloc(size_t n, size_t z) { return ++calls == fail_at ? NULL : __real_calloc(n,z); }
void *__wrap_aligned_alloc(size_t a, size_t n) { return ++calls == fail_at ? NULL : __real_aligned_alloc(a,n); }
static bool cancel(void) { return false; }

enum { FRAMES = 36000 };
static int16_t reference[2][FRAMES * 2], block[2018];
int main(int argc, char **argv)
{
    assert(argc == 3);
    track_info_t info;
    char error[96];
    decoder_t *d[2];
    for (int k = 0; k < 2; k++)
    {
        d[k] = decoder_open(argv[k+1], &info, error, sizeof(error));
        assert(d[k] && decoder_has_read16(d[k]));
        assert(decoder_read16(d[k], reference[k], FRAMES) == FRAMES);
        decoder_close(d[k]);
        d[k] = decoder_open(argv[k+1], &info, error, sizeof(error));
        assert(d[k] && decoder_prime(d[k], 2));
    }
    unsigned before = calls;
    for (int round = 0; round < 50; round++)
    {
        for (int k = 0; k < 2; k++)
        {
            unsigned at = (round * (233 + 888 * k)) % (FRAMES - 1009);
            if (round) assert(decoder_seek(d[k], at) == at);
            int got = 0;
            while (got < 1009)
            {
                int n = decoder_read16(d[k], block + 2 * got, 1009 - got);
                assert(n > 0);
                got += n;
            }
            assert(!memcmp(block, reference[k] + 2 * at, sizeof(block)));
            uint8_t levels[DECODER_LEVELS];
            assert(d[k]->ops->levels(d[k], levels) == 4);
        }
    }
    decoder_close(d[0]);
    assert(decoder_seek(d[1], 0) == 0);
    decoder_poll = cancel;
    assert(decoder_seek(d[1], 100000) < 100000);
    decoder_poll = NULL;
    assert(decoder_seek(d[1], 0) == 0);
    assert(decoder_read16(d[1], block, 1009) == 1009 && !memcmp(block, reference[1], sizeof(block)));
    assert(decoder_seek(d[1], UINT64_MAX) == info.total_frames);
    assert(decoder_read16(d[1], block, 1) == 0);
    decoder_close(d[1]);
    assert(calls == before);

    decoder_poll = cancel;
    assert(!decoder_open(argv[2], &info, error, sizeof(error)));
    decoder_poll = NULL;
    calls = 0;
    decoder_t *test = decoder_open(argv[2], &info, error, sizeof(error));
    assert(test);
    unsigned total = calls;
    decoder_close(test);
    for (fail_at = 1; fail_at <= total; fail_at++)
    {
        calls = 0;
        test = decoder_open(argv[2], &info, error, sizeof(error));
        if (test)  // Optional allocation failed. Output still has to match.
        {
            assert(decoder_seek(test, 237) == 237);
            assert(decoder_read16(test, block, 1009) == 1009);
            assert(!memcmp(block, reference[1] + 474, sizeof(block)));
            decoder_close(test);
        }
    }
    printf("two live decoders, allocation-free read/seek, cancellation, %u allocation failures", total);
}
"""


def instances():
    player = HERE.parents[1]
    engine = player / "engine"
    formats = player / "formats.twl"
    main = WORK / f"hvl-instances-{os.getpid()}.c"
    exe = main.with_suffix("")
    main.write_text(DUAL)
    paths = [save("dual", hvl, effects(hvl)) for hvl in (False, True)]
    ntr = int(info(paths[0])["rate"]) == 32728
    args = ["gcc", "-std=gnu11", "-O1", "-g", "-ffunction-sections", "-fdata-sections", "-fno-omit-frame-pointer",
            "-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-DMUSIC_NTR" if ntr else "-DMUSIC_FORMATS_ALL",
            f"-I{engine}", f"-I{formats}/common", main, *sorted((formats / "hvl").glob("*.c")),
            *(engine / name for name in ("decoder.c", "formats.twl.c", "halve.twl.c", "cp949_table.c")),
            "-Wl,--gc-sections,--wrap=malloc,--wrap=calloc,--wrap=aligned_alloc", "-lm", "-o", exe]
    run = subprocess.run(args, capture_output=True, text=True)
    check(run.returncode == 0, run.stderr[-1500:])
    run = subprocess.run([exe, *paths], capture_output=True, text=True, timeout=30)
    check(run.returncode == 0, run.stderr[-1500:])
    return run.stdout


def cases():
    return [("versions and pitch", versions), ("effect reference", compare), ("position commands", navigation),
            ("format limits", bounds), ("malformed data", damaged), ("concurrent instances", instances)]


if __name__ == "__main__":
    samples(Path(sys.argv[1]))
