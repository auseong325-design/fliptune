> **1.1.27**
> Helix DNA Client technology included. Copyright (c) RealNetworks, Inc., 1995-2002. All rights reserved.
>
> 본체 소스와 수정 내역은 같은 릴리스의 `Source.zip`에 있습니다.
> Handheld source and modifications are in `Source.zip` under RPSL 1.0. See `NOTICE.txt` and the license text.

# DS Fliptune · DSi Fliptune · 제작에 도움을 준 프로젝트와 사람들

음악을 고르는 두 화면부터 Windows의 미니 플레이어까지, DSi Fliptune은 25개 테마의 그림과 효과음을 두 기기에서 함께 씁니다. 그 작업의 바탕이 된 홈브루 도구, 코덱, 글꼴과 장치 연구를 나눠 주신 분들께 감사드립니다.

DSi Fliptune uses the same original artwork and sound cues for its 25 skins on the handheld and the Windows companion. Thanks to the authors and maintainers who made the homebrew tools, decoders, typefaces and hardware documentation available.

DS·DS Lite와 DSi의 소리 크레딧을 함께 싣습니다. DS판은 필요한 디코더와 서랍 모듈을 메모리에 교대로 올립니다. MT2와 PSF·miniPSF 재생은 DSi 전용입니다. 기종과 형식별 제한은 `Formats.md`에서 확인하세요.

These credits cover both players. DS and DS Lite load decoder and drawer modules on demand. MT2 and PSF/miniPSF playback are exclusive to DSi. See `Formats.md` for the supported variants.

## 본체와 연결 · Handheld and connectivity

