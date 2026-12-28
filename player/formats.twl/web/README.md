# Audio-only packet streams

These readers were written for Fliptune using the file layouts below.
The decoders are the player's existing fixed-point Opus and Vorbis code.
No video decoder, external demuxer, firmware, game audio or encryption
component is required.

- [EBML](https://www.rfc-editor.org/rfc/rfc8794.html),
  [Matroska](https://www.rfc-editor.org/rfc/rfc9559.html),
  [codec mappings](https://www.matroska.org/technical/codec_specs.html)
  and [WebM](https://www.webmproject.org/docs/container/).
- Nintendo and related packet headers as documented by the vgmstream
  contributors in [opus.c](https://github.com/vgmstream/vgmstream/blob/master/src/meta/opus.c)
  and [ktss.c](https://github.com/vgmstream/vgmstream/blob/master/src/meta/ktss.c).
  See the console stream notes for attribution.

## Scope

- `.weba` and `.mka` require one enabled audio track, Opus mapping family 0
  or Vorbis, one or two channels. The track must precede the first cluster.
  Fixed, Xiph and EBML lacing, unknown-sized segments and clusters, Opus
  pre-skip, gain and packet-level discard padding are supported. Playback
  follows packet order. Timestamp gaps, non-unit track scales, linked
  segments, content encodings, encrypted audio and video tracks are outside
  the supported layout. The DSi movie browser retains `.webm` for video.
  Use `.weba` for an audio-only WebM file.
- `.lopus` and Nintendo `.opus` support basic 0x80000001 packets. `.nop`
  uses the sadf/opus wrapper. `.ktss` type 9 uses Opus, while type 2 is
  handled by the console stream reader. These are mono or stereo 48 kHz
  outputs. File loop points and multistream mapping are unsupported.
- The packet caps are 8 KiB for Opus and 32 KiB for Vorbis. On open, a
  stream up to 256 KiB can be counted exactly within 8,192 packets. Larger
  streams use a length field or a 32-packet estimate for display. An estimate
  never shortens playback. An exact sample count in a Nintendo wrapper can
  trim the last packet.
- The reader retains 128 sparse positions. Seeking uses sample counts and
  pre-roll, with slightly different Opus output possible after a restart.
  A first distant seek may read intervening headers. Cancellation is polled
  every 16 packets during long scans. There is no per-frame allocation.

Run `python3 player/tests/formats/run.py web` after building the format tests.
Inputs come from synthetic PCM, the host FFmpeg encoders and local packet
builders. The suite includes streaming clusters, lacing, malformed input,
long files with no duration, metadata, seeks and checks against Ogg output.
