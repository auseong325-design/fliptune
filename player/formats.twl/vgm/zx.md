# ZX Spectrum AY tracker modules

`zx.c` is an independent integer implementation for the project's RPSL
player. It translates compiled tracker data once on open or probe. No Z80
program runs, and the audio callback needs no tracker code or allocations.
The existing VGM rack synthesizes the AY chips, mixes, loops, fades and seeks.
No external driver, ROM, music file or sound bank is required.

## Integration and ownership

* Use `vgm_ops` and `F_ALL` for `.pt3`, `.pt2`, `.pt1` and `.stc`. Match the
  final extension case-insensitively. Invoke the loader after `dio_load` and
  before identifying GYM or VGM from the first bytes. Exclude these extensions
  from the fast VGM probe, since a PT3 title can start with `Vgm `.
* Call `zx_load(d, info, &v->file, &v->size, MAX_FILE)`. On failure, return
  false and let the caller free the unchanged input. Success frees the input
  and installs a heap-allocated VGM with 16 trailing zeroes. The padding is
  included in `cap` and excluded from `*size`. Continue through the normal VGM
  reader. Preserve the input codec set in `info->codec` when computing lengths.
* PT3 supplies title and author fields. PT1 and PT2 supply a title. STC
  supplies a short identification field that may contain a compiler label.
  Tags use the player's legacy text decoder. Some DOS or Cyrillic strings
  can display incorrectly.

## Playback