| 역할 / Role | 프로젝트와 기여 / Project and contribution |
|---|---|
| DS·DSi 메뉴 번역과 글꼴 / DS and DSi menu text and fonts | 3DS Fliptune의 언어 목록, 공통 번역, 키보드 배열, 검색 표와 문자 배치 코드를 사용하고 작은 화면에 맞춰 문구를 조정했습니다. Both editions adapt the locale list, shared translations, keyboard layouts, text layout code and font subsets from 3DS Fliptune (MIT for code and text). Additional translations include machine-assisted drafts. Additional glyphs include Noto Sans Georgian and Armenian, Noto Kufi Arabic, Heebo, Sarabun, Unifont and Fusion Pixel. See Fliptune-MIT, WorldFonts-OFL, Unifont-OFL and FusionPixel-OFL in `licenses/fonts/`. |
| 한자 독음 / Mandarin search | 3DS Fliptune의 Unihan 16.0 독음 표로 병음과 주음 검색을 제공합니다. The table in `player/rust/queue/src/han.bin` comes from 3DS Fliptune and the Unicode Han Database. See `licenses/Unicode.txt` and `licenses/fonts/Fliptune-MIT.txt`. |
| 본체 빌드와 런타임 / SDK | [BlocksDS](https://blocksds.skylyrac.net/) and [Wonderful](https://wonderful.asie.pl/) toolchains, libnds, libteak, FatFs, picolibc, GCC and the Rust project. The player uses Rust core, miniz_oxide and adler2. |
| 카트리지 / Cartridge | The [LNH team’s DSpico USB examples](https://github.com/LNH-team/dspico-usb-examples/tree/651084bb756136e8740cef1ad73340005fd8d09c) document the cartridge commands and event format. DSi Fliptune implements its own audio endpoints and playback controls. |
| 무선 / Wi-Fi | [DSWiFi](https://github.com/blocksds/dswifi), [lwIP](https://savannah.nongnu.org/projects/lwip/) and [Mbed TLS](https://github.com/Mbed-TLS/mbedtls/releases/tag/mbedtls-3.6.8). |
| 글꼴 / Fonts | [Galmuri](https://github.com/quiple/galmuri) by Lee Minseo and [Noto Sans CJK KR](https://github.com/notofonts/noto-cjk) by Adobe and the Noto CJK contributors. The adapted DSi Music Screen 12 and 16 tables, used on the handheld and in the Windows app, retain the SIL Open Font License 1.1. The letters on the toys are Galmuri11 and Nanum Pen Script, Copyright (c) 2010, NHN Corporation (both SIL OFL 1.1). |
| 가상 본체 시험 / Emulator testing | The [melonDS](https://github.com/melonDS-emu/melonDS) project and contributors. The emulator is a test dependency. The packages contain no system firmware, keys or NAND images. |

## 소리와 화면 · Audio, images and video

- RealNetworks Helix DNA for MP3, the AAC tables and the DSi movie AAC-LC decoder. See also the AAC music implementation notes in `licenses/formats.twl/aac/`. The AAC port draws on [Gericom’s YoutubeDS](https://github.com/Gericom/YoutubeDS/tree/ce58f052e5eb2485a8459054402cb12fa8eaf775/arm9/source).
- David Reid and the [dr_libs contributors](https://github.com/mackron/dr_libs) for dr_flac.
- ChaN for TJpgDec. The [Wuffs project](https://github.com/google/wuffs) provides other still-image decoders.
- [PL_MPEG](https://github.com/phoboslab/pl_mpeg) by Dominic Szablewski and kjmp2 by Martin J. Fiedler for MPEG-1 and MP2.
- [h264bsd](https://github.com/oneam/h264bsd) for AVC and the WebM project’s [libvpx](https://github.com/webmproject/libvpx) for VP8.
- The MPEG-4 Part 2 and H.263 decoder is our own. The code tables and rules of its DivX 3 part come from [FFmpeg](https://ffmpeg.org/), Copyright (c) 2001 Fabrice Bellard and 2002–2013 Michael Niedermayer (LGPL 2.1 or later, `player/arm9/source/movie_div3.twl.c`).
- [Xiph.Org](https://xiph.org/) and contributors for libopus and the fixed-point [Speex](https://www.speex.org/) decoder. DSi movie playback also uses Tremor and libogg. Both music players use Fliptune’s fixed-point Vorbis decoder for Ogg and audio-only Matroska/WebA. The Speex 1.2.1 notices are in `licenses/formats.twl/speex/`.
- The [Musepack Development Team](https://www.musepack.net/index.php?pg=src) for the BSD-licensed SV7 and SV8 decoder, adapted from libmpcdec r475.
- Pete Gordon for the [HivelyTracker](https://github.com/pete-gordon/hivelytracker) replayer and tables used for AHX and HVL (BSD-3-Clause).
- The 3DS Fliptune contributors for additional MIT-licensed tracker loaders. Their notice accompanies the libxmp notices.
- The authors of the [QOA specification](https://qoaformat.org/qoa-specification.pdf), the [Matroska project](https://www.matroska.org/technical/codec_specs.html), the [S98 specification](https://github.com/rururutan/s98spec3) and the tracker and console documentation listed in the format notes. The tests generate their own inputs.
- [FFmpeg](https://ffmpeg.org/) contributors for the WMA 1, 2, Pro and Lossless decoders, on which the ones here are based (LGPL 2.1 or later, changes in `player/formats.twl/wma/README.md`).
- Apple for the [ALAC reference decoder](https://github.com/macosforge/alac) (Apache 2.0), David Bryant for [WavPack](https://www.wavpack.com/) and Matthew T. Ashland for [Monkey’s Audio](https://www.monkeysaudio.com/) (BSD). The decoders here were written after them for the ARM9.
- [libxmp](https://github.com/libxmp/libxmp) by Claudio Matsuoka, Hipolito Carraro Jr, Alice Rowan and contributors (MIT) for the tracker loaders and players, with details from [OpenMPT](https://openmpt.org/) and [MilkyTracker](https://milkytracker.org/) (BSD).
- [Game_Music_Emu](https://github.com/libgme/game-music-emu) by Shay Green and contributors (LGPL 2.1 or later) for the processors of the NSF, GBS, SPC, HES, KSS, AY and SAP players and the sound chip of the SNES, and [ymfm](https://github.com/aaronsgiles/ymfm) by Aaron Giles (BSD) for the FM tables.
- The SID player is our own. The rule for combined waves and its four constants follow [jsSID](https://github.com/og2t/jsSID) 0.9.1 by Mihaly Horvath (Hermit), the counter of the envelope Kevin Horton's notes on the die, and the file header the description by the [High Voltage SID Collection](https://www.hvsc.c64.org/).
- [MuseScore_General](https://musescore.org/) by S. Christian Collins, after FluidR3 by Frank Wen and FluidR3Mono by Michael Cowgill (MIT), for the instruments of the MIDI player.
- The authors of [ndspy](https://ndspy.readthedocs.io/) and [vgmstream](https://github.com/vgmstream/vgmstream), GBATEK, psx-spx, Valley Bell’s Recomposer notes and the PSF, 2SF and NCSF descriptions, whose documentation made the console formats possible.
- [libnds](https://github.com/blocksds/libnds) by Adrian "asie" Siekierka, Epicpkmn11 and Dave Murphy (WinterMute) for the start-up sequence of the cameras (zlib license, altered in `player/arm7/source/camera.c` and `player/arm9/source/studio/camera.twl.c`).

### 음악 형식별 출처 · Music format notes

크레딧 룸에는 주요 프로젝트 이름을 표시합니다. 직접 만든 판독기와 형식 설명을 참고한 부분은 아래 표에서 구분합니다. 경로는 설치 ZIP의 `licenses/formats.twl/`을 기준으로 합니다.

The rooms show a selection of names. These notes distinguish decoder code from format references. Paths below start at `licenses/formats.twl/` in the installation ZIP.

| 형식 / Formats | 구현과 참고 자료 / Implementation and references | 동봉 문서 / Included notes |
| --- | --- | --- |
| WebA, MKA, QOA | Fliptune readers, Matroska and QOA specifications | `web/README.txt`, `qoa/README.txt` |
| MPC, MPP, MP+, SPX | Musepack r475, Xiph.Org Speex | `mpc/README.txt`, `speex/README.txt` |
| AHX, HVL, tracker modules | Pete Gordon’s HivelyTracker, libxmp and Fliptune loaders | `hvl/README.txt`, `xmp/README.txt` |
| MUS, XMI, HMI, HMP | Fliptune readers and MIDI engine with MuseScore_General instruments | `midi/DOS.txt`, `midi/README.txt` |
| S98, YM, VTX, PSG, DRO, WLF, CMF | Fliptune register readers and FM engine, ymfm tables | `vgm/LOGS.txt`, `vgm/README.txt` |
| MDX, PDX, AdLib and ZX trackers | Fliptune readers, MXDRV and tracker format references. PDX supplies samples for MDX. | `vgm/mdx.txt`, `vgm/adlib.txt`, `vgm/zx.txt`, `vgm/asc.txt`, `vgm/psc.txt` |
| SAP and other chip players | Game_Music_Emu cores with Fliptune playback code | `gme/README.txt` |
| IDSP, HPS, BNS, MCA, RWSD, BRWSD, ADS, SS2, VGS, MSF, XVAG, KTSS, LOPUS, NOP | Fliptune stream readers, vgmstream format references and libopus for Opus payloads | `stream/README.txt` |
| GSF, SDAT, SSEQ, NCSF, 2SF | Fliptune playback code, GBATEK, ndspy and format documentation | `gsf/README.txt`, `sdat/README.txt` |

## 장난감의 소리와 곡 · Sounds and tunes of the toys

- **DSi 크레딧 무대**에서 들리는 〈불이 꺼진 뒤에도〉는 이 페이지를 위한 새 곡입니다. 빗살 28음의 울림과 태엽, 걸쇠, 뚜껑 소리까지 모두 합성했습니다. DSi 인트로의 초록색 상자를 본체에서 직접 돌려 볼 수 있게 다시 모델링했습니다.
- **DSi credits** use the original piece “A Light Left On”. Its 38 bars and the synthesis of each steel note, ratchet, catch and hinge are in `player/tools/brand/encore.py` and `steel.py`. The handheld model reuses the design of the green DSi opening icon. The following recording and tune credits refer to the separate toys in the drawer.
- DS·DS Lite의 〈불이 꺼진 뒤에도〉는 같은 원곡의 주선율 118음을 유지하고 낮은 반주를 66음으로 줄였습니다. DS 인트로의 오르골과 함께 두 화면에서 연주를 따라갑니다.
- The DS arrangement of “A Light Left On” keeps all 118 melody notes and uses 66 lower notes. `player/ntr/tools/roll_audio.py` reads the original score, selects the accompaniment and synthesizes three steel samples for the DS sound hardware.

- Keyboard sounds from Mechvibes (https://mechvibes.com), Hai Nguyen, CC BY 4.0, changed. 글쇠 고리의 누르는 소리와 돌아오는 소리입니다. The key ring's clicks, cut from the recordings, changed in pitch and tone and packed again. [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)
- 그 밖의 녹음은 [Freesound](https://freesound.org/)의 CC0 녹음 스무 개와 [Wikimedia Commons](https://commons.wikimedia.org/)의 공유 저작물 두 개입니다. The other recordings are twenty CC0 recordings from Freesound and two in the public domain from Wikimedia Commons.
- 녹음마다 이름, 만든 이, 쓴 곳은 `Source.zip`의 `player/tools/toys/SOURCES.md`에 적었습니다. `player/tools/toys/SOURCES.md` in `Source.zip` lists each recording with its author and use.
- 오르골과 유리구슬의 곡은 보호 기간이 끝난 가락을 손으로 옮겨 적었습니다. ‘맨 아래 서랍’과 두 전화기의 벨소리는 이 플레이어를 위해 만들었습니다. The tunes were written down by hand from melodies whose protection has ended. “The Bottom Drawer” and the ringing melodies of the phone were made for this player.

## 눕는 전화기 · The lying-screen phone

- 전화기의 모양, TENA 화면, 종이비행기의 그림과 규칙은 이 플레이어를 위해 새로 만들었습니다. 실제 제품이나 서비스의 그림과 소리는 쓰지 않았습니다. 이 부분의 코드와 그림(`player/pocket/`)은 따로 떼어 쓸 수 있게 MIT 조건으로 둡니다. The phone, its TENA pages and the paper plane were made for this player, with no picture or sound of a real product or service. That part (`player/pocket/`) is also available on its own under the MIT licence.

## 문서 · Documents

- 본 제품은 한글과컴퓨터의 한글 문서 파일(.hwp) 공개 문서를 참고하여 개발하였습니다. This product was developed with reference to Hancom's published HWP document format.
- The names of characters in PDF files come from the [Adobe Glyph List](https://github.com/adobe-type-tools/agl-aglfn) (BSD, `licenses/AdobeGlyphList.txt`).

## Windows 앱 · Windows companion

The full ZIP includes the Microsoft [.NET](https://github.com/dotnet/runtime) and [Windows Desktop](https://github.com/dotnet/wpf) runtimes with [Windows Forms](https://github.com/dotnet/winforms). Optional conversion uses separately installed CPython, Pillow, pillow-heif, pypdfium2, defusedxml and imageio-ffmpeg. Their binaries are downloaded on the PC by the optional installer. The public archives contain no FFmpeg, HEIF or PDFium programs or libraries. Only the WMA decoder and the DivX 3 tables of the handheld are derived from FFmpeg source.

## 고지문 찾기 · Where to find the notices

기종별·통합 설치 ZIP에는 `licenses/` 아래에 본체 글꼴·코덱·런타임·통신 구성 요소의 원문을 넣었습니다. Windows 관련 고지는 PC 앱이 들어 있는 ZIP에 있습니다. 각 구성 요소에는 해당 저작자의 조건이 적용됩니다. 이 문서는 각 권리자의 허락을 대신하지 않습니다.

All installation packages include handheld notices under `licenses/`. The package with the Windows app also contains the desktop notices. Component notes in `licenses/codecs/` refer to paths in the source tree. The source snapshot retains the relevant headers, notices and descriptions of local changes. Each component keeps its own terms.

DSi Fliptune은 독립적으로 만든 홈브루입니다. Nintendo 및 위 프로젝트의 공식 제품이 아닙니다. Nintendo DS, DSi and Nintendo 3DS are trademarks of Nintendo. This independent homebrew project has no endorsement from Nintendo or the upstream maintainers.
