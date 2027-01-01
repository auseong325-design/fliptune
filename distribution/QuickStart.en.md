# DSi Fliptune 1.1.27 quick start

> Helix DNA Client technology included. Copyright (c) RealNetworks, Inc., 1995-2002. All rights reserved.

For conversion (F4) only, install Python 3.12 x64 and run `PC/Install-Converter.cmd` once while online. Keep the PC folder together in a writable location. The player opens Xvid and DivX video up to 352×288. Use Convert (F4) to shrink larger files or those that stutter.

DSi Fliptune is a music player for Nintendo DSi. Besides MP3 and FLAC it plays AAC, Opus, WMA, WebA, QOA, Musepack, MIDI, trackers and sound chip files such as S98 without conversion. DSi mode recognizes 176 music extensions. DS mode recognizes 173 and leaves out MT2, PSF and miniPSF. See `Formats.md` for supported codecs and limits. A single ROM (`roms/dsi_music.nds`) covers normal playback, the Wi-Fi link to a PC and DSpico USB audio. A single Windows x64 program (`DSi-Music.exe`) covers every PC feature. Nothing changes the firmware of your console or cartridge.

> Back up your card to a PC before you start. Keep your existing music, settings and pairing files.

Back up your card. Merge the new `roms/` and `_dsimusic/themes/` folders into the card root, and replace the entire `PC/` folder on Windows. For DS or DS Lite, merge `roms/` and `_dsmusic/` from the DS package. Keep your music, settings, playlists and pairing data.

## Launch environments

| How you launch it | Music, reader and Wi-Fi | USB audio |
|---|---|---|
| DSpico in DSi (TWL) mode | Available | Choose it from PC Link |
| DSi mode from a launcher such as TWiLight Menu++ | Available. The launcher must give access to the card in DSi mode. The 3DS family runs it this way too | Shown only when the DSpico DLDI is identified |
| DS, DS Lite or DS mode | Nearly the same formats via the separate `ds_music.nds` | Unsupported |

For DS and DS Lite use **DS-Music-1.1.27-NTR.zip** from the same release. The rest of this guide covers **DSi Fliptune**.

In DS mode `dsi_music.nds` shows `DS / DS Lite or DS mode. Run this in DSi (TWL) mode.` and stops. Switch the launcher to DSi mode and start it again.

## Choose a package

| File | What it holds | Choose it if |
|---|---|---|
| `DSi-Music-1.1.27.zip` | `SD/` for the card and `PC/` for the Windows program | You are new or want the PC program too |
| `DSi-Music-1.1.27-SD.zip` | Top-level `roms/` and `_dsimusic/` folders, guides and notices | You only need to update the card |
| `Fliptune-1.1.27-Card.zip` | DS and DSi on one card | You share a card across consoles |

For the combined package, merge `roms/`, `_dsimusic/` and `_dsmusic/` into the card root. Use `roms/ds_music.nds` on DS, DS Lite and in DS mode. The packages contain no personal music files, settings or history. When upgrading from 1.0.0, copy the folders from the same ZIP as the ROM. DS needs both `_dsmusic/codecs/` and `_dsmusic/languages.bin`.

**DSi** runs `roms/dsi_music.nds`. The ROM contains 56 additional languages and 13 toys. Copy the 25 themes to `_dsimusic/themes/`.

## First-time setup

1. Extract the ZIP on your PC.
2. Merge just the **`roms/` and `_dsimusic/` folders** into the root of a FAT32 card. They are inside `SD/` in the full ZIP and at the top level of the SD-only ZIP. Keep any existing folders.
3. Check that the card has `roms/dsi_music.nds` and 25 theme folders under `_dsimusic/themes/`. Each theme folder holds a `theme.ini` and a `theme.pak`.
4. Put some music files, such as MP3 or FLAC, in any folder, for example `Music/`.
5. Keep `PC/DSi-Music.exe` from the full ZIP on your Windows PC. Do not copy it to the card.
6. Launch `roms/dsi_music.nds` on the DSi in **DSi (TWL) mode**. Pick a folder and track with the D-pad and press A.

