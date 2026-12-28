# AHX and HivelyTracker

`hvl_ops` handles Amiga `.ahx` (THX versions 0, 1 and 2) and `.hvl` (HVL
versions 0 and 1). Both use `F_ALL | F_SONGS`. Song 1 starts at position
zero. Songs 2 onward use the file's subsong offsets. The unrelated CRI
audio format also called AHX is outside this decoder.

## Source and redistribution

The reference is Pete Gordon's [HivelyTracker 1.9 replayer](https://github.com/pete-gordon/hivelytracker/tree/f393ca7c6416f00bcb574b334a7e8b57dcb19eb2/Replayer_Windows),
commit `f393ca7c6416f00bcb574b334a7e8b57dcb19eb2`, and its
[command reference](https://github.com/pete-gordon/hivelytracker/blob/f393ca7c6416f00bcb574b334a7e8b57dcb19eb2/Docs/commandref.html).

Copyright (c) 2006-2018, Pete Gordon. The [upstream license](https://github.com/pete-gordon/hivelytracker/blob/f393ca7c6416f00bcb574b334a7e8b57dcb19eb2/LICENSE)
is BSD-3-Clause. It permits modified source and binary redistribution.
Retain [LICENSE](LICENSE) with the source and reproduce its full notice,
conditions and disclaimer in materials accompanying binaries. The names
of the copyright holder and contributors require prior written permission
for endorsement or promotion. Keep this notice alongside the project's
RPSL notices.

- `hvl.c` and `hvl.h` implement Fliptune's file checks, compact index,
  decoder API and seek state. The file layout follows `hvl_replay.c` and
  `hvl_replay.h`.
- `replay.c` adapts the note, instrument, effect and tick behavior of
  `hvl_replay.c`. It shares row navigation between playback and timing.
- `waves.c`, `periods.h` and `tables.h` adapt the oscillator equations,
  Amiga periods, vibrato and filter initial states from `hvl_tables.c`.
  The quarter-sine panning gains were calculated from its formula.
- No third-party modules, instrument banks, ROMs or other players are
  included. The tests generate their own oscillator inputs.

## Playback and limits

The mixer renders signed stereo PCM at the player's native integer rate
(32,728 Hz on DS and 47,605 Hz on DSi). It carries the fractional sample
between ticks. Pitch, pulse modulation, resonant filters, noise, stereo
placement, ADSR and ring modulation use integer arithmetic. AHX uses
stereo setting 2 and gain 76%. HVL supplies those settings in its header.

| Limit | DS | DSi |
| --- | --- | --- |
| AHX | 4 channels | 4 channels |
| HVL at 50, 100, 150 or 200 Hz | 4–16 channels | 4–16 channels |
| Optional seek history | 16 KiB | 48 KiB |

No channels are discarded. With `NTR_LONG_TESTS=1`, the DS codec tests
exercise a 16-channel 200 Hz module with filter sweeps, ring modulation and
repeated volume and folder controls in melonDS. Emulator measurements are
not hardware timings.

Files must be uncompressed, at most 80 KiB, with 1–1,000 positions,
1–64 rows per track, up to 256 tracks and 1–64 instruments. The loader
requires valid position references, a supported waveform, lengths in range
and a NUL-terminated title at the end of the instrument section. It ignores
unused instrument names. The player stops before an F00 row. Otherwise
the first pass and one repeat of the detected loop are followed by the
shared eight-second fade. The body is limited to 30 minutes. Effects that
would jump outside an instrument list stop that list. A Dxx row past the
end of a track falls back to row zero. The decoder has no external sample
or system dependencies.

Every open owns its file, row offsets, voices, oscillator cache, noise
and seek history. The per-channel cache holds one oscillator of up to 128
bytes. Noise takes 1,920 bytes when used, or 120,960 bytes if the module
also requests filtering. For the ARM9 layout the combined allocation
bounds are 260,432 bytes on DS and 293,200 bytes on DSi, excluding the
shared decoder's file I/O and allocator overhead. Reads and seeks never
allocate. A seek advances the same state without mixing. Snapshots are
optional and refer only to the instance's immutable file.

## Regression tests

After registering the extensions, run these commands from
`player/tests/formats` in a disposable source copy with the project's
host dependencies. The host driver uses the USB cache API.

```sh
make -j4 ONLY=hvl CC='gcc -DMUSIC_USB'
python3 run.py hvl
make -j4 ONLY=hvl OUT=build-ntr CC='gcc -DMUSIC_USB -DMUSIC_NTR'
DECODE=build-ntr/decode DECODE_SAN=build-ntr/decode-san FORMAT_WORK=build-ntr/media python3 run.py hvl
python3 test_hvl.py build/media
```

The last command writes `hvl-effects.ahx` and `hvl-effects.hvl`, each with
two selectable songs. The tests check PCM, timing, control flow, seeking,
limits, malformed input, simultaneous instances and allocation failures.
For the reference CRCs, initialize the pinned replayer with stereo 2,
select subsong 0 or 1, and call `hvl_play_irq` once per tick. Then call
`hvl_mixchunk` for the difference between consecutive values of
`floor(tick * rate / 150)`. Hash the interleaved little-endian signed
16-bit output before the fade, over 320 ticks for the main song and 240
for the second. The reference was compiled with signed plain char,
32-bit integer wrapping and `-fcommon`. The normal tests need no external
replayer or downloaded samples.
