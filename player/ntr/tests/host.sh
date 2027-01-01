#!/usr/bin/env bash
# Host checks for the DS player (ASan + UBSan). usage: host.sh OUTDIR
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
player="$(cd "$here/../.." && pwd)"
out="$1"
mkdir -p "$out"
# Same symbols as the BlocksDS bin2c header used on the console.
python3 "$player/tools/pack_font.py" "$player/arm9/data/font12.bin" "$out/font12.bin"
python3 - "$out/font12.bin" "$out" <<'EOF'
import sys
data = open(sys.argv[1], "rb").read()
out = sys.argv[2]
open(f"{out}/font12_bin.h", "w").write(
    "#pragma once\n#include <stdint.h>\n"
    f"#define font12_bin_size ({len(data)})\nextern const uint8_t font12_bin[{len(data)}];\n")
with open(f"{out}/font12_bin.c", "w") as f:
    f.write(f'#include "font12_bin.h"\nconst uint8_t font12_bin[{len(data)}] = {{\n')
    for i in range(0, len(data), 32):
        f.write(",".join(str(b) for b in data[i:i + 32]) + ",\n")
    f.write("};\n")
EOF
san="-DMUSIC_LANGUAGES -DNTR_HOST -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer"
gcc -std=gnu11 -O1 -g $san -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare \
    -I"$out" -I"$player/ntr" -I"$player/ntr/arm9" -I"$player/engine" \
    "$here/host_ntr.c" "$player/ntr/arm9/text.c" "$player/ntr/arm9/lang.c" "$player/ntr/arm9/resource.c" \
    "$player/engine/resampler.c" "$player/engine/src_design.twl.c" "$player/ntr/arm9/src_tables_ntr.c" "$out/font12_bin.c" \
    -lm -o "$out/host_ntr"
"$out/host_ntr"
gcc -std=gnu11 -O1 -g $san -DMUSIC_NTR -Wall -Wextra -I"$player/ntr" -I"$player/ntr/arm9" \
    "$here/host_lists.c" "$player/ntr/arm9/lists.c" "$player/arm9/source/storage.c" "$player/arm9/source/sleeves.c" -o "$out/host_lists"
( bin=$(realpath "$out/host_lists"); cd "$(mktemp -d -p "$out" listsXXXXXX)" && "$bin" )
gcc -std=gnu11 -O1 -g $san -DMUSIC_NTR -Wall -Wextra -Werror -I"$player/engine" -I"$player/ntr/arm9" \
    "$here/host_thumb.c" "$player/ntr/arm9/thumbnail.c" "$player/arm9/source/storage.c" -o "$out/host_thumb"
( bin=$(realpath "$out/host_thumb"); cd "$(mktemp -d -p "$out" thumbXXXXXX)" && "$bin" )
# Run against real pack bytes in disposable NitroFS and FAT trees.
gcc -std=gnu11 -O1 -g $san -Wall -Wextra -Werror -Wno-unused-parameter -Wno-sign-compare \
    -I"$out" -I"$player/ntr" -I"$player/ntr/arm9" \
    "$here/host_languages.c" "$player/ntr/arm9/order.c" "$player/ntr/arm9/resource.c" \
    "$player/ntr/arm9/text.c" "$player/arm9/source/typing.c" "$out/font12_bin.c" \
    -Wl,--wrap=malloc -o "$out/host_languages"