**If you never see the logo**, record any stage number and wording. On the console SD, hold **L** as the player starts to skip the slot and transfer SD data using the CPU. Release L on a slot-card launch. After any removal during an SD transfer, power off before reseating the card and starting again. DS mode requires `ds_music.nds` and a launcher providing storage access.

```text
Card root
├─ roms
│  └─ dsi_music.nds
├─ _dsimusic
│  └─ themes
│     └─ 25 theme folders
└─ Music
   └─ Favourite song.flac
```

The logo and the version show for a moment, then the file list opens. Any button skips the logo. There is no USB question at launch. Turn on USB audio from PC Link when you need it.

Settings and themes stay on the drive the player was launched from. A homebrew menu on the internal SD uses the internal SD first, and a cartridge launch uses the cartridge first. The other drive is used only if the first cannot be opened. Keep `_dsimusic/` on the card you launch the player from.

## Updating from 0.54

Replace `roms/dsi_music.nds` on the card and the PC program. Keep the theme folders, settings and music. The `Drawer/` folder appears at the root of the card when you save the first page.

## Updating from 0.53

1. Back up `roms/dsi_music.nds` and any themes you edited to your PC.
2. Replace the ROM with `roms/dsi_music.nds` from the new ZIP.
3. Copy the new theme folders `_dsimusic/themes/folder/`, `soda/`, `orbit/`, `ipod/`, `itunes/`, `classicamp/`, `luna/` and `diner/`. If you never edited the stock themes, you can overwrite the whole `_dsimusic/themes/` folder instead.
4. Leave `_dsimusic.cfg`, the `_dsimusic/` folder with your library, favorites and history, and your music as they are. Keep `_dsimusic/wifi/`, which holds your Wi-Fi pairing. The same Windows account needs no new pairing.
5. Update the PC program as well. It still connects to a 0.53 player, but dragging the seek bar or volume then moves in 10-second or single steps.

Older Wi-Fi or USB ROMs can stay on the card as backups. The new ROM opens every mode. Theme sync is off when the PC is connected to an old Wi-Fi-only build.

## Basic controls

| Where | What to do |
|---|---|
| Player | A plays or pauses, B opens Files, Up and Down change volume, Left and Right seek ten seconds |
| Changing tracks | Tap L or R for the previous or next track. Hold for about half a second to seek |
| Menus and settings | X opens the current menu, START opens settings |
| Upper screen | During playback, Y cycles through the cover, lyrics, diagnostics and spectrum views you enabled |
| Screens and lock | Tap SELECT to turn the screens off or on. Hold it for about a second to lock or unlock controls |
| Exit | Unlock, release all keys, then press START and SELECT together |

On first launch, choose your language. English is highlighted by default. Updates keep your selection. Open **Settings → Language** at the card root on DS or DS Lite, or **Settings → Input → Language** on DSi. On first use, **START → X → X** takes you to the Input tab on DSi.

Tap the arrows beside the current language or press **Left/Right** to switch. Tap the name or press **A** for all 58 choices, sorted by their native names. **Y** also opens the list on DSi. In the list, up/down moves one row and left/right moves six. Press **A** to apply or **B** to cancel.

On DS, tap **≡** or the folder name to open the menu. Tap Search, use **▲▼** beside the search field to pick a result and tap Play. **SELECT + Up** also searches the current folder. Other actions include queue, locate song, lyrics, spectrum, mute/restore, sleep timer and Select tracks. Press **SELECT + B** to go to the card root. While selecting tracks, you can also tap **≡ → Memory card**. Update `_dsmusic/languages.bin` and `_dsmusic/codecs/` from the same ZIP as the ROM.

