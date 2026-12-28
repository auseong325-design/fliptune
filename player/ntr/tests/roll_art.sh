#!/usr/bin/env bash
# Standalone test. Keep the mock NitroFS and all build products under OUT.
set -euo pipefail
mkdir -p "$1"
out=$(realpath "$1")
cd "$(dirname "$0")/../.."
source ../scripts/wsl_env.sh
mkdir -p "$out/nitro:"
cp ntr/data/languages.bin "$out/nitro:/languages.bin"
python3 tools/pack_font.py arm9/data/font12.bin "$out/font12.bin"
"$BLOCKSDS/tools/bin2c/bin2c" "$out/font12.bin" "$out"
flags=(-std=gnu11 -O2 -Wall -Wextra -Werror -Wno-unused-parameter -Wno-sign-compare
       -ffunction-sections -fdata-sections -DMUSIC_LANGUAGES -DNTR_HOST -DMUSIC_UI_TEST
       -I"$out" -Intr -Iarm9/source -Iengine -Icommon)
src=(ntr/tests/roll_art_probe.c ntr/drawer/{gfx,port}.c ntr/arm9/{text,lang,resource}.c "$out/font12_bin.c")
san=(-g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
gcc "${flags[@]}" "${san[@]}" -DMUSIC_NTR -c ntr/drawer/roll_art.c -o "$out/host.o"
gcc "${flags[@]}" "${san[@]}" "${src[@]}" "$out/host.o" -Wl,--gc-sections -o "$out/host"
(cd "$out" && ./host >host-frames)
echo "Roll: LCD clipping, hinge, redraw, pause, end, restart and locale widths passed"
if [[ -x "${QEMU:-}" ]]; then
    t="$WONDERFUL_TOOLCHAIN/toolchain/gcc-arm-none-eabi"
    cc="$t/bin/arm-none-eabi-gcc"
    "$cc" "${flags[@]}" -mcpu=arm946e-s+nofp -Os -mthumb -DMUSIC_NTR -include ntr/drawer/ds.h \
        -c ntr/drawer/roll_art.c -o "$out/arm.o"
    "$cc" "${flags[@]}" -mcpu=arm946e-s+nofp -marm -nostdlib \
        -Wl,--gc-sections,-z,noexecstack,-e,_start,-Ttext=0x10000 \
        "${src[@]}" "$out/arm.o" "$t/arm-none-eabi/lib/thumb/arm946e-s/libc.a" -lgcc -o "$out/arm"
    timeout 60s "$QEMU" -cpu arm926 "$out/arm" >"$out/arm-frames"
    cmp "$out/host-frames" "$out/arm-frames"
    echo "Roll: ARMv5TE and host LCD digests match"
else
    echo "SKIPPED: qemu-arm unavailable for roll comparison"
fi
