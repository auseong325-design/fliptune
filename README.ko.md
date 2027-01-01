# DSi Fliptune

![DSi Fliptune: 오르골 상자 아이콘과 로고](docs/DSi-Music/images/opening.gif)

**한국어**　·　[English](README.md)　·　[다운로드](https://github.com/auseong325-design/fliptune/releases/tag/v1.1.27)　·　[빠른 시작](distribution/QuickStart.ko.md)

위 화면에는 가사나 스펙트럼을 띄우고, 아래 화면에서는 다음 곡을 고르세요. DSi Fliptune은 Nintendo DSi용 음악 플레이어입니다. 알파판에서는 DSi Music이라고 불렀습니다. MP3와 FLAC부터 AAC, Opus, WMA, MIDI, 트래커, 게임기 음원까지 [음악 확장자 176개](docs/DSi-Music/Formats.md#한국어)를 인식합니다. 노래를 들으며 메모를 쓰고 그림을 그리면 [서랍](docs/DSi-Music/Drawer.md)에 그 노래와 함께 남고, 서랍 맨 아래 칸에는 [장난감 열세 개](docs/DSi-Music/Toys.md)가 들어 있습니다. Windows 앱과 25가지 테마를 공유하고, 음악을 듣던 기기에서 책과 사진, 짧은 영상도 열 수 있습니다.

**DS·DS Lite**에서는 [DS Fliptune](docs/DSi-Music/DS.md)이 음악 확장자 173개를 인식합니다. MT2·PSF·miniPSF는 DSi 모드에서 재생하세요. **Windows 앱**에서 직접 재생할 수 있는 음악은 MP3와 FLAC입니다.

**1.1.27 · DS, DSi, Windows x64**　카드를 백업한 뒤 새 `roms/`와 `_dsimusic/themes/`를 카드 최상위에 합치고 Windows에서는 `PC/` 폴더 전체를 갱신하세요. DS·DS Lite는 DS용 ZIP의 `roms/`와 `_dsmusic/`를 합치세요. 기존 음악, 설정, 재생목록과 등록 정보는 그대로 두세요.

| 곡과 앨범 표지 | 가사 따라 읽기 | 스펙트럼 |
| :---: | :---: | :---: |
| ![곡과 앨범 표지](docs/DSi-Music/images/crystal.png) | ![가사 따라 읽기](docs/DSi-Music/images/berry-lyrics.png) | ![스펙트럼](docs/DSi-Music/images/metro-spectrum.png) |

## DSi Wi-Fi

**Windows용 DSi-Music.exe와 DSi 본체판 1.1.27**을 사용합니다. 플레이어와 테마를 처음 설치할 때는 여전히 카드에 파일을 복사해야 합니다. 무선 등록에는 카드를 PC에 꽂을 필요가 없습니다. DS 모드에서는 Wi-Fi를 쓸 수 없습니다.

1. DSi 본체 인터넷 고급 설정 4~6에 2.4 GHz WPA2-PSK(AES) 공유기를 등록합니다. 같은 공유기의 PC에서 **연결(F5) → Wi-Fi 연결**을 열고 개인 네트워크를 고른 뒤 **QR / PIN**을 누릅니다.
2. DSi 파일 목록에서 **X → Y**로 PC Link를 열고 **X**를 한 번 더 누릅니다. 첫 등록에 쓸 난수 자료를 모으기 위해 막대가 찰 때까지 화면의 칸 안에 자유롭게 선을 그립니다. 그린 내용은 파일로 저장하지 않습니다.
3. **A**로 QR을 읽고 **X**로 바깥쪽과 안쪽 카메라를 전환합니다. 카메라 없이 시작하거나 인식에 실패하면 **Y**로 PIN을 고릅니다.
4. PIN을 고른 경우 PC 주소를 선택하고 **A**를 누릅니다. 목록에 없으면 **Y**로 PC의 IP 주소를 입력합니다. PC의 여섯 자리를 앞자리 0까지 입력하고 **OK** 또는 **START**로 확인합니다. 터치, 방향키와 **A**를 쓸 수 있으며 **X**로 한 자리를 지웁니다.
5. 두 화면의 번호를 확인하고 본체가 승인을 기다릴 때만 PC에서 **번호가 같아요**를 누릅니다. 초대는 2분, 확인은 최대 45초입니다. 세 번 틀리거나 시간이 지나면 다시 시작합니다. 기존 등록 파일을 덮어쓰지 않습니다.
6. 다음에는 같은 Windows 계정에서 **대기 시작**, DSi에서 **X → Y → A**로 연결합니다. 기존 SD 등록과 확인도 지원합니다.

## DS와 DSi에서 여러 곡을 고르고 듣기

- DSi에서 폴더나 보관함을 열고 X → 여러 곡 선택을 고릅니다. A 또는 터치로 곡을 표시합니다. 폴더를 옮겨도 순서는 유지됩니다. X로 선택 메뉴를 다시 열어 재생, 대기열에 추가, M3U8 저장 또는 기존 목록에 추가를 고릅니다.
- DSi의 X → 선택한 곡에서 만들 목록을 먼저 살펴봅니다. 곡에 맞춰 X → 순서 바꾸기를 누르고 방향키로 옮긴 뒤 A로 확정합니다. B로 이번 이동을 취소할 수 있습니다. 곡 추가, 목록에서 빼기와 저장도 같은 메뉴에 있습니다.
- DSi의 음악 보관함 → 재생목록에서 X로 새 목록 만들기, 편집, 이름 바꾸기, 휴지통을 엽니다. 다른 프로그램에서 만든 목록을 편집하면 새 이름으로 저장합니다.
- DS에서는 제목 표시줄을 눌러 여러 곡 선택을 시작합니다. A 또는 터치로 고른 뒤 제목 표시줄이나 SELECT로 재생·저장을 고릅니다. 재생목록에서 기존 M3U8 파일을 골라 추가할 수도 있습니다. 순서 변경과 이름 편집은 같은 카드의 DSi판에서 합니다.
- 두 기종의 목록은 카드의 /_dsimusic/에 저장됩니다. DS는 DS-0001.m3u8처럼 번호를 붙입니다. 목록 순서를 바꾸거나 목록에서 빼도 음악 파일은 그 자리에 남습니다.

### 표지 지정

- DSi는 곡 위에서 X → 표지 → 곡 표지 또는 앨범 표지를 고른 뒤 JPG, JPEG, PNG를 엽니다. 앨범 태그가 비어 있으면 폴더를 기준으로 지정합니다. 사진 위에서 X → 표지로 사용을 고르면 재생 중인 곡에 적용합니다.
- DS는 먼저 음악을 튼 뒤 그림 파일에 커서를 놓고 제목 표시줄 메뉴에서 곡 표지 또는 앨범 표지를 고릅니다. 선택한 곡이 없는 여러 곡 선택 메뉴에서 표지 초기화를 찾을 수 있습니다.
- 개별 곡 표지를 먼저 사용합니다. 직접 고른 사진을 옮기거나 이름을 바꿨다면 다시 지정하세요. DS와 DSi는 같은 카드의 /_dsimusic/sleeves/에 지정 기록을 공유합니다. 음악 파일과 사진은 변경하지 않습니다.
- FLAC의 앞표지, 여러 그림, 태그 속 그림과 일부 점진 JPEG를 읽도록 개선했습니다. 점진 JPEG는 기기 메모리에 맞게 축소해서 표시하며 모든 JPEG 변형을 지원하지는 않습니다.

## 2027 에디션

설정의 테마 목록 마지막 쪽에서 **Dawn 27** 또는 **Snow 27**을 고르세요. 항구의 연하장과 눈 쌓인 마을을 담은 스노글로브가 새로 들어 있습니다. DS와 DSi에서는 기본 표지 옆으로 작은 배와 기차가 지나갑니다. 동봉한 두 실행 파일을 각 기종에 맞게 사용하세요.

## 휠 컬렉션

휠 블랙(Wheel Black)을 추가하고 휠 클래식과 실버믹스 7을 다듬었다. DSi 본체는 설정의 화면 항목에서, Windows는 F6에서 고른다. 휠 블랙과 휠 클래식은 같은 네 가지 조작음을 공유한다. DS판은 네 가지 내장 테마와 외부 스킨 21종으로 구성한다. DS의 스킨은 색과 그림을 바꾸며 기존 버튼 조작을 유지한다.

## 듣던 노래와 함께 남는 서랍

재생 화면에서 연필을 누르면 지금 나오는 노래에 스티커 메모가 붙습니다. 서랍에는 메모장과 그림판, 도장을 찍는 그림일기, 귀퉁이에 그리던 플립북, A면과 B면이 있는 믹스테이프가 들어 있습니다. 한참 뒤에 꺼내 **A**를 누르면 그때 듣던 노래가 다시 나옵니다.

| 노래에 붙인 메모 | 오늘의 서랍 | 그림일기 |
| :---: | :---: | :---: |
| ![재생 화면의 스티커 메모](docs/DSi-Music/images/drawer-play.png) | ![서랍 첫 화면](docs/DSi-Music/images/drawer-home.png) | ![도장을 찍은 그림일기](docs/DSi-Music/images/drawer-diary.png) |

| 믹스테이프 | 그림판 | 달력과 할 일 |
| :---: | :---: | :---: |
| ![테이프의 A면](docs/DSi-Music/images/drawer-tape.png) | ![그림판](docs/DSi-Music/images/drawer-paint.png) | ![달력](docs/DSi-Music/images/drawer-desk.png) |

일기와 그림판, 플립북, 메모에는 카메라로 찍은 사진을 붙입니다. QR 코드를 읽어 글로 남기고, 한 달 동안 많이 들은 노래를 모아 봅니다.

| 사진 찍기 | QR 읽기 | 이달의 노래 |
| :---: | :---: | :---: |
| ![카메라 화면](docs/DSi-Music/images/drawer-camera.png) | ![코드를 읽은 화면](docs/DSi-Music/images/drawer-scan.png) | ![한 달 동안 들은 노래](docs/DSi-Music/images/drawer-month.png) |

모두 카드의 `Drawer` 폴더에 TXT, PNG, WAV와 M3U8로 저장되어 PC에서도 열립니다. DS·DS Lite에서도 메모, 그림, 일기와 믹스테이프를 쓸 수 있습니다. [서랍 설명서](docs/DSi-Music/Drawer.md)

### 맨 아래 칸의 장난감

서랍 맨 아래 칸에는 노래를 들으며 만지작거리는 물건 열세 개가 있습니다. 카세트테이프의 구멍에 펜을 대고 돌리면 연필로 감을 때처럼 듣던 노래가 감깁니다. 접는 전화기는 뚜껑을 잡아 접고, 오르골은 핀을 꽂아 직접 곡을 만듭니다. 화면이 눕는 전화기로는 종이비행기를 날립니다. 날아가는 길은 듣는 노래마다 다릅니다. DSi와 DSi XL에서 쓸 수 있습니다. [장난감 설명서](docs/DSi-Music/Toys.md)

| 맨 아래 칸 | 카세트테이프 | 접는 전화기 |
| :---: | :---: | :---: |
| ![장난감이 놓인 맨 아래 칸](docs/DSi-Music/images/toys-box.png) | ![연필로 감는 카세트테이프](docs/DSi-Music/images/toys-cassette.png) | ![펼친 전화기](docs/DSi-Music/images/toys-phone.png) |

| 눕는 전화기 | 종이비행기 | 무지개 스프링 |
| :---: | :---: | :---: |
| ![TENA에 접속한 눕는 전화기](docs/DSi-Music/images/toys-lying.png) | ![옥상 사이를 나는 종이비행기](docs/DSi-Music/images/toys-plane.png) | ![활 모양으로 선 무지개 스프링](docs/DSi-Music/images/toys-spring.png) |

| DS · 두 화면 자막 | DSi · 무대 위 오르골 |
| :---: | :---: |
| ![DS 크레딧 룸](docs/DSi-Music/images/ds-credits.png) | ![DSi 크레딧 룸](docs/DSi-Music/images/dsi-credits.png) |

## 내 기기에 맞는 파일

| 기기 | 받을 파일 | 실행할 파일 |
|---|---|---|
| DS·DS Lite, DS 모드 | [**DS-Music-1.1.27-NTR.zip**](https://github.com/auseong325-design/fliptune/releases/download/v1.1.27/DS-Music-1.1.27-NTR.zip) · [경량판 사용법](docs/DSi-Music/DS.md) | `roms/ds_music.nds` |
| DS·DSi 한 카드에 설치 | [**Fliptune-1.1.27-Card.zip**](https://github.com/auseong325-design/fliptune/releases/download/v1.1.27/Fliptune-1.1.27-Card.zip) | `roms/ds_music.nds` / `roms/dsi_music.nds` |
| DSi·DSi XL, 3DS 계열 | [**DSi-Music-1.1.27-SD.zip**](https://github.com/auseong325-design/fliptune/releases/download/v1.1.27/DSi-Music-1.1.27-SD.zip) | `roms/dsi_music.nds` |
| DSi·3DS 계열과 Windows x64 | [**DSi-Music-1.1.27.zip**](https://github.com/auseong325-design/fliptune/releases/download/v1.1.27/DSi-Music-1.1.27.zip) | 위 DSi판과 `PC/DSi-Music.exe` |

**DS·DS Lite에서 듣기**　카드를 백업하고 같은 ZIP에 있는 `roms/ds_music.nds`와 `_dsmusic/` 폴더를 음악과 함께 복사하세요. DLDI 드라이버로 카드에 접근할 수 있는 홈브루 런처에서 실행합니다. 폴더 안에서 **A**로 재생하고 **START**로 멈추거나 이어 듣습니다. 즐겨찾기, 셔플·반복, 구간 탐색, 이어 듣기와 25가지 테마를 지원합니다. 추가 테마 21개는 ZIP의 `_dsmusic/skins/` 폴더를 카드 최상위의 같은 위치에 합치세요.

| Amp 98 | Tape Deck | Luna XP |
|:---:|:---:|:---:|
| ![Amp 98](docs/DSi-Music/images/ds-amp.png) | ![Tape Deck](docs/DSi-Music/images/ds-tape.png) | ![Luna XP](docs/DSi-Music/images/ds-luna.png) |

Windows 동봉판에는 DS·DSi용 앱(1.1.27+ds.dsi)이 들어 있습니다.

## DSi에서 처음 실행하기

1. SD를 백업하고 [릴리스](https://github.com/auseong325-design/fliptune/releases/tag/v1.1.27)에서 **DSi-Music-1.1.27.zip**을 풉니다. `SD/` **안의 내용**을 카드 최상위에 복사합니다. `-SD.zip`은 `roms/`와 `_dsimusic/` 두 폴더를 카드 최상위에 합칩니다. 기존 음악, 설정, 직접 수정한 테마와 Wi-Fi 등록 정보는 보존하세요.
2. 홈브루 실행 환경에서 `roms/dsi_music.nds`를 DSi 모드로 엽니다. Windows x64에서는 `PC/DSi-Music.exe`를 실행합니다. 펌웨어 변경은 필요 없습니다.
3. 처음 실행하면 언어 선택 화면이 열립니다. 기본 선택은 영어이며 업데이트하면 저장한 언어를 유지합니다. DSi는 **설정 → 조작 → 언어**, DS·DS Lite는 카드 최상위의 **설정 → 언어**에서 좌우로 바꾸거나 이름 또는 **A**로 전체 목록을 여세요. Windows 앱에서도 같은 58개 언어를 검색해 따로 선택할 수 있습니다.

**업데이트**　카드를 백업한 뒤 새 `roms/`와 `_dsimusic/themes/`를 카드 최상위에 합치고 Windows에서는 `PC/` 폴더 전체를 갱신하세요. DS·DS Lite는 DS용 ZIP의 `roms/`와 `_dsmusic/`를 합치세요. 기존 음악, 설정, 재생목록과 등록 정보는 그대로 두세요.

### 실행 환경

| 실행 방법 | 음악·독서·Wi-Fi | USB 오디오 |
|---|---|---|
| DSpico에서 DSi 모드로 실행 | 사용 가능 | 호환 DSpico에서 PC 연결 메뉴로 선택 |
| TWiLight Menu++ 등에서 DSi 모드로 실행 | 사용 가능. DSi 모드에서 카드를 읽을 수 있어야 합니다. 3DS 계열도 이 방법으로 실행합니다. | DSpico가 없으면 꺼짐 |
| DS·DS Lite 또는 DS 모드 | 별도 `ds_music.nds`로 [173가지 확장자](docs/DSi-Music/Formats.md) 재생 | 미지원 |

DSi판은 DSi의 확장 메모리와 134 MHz CPU를 사용하고 Wi-Fi는 고급 연결 설정을 사용합니다. USB 오디오는 실제 DSpico와 PC에서 확인했습니다. 3DS 계열은 New 3DS XL의 TWiLight Menu++에서 실행했습니다. 다른 런처와 실제 무선 연결은 확인이 필요합니다.

## 듣는 방식에 맞춰 꾸미기

파일 목록에서 **X**로 메뉴를 열고 재생 중 **Y**로 위 화면을 넘깁니다. 자주 보는 화면만 순환하도록 설정하고, 버튼 동작과 덮개 잠금도 조정할 수 있습니다. 이퀄라이저 화면에서 **Y**를 누르면 라디오, 카세트, 8비트, 노래방 음장으로 들을 수 있습니다. 화면 보호기는 보호기가 떠 있을 때 **X**로 끕니다.

| 빠른 메뉴 | 이퀄라이저 | 시계 보호기 |
| :---: | :---: | :---: |
| ![빠른 메뉴](docs/DSi-Music/images/ion-menu.png) | ![이퀄라이저](docs/DSi-Music/images/matrix-eq.png) | ![시계 보호기](docs/DSi-Music/images/saver-clock.png) |

| 화면 설정 | Y 순환 선택 | 버튼 지정 |
| :---: | :---: | :---: |
| ![화면 설정](docs/DSi-Music/images/display-ko.png) | ![Y 순환 선택](docs/DSi-Music/images/cycle-ko.png) | ![버튼 지정](docs/DSi-Music/images/buttons-ko.png) |

## DSi에서 곡을 찾고 재생목록에 이름 붙이기

**X → 음악 보관함**을 열면 카드의 음악을 저절로 찾습니다. **Y**를 눌러 보세요. ‘여름’이나 초성 ‘ㅇㄹ’을 입력하면 위 화면에 곡이 나타납니다. **START**로 결과를 열고 **A**로 재생하세요. 듣고 있는 순서가 마음에 들면 **대기열 → X → M3U8 저장**에서 이름을 붙여 두세요. [자판 사용법과 25개 테마](docs/DSi-Music/Keyboard.md)

| 두벌식으로 검색 | 전체 결과에서 선택 | 대기열에 이름 붙이기 |
|:---:|:---:|:---:|
| ![Folder Sky의 한글 자판](docs/DSi-Music/images/keys-folder.png) | ![검색 결과](docs/DSi-Music/images/keys-result-ko.png) | ![Berry Charm의 파일 이름 입력](docs/DSi-Music/images/keys-berry.png) |

## 책갈피를 남기고, 사진과 영상을 보기

TXT·Markdown·EPUB은 글을 중심으로, CBZ는 페이지 단위로 봅니다. 한글(HWP·HWPX), DOCX, PPTX, XLSX와 PDF에서도 글과 표를 읽습니다. 세로로 돌리거나 책갈피로 다시 찾아가세요. TXT와 가사 파일은 **X → 글 고치기**로 본체에서 고칠 수 있습니다. 복잡한 PDF는 PC에서 페이지로 변환하면 원래 배치를 보존할 수 있습니다.

| Markdown | 세로 읽기 | 독서 도구 |
| :---: | :---: | :---: |
| ![Markdown](docs/DSi-Music/images/read-md.png) | ![세로 읽기](docs/DSi-Music/images/read-portrait.png) | ![독서 도구](docs/DSi-Music/images/read-tools.png) |

| 전자책 | 만화책 | 변환한 페이지 |
| :---: | :---: | :---: |
| ![전자책](docs/DSi-Music/images/read-epub.png) | ![만화책](docs/DSi-Music/images/read-cbz.png) | ![변환한 페이지](docs/DSi-Music/images/read-pages.png) |

| 한글 문서 | 표 계산 파일 | 영상 자막 |
| :---: | :---: | :---: |
| ![HWP에서 읽은 순서표](docs/DSi-Music/images/drawer-hwp.png) | ![XLSX로 만든 여행 경비](docs/DSi-Music/images/drawer-xlsx.png) | ![영상 위의 자막](docs/DSi-Music/images/drawer-subtitles.png) |

| JPEG 사진 | GIF | WebP |
| :---: | :---: | :---: |
| ![JPEG 사진](docs/DSi-Music/images/photo-jpeg.png) | ![GIF](docs/DSi-Music/images/photo-gif.png) | ![WebP](docs/DSi-Music/images/photo-webp.png) |

| H.264 영상 | 재생 메뉴 | WebM |
| :---: | :---: | :---: |
| ![H.264 영상](docs/DSi-Music/images/video-avc.png) | ![재생 메뉴](docs/DSi-Music/images/video-menu.png) | ![WebM](docs/DSi-Music/images/video-webm.png) |

예전에 구워 둔 **DivX·Xvid AVI를 변환 없이 재생**합니다. 이름이 같은 SMI·SRT·ASS 자막도 함께 나옵니다. 에뮬레이터에서 256×192는 25 fps까지 모든 화면이 나왔고, 320×240은 24 fps에서 움직임이 많은 장면의 화면을 건너뛰었습니다. 파일 확장자가 같아도 코덱·프로필·해상도에 따라 재생 여부가 달라집니다. 320×240 H.264 시험 영상은 12 fps에서 화면이 늦어졌습니다. 이 경우 PC에서 256×192 이하로 변환하세요.

### 클릭 휠부터 주크박스까지

재생 중 **MENU**를 누르면 위 화면에 Wheel 메뉴가 열립니다. 아래 휠을 돌려 항목을 고르고 가운데를 눌러 엽니다. **음악 → 모든 곡**에서 곡을 선택하거나 **재생 대기열**에서 재생 순서를 따라갈 수 있습니다. MENU로 한 단계씩 돌아갑니다. 파일 작업과 대기열 편집은 X 메뉴를 씁니다.

재생 중 **START → X → A**로 **Wheel Classic**을 고르세요. 휠을 따라 펜을 돌리면 음량이 바뀝니다. 가운데를 한 번 누르고 휠을 돌린 뒤 펜을 떼면 곡 안에서 이동합니다. Windows에서는 **F6**으로 **SilverMix 7**을 고르고 **F1**을 누르면 [앨범 표지를 넘겨 볼 수 있습니다](docs/DSi-Music/images/pc-itunes.png).

| Wheel Classic | SilverMix 7 |
| --- | --- |
| ![Wheel Classic](docs/DSi-Music/images/ipod.png) | ![SilverMix 7](docs/DSi-Music/images/itunes.png) |

| Amp 98 | Luna XP | Diner 45 |
| --- | --- | --- |
| ![Amp 98](docs/DSi-Music/images/classicamp.png) | ![Luna XP](docs/DSi-Music/images/luna.png) | ![Diner 45](docs/DSi-Music/images/diner.png) |

### 폴더폰과 슬라이드폰을 떠올리는 새 테마

은빛 경첩과 보랏빛 야경의 **Folder Sky**, 여름 대기화면과 반투명 키의 **Soda Beach**, 검은 유리에 붉은 터치 조명이 켜지는 **Orbit Black**을 추가했습니다. 테마마다 작은 움직임과 네 가지 조작음이 다릅니다.

| Folder Sky | Soda Beach | Orbit Black |
| :---: | :---: | :---: |
| ![Folder Sky](docs/DSi-Music/images/folder.png) | ![Soda Beach](docs/DSi-Music/images/soda.png) | ![Orbit Black](docs/DSi-Music/images/orbit.png) |

[오프라인 테마 갤러리](https://github.com/auseong325-design/fliptune/releases/download/v1.1.27/Theme-Gallery.html)를 내려받아 브라우저에서 열면 25종의 본체와 Windows 화면을 비교하고 조작음을 직접 들어 볼 수 있습니다.

## PC와 연결하기

본체 고급 설정 4~6 중 하나에 2.4 GHz WPA2-PSK(AES) 공유기를 등록합니다. WPS 버튼은 최초 등록에 사용합니다. WEP와 개방망은 지원하지 않습니다. 처음에는 [QR, 여섯 자리 번호 또는 SD 카드로 PC를 등록](docs/DSi-Music/WiFi.md)합니다. 등록한 뒤 PC의 **F5**에서 대기를 시작하고 본체 파일 목록에서 **X → Y → A**를 누릅니다. DSpico가 감지되면 **X → Y → Y**로 USB 오디오를 엽니다. ↑↓로 소리를 보낼 방향을 고르고 **A**를 누릅니다. 본체에 연결 안내가 뜬 뒤 USB 데이터 케이블을 연결하세요. 끝낼 때는 **B**를 누르고 해제를 확인한 뒤 케이블을 뽑습니다.

| PC 연결 메뉴 | Wi-Fi 시작 | DSpico USB 선택 |
| :---: | :---: | :---: |
| ![PC 연결 메뉴](docs/DSi-Music/images/wifi-menu.png) | ![Wi-Fi 시작](docs/DSi-Music/images/wifi-panel.png) | ![DSpico USB 선택](docs/DSi-Music/images/usb-start.png) |

### PC에서 듣는 노래를 DSi에서 보기

USB로 PC 소리를 들으면 DSi에 노래 제목과 표지, 가사가 나옵니다. 아래 화면의 단추로 PC의 곡을 넘기고, 음색과 지연을 고르고, 듣는 채로 서랍을 엽니다. PC에서 붙인 쪽지는 그 노래의 스티커 메모로 남습니다. PC 앱의 **F5 → 지금 듣는 곡**에서 켜며 처음에는 꺼져 있습니다. Wi-Fi로 연결하면 소리는 PC에서 나고 DSi는 리모컨으로 씁니다. [USB 설명서](docs/DSi-Music/USB.md#pc의-노래를-dsi에서-보기) · [무선 설명서](docs/DSi-Music/WiFi.md#pc-리모컨)

| PC의 노래와 단추 | 음색과 지연 | PC에서 붙인 쪽지 |
| :---: | :---: | :---: |
| ![PC의 노래와 조작 단추](docs/DSi-Music/images/usb-desk.png) | ![이퀄라이저, 음장, 지연](docs/DSi-Music/images/usb-desk-tone.png) | ![화면에 펼쳐진 쪽지](docs/DSi-Music/images/usb-desk-note.png) |

### 카드와 PC를 맞추기

**F5 → 맞추기**는 고른 폴더와 재생 목록에서 새로 생기거나 바뀐 곡만 카드로 보냅니다. DSi에서 듣던 곡을 PC에서 이어 듣거나 그 반대로 넘기고, 서랍의 새 메모와 그림을 백업합니다. 카드를 PC에 꽂아도 되고 Wi-Fi로 연결해도 됩니다. [맞추기 설명](docs/DSi-Music/Desktop.md#맞추기)

| F5 · 맞추기 | F5 · 지금 듣는 곡 |
| :---: | :---: |
| ![카드와 PC를 비교한 맞추기 화면](docs/DSi-Music/images/pc-sync.png) | ![지금 듣는 곡 화면과 쪽지](docs/DSi-Music/images/pc-now.png) |

## Windows에서 음악을 관리하는 두 가지 방법

**Ctrl+L**로 두 화면이 보이는 DS형과 곡 목록이 넓은 실용형을 오갑니다. 재생 중인 곡은 그대로 이어집니다. **Ctrl+M**은 미니 모드입니다. 돋보기 메뉴에서 자동 또는 75~150% 배율을 선택할 수 있습니다.

- 재생바와 음량 바를 누르거나 끌어 조절합니다. DS형에서는 위아래 재생바를 모두 쓸 수 있습니다. 실시간 USB 입력은 음량만 조절합니다.
- **Ctrl+Shift+O**로 음악 폴더를 추가하고 **Ctrl+F**로 곡명·아티스트·앨범을 찾습니다. 열 제목을 눌러 정렬하고 **#**으로 원래 순서를 복원합니다.
- **Ctrl+Y**로 가사를, **Ctrl+Shift+Y**로 바탕화면 가사를 켭니다. 표시창을 누르면 막대, 파형, 레벨 미터, 테마 그림으로 바뀝니다. **메뉴 ▼**에 곡 알림과 취침 예약이 있고, 로고 옆 아이콘도 여기서 숨깁니다.
- M3U·M3U8을 불러오거나 **Ctrl+S**로 재생 목록을 저장합니다. 원하는 곡만 골라 Wi-Fi로 본체에 보낼 수도 있습니다.

| 실용형 음악 보관함 | 보관함 검색 |
| :---: | :---: |
| ![실용형 음악 보관함](docs/DSi-Music/images/pc-library.png) | ![보관함 검색](docs/DSi-Music/images/pc-search.png) |

| F1 · PC 음악 | 미니 모드 |
| :---: | :---: |
| ![F1 · PC 음악](docs/DSi-Music/images/pc-player.png) | ![미니 모드](docs/DSi-Music/images/pc-mini.png) |

| F2 · 본체에 보내기 | F3 · PC로 받기 |
| :---: | :---: |
| ![F2 · 본체에 보내기](docs/DSi-Music/images/pc-send.png) | ![F3 · PC로 받기](docs/DSi-Music/images/wifi-pc.png) |

| F4 · 파일 변환 | F5 · 장치 연결 |
| :---: | :---: |
| ![F4 · 파일 변환](docs/DSi-Music/images/pc-convert.png) | ![F5 · 장치 연결](docs/DSi-Music/images/pc-link.png) |

| USB 오디오 | F6 · 25가지 테마 |
| :---: | :---: |
| ![USB 오디오](docs/DSi-Music/images/pc-usb.png) | ![F6 · 25가지 테마](docs/DSi-Music/images/pc-themes.png) |

| F7 · 서랍 | F7 · 믹스테이프 |
| :---: | :---: |
| ![카드의 메모를 보고 고치기](docs/DSi-Music/images/pc-drawer.png) | ![A면과 B면의 곡](docs/DSi-Music/images/pc-drawer-tape.png) |

카드를 꽂고 **F7**을 누르면 본체에서 쓴 메모와 그림을 보고, 찾고, 백업할 수 있습니다.

**F4 변환만** Windows용 Python 3.12 x64가 필요합니다. 쓰기 가능한 폴더에 `PC/` 전체를 두고 인터넷에 연결한 상태에서 `PC/Install-Converter.cmd`를 한 번 실행하세요. **F6 → 흐림**을 끄면 25개 테마의 글자와 표지, 버튼이 선명해집니다. 다시 켜면 본체 느낌으로 돌아옵니다. **F6**에서 표지를 한 번 누르면 PC 테마가 바뀌고 바로 저장됩니다. 본체도 바꾸려면 연결한 뒤 **DSi에 적용**을 누르세요.

본체 사진은 melonDS에서, PC 화면은 Windows 앱에서 시험용 파일로 캡처했습니다. DSi 서랍과 문서, 자막 그림은 본체의 화면 코드를 PC에서 실행해 만들었습니다. 연결 예시는 가상 장치로 재현했습니다.

## Fliptune 개발 방식

저는 한국에서 고등학교에 다니며 소프트웨어 개발을 배우고 있습니다. Fliptune은 그 과정에서 시작한 개인 프로젝트입니다.

코드 작성과 디버깅, 기술 조사, 문서 초안 작성에 Claude와 Codex 등 AI 코딩 에이전트를 적극적으로 활용합니다. 저는 Fliptune의 개발 방향을 정하고 기능을 설계하며, 실제 기기에서 테스트한 결과와 사용자 피드백을 바탕으로 앱을 개선합니다.

## 구현 언어와 자료

- DS와 DSi 모두 화면과 오디오 처리는 C와 ARM 어셈블리로 구현했습니다. 두 버전에서 Rust로 재생 순서를 만들고, DSi판에서는 재생 상태와 보관함 검색, 파일 형식 분석에도 Rust를 씁니다.
- Windows 앱은 C#과 .NET 10 WinForms로 만들었습니다. Python은 테마 제작과 변환, C++은 에뮬레이터 시험, Shell·PowerShell·Make는 빌드와 검증에 씁니다.

[본체 설명서](docs/DSi-Music/Guide.md) · [서랍](docs/DSi-Music/Drawer.md) · [장난감](docs/DSi-Music/Toys.md) · [테마](docs/DSi-Music/Themes.md) · [미디어](docs/DSi-Music/Media.md) · [Windows](docs/DSi-Music/Desktop.md) · [무선](docs/DSi-Music/WiFi.md) · [USB](docs/DSi-Music/USB.md)

독립 홈브루 프로젝트입니다. 본체 자체 코드는 RPSL 1.0으로 제공합니다. 수정한 Helix와 빌드 방법은 같은 릴리스의 **Source.zip**에 있습니다. PC 앱·글꼴·외부 구성 요소에는 각 고지가 적용됩니다.

[Build](BUILD.md) · [Credits](distribution/CREDITS.md) · [Notices](NOTICE.txt) · [RPSL 1.0](LICENSE)

Helix DNA Client technology included. Copyright (c) RealNetworks, Inc., 1995-2002. All rights reserved.