Changing the interface leaves song titles, lyrics and filenames intact. Additional languages include machine-assisted translations. Technical terms, dates and lettering in pictures may remain in English. A failed switch retains the previous selection. At startup, missing data falls back to a built-in language. On DSi, check the path to `roms/dsi_music.nds`. The PC app has its own selector for the same 58 languages.

Press **X** during search or playlist naming to cycle through Korean, English and the extra pages for the selected language. Search for `Café` with `cafe`, or type hiragana to find katakana. Both Chinese menus allow searches by the main Mandarin reading in pinyin or zhuyin, including initials. The keyboard does not convert those spellings into Chinese characters.

## DS and DSi playlists and cover art

- On DSi press X in a folder or the library and choose Select tracks. Mark songs with A or the stylus. Press X again for playback, queue, Save M3U8 or Add to playlist. The selection survives folder changes.
- Open Selection, focus a track and choose X → Reorder. Move it with the D-pad. A keeps the move, B undoes it. Save your edits with Save M3U8. Under Music library → Playlists press X to create, edit, rename or move a list to the bin. Editing an imported list creates a new copy.
- On DS tap the title bar and choose Select tracks. Pick songs with A or the stylus. Open the title menu again or press SELECT to play or save. Use Playlists to append to an existing M3U8. DS automatically numbers lists in /_dsimusic/. Open the same card in the DSi edition to edit the order and name.
- DSi lets you choose JPG or PNG artwork from X → Cover. When the album tag is missing you can set a folder cover. On DS play a song, highlight an image and use the title menu to pick the song or album cover. Use Reset cover to undo a choice. Both editions remember the picture path in /_dsimusic/sleeves/ and leave the music untouched.
- FLAC handling now covers multiple pictures, embedded comment art and reduced previews of common progressive JPEG files.

## Find a song and save a playlist on DSi

Choose **X → Library**. The first visit looks for music on the card by itself. Press **Y** in the library to type. The top screen shows up to six matches. Press **START** for the full list, then **A** to play. **X** switches keyboards, **Y** deletes, and **L** or **R** moves the cursor.

To save the current order, choose **Queue → X → Save M3U8**. Enter a name, check the filename and first four tracks on the top screen, then press **START**. A blank name gets a number. If the name is taken, edit it and try again. Find your list under **Library → Playlists**.

Use the arrows under **START → Display → Saver** to pick Digital, Track, Analog, Vinyl, Night or Cassette. The tape winds onto the right reel as the track plays. Tap the name or press A to preview. Tap or press A to return. Press X while unlocked to disable the saver.

## Notes and drawings

- **A note on a song** Tap the pencil beside the song title on the player. Write with the stylus or type.
- **Open the drawer** Press Right in the right column of the X menu for its second page and choose **Drawer**. It has notes, paint, a picture diary, flipbooks, mixtapes, voice notes, photo booth and a calendar.
- **The song from back then** Press **A** on a page you took out of the drawer to hear what was playing when you made it.
- **Music while you write** Hold R, or L if you are left-handed, and use the D-pad, A, X and Y.
- **Edit text on the card** Select a TXT, MD, LRC, SRT, CSV or M3U8 file and choose **X → Edit text**.
- **Add a photo** In the diary, paint, flipbooks, notes and sticky notes, take a picture with the camera or choose one from the card.
- **Read a QR code** It is under **Tools** in the drawer. It shows the text of a code and saves it as a note. It opens no address and joins no Wi-Fi network.
- **Songs of the month** Also under **Tools**. Turn on **Counting**, and from then on it shows what you played most in each month.

Pages are saved in the `Drawer/` folder as TXT, PNG, WAV and M3U8. F7 on the PC shows them and makes a backup. The alarm rings only while the player is running.

## Taking out the toys

Press **Toys** on the first page of the drawer to open the bottom drawer. It holds thirteen toys, such as a cassette, a phone and a music box. Two phones share one place: **START** changes between the folding one and the one whose screen lies down.

