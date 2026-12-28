# Tracker modules

`xmp.c` plays mod, xm, s3m, it, mtm, 669, med, mmd, stm, amf, gdm, ult, uni, asy, imf, okt, stx, far, ptm,
dbm, nst, wow, psm, mdl, umx, rtm, liq, sfx, dsm, mt2, ims, digi, dtm, plm, c67, dmf, ams, gt2, j2b and symmod.

| Files | From | License |
| --- | --- | --- |
| `xmp.c`, `module_limits.h`, `kernels.*`, `interp_tables.h`, `pitch_tables.h` | written for this player | project |
| `libxmp/` | libxmp 4.7.4+, commit 5c63c2f7809dc6f17342df738a3dde5ca65221c9, https://github.com/libxmp/libxmp | MIT, `libxmp/LICENSE` |
| `libxmp/loaders/itsex.c` | the same, IT sample unpacker by Olivier Lapicque | public domain |
| `libxmp/mixer.c`, `mixer.h`, `tracks.c`, `period.c`, `format.c`, `hio.*`, `load.c` | written or rewritten here behind libxmp's interfaces | MIT |
| `libxmp/loaders/dsm_load.c`, `mt2_load.c` | after OpenMPT's `Load_dsm.cpp`, `Load_mt2.cpp` and MilkyTracker's `LoaderDSM.cpp` | BSD-3-Clause, `libxmp/LICENSE.openmpt`, `LICENSE.milky` |
| `libxmp/loaders/uni_load.c` | written here from the file layout, no code of libmikmod | MIT |

This directory contains no LGPL or GPL code. The port omits libxmp’s `depackers/`, `loaders/prowizard/`, its
mixers, `smix.c`, MD5, file and path functions and the unused loaders. Galaxy uses the separate reader below.

## How it works

- The loaders read through the file buffer. Gzip and J2B files use a temporary memory image
  that is freed once the module is loaded. The scan counts the length in the output frames that the player will make,
  so the length is exact.
- Mixing is in blocks of 256 frames with 32.32 positions. Voices get an 8-tap Kaiser sinc (three cutoffs), a
  4-point spline or linear interpolation, the best for the loudest voices, within a budget of cycles
  (`BUDGET` in `mixer.c`). Loops are unrolled into a window, so the taps see what the loop will play.
- Volumes ramp over 128 frames, new notes over 16, and the last output of a cut voice fades out.
- The output is one block late: a limiter lowers the gain before a loud block instead of clipping.
- Modules with all channels far left or right (MOD and others of the Amiga) play at 60% of that width (`WIDTH`
  in `xmp.c`).
- Seeking starts from saved states of the player and skips frames without mixing them. The result is the same
  as playing there, except for modules that change their samples (EFx), and by the last bits where the limiter
  is at work.
- The console has no clock or file that a module could depend on: two runs are the same.

## Changes in libxmp's files

- `hio.*`: reads through `dio_*` or from memory. `hio_scratch` replaces arrays that are too big for the stack.
- `load.c`, `load_helpers.c`: only what loading from memory needs. The list of single songs by MD5 is gone.
- `scan.c`: time in 1/65536 output frames, reports songs that end, asks `decoder_continue()`.
- `period.c`, `filter.c`, `player.c`: tables and fixed point instead of `pow` and `log`; pitch is passed to the
  mixer in 1/12800 semitones; divisions and doubles removed where a tick does not need them.
- `player.c`: finer vibrato in FT2, ST3 and IT modules, IT moves the vibrato first, tremolo in ST3 and IT is half
  as deep, ST3 retrigger starts ended samples again. A failed start frees everything.
- `effects.c`, `read_event.c`: E9x on rows without a note and E90 like ProTracker, counter of S3M Qxy.
- `virtual.c`: voices fade when they are cut, samples without data are not played.
- `rng.c`: constant seed.
- `common.h`, `player.h`, `virtual.h`, `period.h`: types and members for the above, unused ones removed.
- `extras.c`: no HMN and Startrekker synthesis. `med_extras.c`: reads packed tracks.
- `loaders/sample.c`: guards at both ends, stereo as two planes, 16 bit to 8 bit on request, a limit for the sum of all
  samples.
- `loaders/common.c`: no file search, 8-bit characters stay in names, count of samples right after a failed
  allocation.
- it, xm, s3m, imf, ptm, dbm, gdm, mmd1, mmd3, med4, liq, masi16, rtm: patterns are packed while loading.
- mod, med4: seek to the right place in a module inside another file (MOD in UMX was silent).
- mdl: limit of packed samples is what is left of the file. liq: failed allocation of tracks. mmd_common: no double
  free after a failed allocation. it: a part of the instrument header that nothing used is skipped.
- 669: comment is not kept. All: the name of the tracker is not kept (`libxmp_set_type`).
- mod, stm, med: samples or instruments in other files are not looked for, a MOD or STM song without its samples
  does not open. xm: no Vorbis samples.

## Limits

- The total sample limit is 3300 KiB on DSi and 1400 KiB on DS. On allocation failure the loader retries
  with 8-bit samples. Free memory for the decoder, tracks and temporary buffers can lower these limits.
- The gzip output, J2B input and expanded RIFF, and Symphonie metadata each have a limit of 2000 KiB
  on DSi or 700 KiB on DS.
- Of a module with several songs the first is played, or a long one behind a short jingle.
- Not supported: Startrekker AM synthesis, DBM echo, MT2 plug-ins and automation, OXM, packed MODs.

## Additional module readers

