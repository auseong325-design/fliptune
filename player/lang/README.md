# DS and DSi menu languages

New installations start in English. Updates keep the stored language ID. On DSi open **Settings → Input → Language**. On DS and DS Lite open **Settings → Language** at the card root. Use left/right on the current language to switch, or tap its name or press **A** to browse. DSi also accepts **Y**. In the list left/right moves six rows, up/down moves one, **A** applies and **B** cancels.

The picker uses one shared [display order](../tools/locale_order.py) based on the logical native names, before shaping. [W3C guidance](https://www.w3.org/International/questions/qa-navigation-select) discusses native names and sorting options. We use [CLDR root collation](https://www.unicode.org/reports/tr35/tr35-collation.html#Root_Collation) through ICU. Run `python3 player/tools/locale_order.py` with ICU installed to check it. The pinned order keeps both builds identical across development machines. Update it separately from the stable storage IDs. The Windows interface has its own language control.

## DSi tables and memory

- [languages.tsv](languages.tsv) defines the stable numeric IDs used by the settings file, keyboard and subtitles. Keep the order. The old `english` setting still works on its own. An additional `language` ID is used for choices after English.
- Korean and English use compiled text. The other 56 TSV files use one row per UI key with the hexadecimal key, original English text and a translation in logical reading order. Preserve the exact format conversions, controller names and vertical separators. Existing names, tags and lyrics are outside this dictionary.
- The DSi ROM stores the binary tables and toys in NitroFS. The player checks the length, revision, CRC and offsets before using a table. It also checks format conversions against the original string.
- The player retains only the selected language after switching. It keeps the previous table until a replacement has loaded and passed its checks. A failed switch preserves the previous choice. On startup a missing pack falls back to a built-in language. Switching into an additional language requires the storage device to be available.
- Menu text for Arabic, Persian, Hebrew and Thai is arranged offline using 3DS Fliptune. Search and playlist-name fields keep their underlying UTF-8 and map the cursor to the displayed string. The keyboard has limited bidirectional handling for the characters it can enter. Mixed-direction filenames and arbitrary metadata may still display differently from a desktop text editor.
- [keyboards.tsv](../tools/keyboards.tsv) has 37 printable positions per page, plus a shifted layer. Slashes separate rows of 10, 10, 10 and 7. **X** cycles through pages in search and naming. The full drawer keyboard also offers these pages. The phone keypad remains Korean and English.
- Search ignores common Latin accents and compares kana across scripts and widths. The Chinese interfaces add pinyin, zhuyin and initial matching using the primary Mandarin reading. They have no phonetic-to-Han conversion. The subtitle reader shares the language tags for sidecar files and SAMI tracks.

## Updating translations

A normal build needs only the checked-in data. Verify it without the 3DS checkout using the following command.

```bash
python3 player/tools/locale_build.py --check
```

To change text, keep the Korean and English source literals together, use the catalogue to locate each key and edit the corresponding rows in the 56 TSV files. Common English keys share one translation across screens. The build rejects unknown or missing keys, inconsistent format strings, malformed assets and missing glyphs.

```bash
python3 player/tools/locale_catalog.py
python3 player/tools/locale_build.py --ctr /path/to/fliptune-3ds
python3 player/tools/locale_build.py --check
bash scripts/build_player.sh
bash scripts/test_melonds.sh languages
```

Regeneration uses Python, fontTools, rustc with edition 2024 support and the local 3DS source and font assets. Keep `assets/lang/*.bin`, `arm9/data/world.twl.bin`, `arm9/source/language_data.inc`, `arm9/source/keyboard_data.inc` and [manifest.sha256](manifest.sha256) in sync. The build runs a host UI test for each theme. To capture a specific theme for review, set `LANGUAGE_THEME` to its ID and `LANGUAGE_SCREENS=1` when invoking the host `test_ui languages` binary from a fresh directory containing its theme and language files under `fat:/_dsimusic/`. Each capture is a 256 × 384 BGR555 little-endian framebuffer.

## DS and DS Lite

The NTR build shares the 58 IDs, keyboard definitions, text matching, Arabic joining and input code. **≡ → Search** or **SELECT + Up** searches the current file list. The full drawer keyboard also uses the selected layouts. The DS keeps IDs 0 and 1 for Korean and English at offset 12 of the original 540-byte settings record. A failed language load never overwrites this byte. Switch to one of the built-in languages and save before downgrading to a two-language ROM.

The DS has its own subset of UI strings. Edit [DS labels](../ntr/data/labels.tsv) for new strings and [compact variants](../ntr/data/compact.tsv) for narrow buttons. The generator uses the shared catalog for the remaining strings. With the same tools and 3DS checkout as above, regenerate and verify from the repository root.

```bash
python3 player/ntr/tools/locales.py --ctr /path/to/fliptune-3ds
python3 player/ntr/tools/locales.py
bash scripts/build_ds.sh
bash scripts/test_ds.sh all
```

A normal build uses the checked-in tables. The 12 px font is packed losslessly. Only extra glyphs needed by the DS are included. NitroFS carries one `languages.bin` and the ZIP adds an identical `_dsmusic/languages.bin` for launchers without ROM access. The player decompresses a single language into temporary memory, checks bounds and CRC against the ROM and then replaces the active table (up to 24 KiB). The two built-in languages remain available without either copy. No DSi theme, toy or language folder is needed for DS mode.

## Sources and limits

The language list, common translations, layout routines, keyboard references, extra font assets and Mandarin table come from the local 3DS Fliptune project. See [font notes](../fonts/README.md), [3DS code and text license](../fonts/Fliptune-MIT.txt) and [Unicode license](../../distribution/licenses/Unicode.txt). The Mandarin table corresponds to the 3DS `assets/han.bin` derived from Unihan 16.0. Both builds include that table.

DS and DSi text includes machine-assisted drafts and manual revisions. Labels have been checked for fit in the tested views. Native review of every sentence is still pending. Some technical errors, calendar text, stylized lettering inside illustrations and names of file formats remain in English.