The [VGM specification](https://vgmrips.theclassicgamer.net/VGM_Specification)
defines the AY clock, dual-chip flag and commands used here. The stream
has a 128-byte header, a 1,750,000 Hz AY clock and one 0x63 wait per
50 Hz interrupt (882 samples at 44,100 Hz). Only changed registers are
emitted via 0xA0, except for snapshots of registers 0–12 on first play
and at the loop. Every envelope trigger writes register 13, even for an
unchanged shape. The second AY uses bit 7 of the register address.
The VGM contains one traversal of the position list and a loop marker at
the source's restart order. STC loops to the beginning. A loop which relies
on a different tracker state on later passes can sound different. Noise
after a seek has the existing rack's approximation of the generator phase.

| Input | Supported behavior and limits |
| --- | --- |
| PT3 | Four pitch tables with early revisions, two volume laws, persistent line spacing, samples, signed ornaments, tone and noise accumulation, envelope mixing, volume slides and delayed effects 1–5, 8 and 9. Multiple effects take their operands in reverse order. Portamento computes the distance to the target note. A missing version signature uses 3.6 behavior. |
| PT3 TurboSound | Native 48-pattern files with byte 98 equal to 0x30 map pattern N to 47−N on the second AY. A 02TS footer may join two PT3! modules. Each has its own row clock. Loop entry and end must agree to the tick. Nested, mixed, unsynchronized and three-chip combinations are unsupported. The first module supplies the tags. |
| PT2 | Numbered samples and ornaments with length and loop fields, signed tuning adjustments, level, envelope, noise, speed, glissando, slide cancellation and signed portamento. |
| PT1 | Sixteen samples, raw ornament offsets indexed by the sample cursor, speed, rests, holds, envelope, level and deferred instrument changes on note events. |
| STC | Numbered 99-byte sample records, 33-byte ornaments, explicit pattern numbers, signed position transposition, envelope and fixed sample counter with one-based repeat position. The first position byte stores the count minus one. |

A file must contain compiled, relative-offset pattern data. Embedded players,
disk images, editor projects, arbitrary packers and variant clock rates are
outside this reader. The common input layer can decompress gzip. Channel A
ends each pattern. A missing ornament zero defaults to no detuning. A
referenced missing sample, invalid offset, empty pattern, unknown effect,
zero speed or incomplete operand fails conversion. The reader checks data
as it is used, so unused slots can be empty.

## DS resource bounds

Each module occupies at most 65,536 input bytes, or 65,535 per member of
a 02TS pair. Up to 256 positions, 85 Pro Tracker pattern indices, 32 STC
pattern IDs, 64 operators per channel row and 16 delayed PT3 effects per row
are accepted. Conversion stops after 180,000 ticks (one hour before repeats)
or sooner if the log would exceed the caller's budget. Cancellation is
polled every 32 ticks on both passes. The size pass allows a single exact
allocation for the log while retaining the original file until success.
There is no expanded pattern grid or list of events.

A standalone ARM946E-S GCC build with `-marm -O2 -fshort-enums` measured
1,148 bytes of temporary heap state per chip, released before playback.
The two largest individual stack frames were 104 bytes for `zx_load` and
80 bytes for `convert` in that build. These figures exclude the VGM engine,
allocator, library calls and audio buffers. They are not device benchmarks.

## Format and validation sources

* [Alone Coder's PT3.7x description, translated by Volutar](https://raw.githubusercontent.com/Volutar/pt3player/main/PTDOC3.7-en.txt)
  covers the PT3 header, note-table revisions, sample flags, effects and
  mirrored layout. The [six-channel layout notes](https://msx.org/fr/node/5940?page=9)
  describe the paired footer. The [Vortex Tracker notes](https://zxpress.ru/ru/zxnet/music.zx/help-po-tracker-am)
  discuss timing and slides.
* The format section of VfNG/NEW's `PT2.TXT` in
  [PT2Docs.rar](https://ay.strangled.net/PT2Docs.rar) describes compiled
  Pro Tracker 2.101 modules. The archive is indexed by the
  [File Formats Wiki](https://fileformats.archiveteam.org/wiki/Pro_Tracker_v2.xx_module).
  [VTIR's PT1 format notes](https://github.com/corbym/vtir/blob/master/docs/file-formats.md#3--pro-tracker-1-pt1)
  and the [AY emulator format guide](https://documentation.help/AY-3-8910.12-ZX-Spectrum/documentation.pdf#page=36)
  cover legacy headers. [AVR-AY's STC description](https://www.avray.ru/%D1%84%D0%BE%D1%80%D0%BC%D0%B0%D1%82-%D1%84%D0%B0%D0%B9%D0%BB%D0%B0-stc-sound-tracker/)
  describes sample, ornament and channel records. Position decoding follows
  measured playback with the pattern number before the signed transposition.
* Development checks compared generated inputs against
  [audiocore](https://github.com/extoor/audiocore/tree/eb1a0b68e4fb607211a84192022960883d8ed80b/audiocore/src)
  ([MIT, audiocore contributors](https://github.com/extoor/audiocore/blob/eb1a0b68e4fb607211a84192022960883d8ed80b/LICENSE))
  and [Volutar's pt3player](https://github.com/Volutar/pt3player)
  ([MIT, Volutar](https://github.com/Volutar/pt3player/blob/main/LICENSE)).
  Octave seeds and rounding corrections reproduce the observed pitch
  divisors. Early volume scaling and signed envelope accumulation follow
  the audiocore measurements where the two players differed. No source or
  full lookup tables from either player are bundled.

## Reproduction

From the source root in a private Linux copy, generate the synthetic files
or run the actual engine tests with the repository's host prerequisites.

```sh
python3 player/tests/formats/test_zx.py /tmp/zx-inputs
cd player/tests/formats
make ONLY=vgm OUT=build-zx -j4
export DECODE="$PWD/build-zx/decode" DECODE_SAN="$PWD/build-zx/decode-san"
export FORMAT_WORK="$PWD/build-zx/cases"
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 python3 run.py zx
```

The suite constructs tones, effects, long signed envelope ramps, noise,
six-channel layouts and intentionally damaged files. It checks metadata,
probe/open agreement, PCM against independently written AY logs, seek errors,
gzip, deterministic mutations and ARM output through the shared QEMU helper
when available. A separate sanitized loader check exercises both allocation
failures, cancellation in each pass, exact and undersized caps and padding.

For the DS output rate use a separate build and work directory. The shared
ARM test helper normally targets DSi. In a private Linux copy with Wonderful
installed at `/opt/wonderful`, the following commands also pass
`-DMUSIC_NTR` to the helper's ARM compiler without changing the installation.
Run them in `player/tests/formats`.

```sh
make ONLY=vgm OUT=build-ntr CC='gcc -DMUSIC_NTR' -j4
export DECODE="$PWD/build-ntr/decode" DECODE_SAN="$PWD/build-ntr/decode-san"
export FORMAT_WORK="$PWD/build-ntr/cases"
export WONDERFUL_TOOLCHAIN="$(mktemp -d)"
tree=toolchain/gcc-arm-none-eabi
mkdir -p "$WONDERFUL_TOOLCHAIN/$tree/bin"
ln -s "/opt/wonderful/$tree/arm-none-eabi" "$WONDERFUL_TOOLCHAIN/$tree/arm-none-eabi"
gcc="$WONDERFUL_TOOLCHAIN/$tree/bin/arm-none-eabi-gcc"
printf '%s\n' '#!/bin/sh' 'exec /opt/wonderful/toolchain/gcc-arm-none-eabi/bin/arm-none-eabi-gcc -DMUSIC_NTR "$@"' > "$gcc"
chmod +x "$gcc"
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 python3 run.py zx
```

QEMU verifies CPU results only. Real-time headroom, full-system memory use
and SD behavior need separate console testing.
