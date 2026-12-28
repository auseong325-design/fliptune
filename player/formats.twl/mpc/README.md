# Musepack SV7 and SV8

This directory implements `mpc_ops` for the DS and DSi players. The three C
files build with the normal format flags (GNU C11, `-fwrapv` for fixed-point
addition and subtraction). There is no external library to link. All decoding
is fixed point. The engine receives interleaved signed 16-bit or Q31 samples.

## Source and license

The decoder is adapted from the [official Musepack r475 release](https://www.musepack.net/index.php?pg=src)
of 2011-08-10, [musepack_src_r475.tar.gz](https://files.musepack.net/source/musepack_src_r475.tar.gz).
The archive has SHA-256 `a4b1742f997f83e1056142d556a8c20845ba764b70365ff9ccf2e3f81c427b2b`
and upstream MD5 `754d67be67f713e54baf70fcfdb2817e`.
Copyright (c) 2005-2009, The Musepack Development Team.
The bit reader is Copyright (c) 2007-2009, The Musepack Development Team.
The BSD-3-Clause notices and terms are in [LICENSE](LICENSE). Include that
file in the notices for binary distributions.

* `mpc_core.h` contains the decoder state and the needed types and constants
  from `libmpcdec/decoder.h` and `include/mpc/{mpc_types,mpcdec}.h`.
* `mpc_decoder.c` combines the SV7/SV8 unpackers and fixed-point requantizer
  from `libmpcdec/mpc_decoder.c` and `requant.{c,h}`. It checks band, resolution
  and scale-factor ranges. Unity-gain scale factors are precomputed with
  r475's SET_SCF recurrence, starting at 1.0 for index 1. Steps multiply by
  0.83298066476582673961 or its reciprocal in binary64. The stored integer
  is the truncated product with 2 to the power of the stored shift.
* `mpc_bits.h` and `mpc_huffman.h` use `libmpcdec/mpc_bits_reader.{c,h}` and
  `huffman.{c,h}`. The reader bounds every advance and derives the truncated
  binary lengths from one table. The Huffman lookup tables initialize once.
* `mpc_synth.c` uses `libmpcdec/synth_filter.c` and the fixed-point arithmetic
  from `mpcdec_math.h`. Left shifts use unsigned operands. Filter coefficients
  are compile-time constants. The two channels share one work area between
  their filter histories, and the transform replaces each row with PCM after
  reading it. Together these save 18 KiB per open decoder.
* `mpc.c` is the player's packet reader, index and output adapter. Its format
  reference was `libmpcdec/{mpc_demux,streaminfo}.c`. It calls the shared
  sector and tag readers. No upstream file I/O, seek-table parser, shared
  tools, encoder or LGPL helper headers are included.

## Playback limits

* Local `.mpc`, `.mpp` and `.mp+` files with known length. SV7 decodes as stereo.
  SV8 supports one or two channels. Rates are 32000, 37800, 44100 and 48000
  Hz. SV7 intensity stereo, older versions, chained streams, chapter selection
  and native ReplayGain chunks are unsupported. ID3 and APE tags use the
  engine's support, including ReplayGain text tags.
* Files must fit the player's signed 32-bit byte offsets. Sample counts
  must fit 32 bits with two frames of headroom. The SV8 stream header
  must come first and its CRC must match. Up to 128 packet headers are
  visited per audio-packet search. Invalid frame boundaries, unsupported
  parameters and short reads stop playback. Audio payloads have no general
  integrity check, so a damaged file can still produce audible artifacts.
* The decoder skips the 481-sample synthesis delay and honors SV8 leading
  trim and SV7 gapless length. One 8 KiB input window handles large packets.
  One allocation on open holds the decoder, PCM, window and 64 seek points
  (45,320 bytes in the ARM946E-S build).
  A metadata probe needs no decoder state. No allocation occurs in read or
  seek. Long seeks poll for cancellation. SV7 seeks replay scale factors and
  the noise state. SV8 can skip full packets when encoder information rules
  out perceptual noise substitution. An initial distant seek can take longer
  than later seeks through the same range.

## Host regression

From the source root with the extensions registered, run

~~~sh
make -C player/tests/formats ONLY=mpc
MPPENC=/path/to/mppenc MPCENC=/path/to/mpcenc python3 player/tests/formats/run.py mpc
~~~

The [Linux host tools](https://www.musepack.net/index.php?pg=lin) used in
testing were mppenc 1.15v for SV7 and mpcenc 1.30.0 for SV8. Executables
on PATH also work. They are external test tools only. The tests synthesize
16-bit WAV input and invoke each encoder with `--silent --overwrite`.
No media or tool binaries are included. Without a particular encoder its
positive cases are skipped. The invalid-header cases run without either one.
