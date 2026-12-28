# Console streams

`stream.c` plays .brstm, .bcstm, .bfstm, .brwav, .bcwav, .bfwav, .dsp, .strm, .swav, .adx, .vag,
.bwav and .ast files. `stream_arm.s` is the ADPCM kernel for ARM9. The code is our own.

The layouts of the containers were read from the source of [vgmstream](https://github.com/vgmstream/vgmstream)
(ISC license, Copyright (c) 2008-2025 Adam Gashlin, Fastelbja, Ronny Elfert, bnnm, Christopher Snowhill, NicknineTheEagle,
bxaimc, Thealexbarney, CyberBotX, and others), from the tables of GBATEK, and checked with ffmpeg as a reference.

## Additional console streams

`console.h` reads the following layouts using the same PCM, DSP and PlayStation
ADPCM decoders. The player selects the first track or the first two channels.

| Extension | Supported layout |
| --- | --- |
| .idsp | Namco DSP, planar or interleaved, including a short last block |
| .hps | Mono or stereo HALPST, per-block DSP history, backward loop links, up to 65,536 blocks |
| .bns | Standalone Wii BNS 1.00, mono or stereo DSP |
| .rwsd, .brwsd | RWSD 1.02 with one WAVE record and appended audio, optional LABL, DSP or signed PCM8/16BE |
| .mca | Capcom MADP v3–5, DSP with a fixed interleave |
| .ktss | DSP type 2, versions 1 and 3. Opus is outside this reader. |
| .ads, .ss2 | SShd/SSbd, audio at 0x28 or 0x800, PCM16LE or PS ADPCM. Ambiguous loop markers are ignored. |
| .vgs | VgS! v2, equal rates, up to eight tagged stems. Only complete groups play. |
| .msf | PCM16BE, PCM16LE and PS ADPCM with byte-based loop markers |
| .xvag | Little or big endian, first chunk fmat, one layer and one stream, PS ADPCM type 6 |

The readers were written for this engine from public layout descriptions
in [WiiBrew](https://www.wiibrew.org/wiki/Banner#BNS) and
[hcs's HALPST notes](https://www.hcs64.com/mboard/forum.php?showthread=16535),
plus the field definitions in [VGAudio](https://github.com/Thealexbarney/VGAudio/tree/master/src/VGAudio/Containers)
(MIT, Idsp and Hps) and [vgmstream](https://github.com/vgmstream/vgmstream/tree/master/src/meta)
(ISC, ngc_dsp_std, halpst, bns, rwsd, madp, ktss, sshd, vgs, msf and xvag).
No game data or third-party decoder code is included.

Run `python3 run.py more_streams stream` in `player/tests/formats` after building the host
tools. `test_more_streams.py` packs seeded noise and compares the output, loops,
fade and seeks with Python models. It also checks invalid files, selected layouts
against ffmpeg, and the ARM output under QEMU when available.
