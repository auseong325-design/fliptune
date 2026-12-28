# X68000 MDX and PDX

The player reads an unpacked MXDRV score at open time and produces an in-memory
VGM 1.71 stream. The VGM rack handles YM2151 synthesis, OKIM6258 ADPCM, the
sample clock, looping, fading and seek snapshots. The converter has no playback
callback, persistent memory, generated audio assets or firmware dependency.

## Integration

Both players register `.mdx` with `vgm_ops`. In `vgm.c`, `score_reader`
selects `mdx_load` by a case-insensitive extension. After `dio_load` succeeds,
`vgm_open` calls the reader with `d, info, &v->file, &v->size, MAX_FILE`
before the GYM heuristic. A title can start with `Vgm ` or `GYMX`, so the
fast VGM header probe also excludes MDX. The length calculation preserves
the reader's `MDX` codec label.

The input buffer belongs to the caller until conversion succeeds. On success
the loader frees it and returns the replacement through the same pointers.
The 16 zero bytes past the VGM end count against `cap` and are excluded from
`*size`. On failure the original pointers and bytes remain valid for cleanup.
The first title field is passed through the common Shift-JIS/UTF-8 tag helper.

## Coverage

- Big-endian relative offsets, 9 or 16 parts, shared part offsets and 27-byte
  instruments before or after the music. A–H use the 4 MHz OPM. P–W can play
  samples from the named bank. A score with no patch selection uses patch 0
  or the first available patch. A missing explicitly selected FM patch fails.
- Notes, rests, instrument and channel changes, pan, carrier attenuation,
  gate length, ties, key-on delay, detune, portamento, tempo, direct register
  writes, noise, synchronization, nested repeats, final-pass escapes and
  backward song loops. Timer B starts at 200. Fractional time carries over
  between events and tempo changes. Each MDX clock advances the VGM time by
  `(256 - timerB) * 7056 / 625` samples at 44.1 kHz.
- Hardware LFO setup uses OPM registers. Software pitch and volume modulation,
  relative detune, transpose and the extended fade are approximations. Noise,
  random LFO, phase resets, unusual sync patterns and notes tied across a loop
  boundary can differ from a particular driver revision. The extended fade
  changes FM levels only. Direct PCM8 system calls and the reserved E7 flag
  have no effect. Unsupported commands, including cross-part injection, fail.
- Where the command references differ, this reader follows the MDX command
  reference for volume steps (F9 louder, FA quieter) and LFO switching
  (80 off, 81 on). A square LFO stores a signed peak in 1/256 units and a
  half-period in clocks. Repeat back links can target the counter byte or
  the command just after it.
- A VGM has one loop. It starts after all introductions and finite parts.
  For unequal part lengths the converter takes the least common multiple up
  to the larger of 16,384 MDX clocks and twice the longest part period.
  Beyond that it uses the longest period. This bounds expansion but shorter
  parts can restart out of phase. The rack applies its usual two plays and
  eight-second fade. A natural end has no long fade.

## Sample banks

Only a plain file name in the score's directory is used. A missing extension
gets `.pdx` or `.PDX`. The original suffix spelling is tried when present.
Use matching stem case on case-sensitive filesystems. Path components, drive
prefixes, control characters, wildcards and hidden names are refused.
When a DSpico cartridge lends its slot to USB, the player first copies both
files in 128 KiB parts within the existing per-song memory budget. If they
do not fit, the cartridge retains the slot and normal playback continues.
The decoder reads the copied bank from RAM until release.
An absent bank, an invalid row
or an unsupported sample mode leaves that PCM note silent. A playable FM
part can continue. A score with no playable key-on is rejected.

The reader accepts up to 16 contiguous banks of 96 big-endian offset/length
pairs. Each pair uses absolute byte positions. Only the referenced ADPCM
ranges are copied to VGM data blocks of type 04. Exact aliases share the
same block. Commands 90–95 feed the OKIM6258 low nibble first at the five
standard F0–F4 rates, with the byte frequency rounded to integral Hz.
The two available chip instances support **two simultaneous PCM hits**.
A third hit replaces the one nearest its estimated end. This limits PCM8
polyphony. PCM8 software volume, 8/16-bit linear PCM, other Mercury formats
and packed MDX/PDX variants are outside this implementation.

