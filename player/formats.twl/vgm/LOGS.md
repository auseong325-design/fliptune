# Register log inputs

The path suffix selects a reader inside `vgm_ops`. The public format table handles the
`IM10` tracker signature before dispatching id Software IMF. These readers have their
own parsers and use the existing VGM rack, synthesis tables and mixer. They require no
external music, ROM, patch bank or archive library. See [the rack notes](README.md)
for its existing credits and DS synthesis tradeoffs.

## Supported files

| Suffix | Reader and limits |
| --- | --- |
| S98 | Uncompressed v1 and v3, including v3 device lists. With no list the chip is a YM2608 at 7,987,200 Hz. Experimental v2 accepts 16-byte device entries at 0x20 up to type zero or the end of the table. Only synthetic v2 data was tested. |
| DRO | DOSBox v0.1/1.0 with 21- or 24-byte header and v2.0 with an interleaved, uncompressed code map. Single OPL2, left/right dual OPL2 and OPL3. Delays determine the length. |
| IMF, WLF | OPL2 type 0 raw and type 1 with a 16-bit byte count. IMF runs at 560 Hz and WLF at 700 Hz. No rate field exists. A 280 Hz file needs conversion. The reader checks for plausible registers, a key-on or percussion trigger and positive duration. Early 32-bit chunks are outside this subset. |
| PSG | ZX-style PSG with a 16-byte header or early marker at offset 4. AY clock 1,773,400 Hz, default 50 Hz or the v10+ header rate. Reads FF frame markers, FE skips in multiples of four, FD or EOF. Ignores MSX ports and extra devices. |
| YM | YM2, YM3 and YM3b register planes at 2 MHz and 50 Hz. YM5 and YM6 support planar and interleaved 16-byte frames with the header clock and rate. Reads the first 14 registers and preserves the envelope on shape FF. Skips sample bodies and omits Atari timer effects, digidrums and YM2 special effects. |
| VTX | Lowercase `ay` and `ym` headers with five strings, mono or six stereo orders and a raw LH5 stream. Old uppercase headers are unsupported. |
| CMF | Creative CTMF 1.0/1.1 with a fixed header tick rate, one MIDI-style stream, running status and file-supplied 16-byte OPL2 instruments. Supports program changes and nine melodic voices, or six plus five percussion sounds. |

S98 device IDs are 1 YM2149 (external clock divided by two), 2 YM2203, 3 YM2612,
4 YM2608, 5 YM2151, 6 YM2413, 7 YM3526, 8 YM3812, 9 YMF262, 15 AY-3-8910 and
16 SN76489. Type zero is a placeholder. Each rack chip type can appear twice,
including AY and YM2149 together. Devices can have different clocks. The reader
honors the channel masks for AY, the YM2203 SSG and mono FM, and the SN stereo
output. Stereo FM uses its chip registers. OPNA rhythm uses the rack's synthesized
drums. ADPCM-B RAM is allocated only for chips receiving sample writes.

CMF handles volume, tremolo/vibrato depth, rhythm mode, fine transpose up/down
and note release controllers. Volume and transpose affect subsequent notes.
Pitch bend, aftertouch, SysEx and metadata events are consumed without changing
synthesis. FC and FF 2F 00 terminate the stream. Four original fallback sounds
cover references to a missing resident driver bank. Velocity, voice allocation and
these substitutes can sound different from a particular DOS driver.

## Timing, memory and validation

- `logs.c` scans byte commands and validates frame dimensions at open, including
  during a probe. It retains the input and advances a cursor in the rack's seek
  snapshots. `logs_cmf.c` also saves the channels and voice assignments there.
  No expanded list of writes is built. Rendering allocates no memory.
- Tick totals and duration calculations use 64-bit integers. The inner timing
  loop carries another 32 fractional bits below the rack's fixed-point frame
  position. The body including repeats is limited to 12 hours. S98 loops must
  land on a command boundary and last at least 1 ms. A positive YM or VTX
  loop frame selects the repeated section. Zero means one pass here. YM3b
  tries big-endian first and accepts little-endian if the first value is outside
  the dump. A loop plays twice followed by the shared eight-second fade.
