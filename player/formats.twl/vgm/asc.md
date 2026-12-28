# Sound Tracker Pro and ASC Sound Master

[asc.c](asc.c) translates compiled ZX Spectrum data for one AY-3-8910 into
an in-memory VGM on open or probe. It is an independent integer implementation
for this RPSL player. It needs no Z80 routine, sound bank or ROM. No tracker
code runs in the audio callback.

## Integration

Register the final extensions `.stp` and `.asc` with `vgm_ops` and `F_ALL`.
Match case-insensitively in the VGM score reader, including its probe path.
Call `asc_load(d, info, &v->file, &v->size, MAX_FILE)` after `dio_load` and
before the GYM heuristic. A small initial speed can resemble a GYM command.
On success continue through normal VGM playback and keep `info->codec`
(`STP` or `ASC`) when setting the duration. On failure return false and
let the caller free the original file. Conversion only replaces and frees
the original after both passes succeed. The output has 16 trailing zero
bytes, counted in `cap` and excluded from `*size`.

## Data blocks

* STP uses a 10-byte header with four file-relative directory offsets.
  Each position selects a six-byte pattern descriptor and a signed
  transposition. Channel A ends the pattern with 00. The reader handles
  96 pitches, row spacing, attenuation, signed glissando, envelope
  selection, noise, tone offsets and masks. Samples have four-byte steps.
  Ornaments supply signed semitone offsets. Both have up to 32 steps.
  A loop outside the sequence plays it once. A missing ornament zero
  defaults to no shift. The two KSA compiler markers select a 25-byte title.
* ASC accepts the eight-byte early header and the nine-byte header with
  a loop index. Pattern, sample and image pointers are relative to their
  respective directories. Up to 100 positions, 32 patterns, 32 samples
  and 32 images are supported. Channel A ends the pattern with FF. Row
  spacing and outstanding channel waits persist across positions. Samples
  use three-byte steps and images use two, up to 150 steps each. The
  reader implements sustain, release, holds, volume changes, glissando,
  portamento, speed changes and shared noise and envelope controls. The
  optional 63-byte ASM label supplies a title and, with a BY separator,
  the author. Tags in both formats use the player's legacy text conversion.

Only standalone module blocks with usable offsets are supported. Executable
players, editor work files, address-relocated memory images, disk containers
and multiple chips are outside this reader. A referenced record cannot
overlap a different record in its bank. Identical offsets can share data.
A pattern has up to 64 rows and each channel cell up to 64 operations.
Invalid pointers in use, truncated operands, empty patterns, zero tempo,
ASC command FD and portamento durations outside 1–127 fail conversion.
There is no fallback to another decoder after a failed score conversion.

## Playback and resource limits

The generated [VGM 1.51](https://vgmrips.theclassicgamer.net/VGM_Specification)
uses a 1,750,000 Hz clock and 50 tracker ticks per second. One tick waits
882 samples at 44,100 Hz. Consecutive unchanged ticks share a wait of up
to 74 ticks. Writes use A0. Registers 0–12 are restored at the beginning
and at the loop. Register 13 is written only on a shape event, including
repeated triggers of the same shape.

One traversal of the position list determines the loop body. The VGM
engine supplies repeats, fade, seeking and synthesis. Songs that change
tracker state between successive loop traversals can sound different.
The existing AY noise phase approximation also applies after seeking.

Input is limited to 65,536 bytes and one traversal to 180,000 ticks.
The first pass checks the output limit and counts bytes. The second
fills one allocation of that size plus padding. Both poll for cancellation
every 32 ticks. The source is retained throughout conversion. Temporary
heap state measured 688 bytes on ARM946E-S. GCC 16.2 with `-marm -O2
-fshort-enums` reported static frames of 120 bytes for `asc_load` and
80 bytes for `convert`. These figures exclude the VGM rack, allocator,
library functions and audio buffers.

## References and playback choices

* [VfNG/NEW's STP description in Echo 3](https://zxpress.ru/eng/ezines/echo/03/sound-tracker-pro-music-module-format-documentation-by-ksa-software-with-detailed-data-structure)
  describes offsets, relocation, records and command ranges.
  [KSA's manual](https://zxtunes.com/en/software/sound-tracker-pro)
  explains masks, loops and editor controls. [VTIR's format notes](https://github.com/corbym/vtir/blob/master/docs/file-formats.md#5--sound-tracker-pro-stp)
  identify the second KSA title marker.
* [Sergey Bulba's AY Emulator guide](https://documentation.help/AY-3-8910.12-ZX-Spectrum/ay_e8obn.htm)
  documents the early, later and tagged ASC layouts. [Andrew Sendetskiy's ASM manual](https://zxtunes.com/en/software/asc-sound-master-0-12)
  describes sample and image controls, holds, release and pitch effects.
* Synthetic inputs were played separately with [audiocore](https://github.com/extoor/audiocore/tree/eb1a0b68e4fb607211a84192022960883d8ed80b/audiocore/src)
  ([MIT, audiocore contributors](https://github.com/extoor/audiocore/blob/eb1a0b68e4fb607211a84192022960883d8ed80b/LICENSE))
  and the [ZXTune](https://zxtune.bitbucket.io/info/features/) r5112
  command-line binary. A sweep of each format's note numbers established
  octave divisors and rounding. Where results differed, ASC uses the
  eight-bit envelope period, signed glissando increments and per-cell
  effect timing measured with audiocore. STP clamps transposed notes to
  the table and treats an FF ornament loop as one-shot as observed in
  ZXTune. No third-party source, register dumps or music are bundled.

## Reproduction

In a private Linux copy of the source tree with the host test dependencies
installed, build and run the [generated tests](../../tests/formats/test_asc.py).

```sh
python3 player/tests/formats/test_asc.py /tmp/asc-fixtures
cd player/tests/formats
make -j4 ONLY=vgm
python3 run.py asc
make -j4 ONLY=vgm OUT=build-ntr CC='gcc -DMUSIC_NTR' CXX='g++ -DMUSIC_NTR'
DECODE="$PWD/build-ntr/decode" DECODE_SAN="$PWD/build-ntr/decode-san" \
  FORMAT_WORK="$PWD/build-ntr/media" python3 run.py asc
```

The suite compares complete PCM against independent VGM events, probes
metadata, seeks across loops and checks gzip input, malformed data, output
budgets, cancellation, allocation failures and buffer ownership. It uses
ASan and UBSan on the host. With the project's ARM compiler and qemu-arm,
it also compares ARM PCM to host samples. These checks use synthetic data.
Console timing, SD I/O and playback on physical hardware remain untested.
