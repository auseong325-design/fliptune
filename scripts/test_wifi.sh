#!/usr/bin/env bash
# Windows .NET and WSL interop. Each test has a disposable SD, a disposable
# PC identity and a loopback-only endpoint. Never read actual card contents.
set -euo pipefail
{
cd "$(dirname "$0")/.."
root=$PWD
command -v dotnet.exe >/dev/null || { echo "Needs Windows dotnet.exe in WSL PATH" >&2; exit 1; }
stage=$(mktemp -d /tmp/dsimusic.wifi.XXXXXXXX)
mkdir -p .local/wifi
cases=$(mktemp -d "$root/.local/wifi/interop.XXXXXXXX")
trap 'rm -rf -- "$stage" "$cases"' EXIT
tests=player/tests/wifi
lib=player/experiments/wifi
tls="$stage/tls"
export PYTHONDONTWRITEBYTECODE=1
ulimit -c 0
python3 scripts/check_transfer.py
dotnet.exe build "$tests/Integration.csproj" -c Release --nologo
suite=$(wslpath -w "$root/$tests/bin/Release/net10.0-windows/Integration.dll")
mkdir "$cases/test-host"
dotnet.exe "$suite" "$(wslpath -w "$cases/form")" --form
bash scripts/wifi_tls.sh host "$tls" "$root/tools/downloads" "$lib/music_tls_config.h" \
    >"$stage/tls.log" 2>&1 || { tail -20 "$stage/tls.log"; exit 1; }
flags=(-std=gnu11 -Wall -Wextra -Werror -I"$lib" -Iplayer/engine -Iplayer/codecs/drflac -I"$tls/include" -L"$tls/library")
gcc "${flags[@]}" -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer \
    -fno-sanitize-recover=all "$lib/files.twl.c" "$lib/match.twl.c" player/engine/formats.twl.c "$tests/test_files.c" \
    -lmbedcrypto -o "$stage/files"
"$stage/files"
gcc "${flags[@]}" -O2 "$lib/files.twl.c" "$lib/match.twl.c" player/engine/formats.twl.c "$lib/tls.twl.c" "$tests/client.c" \
    -lmbedtls -lmbedx509 -lmbedcrypto -o "$stage/client"
dotnet.exe "$suite" "$(wslpath -w "$cases/test-host")" "$stage/client"
bash scripts/test_wifi_sync.sh link "$stage" "$cases" "$tls"
bash scripts/test_wifi_song.sh link "$stage" "$cases" "$tls"
flavor=wifi
. "$root/scripts/melonds_core.sh"
cd "$root"
fixture="$stage/fixture"
bash scripts/wifi_fixture.sh "$fixture" "$stage"
bash scripts/test_wifi_sync.sh dsi "$stage" "$cases" "$fixture"
bash scripts/test_wifi_song.sh dsi "$stage" "$cases" "$fixture"
for path in radio manual; do
    folder="$cases/test-$path"
    mkdir -p "$folder/themes"
    while IFS= read -r theme; do
        cp -R "$root/artifacts/music/themes/${theme%$'\r'}" "$folder/themes/"
    done < "$root/player/tools/themes.txt"
    cp "$fixture/player/dsi_music.nds" "$fixture/A.mp3" "$fixture/choice.mp3" "$folder/"
    dotnet.exe "$suite" "$(wslpath -w "$folder")" "$fixture/run" "--$path"
done
}
