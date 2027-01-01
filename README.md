# DSi Fliptune

![DSi Fliptune: the music box and the name](docs/DSi-Music/images/opening.gif)

**English** · [한국어](README.ko.md) | [Download 1.1.27](https://github.com/auseong325-design/fliptune/releases/tag/v1.1.27) · [Quick start](distribution/QuickStart.en.md) · [Guide](docs/DSi-Music/Guide.en.md) · [Film on YouTube](https://youtu.be/5ibWKmLX3-8)

Play music from your card on Nintendo DSi or DSi XL. DSi Fliptune recognizes [176 music file extensions](docs/DSi-Music/Formats.md#english), including MP3, FLAC, AAC, Opus, WMA, MIDI, tracker modules and game music. The upper screen shows the cover, synced lyrics or a spectrum while you pick the next song on the lower one.

**DS Fliptune** recognizes [173 music extensions](docs/DSi-Music/DS.md) on DS and DS Lite. MT2, PSF and miniPSF require DSi mode. The **Windows app** shares the 25 themes, plays MP3 and FLAC on your PC and syncs your library with the card.

**1.1.27 · DS, DSi, Windows x64**  Back up your card. Merge the new `roms/` and `_dsimusic/themes/` folders into the card root, and replace the entire `PC/` folder on Windows. For DS or DS Lite, merge `roms/` and `_dsmusic/` from the DS package. Keep your music, settings, playlists and pairing data.

| Player | Lyrics | Spectrum |
| :---: | :---: | :---: |
| ![Now playing in Lagoon CD](docs/DSi-Music/images/en/theme-lagoon.png) | ![Synced lyrics in Berry Charm](docs/DSi-Music/images/en/lyrics.png) | ![Spectrum in Metro FM](docs/DSi-Music/images/en/spectrum.png) |


| DS · Two-screen credits | DSi · Music box on stage |
| :---: | :---: |
| ![DS Credits Room](docs/DSi-Music/images/ds-credits.png) | ![DSi Credits Room](docs/DSi-Music/images/dsi-credits.png) |

## DSi Wi-Fi

Use **DSi-Music.exe 1.1.27** on Windows and **DSi Fliptune 1.1.27**. The initial player installation still requires copying the player and themes to your card. Once installed, you can leave the card in the DSi while pairing. Wi-Fi requires DSi mode.

1. Set up a 2.4 GHz WPA2-PSK (AES) router in DSi Advanced Setup slots 4–6. Connect the PC to the same LAN. On Windows, choose **Connect (F5) → Wi-Fi link**, select the private network and click **QR / PIN**.
2. From Files, press **X → Y** to open PC Link, then **X** once more. Draw freely inside the box until the bar fills. This supplies randomness for the first connection. The drawing is never saved to a file.
3. Press **A** to scan and **X** to switch between the outer and inner cameras. Press **Y** before or during scanning to use PIN without a camera.
4. For PIN, select the PC address and press **A**. If it is missing, use **Y** to enter the PC IP address. Enter all six digits from the PC, including leading zeroes. Use touch or the D-pad and **A**, **X** to erase and **OK** or **START** to confirm.
5. Click **Codes match** on the PC only when the two screens agree and your DSi is waiting for approval. The invitation lasts two minutes, with up to 45 seconds to confirm. Start again after three mistakes or a timeout. Existing files are left intact.
6. Next time use the same Windows account, click **Start listener** and press **X → Y → A** on the DSi. You can still pair or check the SD card using a reader.

## DS and DSi playlists and cover art

- On DSi press X in a folder or the library and choose Select tracks. Mark songs with A or the stylus. Press X again for playback, queue, Save M3U8 or Add to playlist. The selection survives folder changes.
- Open Selection, focus a track and choose X → Reorder. Move it with the D-pad. A keeps the move, B undoes it. Save your edits with Save M3U8. Under Music library → Playlists press X to create, edit, rename or move a list to the bin. Editing an imported list creates a new copy.
- On DS tap the title bar and choose Select tracks. Pick songs with A or the stylus. Open the title menu again or press SELECT to play or save. Use Playlists to append to an existing M3U8. DS automatically numbers lists in /_dsimusic/. Open the same card in the DSi edition to edit the order and name.
- DSi lets you choose JPG or PNG artwork from X → Cover. When the album tag is missing you can set a folder cover. On DS play a song, highlight an image and use the title menu to pick the song or album cover. Use Reset cover to undo a choice. Both editions remember the picture path in /_dsimusic/sleeves/ and leave the music untouched.
- FLAC handling now covers multiple pictures, embedded comment art and reduced previews of common progressive JPEG files.

## 2027 Edition

Choose **Dawn 27** or **Snow 27** on the last page of the DSi theme menu. Look for the postcard and snow globe on the covers. A little sailboat and a train travel next to the cover, including when the song has its own artwork. Use the matching executables and theme folders supplied with this edition.

## Wheel Collection

This edition adds Wheel Black and refines Wheel Classic and SilverMix 7. Select a theme in the DSi display settings or with F6 on Windows. Both wheels share four button sounds. On DS the four built-in themes and 21 external skins use the standard controls.

## Download

| Your console | File | Open this |
|---|---|---|
| **DSi, DSi XL** | [DSi-Music-1.1.27-SD.zip](https://github.com/auseong325-design/fliptune/releases/download/v1.1.27/DSi-Music-1.1.27-SD.zip) | `roms/dsi_music.nds` in DSi mode |
| **3DS family** | the same DSi file | through TWiLight Menu++ |
| **DS, DS Lite** | [DS-Music-1.1.27-NTR.zip](https://github.com/auseong325-design/fliptune/releases/download/v1.1.27/DS-Music-1.1.27-NTR.zip) | `roms/ds_music.nds` |
| DS and DSi on one card | [**Fliptune-1.1.27-Card.zip**](https://github.com/auseong325-design/fliptune/releases/download/v1.1.27/Fliptune-1.1.27-Card.zip) | `roms/ds_music.nds` / `roms/dsi_music.nds` |
| **DSi with the Windows app** | [DSi-Music-1.1.27.zip](https://github.com/auseong325-design/fliptune/releases/download/v1.1.27/DSi-Music-1.1.27.zip) | also `PC/DSi-Music.exe` |

The Windows bundle includes the DS and DSi companion app (1.1.27+ds.dsi). The console has to be able to run homebrew already. Fliptune does not change its firmware.

1. Back up your card.
2. Merge `roms/` and `_dsimusic/` for DSi, or `roms/` and `_dsmusic/` for DS. The shared card ZIP includes all three folders. The Windows bundle keeps the card files inside `SD/`. Update the DS codec modules and `languages.bin` along with the ROM.
3. Put music in any folder and open the player.
4. On first launch, choose your language. English is highlighted by default. Updates keep your selection. Open **Settings → Input → Language** on DSi or **Settings → Language** on DS. Use left/right to switch or tap the name for all 58 languages. The Windows app has its own searchable list of the same 58 languages.

**A** plays or pauses, **B** opens the files, **X** opens the menu and **Y** changes the upper screen. The [quick start](distribution/QuickStart.en.md) has the rest.

<details>
<summary>Updating from an alpha</summary>

Your music, settings and pairing data stay where they are. The files kept their old names.

- Back up your card. Merge the new `roms/` and `_dsimusic/themes/` folders into the card root, and replace the entire `PC/` folder on Windows. For DS or DS Lite, merge `roms/` and `_dsmusic/` from the DS package. Keep your music, settings, playlists and pairing data.

</details>

### What works where

| | DSi, DSi XL | 3DS family in DSi mode | DS, DS Lite |
|---|---|---|---|
| Music | 176 extensions | 176 extensions | 173 extensions |
| Books, photos and video | Yes | Yes | Text, pictures and DPG video |
| Drawer | Yes | Yes | Yes, without recording, camera and backdrop |
| Toys | Yes | Yes | No |
| Wi-Fi link to the PC | Yes | Not tried | No |
| USB audio | With a DSpico | No | No |

The launcher has to start the DSi edition in DSi mode with access to the card. On the 3DS side it was tried with TWiLight Menu++ on a New 3DS XL. DS cartridges need a working DLDI driver. They have not been tried one by one.

## 25 themes

Every theme has its own buttons, cover, motion and sounds. Press **START → X → A** to choose one. The [theme page](docs/DSi-Music/Themes.en.md) shows them all, and the [offline gallery](https://github.com/auseong325-design/fliptune/releases/download/v1.1.27/Theme-Gallery.html) lets you hear them in a browser.

| Wheel Classic | Studio 11 | Luna XP |
| :---: | :---: | :---: |
| ![A click wheel on the lower screen](docs/DSi-Music/images/en/theme-ipod.png) | ![Wood, brass and level meters](docs/DSi-Music/images/en/theme-studio.png) | ![Green hill and blue sky](docs/DSi-Music/images/en/theme-luna.png) |

| Amp 98 | Diner 45 | Bit Arcade |
| :---: | :---: | :---: |
| ![Green digits on black](docs/DSi-Music/images/en/theme-classicamp.png) | ![Red buttons and a checkered counter](docs/DSi-Music/images/en/theme-diner.png) | ![Pixel art with a yellow play button](docs/DSi-Music/images/en/theme-arcade.png) |

There is a ten-band equalizer with Radio, Cassette, 8-bit and Karaoke modes. You can remap the buttons, choose which upper screens **Y** steps through, and lock the controls when the lid is closed.

| Menu | Equalizer | Search |
| :---: | :---: | :---: |
| ![The X menu in Tape Deck](docs/DSi-Music/images/en/menu-tape.png) | ![Ten bands and presets](docs/DSi-Music/images/en/eq.png) | ![Results appear while you type](docs/DSi-Music/images/keys-soda.png) |

Open **X → Library** and the player finds the music on the card by itself. Press **Y** there to [search by typing](docs/DSi-Music/Keyboard.md#find-a-song-and-save-the-queue).

## A drawer that remembers the song

Tap the pencil on the player to stick a note on the song you hear. The drawer also has a notepad, paint, a picture diary, flipbooks, voice notes and a small desk with a calendar. Whatever you make is kept with the song that was playing. Find it months later, press **A**, and that song plays again.

| Sticky note | Mixtape | Desk |
| :---: | :---: | :---: |
| ![A drawing stuck on the song](docs/DSi-Music/images/en/sticky.png) | ![Side A of a 60 minute tape](docs/DSi-Music/images/en/mixtape.png) | ![Calendar and to-do list](docs/DSi-Music/images/en/desk.png) |

A mixtape really has two sides. The music stops at the end of side A until you press **Y** to turn the tape over.

| Paint | Camera | Songs of the month |
| :---: | :---: | :---: |
| ![A cat drawn with the stylus](docs/DSi-Music/images/en/paint.png) | ![Taking a photo for the diary](docs/DSi-Music/images/en-drawer-camera.png) | ![The five songs played most](docs/DSi-Music/images/en/month.png) |

Everything is saved in the `Drawer` folder as TXT, PNG, GIF, WAV and M3U8, so any computer can open it. [Drawer guide](docs/DSi-Music/Drawer.md#drawer)

### Toys in the bottom drawer

Thirteen things to fiddle with while a song plays. There is no score to beat and no end to reach. Turn a hub of the cassette with the stylus and the song winds along. Set pins in the music box to make your own tune. On the phone from 2004 you can fly a paper plane, and every song gives it a different route. DSi edition only. [Toy guide](docs/DSi-Music/Toys.md#toy-box)

| Cassette | Folding phone | Paper plane |
| :---: | :---: | :---: |
| ![Winding a cassette with a pencil](docs/DSi-Music/images/en/cassette.png) | ![The phone, open](docs/DSi-Music/images/en-toys-phone.png) | ![A paper plane between the roofs](docs/DSi-Music/images/en-toys-plane.png) |

## Read and watch

Music keeps playing while you read a book or look at photos. EPUB, comics, PDF text, DOCX, PPTX and XLSX open on the console, and you can turn it sideways and hold it like a book. Old DivX and Xvid files play as they are, with subtitles from an SRT, ASS or SMI file of the same name.

| EPUB | Photo | Video with subtitles |
| :---: | :---: | :---: |
| ![Alice's Adventures in Wonderland](docs/DSi-Music/images/en/epub.png) | ![Earth from Apollo 17](docs/DSi-Music/images/en/photo.png) | ![A turning Earth with a subtitle](docs/DSi-Music/images/en/video.png) |

Keep video small. 256×192 ran at 25 fps in an emulator, and larger or newer files need the converter in the Windows app. The [media page](docs/DSi-Music/Media.en.md) lists every format and its limits.

## With a PC

### USB audio through a DSpico

Connect a DSi with a [DSpico](https://github.com/LNH-team/dspico) to the PC by USB. Listen to the DSi on the PC, or let the DSi be the speaker of the PC. While it plays the PC's sound it is a remote control too, with the title, cover and lyrics of the song on its screens. [USB guide](docs/DSi-Music/USB.md#english-quick-start)

| Choose a direction | The PC's song on the DSi | A note sent from the PC |
| :---: | :---: | :---: |
| ![The USB menu](docs/DSi-Music/images/en/usb.png) | ![Title, cover, lyrics and buttons](docs/DSi-Music/images/en/usb-song.png) | ![A note open on the screen](docs/DSi-Music/images/en-usb-desk-note.png) |

### Windows app

A player for the music on your PC with the look of the console. It also sends files over Wi-Fi, converts video and books, and opens the drawer of the card.

![The music library](docs/DSi-Music/images/en/pc-library.png)

| Album flow in SilverMix 7 | Sync |
| :---: | :---: |
| ![Covers in a row above the song list](docs/DSi-Music/images/en/pc-flow.png) | ![Comparing the card and the PC](docs/DSi-Music/images/en/pc-sync.png) |

| Lyrics | The drawer on the PC |
| :---: | :---: |
| ![Lyrics on the DS style player](docs/DSi-Music/images/en/pc-lyrics.png) | ![A mixtape with side A and side B](docs/DSi-Music/images/en/pc-drawer.png) |

**Sync** copies only new and changed songs, picks up a song where the other side stopped, and backs up the drawer. It works with the card in the PC or over Wi-Fi. For Wi-Fi the DSi needs a 2.4 GHz network with WPA2 in advanced connection 4–6. [Windows guide](docs/DSi-Music/Desktop.en.md) · [Wi-Fi guide](docs/DSi-Music/WiFi.md#english-quick-start)

## DS Fliptune

The DS has 4 MB of memory, so this edition is built around playing music. It keeps the 25 themes, synced lyrics, favorites, search and resume, and shares the pages of the drawer with the DSi. [DS guide](docs/DSi-Music/DS.md#getting-started-on-a-ds-or-ds-lite)

| Amp 98 | Tape Deck | Metro FM |
| :---: | :---: | :---: |
| ![DS Fliptune in Amp 98](docs/DSi-Music/images/en/ds-classicamp.png) | ![DS Fliptune in Tape Deck](docs/DSi-Music/images/en/ds-tape.png) | ![DS Fliptune in Metro FM](docs/DSi-Music/images/en/ds-metro.png) |

## Troubleshooting

If startup stalls on DSi, hold **L** while launching to try the console SD card. Release **L** when launching from a cartridge. On DS, copy the matching `_dsmusic/codecs/` and `_dsmusic/languages.bin` alongside the updated ROM. See the [release notes](CHANGELOG.md) for the full list of changes.

If something breaks, please [open an issue](https://github.com/auseong325-design/fliptune/issues) with your console, launcher, version and what the screen said. English and Korean are both fine.

## Guides

| Topic | |
|---|---|
| Start | [Quick start](distribution/QuickStart.en.md) · [Guide to the DSi player](docs/DSi-Music/Guide.en.md) · [DS and DS Lite](docs/DSi-Music/DS.md#getting-started-on-a-ds-or-ds-lite) |
| Music | [Music formats](docs/DSi-Music/Formats.md#english) · [Search and playlists](docs/DSi-Music/Keyboard.md#find-a-song-and-save-the-queue) · [Themes](docs/DSi-Music/Themes.en.md) |
| While you listen | [Drawer](docs/DSi-Music/Drawer.md#drawer) · [Toys](docs/DSi-Music/Toys.md#toy-box) · [Books, photos and video](docs/DSi-Music/Media.en.md) |
| With a PC | [Windows app](docs/DSi-Music/Desktop.en.md) · [Wi-Fi](docs/DSi-Music/WiFi.md#english-quick-start) · [USB audio](docs/DSi-Music/USB.md#english-quick-start) |
| Source | [Build and test](BUILD.md) · [Changes](CHANGELOG.md) · [Credits](distribution/CREDITS.md) |

## How I develop Fliptune

I'm a high school student in South Korea, and Fliptune is a personal project I work on to learn more about software development.

I rely heavily on AI coding agents, including Claude and Codex, to write and debug code, research technical questions and draft documentation. I set the direction for Fliptune, design features, test on real hardware and refine the app based on test results and user feedback.

## Source and licenses

The console players are written in C, ARM assembly and Rust, the Windows app in C#. The handheld code is offered under the [RPSL 1.0](LICENSE). The Windows app, fonts and third-party parts have [notices of their own](NOTICE.txt). `Source.zip` in the release holds the complete source with the modified components and build instructions.

The pictures come from the 1.1.0 programs running in an emulator and on Windows, some of them from the console's screen code on a PC. Connected devices are simulated.

Helix DNA Client technology included. Copyright (c) RealNetworks, Inc., 1995-2002. All rights reserved.

Independent homebrew, not affiliated with Nintendo.