1. Tap a toy to pick it up, or choose it with the D-pad and press A.
2. Follow the three lines on the upper screen with stylus and buttons. Turning the cassette or the CD winds the song you hear.
3. Press **B** to put it down. For the key ring only, hold B for about half a second. In the box, B goes back to the drawer.

**START** has what each toy can do, and the sound and the floor. Tunes made with the music box are saved as TXT in `Drawer/Musicbox/`.

## The music box in the Credits Room

On DSi, press **START** and choose **Settings → Device → Credits Room**. The credits appear above the stage while the music box from the opening plays “A Light Left On” once. Wind the key to open the lid or play again after the last note.

| Action | Touch | Buttons |
|---|---|---|
| Play or pause | Tap the brass cylinder | A |
| Wind the spring | Move the left key up and down | Up |
| Open or close the lid | Tap the lid or its brass clasp | X |
| Find a passage | Slide the cylinder up or down | Y starts over |
| Play notes by hand | Brush the six silver teeth | |
| Turn the box | Drag the floor left or right | L or R |
| Read the credits | Wait for the next page | Left or right |
| Return to Settings | Tap the lower left corner | B or START |

Closing the console suspends the box. Returning to Settings resumes only a track that was playing on entry. End any PC speaker or remote session first.

**DS and DS Lite** have a small music box under **Settings → Credits Room** at the card root. Both screens carry the scrolling credits. The DS arrangement keeps the melody and pares back the lower part. Tap the box or press **A** to pause or resume. Drag the bar to seek, or press left/right for five-second steps. Up/down changes volume. **Y** restarts and **B** or **START** returns to Settings.

## Changing the theme on the DSi

1. From the player press **START → X → A**.
2. Move with the D-pad to preview each theme on the upper screen. Nine themes fit on a page, so the 25 themes span three pages.
3. Press A or tap a cover to apply it. Press B or X to cancel and keep your current theme.

**Upgrading from 0.54.0-alpha.2** Replace the ROM and PC app, then add `ipod`, `itunes`, `classicamp`, `luna` and `diner` under `_dsimusic/themes/`. Keep your music and settings.

Tap **MENU** during playback. Spin the wheel to highlight an item on the upper screen and press the center to open it. Choose **Music → All tracks** or **Up Next**, turn to a song and press the center to play. MENU goes back one level. Use X for file actions and queue editing.

**Wheel Classic** Turn the wheel to adjust volume. Tap the center to switch to seeking, turn the wheel and lift the stylus to jump by the displayed number of seconds. Tap the center again to return to volume. Tap the top for Menu, the bottom for play or pause, and the sides for previous or next.

**SilverMix 7** Choose the skin with F6 on Windows and press F1. Select an album with its cover or the scrollbar, then click the center cover to play. Ctrl+L switches layouts.

0.54 adds three phone-inspired themes: **Folder Sky**, **Soda Beach** and **Orbit Black**.

## Using the PC program

Open `DSi-Music.exe` on Windows x64. The basic player needs no installation or sign-in. Click the language button at the top of the window to search all 58 languages by local name, English name or code. Windows saves its choice separately.

| Key | Tab | What it does |
|---|---|---|
| F1 | PC Music | Plays MP3 and FLAC on the PC. Add files with Ctrl+O, a folder with Ctrl+Shift+O, or drop them in |
| F2 | Send | Sends files from the PC to the DSi |
| F3 | Receive | Browses the DSi folders, downloads files and plays tracks on the DSi |
| F4 | Convert | Prepares video, pictures and documents that the DSi cannot open directly |
| F5 | Connect | Handles Wi-Fi pairing and the listener, DSpico USB audio, sync with the card and sending the song you hear |
| F6 | Skins | Applies the 25 themes on the PC and on the DSi |
| F7 | Drawer | Shows the notes and pictures on the card, edits text and makes a backup |

### Two layouts and zoom