- File and decoded data limits are each 1,200 KiB on DS and 3,700 KiB on DSi.
  `logs_lh5.c` accepts one YM archive member with an LHA level 0, 1 or 2 header
  and method `-lh0-` or `-lh5-`. It checks header sums, level-2 header CRC when
  present and the file CRC when present. LH5 holds the input, output and about
  1.7 KiB of Huffman tables together while opening. It uses the output as the
  8 KiB history and frees the packed data before allocating the rack. Allocation
  can fail below the size caps when free RAM is low.
- The reader limits the device list to 64 entries and the active rack to 24 units.
  It checks clocks and rejects unrepresentable chip timing. Very long AY envelope
  intervals saturate to the rack's signed timer range. The original register
  bytes remain in snapshots for later partial writes.
- A roughly 5 ms scan window allows up to 8,192 commands or 512 CMF events.
  Initial non-looped OPNA RAM transfers have a separate 512 KiB allowance.
  Uploads above 512 bytes are primed during open. Mutable sample RAM forces
  backward seeking to replay from the start. Large files, many simultaneous FM
  chips and distant seeks can be slow on DS. Host and QEMU checks do not measure
  real-time playback on hardware.
- S98 accepts ASCII or full-width keys for title, artist/composer, game/album
  and genre. S98, YM and VTX use the common UTF-8 and Shift-JIS handling.
  IMF type 1 and CMF use the legacy text path for title and author.
  UTF-8 BOMs are stripped.
  Legacy DOS and European code pages are not individually identified.

## Reproducing the checks

From a disposable Linux copy of the source tree with the host test dependencies,
generate eight independent single-tone fixtures with the following command.
The optional duration is 1 to 60 seconds.

```sh
python3 player/tests/formats/test_logs.py /tmp/fliptune-tones --seconds 8
```

Run the optimized decoder, ASan/UBSan checks and optional ARM comparison with
the existing test runner. The tests construct all their input, including the
Huffman blocks, S98 device matrix and CMF instruments. The VGM suite also has
an optional external sample check.

```sh
make -C player/tests/formats -j4 ONLY="vgm gme xmp"
python3 player/tests/formats/run.py logs vgm
```

For the DS host configuration, keep the outputs separate. The shared QEMU
helper targets the DSi rate, so this run skips its ARM case.

```sh
make -C player/tests/formats -j4 ONLY="vgm gme xmp" OUT=ntr CC="gcc -DMUSIC_NTR" CXX="g++ -DMUSIC_NTR"
DECODE="$PWD/player/tests/formats/ntr/decode" DECODE_SAN="$PWD/player/tests/formats/ntr/decode-san" \
    python3 player/tests/formats/run.py logs
```

## Format references

The parsers, LH5 decoder and test encoders were written independently from public
descriptions. No third-party player source or original sound ROM was imported.

- [S98 v3 specification](https://github.com/rururutan/s98spec3/blob/master/s98spec3-en.md)
  and [S98 structure and earlier headers](https://hed0rah.github.io/audio_files_anatomy/s98-anatomy.html)
- ModdingWiki [DRO](https://moddingwiki.shikadi.net/wiki/DRO_Format),
  [IMF](https://moddingwiki.shikadi.net/wiki/IMF_Format) and
  [CMF](https://moddingwiki.shikadi.net/wiki/CMF_Format)
- AY-3-8910/12 ZX Spectrum documentation for
  [PSG](https://documentation.help/AY-3-8910.12-ZX-Spectrum/ay_e9zqf.htm),
  [YM](https://documentation.help/AY-3-8910.12-ZX-Spectrum/ay_e0625.htm) and
  [VTX](https://documentation.help/AY-3-8910.12-ZX-Spectrum/ay_e0irc.htm)
- [LHA headers](https://github.com/jca02266/lha/blob/master/header.doc.md),
  [LZH archive structure](https://old-file-viewer.bobpritchett.com/docs/lzh-archive)
  and [LH5 block size semantics](https://entropymine.wordpress.com/2020/11/23/the-blocksize-field-in-lha-compression-format/)