(
    exe="$(realpath "$out/host_languages")"
    work=$(mktemp -d)
    trap 'rm -rf -- "$work"' EXIT
    cd "$work"
    mkdir -p nitro: fat:/_dsmusic
    cp "$player/ntr/data/languages.bin" nitro:/languages.bin
    "$exe"
)
# Storage core: settings record, favourites, folder lists, text and scroll
# helpers. rename/remove/malloc are wrapped to follow FAT rules and to fail
# or stop at every step.
gcc -std=gnu11 -O1 -g $san -Wall -Wextra -Werror -Wno-unused-parameter \
    -I"$player/ntr" -I"$player/ntr/arm9" -I"$player/engine" \
    -ffunction-sections -Wl,--gc-sections "$here/host_core.c" "$player/ntr/arm9/library.c" "$player/ntr/arm9/settings.c" \
    "$player/ntr/arm9/util.c" "$player/ntr/arm9/lang.c" "$player/ntr/arm9/resource.c" \
    -Wl,--wrap=rename,--wrap=remove,--wrap=malloc -o "$out/host_core"
"$out/host_core"
# Exercise the real DS skin loader and two-slot settings file. Only VRAM is mocked.
gcc -std=gnu11 -O1 -g $san -Wall -Wextra -Werror -Wno-unused-parameter \
    -I"$here/theme-host" -I"$player/ntr" -I"$player/ntr/arm9" -I"$player/engine" \
    -ffunction-sections -Wl,--gc-sections "$here/host_themes.c" "$player/ntr/arm9/themes.c" \
    "$player/ntr/arm9/settings.c" "$player/ntr/arm9/util.c" -o "$out/host_themes"
(
    exe="$(realpath "$out/host_themes")"
    work=$(mktemp -d)
    trap 'rm -rf -- "$work"' EXIT
    cd "$work"
    mkdir -p fat:/_dsmusic/skins
    cp "$player"/ntr/skins/*.dsk fat:/_dsmusic/skins/
    "$exe"
)
# Compare the visible dirty bands with a full refresh on every test frame.
visual=(-DMUSIC_LANGUAGES -DNTR_HOST "$here/skin_probe.c" "$player/ntr/arm9/order.c" "$player/ntr/arm9/lang.c" "$player/ntr/arm9/resource.c" "$player/ntr/arm9/text.c" "$out/font12_bin.c" -I"$out" -I"$player/ntr")
gcc -std=gnu11 -O2 $san -Wall -Wextra -Werror "${visual[@]}" -o "$out/lcd-host"
"$out/lcd-host" > "$out/host-frames"
echo "DS skin: 480 full vs partial LCD frame pairs, 49152 touch positions and 32256 menu pixels and all fill widths passed"
# The ARM run exercises the block stores excluded from the host build.
. "$player/../scripts/wsl_env.sh"
if [[ -x "${QEMU:-}" ]]; then
    t="$WONDERFUL_TOOLCHAIN/toolchain/gcc-arm-none-eabi"
    "$t/bin/arm-none-eabi-gcc" -std=gnu11 -O2 -mcpu=arm946e-s+nofp -marm -nostdlib \
        -ffunction-sections -fdata-sections -Wl,--gc-sections,-z,noexecstack,-e,_start,-Ttext=0x10000 \
        "${visual[@]}" "$t/arm-none-eabi/lib/thumb/arm946e-s/libc.a" -lgcc -o "$out/lcd-arm"
    timeout 60s "$QEMU" -cpu arm926 "$out/lcd-arm" > "$out/arm-frames"
    cmp "$out/arm-frames" "$out/host-frames"
    echo "DS skin: ARMv5TE and host LCD digests match"
else
    echo "SKIPPED: qemu-arm unavailable for DS skin comparison"
fi
# The generated filter tables match the generator.
python3 "$player/ntr/tools/gen_src_tables_ntr.py" "$out/src_tables_ntr.c" >/dev/null
cmp "$out/src_tables_ntr.c" "$player/ntr/arm9/src_tables_ntr.c"
echo "src_tables_ntr.c reproduces"
# The DS arrangement and roll are reproducible without the 3D DSi page.
python3 "$player/ntr/tools/roll_audio.py" --check
gcc -std=gnu11 -O1 -g $san -Wall -Wextra -Werror "$here/roll_audio.c" -o "$out/roll_audio"
"$out/roll_audio"
bash "$here/roll_art.sh" "$out/roll"