- Press **Ctrl+L** or click **Library view** or **DS view** in the title bar. The library view gives the track list more room. The DS view stacks two screens like the handheld. Playback continues.
- Choose **Auto** or 75, 90, 100, 110, 125 or 150% from the magnifier menu. **Ctrl++** and **Ctrl+−** change one step and **Ctrl+0** returns to automatic sizing.
- Click or drag the seek bar and volume slider. The DS view has a seek bar on both screens. Live USB input cannot be scrubbed and only has volume.
- Click **Mini player** in the title bar or press **Ctrl+M**. Click **Expand**, press **Ctrl+M** again or press **Esc** to restore the previous window size or maximized state. In a narrow window, look for the small window icon in place of the Expand label.

### PC music library

- **Ctrl+Y** shows lyrics and **Ctrl+Shift+Y** puts them on the desktop. **Menu ▼** on the player has track notices and a sleep timer. Click the display to change between bars, waveform, level meters and the skin’s picture.
- **Ctrl+F** searches titles, artists, albums, file names and folders. Click × in the search box to see the full list again.
- Click a column heading to sort and click it again to reverse the order. **#** restores the original order.
- **Load playlist** reads M3U and M3U8. **Ctrl+S** saves M3U8. The library holds up to 5,000 tracks.
- Once connected over Wi-Fi, **Send selected now** or **Ctrl+Shift+S** sends just the selected tracks to the DSi.

### Choosing a skin on the PC

- In **F6**, click a cover once or move to it with the arrow keys. The PC theme changes and is saved at once. The cover with a check mark is the current theme.
- While connected over Wi-Fi, **Apply to DSi** applies the PC theme on the console too. **Use DSi skin** saves the console's current theme on the PC. You can also keep different looks on each.
- Button sounds and motion can be switched off separately on the PC.

### Keep card and PC the same

1. Put the card in the PC or connect over Wi-Fi, and open **F5 → Sync**. For Wi-Fi choose **DSi · Wi-Fi** at the top.
2. Choose the music for the card with **+ Folder** or **+ Playlist**.
3. Press **Compare**, check how many songs are new or changed, and press **Sync**. They go into `music/` on the card.

- **Go on** plays on the PC from where the DSi stopped. **To the DSi** hands over the song you are hearing on the PC, with its position.
- **Back up** under **Drawer** fetches only new notes, drawings and recordings.
- With **Remove gone songs** on, songs you removed from the list on the PC move to `_dsimusic/trash/` on the card. They are not deleted.

## Connecting to a PC over Wi-Fi

### One-time setup

1. Register your router on the DSi. The network must be **2.4 GHz WPA2-PSK (AES)** with DHCP. In DSi System Settings choose **Internet → Connection Settings → Advanced Setup → an empty connection 4, 5 or 6 → WPS → Push-button**, then press the WPS button on the router. Run the connection test on the console.

Use **DSi-Music.exe 1.1.27** on Windows and **DSi Fliptune 1.1.27**. The initial player installation still requires copying the player and themes to your card. Once installed, you can leave the card in the DSi while pairing. Wi-Fi requires DSi mode.

1. Set up a 2.4 GHz WPA2-PSK (AES) router in DSi Advanced Setup slots 4–6. Connect the PC to the same LAN. On Windows, choose **Connect (F5) → Wi-Fi link**, select the private network and click **QR / PIN**.
2. From Files, press **X → Y** to open PC Link, then **X** once more. Draw freely inside the box until the bar fills. This supplies randomness for the first connection. The drawing is never saved to a file.
3. Press **A** to scan and **X** to switch between the outer and inner cameras. Press **Y** before or during scanning to use PIN without a camera.
4. For PIN, select the PC address and press **A**. If it is missing, use **Y** to enter the PC IP address. Enter all six digits from the PC, including leading zeroes. Use touch or the D-pad and **A**, **X** to erase and **OK** or **START** to confirm.
5. Click **Codes match** on the PC only when the two screens agree and your DSi is waiting for approval. The invitation lasts two minutes, with up to 45 seconds to confirm. Start again after three mistakes or a timeout. Existing files are left intact.
6. Next time use the same Windows account, click **Start listener** and press **X → Y → A** on the DSi. You can still pair or check the SD card using a reader.