## Bounds and verification

The size pass follows the channel clocks, counting VGM bytes and marking
samples. The second pass writes directly into one allocation. A temporary
8 KiB buffer aligned to 32 bytes and at most 1,536 sample descriptors suffice for
the bank. Neither the whole bank nor an event list is duplicated. Conversion
checks for cancellation while reading, sequencing and copying samples.
The input and the output coexist until conversion succeeds. Available heap
space can therefore limit a track even when it fits the file cap.
The DS cap is 1,200 KiB and the DSi cap is 3,700 KiB, as supplied by the rack.
There are limits of eight nested repeats, 4,096 commands and 4,096 output
bytes at one instant, 1,048,576 commands per pass, 524,288 event times and
one hour of VGM before the rack repeats it. An unresolved wait, a loop
without elapsed time or a jump outside its part is rejected.

Run the host regressions from a **private source copy** with the normal
format-test dependencies. The second invocation exercises the DS mixer rate
and its shorter FM path.

```sh
cd player/tests/formats
make -j4 ONLY="vgm gme"
OPENBLAS_NUM_THREADS=1 python3 run.py mdx
make -j4 ONLY="vgm gme" OUT=build-ntr CC="gcc -DMUSIC_NTR" CXX="g++ -DMUSIC_NTR"
DECODE="$PWD/build-ntr/decode" DECODE_SAN="$PWD/build-ntr/decode-san" \
  FORMAT_WORK="$PWD/build-ntr/media" OPENBLAS_NUM_THREADS=1 python3 run.py mdx
```

For a separate set of listening tests, run
`python3 test_mdx.py /tmp/mdx-tones --seconds 8` in that test directory.
Keep all four files together. `FM8.MDX` plays eight FM channels at 440 Hz
on the left and 880 Hz on the right. `FMPCM.MDX` plays FM at 440 Hz and
ADPCM at 512 Hz. `PCM2.MDX` plays two ADPCM channels at 512 and 896 Hz.
Both sample tests read `MDXTEST.PDX`. The duration is rounded to the nearest
MDX clock. No external audio is needed.

The test runner generates its fixtures under `$FORMAT_WORK/mdx` (the default
is `build/media/mdx`) and a companion bank next to its mutated copies.
The `score`, `note`, `repeat`, `loop`, `bank` and
`sample` helpers construct byte strings without an external compiler or a
music collection. The checks compare PCM with independent OPM register
writes, measure pitch, pan, gate and ADPCM rate, compare probes and opens,
seek against linear playback, and exercise malformed and mutated inputs
under ASan and UBSan. These synthetic comparisons do not establish fidelity
to a specific physical X68000, DS or DSi.

## Format references

This is an original implementation under the project's RPSL. No code from
another MDX player or from a driver disassembly is included.

- YURAYSAN's [MXDRV binary format notes](https://w.atwiki.jp/mxdrv/pages/23.html)
  describe the command stream, patch layout, extended commands and PDX rows.
  The [MXC MML notes](https://w.atwiki.jp/mxdrv/pages/19.html) give the default
  tempo, gate length, note range, pan and sample rates.
- The [X68000 OPM register map](https://w.atwiki.jp/mxdrv/pages/24.html)
  gives the timer formula. [OPM master-clock tuning](https://madscient.hatenablog.jp/entry/2016/11/07/125438)
  explains the 4 MHz key fraction correction.
- The [MDX command reference](https://vgmrips.theclassicgamer.net/MDX_File_Format)
  and [PDX layout notes](https://hed0rah.github.io/audio_files_anatomy/pdx-anatomy.html)
  cover control operands and bank aliases. For the title terminator this
  reader follows the Japanese format notes and uses `0D 0A 1A`.
- The [VGM specification](https://vgmrips.theclassicgamer.net/VGM_Specification)
  defines the header, data blocks, register writes and DAC stream commands.
