# Ogg Speex for DS and DSi

The player adapter in `spx.c` provides `speex_ops` for `.spx` on both machines
(`F_ALL`). It uses the engine's sector-aligned I/O, shared UTF-8 tag parser and
native interleaved signed 16-bit output. The engine supplies Q31 conversion
and resampling. No external runtime library is required.

## Source and redistribution

The private `libspeex/` directory is a decoder-only adaptation of
[Xiph.org Speex 1.2.1](https://www.speex.org/downloads/).
The [release archive](https://downloads.xiph.org/releases/speex/speex-1.2.1.tar.gz)
was checked against the Xiph
[SHA-256](https://downloads.xiph.org/releases/speex/SHA256SUMS.txt) and
[SHA-512](https://downloads.xiph.org/releases/speex/SHA512SUMS.txt) lists.
Its SHA-256 is `4b44d4f2b38a370a2d98a78329fefc56a0cf93d1c1be70029217baae6628feea`.

The upstream files retain their individual notices and BSD terms. See the
unaltered [COPYING](COPYING) for the copyright holders, conditions and
disclaimer. They include Xiph.org Foundation, Jean-Marc Valin, Analog
Devices, CSIRO, David Rowe, EpicGames, Jutta Degener and Carsten Bormann.
Keep the notices in source distributions. [LICENSE](LICENSE) combines
the upstream terms with the additional file-specific notices for use in
materials accompanying binaries.
The adapter and tests follow the player project's license.

* The subset comes from `libspeex/` and `include/speex/` in the archive.
  The integer typedefs use the supplied `speex_config_types.h.in` template
  with standard fixed-width C types.
* The portable fixed-point branches were selected with `unifdef` 2.12.
  Encoder code, floating-point API, VBR rate control, CPU-specific paths,
  unused entry points, tools, DSP, tests and build scripts were left out.
  `flags.mk` defines `FIXED_POINT`, `DISABLE_ENCODER`, `DISABLE_FLOAT_API`
  and `DISABLE_VBR`. The last option affects encoding only. Decoding a
  changing bit rate still works. Warnings and notifications are disabled
  in the library. The adapter reports errors to the engine.
* Local changes group each band's allocations and check for allocation
  failure. Reset recreates the initial filter, excitation and callback
  state in place. The shared, aligned scratch area is 4 KiB. The largest
  scratch path in split-band synthesis uses 2,760 bytes. The bit reader
  rejects backwards skips. Invalid sideband modes, missing codebooks and
  zero divisors in the split-band filter return decoder errors. The square
  root approximation doubles a signed exponent by multiplication so it
  handles negative exponents without left-shifting a negative value.
* Sustained periodic signals can cause the upstream fixed-point pitch
  predictor to amplify rounding errors until the output clips. When the
  narrowband excitation RMS exceeds three times the signalled level,
  the decoder reuses the Speex recovery gain. This local guard can
  change the samples of affected frames and following predictions. The
  sustained-tone test exercises this case at all three sample rates. It
  limits runaway prediction. It cannot restore the original tone or
  guarantee that every input is free of clipping.
* The container reader follows the
  [Speex Ogg mapping](https://www.speex.org/docs/manual/speex-manual/node8.html).
  It has no dependency on the private reader in the player's other Ogg
  decoder. File data stays in engine buffers and bounded packet storage.

## Scope

* One complete Ogg logical stream, header version 0 or 1, mode bitstream
  version 4, mono or intensity stereo, 8, 16 or 32 kHz in the corresponding
  narrowband, wideband or ultra-wideband mode. Each frame lasts 20 ms.
  Packets may contain 1 to 10 frames. The identification and audio packet
  limit is 2,048 bytes each. Up to 16 extra header packets are skipped.
* Vorbis comments can cross pages, including base64 FLAC picture blocks.
  The first 512 fields are inspected. Text parsing takes up to 1,024 bytes
  per field and the player applies its own display limits.
* The final Ogg granule gives the output length. Initial lookahead is
  limited to the available padding. On single-page audio the standard
  encoder delay is assumed. A short final packet can end with Speex
  terminators. The track is not advertised as gapless.
* Ordinary seeks use page positions and about 760 ms of prior
  audio when available. A 64-entry history stores excitation seeds and
  vocoder phase for recently played positions. Jumps into sustained tones,
  speech or comfort noise can sound different from continuous decoding.
  Exact seeks replay from the start and take longer on long tracks.
* Checksums, page order and continuation flags are checked as pages are
  read. Opening reads the headers and ends of the audio stream. Damage
  in the middle can therefore be reported later during playback. The
  player stops at a bad packet or page. No packet-loss concealment, raw
  Speex, network transport, chained or multiplexed streams are supported.

On ARM9 the decoder's allocations total 3,456 bytes for a metadata probe
and 13,260, 13,864 or 14,468 bytes for the three playback modes, excluding
the common engine buffer, heap bookkeeping and code. No allocation is
needed in the sample or seek paths.

## Reproduction

Use the repository's host toolchain with FFmpeg built with libspeex,
NumPy and optionally Xiph `speexenc` for the independent muxer case.
From the source root in a private copy, run the following commands.

```sh
make -C player/tests/formats -j4 ONLY="ogg speex"
python3 player/tests/formats/run.py speex
```

The [tests](../../tests/formats/test_speex.py) build local fixtures from
the deterministic tones and noise in `common.source()` and FFmpeg sine
sources. To generate a standalone synthetic stereo test track in a
temporary directory, run

```sh
ffmpeg -f lavfi -i "sine=frequency=440:sample_rate=16000:duration=6" \
  -ac 2 -c:a libspeex -cbr_quality 8 -frames_per_packet 4 -f ogg tone.spx
```
