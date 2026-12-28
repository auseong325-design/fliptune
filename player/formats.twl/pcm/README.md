# PCM and predictive sample formats

`pcm.c` is the only translation unit. Both players use `pcm_ops` with `F_ALL`.
The extra readers in `containers.inc` and `streams.inc` are original implementations
for this project under its RPSL license. The links below document the file layouts
and decoding rules. External audio tools are only used to check synthetic data.

* [IFF 8SVX, including Appendix C and CHAN](https://wiki.amigaos.net/wiki/8SVX_IFF_8-Bit_Sampled_Voice)
  (`.8svx`) supports one octave of mono signed PCM or Fibonacci delta. The high
  nibble comes first, arithmetic wraps at eight bits and the seed is not played.
  One-shot and repeat samples play once. Stereo planes, instrument loops,
  exponential compression and volume envelopes are unsupported.
* [AIFF-C compression types](https://fileformats.org/audio/uncompressed/aiff/aifc/compression-types/)
  (`.aifc`, also FORM AIFC under `.aif` or `.aiff`) adds SDX2 and CBD2.
  Interleaved mono or stereo bytes expand to signed 16-bit samples. Each
  channel starts at zero and an even code resets that channel's predictor.
* [Westwood AUD](https://moddingwiki.shikadi.net/wiki/Westwood_AUD_Format)
  (`.aud`) normally uses the 12-byte little-endian header. Type 0 accepts linear or
  packetized unsigned 8-bit and signed 16-bit PCM. Type 1 accepts mono 8-bit
  [SND1](https://wiki.multimedia.cx/index.php/Westwood_ADPCM_Audio), including
  stored packets. The early 8-byte SND1 variant needs a packet scan at open,
  limited to 8 MiB of data and 65,536 packets. Type 99 accepts mono or stereo 16-bit
  [Westwood IMA](https://wiki.multimedia.cx/index.php/Westwood_IMA_ADPCM),
  with low nibbles first, alternating channel bytes and predictors retained
  across packets. Only files named `.aud` enter this reader since AUD has no
  identifying string. Other formats sharing the extension are unsupported.
* [NIST SPHERE header](https://catalog.ldc.upenn.edu/docs/LDC94S19/wav_spec.html)
  and [sample encodings](https://fileformats.org/audio/uncompressed/sph/)
  (`.nist`, `.sph`) support 1–8 interleaved channels of signed integer PCM
  (8, 16, 24 or 32 bits), A-law and µ-law. The existing mixer handles more than
  two channels. Headers use 1–16 blocks of 1,024 bytes and single-line fields.
  Sample rate, count per channel, channel count and byte width are required.
  Missing coding defaults to PCM and missing byte order to little endian.
  Embedded Shorten, Shortpack and WavPack data are rejected. Optional SPHERE
  checksums are not verified.
* [SoundCap HCOM](https://old-file-viewer.bobpritchett.com/docs/soundcap-format/)
  (`.hcom`) accepts a bare data fork or an FSSD MacBinary file. Direct and
  delta-coded 8-bit mono use the rates listed by `sox --help-format hcom`
  (22,050 Hz divided by 1–4, rounded down to whole Hz).
  A literal first sample precedes MSB-first words. The tree must have at most
  511 nodes and a depth of at most 32. Nontrivial streams need at least one
  bit per encoded sample. The word checksum is checked at the last block.

## Playback and tests

Predictive streams cache 512 decoded frames and at most 64 seek positions.
On ARM9, the PCM state and those buffers occupy 6,472 bytes, plus up to 2,044
bytes for an HCOM tree. This excludes the engine's shared file buffer and
allocator overhead. There are no allocations in read or seek. SDX2 and CBD2
can resume from absolute samples in the preceding 128 frames. Other distant
seeks may need to decode intervening data. The loop polls for cancellation at each block.
The player checks packet lengths progressively and stops on malformed data.

From `player/tests/formats`, export only the synthetic inputs with
`python3 test_more_pcm.py --fixtures /tmp/pcm-inputs`. These full-scale patterns
are intended for sample comparison. To run both PCM suites
in a dedicated host build, use the following commands with the project's
Rust toolchain, NumPy and FFmpeg installed.

```sh
make -j4 ONLY=pcm
python3 run.py pcm more_pcm
IN_PARTS=1 python3 run.py more_pcm
```
