# Quite OK Audio

The reader in `qoa.c` is an independent implementation of Dominic
Szablewski's [QOA specification](https://qoaformat.org/qoa-specification.pdf).
It uses the player license. No encoder or reference source is linked.

Both editions accept local `qoaf` files with one or two channels, a constant
sample rate of 1–96 kHz, and full 5,120-sample frames except at the end.
The last frame establishes the length when the file sample count is zero.
A channel or rate change during playback is unsupported. Seeking restores the
predictor from the selected frame and advances at most one frame. The PCM
buffer holds 20 samples per channel and needs no allocation while playing.

The generated fixtures in `player/tests/formats/test_qoa.py` compare the
PCM with FFmpeg and exercise short last slices, frame boundaries and seeks.