**Optional SD pairing**

To use an SD reader, insert the card in your PC. In the PC program open **Connect (F5) → Wi-Fi link → Pair / check SD** and choose the card root. When it finishes, eject the card safely and put it back in the DSi.

A card already paired on the same Windows account needs no new pairing. If you use both a DSpico and the internal SD, pair the card the player reads its settings from, which is the card you launch it from.

WEP, open networks, WPA, TKIP and WPA3-only networks do not work. Avoid guest networks and settings that block devices from talking to each other.

### Each time you connect

1. Connect the PC to the same router as the DSi.
2. In the PC program choose **Connect → Wi-Fi link → Refresh**, pick the address and click **Start listener**. If the firewall asks, allow access only on a trusted private network.
3. Launch the player on the DSi and press **X → Y → A** from Files or the player. Start from Files if you reassigned X during playback.
4. If the DSi cannot find the PC, press Y on the search screen and enter the address shown on the PC.
5. When you are done, press B on the DSi and click **Stop listener** on the PC.

### What you can do once connected

- **Send (F2)** Drop files in and click **Send all** or **Send selected**. With automatic sorting, files go to `music`, `photo`, `video`, `books`, `documents` or `inbox` by file type.
- **Receive (F3)** Open a card folder, pick files and click **Download**. They are saved to `Downloads/DSi Music/` in your user folder by default.
- **Pick songs from the PC** Select a track in Receive and click **Play on DSi** or **Queue on DSi**.
- **Control playback from the PC** Choose **Wi-Fi** as the **Playback source** to skip tracks, play or pause, use the seek bar and volume, and set repeat and shuffle. The sound comes from the DSi.
- **Sync** **F5 → Sync** sends only the music that changed and backs up the drawer. The player on the DSi has to be 1.0 or later too.
- **Control the PC from the DSi** Turn on sending under **F5 → Now playing** on the PC and press **X PC remote** on the DSi. It shows and skips the songs you hear on the PC. The sound stays on the PC.

Each file must be smaller than 2 GiB, and up to 512 files can be queued. Music pauses during a transfer and then resumes. Files with the same name are never overwritten. Do not remove the card or turn off the console before a transfer finishes.

The `_dsimusic/wifi/` folder on your card holds your personal pairing. Do not share it or copy it to another card.

## DSpico USB audio

Connect the DSpico to the PC with a USB data cable to send sound either way. **Plug USB-C headphones into the PC.** The cartridge cannot drive headphones directly or expose the microSD card as USB storage. Only one direction works at a time.

The USB page appears only when the player was launched through the DSpico DLDI. It stays hidden for other cartridges and internal SD launches.

1. **To send DSi sound to the PC, start a track first.** Close any document or video.
2. Press **X → Y** in Files to open PC Link. When **Y USB** appears at the bottom, press **Y**.
3. Choose a direction with **↑↓** and press **A**, or tap the selected row again. There is no time limit.
4. When the console shows **Waiting for the PC**, connect the DSpico's USB port to the PC with a data cable.
5. Start at a low volume.
6. To finish, stop listening on the PC and press **B** on the DSi. Unplug the cable after **Released. Safe to unplug.** appears.

| Menu | Direction | How to use it |
|---|---|---|
| **Send DSi sound to the PC** · internal SD track | Internal SD to PC headphones | Your queue keeps playing, and L and R skip tracks. On the PC open **Connect → USB audio**, choose the output and click **Monitor on PC**. **Play on connect** is on by default and does this for you |
| **Send DSi sound to the PC** · cartridge track | One cartridge track to PC headphones | The playing track is buffered in memory and repeats. Up to about 7.5 MiB, depending on free memory. Music keeps playing while it loads, and B cancels |
| **Play PC sound on the DSi** | PC sound to the DSi | Choose **DSi Music Speaker** as the Windows sound output. Listen on the DSi speaker or its headphone jack. Your music waits where it stopped. Volume starts at 25%. Meanwhile the DSi is a remote control for the PC: L and R skip tracks, START plays or pauses, Up, Down and the volume buttons set the PC volume and A mutes |

