# DSi Music Screen 12 and 16

The two 1-bit UF12 tables in `player/arm9/data` are adapted for DSi Music.
The font data remains under the SIL Open Font License 1.1. Both copyright
notices and the full license texts accompany the tables.

- [Galmuri 2.40.4](https://github.com/quiple/galmuri/releases/tag/v2.40.4)
  by Lee Minseo, copyright 2019–2025 Lee Minseo (quiple@quiple.dev).
  [License](Galmuri-OFL.txt). Galmuri11 and Galmuri14 provide the main
  pixel alphabets. Galmuri9 supplies the small Latin text and timer digits.
- [Noto Sans CJK KR 2.004](https://github.com/notofonts/noto-cjk/tree/f8d157532fbfaeda587e826d4cd5b21a49186f7c/Sans)
  © 2014–2021 Adobe (http://www.adobe.com/).
  [License](Noto-OFL.txt). This supplies 2,112 fallback characters in each table.

Each table maps 20,861 Unicode characters, including the 11,172 modern
Hangul syllables. The generator selects a subset, adjusts baselines and
spacing, fits overheight glyphs, resolves missing compatibility forms and
rasterizes the remaining outlines. Four symbols are drawn for this project.
The fonts take 563,272 and 730,160 bytes. There is no run-time font engine.

The DSi build runs [pack_font.py](../tools/pack_font.py) on the two UF12
tables. The packed UFH2 files share repeated halves of glyph bitmaps. The
original UF12 files remain available to the DS build. Tests compare all
20,861 entries of each size and check both metadata and bitmap rows.

The extra DSi table `arm9/data/world.twl.bin` holds the missing and
size-adjusted glyphs for the [menu and keyboard pages](../lang/README.md).
The generator reads the corresponding 3DS Fliptune faces, using the
additional Han faces where needed. Notices for the input fonts are
[WorldFonts](WorldFonts-OFL.txt), [Unifont](Unifont-OFL.txt) and
[Fusion Pixel](FusionPixel-OFL.txt). See [3DS Fliptune](Fliptune-MIT.txt)
for its text, keyboard layouts and shaping code.

The toys carry letters as parts of their pictures. The printed ones are
Galmuri11, and the handwriting is Nanum Pen Script, copyright 2010 NHN
Corporation, under the same license ([text](NanumPen-OFL.txt)). The font
files themselves are not in the player.

A regular build uses these precompiled tables. To regenerate them from the
pinned upstream downloads, use Python with Pillow 13.0.0 and FreeType 2.14.3.
The second command compares both generated files byte for byte without
writing to the player directory.

```sh
python -X utf8 player/tools/gen_player_fonts.py --download
python -X utf8 player/tools/gen_player_fonts.py --check
```

The input cache defaults to `tools/downloads/fonts/`. Use `--cache` for an
offline copy of the two inputs. SHA-256 verification runs before decoding.
The Unicode repertoire is stored separately in `player/tools/font-repertoire.txt`.
