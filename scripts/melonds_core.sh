# Shared by test_melonds.sh and test_wifi.sh. Requires $stage, $flavor and $root.
# No BIOS, firmware or NAND dumps are used. Direct boot with built-in
# FreeBIOS is tested against this exact API and SD write implementation.
commit=068ef39083b4983819ee4ee25c748ff4be59f049
checkout="${MELONDS_SOURCE:-$root/research/upstream/melonDS-core}"
cd "$stage"
if ! git -C "$checkout" cat-file -e "$commit^{commit}" 2>/dev/null; then
    checkout="$stage/upstream"
    git init -q --bare "$checkout"
    git -C "$checkout" fetch -q --no-tags --depth=1 https://github.com/melonDS-emu/melonDS.git "$commit"
fi
mkdir source
git -C "$checkout" archive "$commit" | tar -C source -xf -
if [[ "$flavor" == teak-dma ]]; then
    echo "Teakra DMA 0x4000 adapter for temporary melonDS sources; original ROM"
    python3 "$root/scripts/teak_dma_test.py" source/src/teakra
fi
if [[ "$flavor" == startup ]]; then
    # One-shot removal in a disposable card. DETECT stays high to model
    # a swap before the host has checked the removal event. Report all
    # command attempts, without allowing another access to the image.
    python3 - source/src/DSi_SD.cpp <<'PY'
from pathlib import Path
import sys

path = Path(sys.argv[1])
code = path.read_text()
where = 'u8 cmd = Command & 0x3F;'
assert code.count(where) == 1
inject = r"""
            if (!Num && !(PortSelect & 1)) {
                static const char* event = std::getenv("FLIPTUNE_REMOVE_AT");
                static bool removed = false;
                if (event && (removed || cmd == std::atoi(event))) {
                    std::fprintf(stderr, "SD_TEST %s %u\n", removed ? "after" : "remove", (unsigned)cmd);
                    removed = true;
                    IRQStatus |= (1u << 3);
                    return;
                }
            }
"""
path.write_text('#include <cstdio>\n#include <cstdlib>\n' + code.replace(where, where + inject))
PY
fi
if [[ "$flavor" == twilight ]]; then
    echo "CMD_BUSY for SD multi-block reads in the temporary TWiLight Menu++ core only"
    python3 - source/src/DSi_SD.cpp <<'PY'
from pathlib import Path
import sys

# The pinned core masks bit 14 of STATUS1 to zero. TWiLight's ARM7
# waits for it to rise after CMD18 before waiting for DATA_END.
path = Path(sys.argv[1])
code = path.read_text()
old = "case 0x01E: return ((IRQStatus >> 16) & 0x8B7F);"
assert code.count(old) == 1
path.write_text(code.replace(old, """case 0x01E: {
        bool busy = !Num && (Command & 0x3F) == 18 &&
                    (!DataFIFO[0].IsEmpty() || !DataFIFO[1].IsEmpty() || !DataFIFO32.IsEmpty());
        return ((IRQStatus >> 16) & 0x8B7F) | (busy ? 0x4000 : 0);
    }"""))
PY
fi
if [[ "${FLIPTUNE_CARD_MATRIX:-}" == 1 && ( "$flavor" == twilight || "$flavor" == bootstrap ) ]]; then
    # Configure only the formatter of the disposable FAT images. Never
    # pass a real drive to a formatting tool. Keep both SD I/O paths intact.
    python3 - <<'PY'
from pathlib import Path

storage = Path("source/src/FATStorage.cpp")
code = storage.read_text()
assert code.count("fsopt.n_fat = 1;") == 1
storage.write_text("#include <cstdlib>\n" + code.replace("fsopt.n_fat = 1;", """
        fsopt.n_fat = 1;
        if (const char* unit = std::getenv("FLIPTUNE_SD_CLUSTER")) {
            fsopt.au_size = std::strtoul(unit, nullptr, 10);
            fsopt.n_fat = 2;
            if (!std::getenv("FLIPTUNE_SD_LBA")) fsopt.fmt |= FM_SFD;
        }"""))

# Use the same LBA in the MBR partition entry and the FAT boot sector.
# Retain FatFs's original CHS geometry and default single-FAT layout.
formatter = Path("source/src/fatfs/ff.c")
code = formatter.read_text()
for old, new in (("nxt_alloc32 = n_sc;", "nxt_alloc32 = TEST_LBA;"),
                 ("b_vol = N_SEC_TRACK;", "b_vol = TEST_LBA;")):
    assert code.count(old) == 1
    code = code.replace(old, new)
formatter.write_text("""#include <stdlib.h>
#define TEST_LBA (getenv("FLIPTUNE_SD_LBA") ? strtoul(getenv("FLIPTUNE_SD_LBA"), NULL, 10) : 63)
""" + code)
PY
fi
echo "Building melonDS $commit (interpreter, software video)"
cmake -S source -B core -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DCMAKE_BUILD_TYPE=Release \
      -DENABLE_OGLRENDERER=OFF -DENABLE_GDBSTUB=OFF -DENABLE_JIT=OFF \
      -DENABLE_LTO_RELEASE=OFF -DBUILD_QT_SDL=OFF >core.log 2>&1 &&
    cmake --build core --target core -j4 >>core.log 2>&1 || { tail -40 core.log; exit 1; }
