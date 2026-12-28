"""DSi direct launch with different launcher hand-offs. The SD contents
and ROM copy in every case are disposable. No BIOS, NAND or exploit chain.
"""
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import shutil
import struct
import sys
import zlib

from PIL import Image

from test_rom import A, B, L, LEFT, START, X, Y, DOWN, Card, ROM, Sequence, make_stress

# Storage, argv[0], hardware state and keys held during startup.
CASES = {
    "normal": ("sd", "sd:/BOOT.NDS", ()),
    "cold": ("sd", "", ("COLD",)),
    "no-argv": ("sd", "", ("CROWDED", "LOCKED")),
    "stale-sd": ("slot", "sd:/old/music.nds", ()),
    "stale-slot": ("sd", "fat:/other/player.nds", ()),
    "locked": ("sd", "sd:/BOOT.NDS", ("LOCKED",)),
    "high-wram": ("sd", "sd:/BOOT.NDS", ("HIGH_WRAM",)),
    "high-wram-l": ("sd", "sd:/BOOT.NDS", ("HIGH_WRAM", "HOLD_L")),
    "recovery": ("sd", "fat:/other/player.nds", ("HOLD_L", "NO_SDIRQ")),
    "locked-irq": ("sd", "sd:/BOOT.NDS", ("LOCKED", "NO_SDIRQ")),
}


def check_relocation(card, frame):
    """Compare the freshly relocated ARM9i image with the ROM at boot."""
    elf = Path(os.environ.get("PLAYER_ELF") or Path(sys.argv[1]) / "arm9.elf").read_bytes()
    rom = ROM.read_bytes()
    src, _, load, size = struct.unpack_from("<4I", rom, 0x1c0)
    # ELF32 little-endian PT_LOAD has the relocated VMA and the original LMA.
    phoff, = struct.unpack_from("<I", elf, 28)
    stride, count = struct.unpack_from("<HH", elf, 42)
    segments = [struct.unpack_from("<8I", elf, phoff + i * stride) for i in range(count)]
    segment, = [s for s in segments if s[0] == 1 and s[3] == load and s[4] == size]
    start = segment[2] - 0x02000000
    memory = (card.path / f"memory-{frame}.bin").read_bytes()
    assert 0 <= start <= len(memory) - size
    expected = rom[src:src + size]
    relocated = memory[start:start + size]
    if relocated != expected:
        i = next(j for j in range(size) if expected[j] != relocated[j])
        raise AssertionError(f"ARM9i changed between load 0x{load+i:08x} and RAM 0x{segment[2]+i:08x}")
    print(f"ARM9i relocation PASS: {size} bytes intact at 0x{segment[2]:08x}")


def launch(name):
    mode, argv, flags = CASES[name]
    card = Card(mode, "start-" + name, song="startup.flac")
    launch_file = card.root / "BOOT.NDS"
    shutil.copyfile(ROM, launch_file)
    if "CROWDED" in flags:
        games = card.root / "roms/nds"
        games.mkdir(parents=True)
        for i in range(72):
            (games / f"game{i:02}.nds").write_bytes(bytes(1024))
    body = f"english=1\neffects=0\npath={card.label}:/A.flac\n".encode()
    (card.root / "_dsimusic.cfg").write_bytes(b"#DSM1 %08X %08X\n" % (len(body), zlib.crc32(body)) + body)
    env = {k: v for k, v in os.environ.items() if not k.startswith("FLIPTUNE_")}
    env.update(OPENING="1", FLIPTUNE_SD32="1", FLIPTUNE_ARGV=argv)
    for key in ("COLD", "LOCKED", "NO_SDIRQ", "HIGH_WRAM"):
        if key in flags:
            env["FLIPTUNE_" + key] = "1"
    # Skip the animation after the drive is ready. Play, change to Japanese
    # from the embedded pack, pause, and check the saved drive.
    seq = Sequence(840)
    if "HOLD_L" in flags:
        seq.press(0, L, 28)
    seq.press(60, B)
    for i, key in enumerate((A, START, X, X, Y)):
        seq.press(230 + 35 * i, key)
    seq.press(394, LEFT)
    seq.press(415, LEFT)
    seq.touch(436, 128, 55)  # second language of the last page
    seq.press(510, START)
    seq.press(620, A)
    (card.path / "memory.txt").write_text("90\n")
    card.run("startup", seq, {195: "ready", 475: "language", 610: "playing"}, env=env)
    check_relocation(card, 90)
    cfg = card.config()
    assert cfg.get("language") == "2" and cfg.get("path") == card.label + ":/A.flac", (name, cfg)
    assert launch_file.read_bytes() == ROM.read_bytes()
    gap = card.signal(303, 597, [601, 1103])
    with Image.open(card.out / "language.png") as screen:
        label = screen.crop((116, 65, 248, 84)).tobytes()
    print(f"{name} startup PASS: 32 GB {mode}, language 2, settings on {card.label}:/, FLAC gap {gap} samples")
    return label


def removal(command):
    card = Card("sd", f"removal-{command}", song="startup.flac")
    env = {k: v for k, v in os.environ.items() if not k.startswith("FLIPTUNE_")}
    env.update(FLIPTUNE_NO_SDIRQ="1", FLIPTUNE_REMOVE_AT=str(command), OPENING="1")
    seq = Sequence(640)
    seq.press(0, L, 28)
    seq.press(60, B)
    if command == 25:
        # Saving a capture writes several sectors at a time.
        seq.press(240, X)
        seq.touch(302, 49, 11)
        seq.touch(380, 188, 162)
    else:
        # Changing the resume/replay setting requires a save even on a
        # cold launch with no external dictionary.
        for i, key in enumerate((START, DOWN, A, START)):
            seq.press(220 + 35 * i, key)
    card.run("remove", seq, {}, env=env)
    events = [line for line in (card.out / "remove.log").read_bytes().splitlines()
              if line.startswith(b"SD_TEST ")]
    assert events == [f"SD_TEST remove {command}".encode()], events[:6]
    print(f"{events[0].decode()} PASS: no further commands to the removed card")


if __name__ == "__main__":
    make_stress("startup.flac", 20)
    with ThreadPoolExecutor(3) as pool:
        result = list(pool.map(launch, sys.argv[3:] or CASES))
    assert len(set(result)) == 1, "language label mismatch across launches"
    if not sys.argv[3:]:
        for cmd in (17, 18, 24, 25):
            removal(cmd)
