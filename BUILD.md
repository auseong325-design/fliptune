# DSi Fliptune 빌드와 검증 · Building and testing

[한국어](README.ko.md) · [English](README.md) · [구성 요소와 고지 / Credits](distribution/CREDITS.md)

이미 빌드한 파일은 [릴리스](https://github.com/auseong325-design/fliptune/releases/tag/v1.1.27)에 있습니다. 사용자는 개발 도구를 설치하지 않아도 됩니다. 이 문서는 플레이어와 Windows 앱을 직접 만들 때 사용하세요.

The [release](https://github.com/auseong325-design/fliptune/releases/tag/v1.1.27) contains ready-to-run files. These steps are for building from source. Use a clean checkout in a short path without spaces, such as `C:\src\dsimusic`. Run PowerShell commands from its root.

## 구성 · Components

```mermaid
flowchart LR
  R["Rust · queue, state, readers"] --> A["DSi ARM9 · C, assembly and Rust"]
  R -->|"Queue"| D["DS ARM9 · music, DPG and 25 skins"]
  D --> DS["ds_music.nds · NTR + DLDI"]
  C["Audio and video decoders"] --> A
  A --> S["ARM7 · SPU"]
  A --> N["dsi_music.nds"]
  T["Twenty-five theme packs"] --> SD["SD package"]
  N --> SD
  T --> P["DSi-Music.exe"]
  E["Python conversion engine"] --> P
  P <-->|"Local Wi-Fi"| A
  A <-->|"DSpico USB audio"| P
```

- `player/` contains the TWL program, codecs, theme generators, checked-in bitmaps and test harnesses. `player/rust/queue/` builds a static library for ARMv5TE. `player/experiments/usb/` and `player/experiments/wifi/` contribute to the standard build.
- `tools/desktop/` is the Windows application. It uses the transport code in `tools/wifi/` and `tools/usb-audio/`. `scripts/prepare_media.py` and `scripts/prepare_documents.py` run in a separate converter.
- `artifacts/music/` is the output directory. The build, test and ZIP commands below do not install to a physical card. Keep the output folder out of Git.

## 1. 본체 · Handheld

검증 환경은 Windows x64와 WSL의 `Ubuntu` 배포판입니다. WSL에서 [Wonderful](https://wonderful.asie.pl/wiki/doku.php?id=getting_started)을 `/opt/wonderful`에 설치하고 rustup을 준비한 뒤 아래를 실행하세요.

Use Ubuntu in WSL, with Git, curl, bzip2, make, GCC/G++, CMake, FFmpeg/ffprobe, Python 3, NumPy and Pillow. The test environment used Ubuntu 26.04, FFmpeg 8.0.1, NumPy 2.5.3 and Pillow 12.3.0. For ARM user-mode tests, put `qemu-arm` on PATH or export `QEMU` with its full path. The logs mark optional skipped tests.

```bash
# WSL, in the checkout
bash scripts/setup_toolchain.sh
rustup toolchain install nightly-2026-12-04 --component rust-src --component clippy
```

Compare the installed packages with [the recorded toolchain](tools/toolchain-packages.lock.txt) for byte comparisons. The setup script requests the repository versions. The tested BlocksDS package is 1.23.0-1. The first build fetches Rust dependencies and verifies [Mbed TLS 3.6.8](scripts/wifi_tls.sh) against a pinned SHA-256 digest.

```powershell
python -X utf8 scripts/workspace.py check
python -X utf8 scripts/workspace.py build
python -X utf8 scripts/workspace.py stage
python -X utf8 scripts/workspace.py reproduce
```

Windows uses `wsl.exe -d Ubuntu`. On Linux, run the same handheld commands with `python3`. `build` runs host tests and ROM checks. `stage` creates the card-only ZIP. `reproduce` uses a Git checkout and compares the ROM, 50 theme files and two manifests against a rebuild from HEAD. Optional stress fixtures come from `player/tools/make_listening_tests.sh` and `player/tools/make_perf_tests.sh`.

### DSi 언어와 장난감 · Languages and toys

DSi판은 `roms/dsi_music.nds`에 추가 언어 56개와 장난감 13종에 필요한 리소스 파일(`.toy`) 14개를 넣습니다. 설치할 때는 ROM과 함께 `_dsimusic/themes/`를 복사합니다.

재빌드한 ROM의 해시가 일정하도록 `ndstool`에 `lang`, `toys` 순서로 폴더를 전달합니다.

The DSi ROM includes all language and toy packs. The build passes `lang` and `toys` to `ndstool` in that order so that filesystem enumeration cannot change the directory IDs or the ROM digest. The card archive contains one ROM per mode. Normal builds use the checked-in fonts, keyboard layouts and translations. See [the locale notes](player/lang/README.md) to regenerate or review them.

With TWiLight Menu++ 27.15.1 on a 32 GB image and a locked ARM7, we reproduced an intermittent ARM9 abort on the menu's “Now Saving…” screen, before the player started. The short launch path worked under the same conditions. The result also depended on the emulated clock and the menu settings file. This is a fallback for affected setups. The normal installer still updates `roms/dsi_music.nds`.

The host UI tests visit all 58 languages in all 25 themes, including text entry and screen savers. In WSL, exercise the additional emulated device cases with the commands below.

```bash
bash scripts/test_melonds.sh startup
bash scripts/test_melonds.sh languages
bash scripts/test_melonds.sh mic
```

`startup` simulates card hand-offs and four interrupted SD commands on disposable storage. Its temporary emulator hook sets the removal bit while the detect bit stays high. `languages` switches languages during playback and checks the saved selection after reboot. `mic` records with the normal codec, alternate interrupt paths and a simulated failed start. The launcher tests below exercise a separate path. These runs do not recreate a physical microphone or a complete homebrew entry chain.

### DS / DS Lite · DS Fliptune

DS판은 `player/ntr/`에서 별도로 빌드합니다. 위의 도구를 설치한 뒤 WSL에서 아래를 실행하세요. `bash scripts/build_ds.sh`는 일반 DSi판이나 Windows 앱을 다시 빌드하지 않습니다. 생성물은 `artifacts/music/ds/ds_music.nds`와 `ds_music.sha256`입니다. 메뉴와 글꼴을 바꿀 때는 [DS 언어 자료](player/lang/README.md#ds-and-ds-lite)도 갱신하세요. [사용법](docs/DSi-Music/DS.md)에서 설치와 조작법을 확인하세요.

Build the NTR target with GNU Make 4.3 or later in WSL. Prepare the Rust dependencies once before the offline build. The DS player shares its queue and some codec sources with the DSi player. It has separate ARM7 and ARM9 targets, mixer tables, linker maps and card settings.

```bash
cargo +nightly-2026-12-04 fetch --locked --manifest-path player/rust/queue/Cargo.toml
cargo +nightly-2026-12-04 build -Z build-std=core --locked --release --target armv5te-none-eabi --manifest-path player/rust/queue/Cargo.toml --target-dir player/ntr/build/rust
python3 player/ntr/tools/locales.py
bash scripts/build_ds.sh
bash scripts/test_ds.sh host
python3 -X utf8 scripts/workspace.py stage-ds
```

DS와 DSi용 오디오 형식 시험은 WSL에서 각각 실행할 수 있습니다. 기종별 합성 주파수와 Rust 형식 목록을 적용하며 두 빌드의 출력과 시험 입력을 분리합니다. `SUITES="web hvl"`처럼 일부 형식만 골라도 됩니다. 실기 속도와 메모리 사용량은 별도로 확인하세요.

Both host suites build optimized and sanitizer decoders. Install NumPy, FFmpeg with libopenmpt, and the development tools above. QEMU and an ARM Linux compiler enable the ARM comparisons. Optional reference encoders and locally supplied samples are only used in tests. The summary reports omitted cases separately. The longer melonDS run also exercises rapid switching and a 16-channel HVL under UI load.

```bash
FORMAT_JOBS=4 make -C player/tests/formats -j4 check-ntr
FORMAT_JOBS=4 make -C player/tests/formats -j4 check-twl
NTR_LONG_TESTS=1 bash scripts/test_ds.sh
```

`stage-ds` creates `artifacts/music/DS-Music-1.1.27-NTR.zip` with the ROM, its matching `_dsmusic/languages.bin`, decoder files, themes, quick start, illustrated guide and third-party notices. You can run it without the DSi or desktop build. Run `python3 -X utf8 scripts/workspace.py check` to verify the current outputs. No cartridge driver is distributed. The launcher supplies one at boot.

The build checks the DS-only unit code, header CRC, six banner titles, memory layout, embedded notices and link map. The host run compares complete and partial screen rendering, with an optional ARMv5TE comparison using QEMU. For the native DS emulator suite, point `MELONDS_SOURCE` at a local Git checkout containing melonDS commit `068ef39083b4983819ee4ee25c748ff4be59f049`. The test uses generated audio and a temporary DLDI card. The full suite boots every language, searches and plays a track, saves multilingual text in the drawer and checks language recovery. Set `NTR_LONG_TESTS=1` for the 15-minute sleep timer and four button timings during codec changes.

```bash
export MELONDS_SOURCE=/path/to/melonDS
bash scripts/test_ds.sh emulator
```

To regenerate the launcher art and filter tables, run `python3 player/tools/make_icon.py` (both launcher tiles), `python3 player/tools/brand/make_opening.py` (the opening picture) and `python3 player/ntr/tools/gen_src_tables_ntr.py` from the checkout root. Rebuild the NTR ROM after changing an input.

### 크레딧 룸과 통합 카드 · Credits Room and a shared card

DSi판의 기기 설정에서 크레딧 룸을 엽니다. 오르골의 황동 걸쇠는 뚜껑과 별도로 회전하고 아래 고리에 맞물립니다. 빌드는 화면·음색 자료와 생성 헤더를 소스에 대조합니다. 원곡이나 모형을 수정했을 때만 첫 명령으로 다시 생성하세요.

Run the first command only after editing the DSi stage, score or instrument. The normal build compares both generated files against their sources. The main ARM9 section of each DSi ROM holds the scene. The DS build has no dependency on these files.

The DSi boot path loads ARM9i at 0x02400000 before relocating it. `scripts/check_rom.py` keeps the temporary image below the boot parameter area using a ceiling of 0x027f0000. The SDK also copies launcher arguments to `__twl_end__` before relocating ARM9i. `scripts/check_arm9_memory.py` checks that earlier boundary and the 1 KiB alignment of the 256 KiB audio FIFO in TWL BSS. The queue and tracker objects use main ARM9 to leave room in the temporary image. `bash scripts/test_melonds.sh startup` compares the relocated bytes against the DSi ROM with different launcher arguments.

```sh
python3 player/tools/brand/curtain.py
python3 player/tools/brand/curtain.py --check
bash scripts/test_melonds.sh credits
# After both build_player.sh and build_ds.sh
python3 scripts/workspace.py stage-card
FLIPTUNE_INSTALL=Card bash scripts/test_melonds.sh twilight
FLIPTUNE_INSTALL=Card FLIPTUNE_MENU_LOCKED=1 bash scripts/test_melonds.sh twilight
```

The menu runs use the local launcher paths in `TWL_MENU` and `NDS_BOOTSTRAP_HB` described above. Both runs install exactly one ROM per mode. The suite checks the selected DSi ROM and the DS ROM, music playback, save positions and the integrity of neighboring files. The `credits` suite uses disposable SD and Slot-1 fixtures with no toy packs. It measures clasp movement, each strike, the six touch targets, release tuning, fast gestures, sleep and playback on exit.

The two screens use row-addressable indexed images. The 28 steel sounds retain their attack and repeat a phase-matched ADPCM tail on the DSi sound channels with a separate decay for each note. The six visible teeth reproduce the small opening icon. The 38 bars, generation of the sounds, geometry and stage are in [encore.py](player/tools/brand/encore.py), [steel.py](player/tools/brand/steel.py), [intro_box.py](player/tools/brand/intro_box.py) and [stage.py](player/tools/brand/stage.py).

## 2. Windows x64

본체 빌드를 먼저 마치세요. Windows 앱은 본체와 같은 테마와 효과음을 사용합니다. Windows용 Python 3.12.10, .NET SDK 10.0.404에서 다음 명령을 검증했습니다.

Build the handheld first. Use Windows x64, Python 3.12.10 and .NET SDK 10.0.404. The application is self-contained. Only F4 conversion needs a separate Python environment.
변환을 시험할 때만 Python 3.12 x64와 인터넷이 필요합니다. 설치 스크립트는 PC 폴더 안에 가상 환경을 만듭니다.

```powershell
python -X utf8 scripts/workspace.py desktop
& ./artifacts/music/PC/Install-Converter.cmd --quiet
python -X utf8 scripts/workspace.py test-desktop
python -X utf8 scripts/workspace.py stage-desktop
python -X utf8 scripts/workspace.py reproduce-desktop
```

Both reproduce commands require Git HEAD. If using Source.zip, initialize and commit the extracted tree first. The ZIP includes the converter scripts. It excludes locally installed Python packages and multimedia binaries.

## 3. 회귀 시험 · Regression tests

H.264 Baseline at 320×240 and 12 fps exceeded the 180 ms p95 frame age budget on the SD camera fixture (278 ms maximum). The 320×240 test at 10 fps passed. The regular camera profile uses 256×192 at 12 fps. To repeat the original stress probe in WSL, run `MUSIC_CAMERA_STRESS=1 bash scripts/test_melonds.sh video`. The timing limit is unchanged.

가상 SD와 가상 슬롯을 사용합니다. 실제 카드나 본체 시스템 파일은 필요 없습니다.

The emulator harness builds the [pinned melonDS core](scripts/melonds_core.sh) and uses temporary SD and Slot-1 fixtures. `test-wifi` uses Windows .NET through WSL interop and a disposable loopback endpoint. Capture USB test audio before the desktop monitor tests.

```powershell
python -X utf8 scripts/workspace.py emulate
python -X utf8 scripts/workspace.py emulate-video
python -X utf8 scripts/workspace.py emulate-media
python -X utf8 scripts/workspace.py emulate-formats
python -X utf8 scripts/workspace.py emulate-drawer
python -X utf8 scripts/workspace.py emulate-usb
python -X utf8 scripts/workspace.py emulate-wifi
python -X utf8 scripts/workspace.py test-wifi
python -X utf8 scripts/workspace.py test-desktop
python -X utf8 scripts/workspace.py gallery
python -X utf8 scripts/test_workspace.py -v
pwsh -NoProfile -File scripts/test_deploy.ps1
python -X utf8 scripts/workspace.py check
```

The offline gallery uses the captures from `emulate` and `test-desktop`. For optional font regeneration, see [the font sources](player/fonts/README.md).

### 선택 시험 · DLDI relocation

To verify patch bounds on local copies, unpack the drivers from the [DS-Homebrew build archive](https://github.com/DS-Homebrew/DLDI/tree/59f49f01bb85814c6d45edff4c34847497b5d359) outside the source tree and set `DLDI_DIR` to that folder. The test skips empty DLDI slots and runs the BlocksDS patcher on a fresh temporary copy for each driver. It does not execute the driver or access a physical card.

```bash
python3 scripts/test_dldi.py "$DLDI_DIR" artifacts/music/ds/ds_music.nds \
    artifacts/music/dsi_music.nds
```

### 선택 시험 · Booting through a loader

DSi판과 DS판을 먼저 빌드합니다. 아래 예시는 PC에 따로 풀어 둔 TWiLight Menu++ 폴더를 사용합니다. 기기의 SD 카드나 NAND를 연결할 필요가 없습니다. 첫 명령은 nds-bootstrap에서, 두 번째는 메뉴에서 시작합니다. 세 번째 실행에서는 ARM7의 SCFG 설정을 잠급니다.

Build both ROMs first. Point the variables at a local unpacked copy of TWiLight Menu++. The launcher files stay on the PC. Each test boots twice on disposable 256 MB and 32 GB cards, checks stereo FLAC playback and the saved position, and verifies the input files. Set `FLIPTUNE_NTR_LANG=es` to select Spanish through the DS settings menu before playback. The test checks the saved language after each boot. Any code from `player/lang/languages.tsv` works.

The standard build rounds the file up to a 64 KiB boundary with zeroes after the used TWL image. This avoided a repeatable second-launch failure in the 25.11.0 menu on the minimal 32 GB test card. It does not change the header, executable code or data offsets. Other file layouts can behave differently. Keep the distributed file intact.

```powershell
$env:NDS_BOOTSTRAP_HB = 'C:\TWL\_nds\nds-bootstrap-hb-release.nds'
$env:TWL_MENU = 'C:\TWL\_nds\TWiLightMenu\dsimenu.srldr'
python -X utf8 scripts/workspace.py emulate-bootstrap
python -X utf8 scripts/workspace.py emulate-twilight
$env:FLIPTUNE_MENU_LOCKED = '1'
python -X utf8 scripts/workspace.py emulate-twilight
Remove-Item Env:FLIPTUNE_MENU_LOCKED
$env:FLIPTUNE_HIGH_WRAM = '1'
python -X utf8 scripts/workspace.py emulate-twilight
Remove-Item Env:FLIPTUNE_HIGH_WRAM
```

마지막 명령은 ARM7 설정을 잠그고 WRAM-A를 `0x037C0000`에 둔 상태에서 메뉴를 시작합니다. `emulate-startup`은 같은 배치에서 일반 실행과 L을 누른 실행을 모두 검사합니다.

The last menu test locks ARM7 SCFG with WRAM-A at `0x037C0000`. This leaves 32 KiB of mirrored shared WRAM at `0x03000000`. The `emulate-startup` suite covers this layout both with and without L held.

After `stage`, `stage-ds` and `stage-card`, set `$env:FLIPTUNE_INSTALL = 'SD'` or `'Card'` and repeat either loader test. It verifies the archives, starts the actual files under `roms/` and checks that every installed theme, skin, codec and companion file stays intact. Use `Remove-Item Env:FLIPTUNE_INSTALL` to return to the minimal installation with a renamed ROM.

WSL users can export Linux paths and run `bash scripts/test_melonds.sh bootstrap` or `bash scripts/test_melonds.sh twilight`. Only the menu test applies a temporary CMD_BUSY model for the menu's SD driver. It starts at `dsimenu.srldr`. Booting through BOOT.NDS, Memory Pit or Flipnote Lenny still needs a console. On a DSi with a stalled internal card, hold L before launching the DSi build to use the CPU transfer path and see the startup stage.

For a longer loader run, use `FLIPTUNE_CARD_MATRIX=1 FLIPTUNE_INSTALL=SD bash scripts/test_melonds.sh twilight`. Repeat with `FLIPTUNE_INSTALL=Card FLIPTUNE_MENU_LOCKED=1` while keeping the matrix enabled. Use a scratch directory with space for sparse image files. Each run boots the DS and DSi builds twice on each of 15 disposable cards. The test checks their boot sectors, playback, saved position and installed files. Capacities range from 256 MiB to 128 GB. The extra 32 GB layouts use two FAT copies, 4–64 KiB clusters and a partition starting at sector 2048, 8192 or 16384, or a volume without a partition table. The layout options change only the formatter in the temporary melonDS source. They make no changes to a physical card.

실기 확인은 [간편 안내의 점검표](distribution/QuickStart.ko.md)를 따릅니다. 에뮬레이터에서는 실제 무선 접속, 카트리지의 USB 오디오, 배터리 사용 시간이나 실기 음질을 입증할 수 없습니다.

For hardware checks see the [quick start](distribution/QuickStart.en.md). Actual wireless association, USB enumeration, audio quality and battery life need physical devices. Review the [component notices](distribution/CREDITS.md) before redistributing any build.

## DSi wireless pairing tests for 1.1.27

The Windows companion and the loopback tests use QRCoder 1.10.0. Retain the MIT notice in tools/desktop/QRCoder-LICENSE.txt when distributing the single-file executable.

* In a WSL checkout on a Windows drive, run **bash scripts/test_wireless_pair.sh** with the same dependencies as test_wifi.sh. The C client uses ASan/UBSan and the console QR reader. The Windows endpoint uses ephemeral loopback sockets, a temporary DPAPI identity and an isolated card directory. No LAN listener or music library is used.
* Set **DSI_PAIR=1** and pass a new output directory to **dotnet run --project tools/desktop-tests/ui/DesktopTests.csproj -c Release -- OUTPUT**. The transparent form exercises all 58 languages, both PC window sizes, enablement, cancellation and leading zeroes.
* For the emulator, use the same disposable stage as scripts/test_melonds.sh wifi. Create **synthetic.pgm** there with **dotnet run --project tools/desktop-tests/wireless/PairTests.csproj -c Release -- --test-pattern OUTPUTFILE** on Windows. Run player/tests/melonds/test_pair.py in place of test_wifi.py. The optional picture contains only synthetic values. The emulator checks both camera slots and the PIN path up to network search without a real access point.