The six files below come from the MIT-licensed loader subset of 3DS Fliptune,
`codec/render/xmp/libxmp/loaders/`. The per-file notices and the entry for libxmp in
the donor project's `NOTICES.md` identify this subset separately. Keep the two MIT
notices in `libxmp/LICENSE` and `libxmp/LICENSE.fliptune` in redistributions.

- `ims_load.c`, `digi_load.c` and `dt_load.c` retain Claudio Matsuoka and Hipolito Carraro Jr's
  original MIT notices. The Fliptune changes cover IMS pitch, DIGI channel bounds and track
  order, and DTM sample indexing and cleanup.
- `dosmod_load.c`, `j2b_load.c` and `symmod_load.c` are MIT work by the 3DS Fliptune contributors,
  copyright 2026. Their format references were the PLM, C67, DMF, AMS, GT2, J2B and SymMOD
  readers in [OpenMPT](https://github.com/OpenMPT/openmpt/tree/e5a6854fd40728a517430372b415bbd10c38e743/soundlib).
  The player links none of OpenMPT. The existing BSD notice is in `libxmp/LICENSE.openmpt`.
- The DS port checks chunk and sample boundaries, packs complete tracks while loading and
  uses the existing mix and seek code. DMF, AMS and Symphonie unpack into the final guarded
  sample buffer after the ordinary sample budget check. No packed-sample decoder runs in the mixer.
  J2B checks its MUSE payload CRC and calls the player's Rust `music_inflate` for zlib data.

All ten extensions use `xmp_ops` and `F_ALL`. Each file needs its own sample data.
The supported effects are a subset of each tracker's commands.

| Extension | Reader and limits |
| --- | --- |
| ims | Images Music System, four channels. The sample offset must agree with all 128 pattern slots. |
| digi | DIGI Booster, one to eight channels, packed or unpacked. No robot, reverse playback, filter, channel switch, second offset or retrace. |
| dtm | Digital Tracker with ProTracker or 2.04 cells, up to 96 rows. No Digital Home Studio 2.06 cells, external samples or paired-channel stereo effects. Fractional tempo and legacy panning are approximate. |
| plm | Disorder Tracker 2, up to 32 channels and 4,096 overlapping clips in 16,384 rows. |
| c67 | Composer 670, four PCM channels. Songs with FM events in played patterns are rejected. |
| dmf | X-Tracker versions 5–10 with embedded PCM or Huffman delta samples. No external banks. Tempo changes use the closest available tick settings. |
| ams | Extreme's Tracker 1.x, raw or compressed samples. No Velvet Studio AMS 2.x instruments. |
| gt2 | Graoumf Tracker in sample mode with SAMP or SAM2. No instrument mode or compressed samples. |
| j2b | Galaxy MUSE with AMFF or AM RIFF contents. The same raw RIFF data can use this extension. Instrument envelopes are omitted. A compressed file's title is read at open. |
| symmod | Symphonie v1 with embedded mono sample instruments, PACK blocks and 8-/16-bit deltas. No external banks, virtual instruments, embedded RIFF/FORM samples or DSP. |

## OpenMPT sample mode

`mptm.c` is an independent reader for the IT-compatible part of modern
MPTM modules. The [OpenMPT extension notes](https://wiki.openmpt.org/Development:_OpenMPT_Format_Extensions)
and OpenMPT's [IT writer](https://github.com/OpenMPT/openmpt/blob/master/soundlib/Load_it.cpp),
[sequence writer](https://github.com/OpenMPT/openmpt/blob/master/soundlib/ModSequence.cpp)
and [serialization format](https://github.com/OpenMPT/openmpt/blob/master/common/serialization_utils.cpp)
describe the file layout. No OpenMPT player or plug-ins are linked.

Both players accept sample mode with the IMPM signature, writer versions
0x088e–0x0891 and compatibility marker 0x0888. The reader checks the final
228 directory, one sequence and matching order list, tempo and speed.
Extra pattern or tuning records, external or FM samples, plug-in routing,
tempo swing, non-classic tempo mode, nonzero restart and more than 64
channels are outside this subset. A map can occupy at most 4 KiB and song
properties must fit in the preceding 8 KiB. The existing IT player reads
the bounded prefix. Files produced by other writers may not have this
layout. A compatible IT export with all samples embedded is preferable
for those files.

## Host checks

Run from `player/tests/formats` in a private source copy with the normal host requirements,
NumPy and FFmpeg with libopenmpt. The explicit output directories keep the two C configurations separate.

```sh
make ONLY=xmp OUT=build-dsi -j4
DECODE=$PWD/build-dsi/decode DECODE_SAN=$PWD/build-dsi/decode-san FORMAT_WORK=$PWD/build-dsi/media python3 run.py more_xmp xmp
(cd ../../rust/queue && cargo +nightly-2026-12-04 build --release --locked --features ntr --target-dir target-ntr)
make ONLY=xmp OUT=build-ds CC='gcc -DMUSIC_NTR' QUEUE=../../rust/queue/target-ntr/release/libmusic_queue.a -j4
DECODE=$PWD/build-ds/decode DECODE_SAN=$PWD/build-ds/decode-san FORMAT_WORK=$PWD/build-ds/media python3 run.py more_xmp
python3 test_more_xmp.py build-dsi/fixtures
```

The last command regenerates only the synthetic periodic test signals. Set `IN_PARTS=1` to
repeat the checks with cached input. The checks cover probe,
open, duration, pitch against libopenmpt, PCM agreement across encodings, seeking, damaged
input and the sample and expansion limits. Host builds exercise the C mixer at both configured
rates. They do not measure ARM timing or physical free RAM.