- PC Link stays on screen while the DSi sends its sound to the PC. A plays or pauses, Up and Down set volume and Left and Right seek ten seconds from that page. The console stays quiet while it sends. Press Y to hear it there as well.
- While you listen to the PC, its volume and the DSi volume move as one. With the lid closed the sound goes on and L and R skip tracks. Turn on **Lid lock** in Settings if you do not want that. The DSi screens go off when the PC sleeps, and any button turns them on. If the PC does not handle the device well, set the third row of the USB menu to **Remote: off** for the plain speaker of earlier versions.
- **To see the PC's song on the DSi** turn on **F5 → Now playing → Send what I'm playing to the DSi** in the PC program. It is off at first. Title, cover and lyrics appear when the third row of the USB menu says **Remote and song info**. Nothing is sent to the internet.
- While you listen to the PC, **Tone** has an equalizer, sound modes and the delay, and **X** opens the drawer. If the player was started from the cartridge, sticky notes you write meanwhile go onto the card when you end the connection. **They are lost if you turn the power off before that.** Release with B and wait for **Notes put into the drawer**.
- To change direction, release with B and choose again. No power cycle is needed.
- Do not use Wi-Fi while USB audio is running. Until you release USB, the player opens no files on the cartridge and saves no settings stored there.
- While **Releasing USB** is shown, leave the cable in.
- When you are done, switch the Windows sound output back to your usual device.

### When USB does not work

| On the DSi | What to do |
|---|---|
| **Waiting for the PC** | Use a data cable rather than a charge-only one, and try another USB port on the PC. |
| **Reconnecting to the PC · Automatic retry** | The player retries up to three times on its own. Wait. |
| **The PC did not recognize it** | Unplug and replug the cable, or try another port and a data cable. |
| **PC asleep or cable out** | Wake the PC or reconnect the cable to continue. |
| **USB session lost** | Press A to retry or B to release. If **A console timer is in use** appears after Wi-Fi, release with B and relaunch the player. |
| **No more USB starts** | The cartridge can start USB three times per power-on. Release with B, unplug the cable, then power the console off and on. |
| **The cartridge is silent** | Unplug the USB cable first, then power the console off and on. Internal SD music keeps playing meanwhile. |

A drive called `RPI-RP2` on the PC is the DSpico bootloader. Copy nothing to it, eject it safely and disconnect the cable.

## Reporting a problem

When you report a problem, include the console model, launcher, version, the steps and any on-screen message.

## Hardware checklist

Tick each item you confirm. If something fails, note the step and what the screen showed. It makes the cause much easier to find.

### Setup

- [ ] The card is backed up on a PC
- [ ] The card has `roms/dsi_music.nds` and 25 theme folders
- [ ] Existing `_dsimusic.cfg`, `_dsimusic/` and music are still there
- [ ] The player opens in DSi mode and goes straight to the file list
- [ ] You noted the launcher used, such as DSpico or TWiLight Menu++

### Playback

- [ ] An MP3 plays from start to finish without dropouts
- [ ] A FLAC plays from start to finish without dropouts
- [ ] Volume, ten-second seek and previous and next track work
- [ ] Music keeps playing with the lid closed
- [ ] After a restart the last track returns, paused
- [ ] The new themes can be chosen on the DSi, and B brings back the original theme

### Drawer

