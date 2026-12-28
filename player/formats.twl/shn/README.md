# Shorten audio on DS and DSi

Fliptune decodes a subset of the Shorten bitstream using its own integer
reader and predictors. This implementation and the synthetic test encoder
were written from the format descriptions for the
[stream header](https://fileformats.org/audio/lossless/shn/stream/),
[commands](https://fileformats.org/audio/lossless/shn/commands/) and
[prediction](https://fileformats.org/audio/lossless/shn/prediction/).
The player license applies. No original Shorten program, SDK, FFmpeg
implementation, sample recording or external decoder is bundled.
FFmpeg is used on the development host to compare generated test vectors.

## Playback

- Standalone `.shn`, versions 1–3, PCM RIFF/WAVE carried by VERBATIM.
  Type 2 is unsigned 8-bit and type 5 is signed little-endian 16-bit.
  Mono or stereo, 8,000 to 48,000 Hz, output in 16-bit samples.
- Fixed predictors 0–3, ZERO, QLPC orders 0–16, up to eight running
  means, an initial block of 32–2,048 frames, shorter final blocks and
  bit shifts including version 1 silence. QLPC order zero follows the
  documented version-specific offset. A test calculates it independently.
- The declared PCM size must be known. The original header can span
  several VERBATIM commands up to 4 KiB in total. At most 16 KiB of
  original trailing chunks are consumed before QUIT. One block group has
  a bounded compressed input budget. Raw, AIFF, A-law and mu-law streams,
  larger predictors and variant outer containers are outside this profile.
- A seek reuses the current block or the nearest earlier saved predictor
  state. There are at most 32 saved positions on DS and 96 on DSi in
  addition to the start. The first seek into unplayed audio can take
  time because it decodes forward. It checks for cancellation between
  blocks. Appended seek tables and sidecar files are not needed.

`make -C player/tests/formats check-ntr SUITES=shn` and `check-twl`
exercise sample accuracy, probing and seek consistency. The long DS
emulator run includes 48 kHz stereo, a 16-tap predictor, 32-frame
blocks and repeated UI changes.
