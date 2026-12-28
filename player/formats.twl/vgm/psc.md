# Compiled PSC, SQT and FTC modules

`psc.c` translates a three-channel ZX Spectrum module to a single AY-3-8910
[VGM 1.51](https://vgmrips.theclassicgamer.net/VGM_Specification). Conversion
runs on open and probe. Playback, mixing, fades, loop counts and seeking use
the existing VGM engine. No tracker interpreter or allocation is added to
the audio callback. Playback needs no external driver, sound bank or ROM.

## Integration

Register `.psc`, `.sqt` and `.ftc` with `vgm_ops` in both format lists. Match
extensions case-insensitively in `score_reader` and bypass the short VGM
probe for these files. After `dio_load`, before log or chip detection, call
`psc_load(d, info, &v->file, &v->size, MAX_FILE)`. Preserve `info->codec`
when filling in the VGM timing fields.

Success frees the module and installs the heap-allocated log. Its final 16
zero bytes count towards `cap` and are excluded from `*size`. Failure leaves
the original pointer, bytes and length with the caller, which must free the
input. The loader reports the reason through `d->error`. PSC has title and
author fields, FTC has a title and SQT has no text header. The legacy text
decoder may display some local character sets incorrectly.

## File layout and playback

* **Pro Sound Creator** accepts `PSC V1.00` through `PSC V1.07`. KVA's
  [C-Net Week #08 article](https://www.zxpress.ru/en/ezines/c-net-week/08/technical-documentation-on-the-module-structure-of-pro-sound-creator-music-editor-detailed)
  describes the header and position records. Instrument pointers are relative
  to the file in versions 1.00–1.03 and to the corresponding directory from
  1.04. Instruments must precede the channel streams and position list.
  Eight-byte positions end with a short record pointing to the loop entry.
  The first two ticks are silent. Samples and ornaments take effect on a
  note. The [compiled playback notes](https://github.com/spectreob/quick-commander-plugins/blob/6eec5922a46ee519de01763c62db626d5e95f46d/playpsc/player.asm)
  clarify the six-byte sample step, active-low loop and stop bits in byte
  four (zero-based), and channel B's three-byte shape and period operand
  for command `7A`. The reader handles loop release, pitch and level slides,
  glides, noise, envelope and speed changes. It advances all voices together,
  including at speeds 1 and 2, where some original players miss channel C.
  Decompiler address commands `67` and `68` are rejected.
* **SQ-Tracker** uses the three patterns and 32-step instruments in the
  [Proxima manual](https://cs.speccy.cz/programs/SQ-Tracker.pdf#page=3).
  The [compiled layout and command notes](https://github.com/spectreob/quick-commander-plugins/blob/6eec5922a46ee519de01763c62db626d5e95f46d/playsqt/player.asm)
  describe the one-based directories and saved addresses. Subtracting
  ten from the sample directory address gives the load base. Seven-byte
  positions select patterns, attenuation, transposition and speed in C, B,
  A order. Channel C sets the row count. The reader supports note replays,
  relative notes, local and global commands, envelopes, slides and separate
  instrument loops. A loop index of 32 stops a sample or links an ornament
  to the sample's restart. Unsynchronized linked loops are rejected. Pitches
  past the table use its last entry. Positions are read as a unit, including
  patterns shorter than three rows.
* **Fast Tracker** accepts the Spectrum `Module: ` and `Fast Tracker v1.xx`
  header. The [FTC format and timing notes](https://github.com/spectreob/quick-commander-plugins/blob/6eec5922a46ee519de01763c62db626d5e95f46d/playftc/player.asm)
  describe the 32 sample and 33 ornament pointers, two-byte positions,
  three channel offsets per pattern and `FFFF` table terminator. File offsets
  and already relocated pointers are supported when the first referenced
  stream follows the table. Channel A's `FF` ends the pattern. The reader
  supports signed transposition, accumulated sample and ornament changes,
  pitch and volume slides, glides, noise, envelope and `EF FE` retrigger.
  It uses the early pitch corrections before 1.07 and the alternate pitch
  table when byte 50 is 2 from 1.07 onwards. The tone is briefly set to
  zero on retrigger. Its phase depends on the AY implementation.

One tick is 882 VGM samples at 44,100 Hz. The AY clock is 1,750,000 Hz.
The writer sends changes with `A0` and writes registers 0–12 in full at
the start and loop entry. It preserves repeated shape writes to register
13 and groups idle ticks with `63` or `61` waits. The log holds one pass
through the positions. A later loop that depends on new tracker state can
sound different. The VGM seek path approximates noise phase, so noise after
a seek can differ from continuous playback.

The supported inputs are compiled single-chip modules. Editor projects,
embedded code, disk images, custom packers, TurboSound pairs and custom
clocks are outside this reader. An explicit `02TS` trailer is rejected.
Missing directory entries may remain unused. Invalid referenced records,
truncated commands, overlapping instruments, invalid loop addresses and
zero speeds fail conversion.

## DS and DSi resource bounds

The input limit is 65,536 bytes. Conversion allows at most 64 operations
per channel row and 180,000 ticks (one hour before repeats). The caller's
log size limit may stop conversion sooner. Every 64 ticks each pass checks
for cancellation. The first pass measures the encoded stream and the
second writes into one exact allocation. The original file remains live
until both passes succeed. There is no expanded score or event queue.

With ARM946E-S GCC, `-marm -O2 -fshort-enums`, the temporary heap state
measured 788 bytes in both configurations. The largest individual stack
frames measured 136 bytes for `convert` and 128 bytes for `psc_load`.
These are object-file measurements. They exclude allocator overhead,
library calls, chip state, the input and the output log.

## Provenance and checks

This is an independent integer implementation for the RPSL player. The
linked Quick Commander format notes and reference players are by Andrey
Bogdanovich (Spectre), [MIT license](https://github.com/spectreob/quick-commander-plugins/blob/6eec5922a46ee519de01763c62db626d5e95f46d/LICENSE),
revision `6eec5922a46ee519de01763c62db626d5e95f46d`. The reference
[ASC tuning](https://github.com/spectreob/quick-commander-plugins/blob/6eec5922a46ee519de01763c62db626d5e95f46d/common/ascnotes.asm),
[Sound Tracker tuning](https://github.com/spectreob/quick-commander-plugins/blob/6eec5922a46ee519de01763c62db626d5e95f46d/common/stnotes.asm)
and [volume law](https://github.com/spectreob/quick-commander-plugins/blob/6eec5922a46ee519de01763c62db626d5e95f46d/common/volumes.asm)
helped check the numeric conventions. The converter uses octave seeds,
rounding masks and integer arithmetic. No external source, player binary,
recording or tracker module is bundled.

In a private Linux source copy with the host build prerequisites, generate
the synthetic inputs, build the optimized and ASan/UBSan decoders and run
both target configurations.

```sh
python3 player/tests/formats/test_psc.py /tmp/psc-inputs
cd player/tests/formats
make -j4 ONLY=vgm OUT=build-twl
DECODE="$PWD/build-twl/decode" DECODE_SAN="$PWD/build-twl/decode-san" \
  FORMAT_WORK="$PWD/build-twl/media" python3 run.py psc
make -j4 ONLY=vgm OUT=build-ntr CC='gcc -DMUSIC_NTR' CXX='g++ -DMUSIC_NTR'
DECODE="$PWD/build-ntr/decode" DECODE_SAN="$PWD/build-ntr/decode-san" \
  FORMAT_WORK="$PWD/build-ntr/media" python3 run.py psc
```

`test_psc.py` generates test tones and short command sequences. The three
basic PCM comparisons use separately constructed AY logs. Other cases
exercise probe, tags, gzip input, seek, cancellation in either pass, failure
of each allocation, exact capacity, zero padding, invalid data and mutations. With the
Wonderful compiler and QEMU available, the suite compares the raw ARM
output against the upper 16 bits of each host sample.

The register hashes in the test came from running the generated inputs
through the pinned reference players in a separate Z80 emulator. To
reproduce the comparison, load a module at `C000`, prepare the note tables
(`TablesMake` for FTC, `NotesMake` otherwise), supply the FTC position count
and call `Init` or SQT's `InitModule` with HL pointing to the module. Run
`Play` or `PlayModule` until bit 7 of `Setup` is set. Exclude initialization
and the tick that enters the second pass. For each tick record registers
0–12 from `imageOut` and the last shape sent to `OutputChip` (255 if none).
Mask registers 1, 3 and 5 to four bits, 6 to five bits and 7 to six bits.
Hash the concatenated 14-byte images with SHA-256. Only the input generator
and expected hashes are needed to run the regression suite.
