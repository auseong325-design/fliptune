"""Static ROM validation only: no emulation or hardware execution."""
from pathlib import Path
import struct
import sys


def crc16(data):
    crc = 0xffff
    for value in data:
        crc ^= value
        for _ in range(8):
            crc = (crc >> 1) ^ (0xa001 if crc & 1 else 0)
    return crc


rom = Path(sys.argv[1]).read_bytes()
if len(rom) < 0x1000:
    raise SystemExit("ROM too short")
assert rom[0x12] == 3, "ROM must be DSi-exclusive (unit code 3)"
assert struct.unpack_from("<H", rom, 0x15e)[0] == crc16(rom[:0x15e]), "Bad header CRC"
assert struct.unpack_from("<H", rom, 0x15c)[0] == crc16(rom[0xc0:0x15c]), "Bad logo CRC"
for name, offset in (("ARM9", 0x20), ("ARM7", 0x30), ("ARM9i", 0x1c0), ("ARM7i", 0x1d0)):
    address, _, load, size = struct.unpack_from("<4I", rom, offset)
    assert size > 0 and address + size <= len(rom), f"Invalid {name} section"
    # Check the temporary destination from the ROM header, not just the final
    # ELF addresses. The boot path can clear 0x027ffe04 before relocation.
    if name == "ARM9i":
        if load < 0x02400000 or load + size > 0x027f0000:
            raise SystemExit(f"Unsafe ARM9i load range 0x{load:08x}..0x{load + size:08x} (limit 0x027f0000)")
        print(f"ARM9i before relocation: 0x{load:08x}..0x{load + size:08x}, {0x027f0000 - load - size} bytes spare")
    print(f"{name}: offset=0x{address:x}, bytes={size}")
arm9, _, _, size = struct.unpack_from("<4I", rom, 0x20)
magic = struct.pack("<I", 0xBF8DA5ED) + b" Chishm\0"
at = rom.find(magic)
assert rom.count(magic) == 1 and arm9 <= at and at + 128 <= arm9 + size, "Invalid DLDI header"
area = rom[at + 15]
# workspace.py also verifies the preserved 1.0.0 ROM, with its 16 KiB slot.
assert area in (14, 15) and rom[at + 13] <= area and at + (1 << area) <= arm9 + size, "Invalid DLDI area"
if "--require-32k" in sys.argv[2:]:
    assert area == 15, "Need space for a 32 KiB DLDI driver"
assert rom[at + 0x60:at + 0x64] == b"DLDI", "Unexpected patched driver"
if "--aligned" in sys.argv:
    if not struct.unpack_from("<I", rom, 0x4c)[0]:
        raise SystemExit("Missing internal language and toy files")
    used = struct.unpack_from("<I", rom, 0x210)[0]
    end, _, _, count = struct.unpack_from("<4I", rom, 0x1d0)
    assert end + count <= used <= len(rom), "Invalid TWL used size"
    assert len(rom) == ((used + 65535) & ~65535) and not any(rom[used:]), "Expected zero fill to 64 KiB"
    assert len(rom) <= (128 << 10) << rom[0x14], "Padded image exceeds header capacity"
    print(f"Standard ROM PASS: {used} bytes used, {len(rom) - used} bytes of padding")
print(f"PASS: DSi-only header, CRCs, ARM9/ARM7/ARM9i/ARM7i bounds, {1 << (area - 10)} KiB DLDI. Runtime NOT tested.")
