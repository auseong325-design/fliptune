#!/usr/bin/env bash
# Some tests use temporary emulator changes for the menu, the virtual
# card formatter, fault injection or Teak DMA. See melonds_core.sh.
set -euo pipefail
# Parse this run as one unit so later edits cannot change it midway.
{
cd "$(dirname "$0")/.."
root="$PWD"
music="$root/artifacts/music"
src="$root/player/tests/melonds"
# Virtual cards and raw captures can fill a RAM-backed /tmp in parallel runs.
scratch="${DSIMUSIC_TEST_TMPDIR:-${XDG_CACHE_HOME:-$HOME/.cache}}"
mkdir -p -- "$scratch"
stage=$(mktemp -d "$(cd -- "$scratch" && pwd -P)/dsimusic.melon.XXXXXXXX")
trap 'rm -rf -- "$stage"' EXIT
flavor=${1:-spu}
evidence=emulator
flags=()
case "$flavor" in
    spu) builds=(spu) ;;
    media) builds=(spu); evidence=emulator-media ;;
    formats) builds=(spu); evidence=emulator-formats ;;
    video) builds=(spu); evidence=emulator-video ;;
    drawer) builds=(spu); evidence=emulator-drawer ;;
    mic) builds=(spu); evidence=emulator-mic ;;
    startup) builds=(spu); evidence=emulator-startup; flags=(-DTEST_STARTUP) ;;
    languages) builds=(spu); evidence=emulator-languages ;;
    credits) builds=(spu); evidence=emulator-credits ;;
    bootstrap|twilight)
        builds=(spu); evidence=emulator-bootstrap; flags=(-DTEST_BOOTSTRAP)
        case "${FLIPTUNE_INSTALL:-}" in
            ""|SD|Card) ;;
            *) echo "FLIPTUNE_INSTALL must be SD or Card" >&2; exit 2 ;;
        esac
        NDS_BOOTSTRAP_HB="$(realpath -e "${NDS_BOOTSTRAP_HB:?provide a local nds-bootstrap-hb-release.nds}")"
        NTR_ROM="$(realpath -e "${NTR_ROM:-$music/ds/ds_music.nds}")"
        export NDS_BOOTSTRAP_HB NTR_ROM
        if [[ "$flavor" == twilight ]]; then
            evidence=emulator-twilight; flags=(-DTEST_TWILIGHT)
            if [[ -n "${FLIPTUNE_MENU_LOCKED:-}" ]]; then evidence+=-locked; fi
            if [[ -n "${FLIPTUNE_HIGH_WRAM:-}" ]]; then evidence+=-high-wram; fi
            TWL_MENU="$(realpath -e "${TWL_MENU:?provide a local dsimenu.srldr}")"
            export TWL_MENU
        else
            unset TWL_MENU
        fi
        if [[ -n "${FLIPTUNE_INSTALL:-}" ]]; then evidence+="-$FLIPTUNE_INSTALL"; fi
        if [[ "${FLIPTUNE_CARD_MATRIX:-}" == 1 ]]; then evidence+="-cards"; fi ;;
    usb) builds=(spu); evidence=emulator-usb; flags=(-DTEST_PICO) ;;
    usb-local) echo "The USB-only ROM is retired: run '$0 usb' on the standard build" >&2; exit 2 ;;
    wifi) builds=(spu); evidence=emulator-wifi ;;
    wifi-local) builds=(wifi) ;;
    labs) builds=(teak) ;;
    all) builds=(spu teak) ;;
    teak-dma) builds=(teak); evidence=emulator-dma ;;
    *) echo "usage: $0 [spu|media|formats|video|drawer|mic|startup|languages|credits|bootstrap|twilight|usb|usb-local|wifi|wifi-local|labs|all|teak-dma]" >&2; exit 2 ;;
esac

. "$root/scripts/melonds_core.sh"
g++ "${flags[@]}" -std=gnu++20 -Wall -Wextra -Werror -DARCHITECTURE_x86_64=1 -O2 -fwrapv \
    -Wno-invalid-offsetof -isystem source/src -isystem core/src -isystem source/src/teakra/include \
    "$src/main.cpp" "$src/platform.cpp" core/src/libcore.a core/src/teakra/src/libteakra.a \
    -pthread -o run

export PYTHONOPTIMIZE=0 PYTHONDONTWRITEBYTECODE=1 OPENBLAS_NUM_THREADS=1 PYTHONPATH="$root/scripts:$root/player/tests"
export PLAYER_ELF="${PLAYER_ELF:-$music/arm9.elf}"
ulimit -c 0
for build in "${builds[@]}"; do
    if [[ "$build" == spu ]]; then
        dir="$music"
        name=dsi_music
    else
        dir="$music/experiments/$build"
        name="dsi_music_$build"
    fi
    (cd "$dir" && sha256sum --check "$name.sha256")
    (cd "$music" && sha256sum --check --quiet player-files.sha256)
    mkdir "$stage/$build"
    cd "$stage/$build"
    cp "$stage/run" .
    image="$dir/$name.nds"
    cp "$image" dsi_music.nds
    cp "$music/player-files.sha256" .
    testmode="$build"
    if [[ "$flavor" == teak-dma ]]; then testmode=teak-dma; fi
    echo "$testmode on $commit" >summary.txt
    sha256sum dsi_music.nds >>summary.txt
    casefile=test_rom.py
    if [[ "$flavor" == bootstrap || "$flavor" == twilight ]]; then casefile=test_bootstrap.py; fi
    if [[ "$flavor" == usb ]]; then casefile=test_usb_audio.py; fi
    if [[ "$flavor" == wifi ]]; then casefile=test_wifi.py; fi
    if [[ "$flavor" == video ]]; then casefile=profile_movies.py; fi
    if [[ "$flavor" == formats ]]; then casefile=test_reading_formats.py; fi
    if [[ "$flavor" == languages ]]; then casefile=test_languages.py; fi
    if [[ "$flavor" == credits ]]; then casefile=test_credits.py; fi
    if [[ "$flavor" == mic ]]; then casefile=test_mic.py; fi
    if [[ "$flavor" == startup ]]; then casefile=test_startup.py; fi
    if [[ "$flavor" == media ]]; then
        python3 -u "$src/test_reading.py" "$music" "$testmode" | tee -a summary.txt
        python3 -u "$src/test_movie_formats.py" "$music" "$testmode" | tee -a summary.txt
        python3 -u "$src/test_movie_seeks.py" "$music" "$testmode" | tee -a summary.txt
        if [[ -f "$music/DSi-Music-0.53.0-dev-Samples.zip" ]]; then
            python3 -u "$src/test_samples.py" "$music" "$testmode" | tee -a summary.txt
        fi
    elif [[ "$flavor" == drawer ]]; then
        for part in opening covers drawer month scan camera toys; do
            python3 -u "$src/test_$part.py" "$music" "$testmode" | tee -a summary.txt
        done
    else
        python3 -u "$src/$casefile" "$music" "$testmode" | tee -a summary.txt
        if [[ "$flavor" == formats && -f "$music/DSi-Music-0.53.0-dev-Samples.zip" ]]; then
            python3 -u "$src/test_movie_returns.py" "$music" "$testmode" | tee -a summary.txt
        fi
    fi
    cmp dsi_music.nds "$image"
    cmp player-files.sha256 "$music/player-files.sha256"
    (cd "$music" && sha256sum --check --quiet player-files.sha256)
    mkdir -p "$dir/$evidence"
    cp -R results/. "$dir/$evidence/"
    cp player-files.sha256 summary.txt "$dir/$evidence/"
done
}