- [ ] The pencil sticks a note on a song, and it shows again the next time the song plays
- [ ] Typing in Notes with both keypads works and the text is saved
- [ ] Lines in Paint do not break and the music keeps playing
- [ ] A recording plays, and the music comes back afterwards
- [ ] The camera takes a photo for the booth. If it does not start, write down the number on the screen
- [ ] A mixtape stops after side A, and Y plays side B
- [ ] The alarm rings. Note whether you hear it with the lid closed
- [ ] The pages are still there after turning the console off and on
- [ ] A photo from the camera goes onto a diary page and a note
- [ ] Read a QR code reads one from a screen or from paper
- [ ] With Counting on, a song heard for more than 30 seconds appears in Songs of the month

### Toys

- [ ] The bottom drawer opens, and each of the thirteen can be picked up and put down
- [ ] The music does not break off while you play with them
- [ ] Turning the cassette moves the position of the song
- [ ] The folding phone keeps its direction after opening and closing it many times
- [ ] The lying-screen phone fetches its game, the paper plane flies, and the best score is still there after a restart
- [ ] The rainbow spring does not get stuck when an end is pushed down or set over
- [ ] The pinwheel turns when you blow at the microphone
- [ ] A photo from the film camera goes into the drawer
- [ ] A tune made with the music box is still there after a restart

### PC program

- [ ] `DSi-Music.exe` opens and each tab from F1 to F7 opens
- [ ] MP3 and FLAC play in PC Music
- [ ] Ctrl+L switches between the library and DS views and the track keeps playing
- [ ] Dragging the seek bar and volume works
- [ ] 75–150% zoom and Auto apply
- [ ] Ctrl+M opens the mini player and pressing it again restores the window
- [ ] One click on a cover in F6 changes the skin, and it is still there after a restart
- [ ] F7 shows the notes and pictures on the card and makes a backup folder
- [ ] After syncing one folder under F5 → Sync, comparing again finds nothing to send
- [ ] A song stopped on the DSi goes on from there on the PC

### Wi-Fi

- [ ] The router is registered by WPS in DSi Advanced Setup 4–6 and the connection test passes
- [ ] I have paired the DSi by QR, PIN or SD card
- [ ] After Start listener on the PC, X → Y → A on the DSi connects
- [ ] When discovery fails, entering the address with Y connects
- [ ] A file sent from the PC opens on the card
- [ ] A file received from the DSi arrives on the PC
- [ ] A track chosen on the PC plays on the DSi, and the seek bar and volume jump straight to the chosen value
- [ ] Apply to DSi and Use DSi skin move the theme both ways
- [ ] Touching the lower screen while connected does not flicker
- [ ] Sync works over Wi-Fi, and goes on after it was interrupted
- [ ] X PC remote shows the PC's song, and L, R and START control it
- [ ] B on the DSi and Stop listener on the PC end the session cleanly

### DSpico USB

- [ ] Launched from a DSpico, the X → Y page shows Y USB
- [ ] With an internal SD track playing, Send DSi sound to the PC plays through the PC headphones after the cable is connected
- [ ] With a cartridge track playing, the same option buffers it and repeats it through the PC headphones
- [ ] Play PC sound on the DSi plays PC sound on the DSi speaker or headphones
- [ ] The first connection with the remote on starts quietly and shows a clock and a spectrum
- [ ] L, R and START each act once in a PC music app, also after a pause of more than ten seconds
- [ ] The Windows volume slider, Up/Down and the volume buttons of the DSi move together
- [ ] With the lid closed L and R skip tracks, and opening it does not interrupt the sound
- [ ] The DSi screens go off when the PC sleeps, and sound returns after it wakes
- [ ] With Now playing on, the DSi shows title, cover and lyrics
- [ ] A note from the PC opens on the DSi and stays in the drawer
- [ ] Started from the cartridge, the toys open during a connection, and notes written meanwhile are in the drawer after the release
- [ ] With Remote: off, the PC sees the same speaker as before
- [ ] B shows the release confirmation, and you can then choose the other direction
- [ ] A late or repeated cable connection is still recognized
