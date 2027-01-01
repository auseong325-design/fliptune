#!/bin/bash
# From WSL on a Windows drive. Uses loopback, temporary identities and simulated cards.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
cd "$root"
ulimit -c 0
work=$(mktemp -d /tmp/fliptune-pair.XXXXXXXX)
trap 'rm -rf -- "$work"' EXIT
lib=player/experiments/wifi
tls=$work/tls
bash scripts/wifi_tls.sh host "$tls" "$root/tools/downloads" "$lib/music_tls_config.h" \
    >"$work/tls.log" 2>&1 || { tail -20 "$work/tls.log"; exit 1; }
gcc -std=gnu11 -g -Wall -Wextra -Werror -I"$lib" -Iplayer/engine -Iplayer/codecs/drflac -I"$tls/include" -L"$tls/library" \
  -O1 -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all \
  "$lib"/{files,match,tls}.twl.c player/engine/formats.twl.c player/studio.twl/qr_read.c \
  player/engine/cp949_table.c player/formats.twl/common/sjis.c player/tests/wifi/pair_client.c \
  -lmbedtls -lmbedx509 -lmbedcrypto -lm -o "$work/pair-client"
dotnet.exe run --project tools/desktop-tests/wireless/PairTests.csproj -c Release -- "$work/pair-client"
