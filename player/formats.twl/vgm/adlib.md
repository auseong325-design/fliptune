# AdLib tracker inputs

`adlib.c` is an original, integer-only file reader under the project's RPSL. It
builds an in-memory VGM 1.71 stream at open. Playback, snapshots, seeking and
the final fade use the normal VGM engine on both machines. No song, sound
bank, driver, ROM, player source, or external runtime is included.

The [VGM specification](https://vgmrips.theclassicgamer.net/VGM_Specification)
defines the header and commands 0x5A, 0x61 and 0x66. The
[OPL register reference](https://moddingwiki.shikadi.net/wiki/OPL_chip)
describes operator addressing, percussion and key transitions.

## Integration

* Register `.rad`, `.hsc`, `.lds` and `.rix` with `vgm_ops` for both targets.
  Match the final extension case-insensitively. HSC and LDS have no magic.
* After `dio_load` in `vgm_open`, call
  `adlib_load(d, info, &v->file, &v->size, MAX_FILE)` for these extensions,
  before testing for GYM or other logs. On failure return false and let
  `vgm_close` free the unchanged input. On success continue down the VGM
  path. The loader sets the three-letter codec and takes the first RAD
  description line as a possible title. Preserve the codec across `lengths`
  if the UI shows the source type. Route probe through the same conversion.
* The converted length excludes the 16 trailing zero bytes. The allocation
  including those bytes must fit `cap`. The input stays valid until the
  exact output size is known and the second pass has succeeded. No writes
  to the card are needed. Working state is one heap object (3,864 bytes
  with the ARM9 GCC configuration used for the standalone check). No
  decompressed pattern matrix, per-note allocations or sample-time work.
* A first visit to an order records the byte and time of a command boundary.
  A repeated order at the same starting row marks an explicit loop for the
  rack. RAD allows two distinct entry rows per order. A normal end stays
  finite. Waits use a fractional accumulator in 44,100 Hz VGM units.
  Empty intervals coalesce. A pass is limited to one
  hour of unlooped output, 1,048,576 time/event steps and 512 consecutive
  register changes at one instant. Long conversions poll `decoder_continue`.

## Format references and boundaries

* **RAD** uses the [Reality 1.1a format description](https://github.com/libxmp/libxmp/blob/master/docs/formats/rad.txt)
  by Shayde, Rogue and Void and the [Reality 2 technical specification](https://www.3eality.com/productions/reality-adlib-tracker/docs).
  File versions 0x10 and 0x21 support nine voices, sparse rows, order jumps,
  50 Hz, slow timer and version 2 BPM (46–300). Supported effects are 1/2
  pitch slides, 3/5 portamento, A/C volume, D pattern break and F speed.
  The old description reverses 1 and 2 compared with playback of a test
  tone. Here 1 raises the pitch. Version 2 accepts two-operator algorithms
  0 and 1, folded to mono. Four-operator algorithms, waveforms above 3,
  MIDI instruments and riffs are rejected. Version 1 uses 16-bit offsets
  and is limited to 65,535 bytes. The optional description is limited to
  8 KiB including its terminator. Legacy text detection can misread DOS
  code pages.
* **HSC** follows Simon Peter's [HSC format notes](https://github.com/libxmp/libxmp/blob/master/docs/formats/hsc.txt)
  and the [Dynart layout and effect notes](https://docs.dynart.net/docs/dos-game-engine/AUDIO/HSC).
  A complete 128-instrument bank and 51 orders precede 1–50 whole patterns.
  High-bit note cells take the program from the second byte. The finetune
  uses the upper nibble and levels use the tracker KSL adjustment. Speed
  starts at two PC timer ticks per row. Fx selects x+1 ticks. Supports
  key-off, 01/03/05/06, 1x/2x, 5x/6x, Ax/Bx/Cx, Dx and Fx. The fade-in and
  drum mapping use one convention among several HSC players. Other global
  volume dialects, packed HSP and truncated final patterns are unsupported.
* **LDS** uses the 46-byte patch variant. File-field and command references
  include the BSD-3-Clause [NativeTS tracker reader](https://github.com/TabulaSonora/NativeTS/blob/7a771763237c0de93c3e265c39b534d4c87d2278/src/midi/midi_formats.cpp#L1412)
  by Kevin López Brante ([license](https://github.com/TabulaSonora/NativeTS/blob/7a771763237c0de93c3e265c39b534d4c87d2278/LICENSE)).
  The layout was used to construct synthetic inputs. This implementation
  emits OPL writes directly from the two operator records. It uses the
  stored PIT divisor, a three-tick lead-in, nine word streams per position,
  packed waits, signed transposition, delayed notes, note lengths, speed,
  level, break, jump, glide, fine pitch and modulation. Software vibrato,
  tremolo, arpeggio and fades are approximations. MIDI pan and program do
  not affect OPL2. A divisor below 1193, speed above 63, more than 256
  positions or patches, digital samples, rhythm mode, the older short
  patch layout and unknown extended commands are unsupported. No game
  resource container is opened.
* **RIX** follows the [VGMPF RIX structure and commands](https://www.vgmpf.com/Wiki/index.php?title=RIX)
  and Malvineous's [AdLib INS description](https://moddingwiki.shikadi.net/wiki/AdLib_Instrument_Format).
  Accepts a standalone 0x55aa file with 64-byte patches and a final 0x8000
  word. Instrument, volume, pitch bend, key and delay events drive nine
  melodic voices or six melodic voices plus five drum triggers. Delay
  units accumulate in groups of 14 per 70 Hz tick. Pitch bend interpolates
  between semitones. MKF archives and external banks are unsupported.

The specifications and synthetic probes above supplied facts about the
formats. No third-party implementation was copied or linked. The Ubuntu
AdPlay 1.9 executable with AdPlug 2.4 served only as a separate comparison
player for these generated signals, including rate, pitch and register
observations. The checked-in tests need neither program. These checks do
not establish compatibility with every tracker revision or commercial song.

## Reproduction

Run these commands from the source root of an integrated private copy.

```sh
make -C player/tests/formats ONLY=vgm
python3 player/tests/formats/run.py adlib
python3 player/tests/formats/test_adlib.py /tmp/adlib-signals
cd player/tests/formats
make ONLY=vgm OUT=build-ntr CC="gcc -DMUSIC_NTR" CXX="g++ -DMUSIC_NTR"
DECODE="$PWD/build-ntr/decode" DECODE_SAN="$PWD/build-ntr/decode-san" \
  FORMAT_WORK="$PWD/build-ntr/media" python3 run.py adlib
```

Invoking `test_adlib.py` directly writes five short test tones into a new or empty directory.
The suite compares their complete output with independent YM3812 command
logs, checks pitch, onsets, key-off, length, metadata, random seeks and
damaged files, and exercises order loops, channel effects and percussion.
It uses the existing `common.py` host tools with ASan and UBSan. The
optimized decoder renders the comparison log. With the USB cache enabled
in the host decoder, set `IN_PARTS=1` to rerun on segmented cached input.
