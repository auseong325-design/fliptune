"""A local nds-bootstrap homebrew loader, then Fliptune on a disposable SD.

NDS_BOOTSTRAP_HB=... [NTR_ROM=...] bash scripts/test_melonds.sh bootstrap
Add TWL_MENU=/path/to/dsimenu.srldr and use the 'twilight' target to
actually select the title in TWiLight Menu++ with default game settings.
FLIPTUNE_MENU_LOCKED=1 models a launcher that cannot change ARM7 SCFG.
FLIPTUNE_HIGH_WRAM=1 in the menu test also puts WRAM-A at 0x037c0000 and locks ARM7 SCFG.
FLIPTUNE_INSTALL=SD tests the verified card files in the staged
DSi and NTR archives instead of the minimal, renamed ROM installation.
Use Card to test both ROMs installed together on one card.
FLIPTUNE_CARD_MATRIX=1 also exercises different SD capacities and FAT layouts.
FLIPTUNE_NTR_LANG=es selects a DS language through the actual settings menu.
No NAND image, real card, or system firmware are needed.
"""
import hashlib
import os
import shutil
import subprocess
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from threading import Lock
from typing import NamedTuple
from zipfile import ZipFile

import numpy as np
from PIL import Image

from check_ds import crc16
from test_rom import A, B, DOWN, HERE, LEFT, OUTPUT, RIGHT, ROM, SOURCE, START, UP, X, Card, Sequence, make_stress
from locale_order import PICKER

MENU = os.environ.get("TWL_MENU")
NTR_LANG = os.environ.get("FLIPTUNE_NTR_LANG")
if NTR_LANG:
    codes = (Path(__file__).resolve().parents[2] / "lang/languages.tsv").read_text(encoding="utf8")
    NTR_ID = [line.split("\t")[0] for line in codes.splitlines()[1:]].index(NTR_LANG)
report_lock = Lock()


def digest(path):
    # Avoid keeping several complete menu images in RAM when running all
    # four card configurations at the same time, including over WSL mounts.
    h = hashlib.sha256()
    with path.open("rb") as f:
        while chunk := f.read(64 * 1024):
            h.update(chunk)
    return h.hexdigest()


def packages():
    edition = os.environ.get("FLIPTUNE_INSTALL")
    if not edition:
        return {}
    if edition not in ("SD", "Card"):
        raise ValueError("FLIPTUNE_INSTALL must be SD or Card")
    import workspace as ws
    version, themes = ws.check_standard(SOURCE)
    if edition == "Card":
        path = SOURCE / ws.card_name(version)
        entries = ws.card_package(SOURCE, version, themes)
        print("Installed", path.name, ws.verify_archive(path, entries))
        files = {dest: h for dest, (_, h) in entries.items()
                 if dest.startswith(("roms/", "_dsmusic/", "_dsimusic/"))}
        return {ds: (path, files) for ds in (False, True)}
    dsi = ws.sd_package(SOURCE, themes)
    ds_version, ntr = ws.ds_package(SOURCE)
    result = {}
    for ds, archive, entries in (
        (False, f"DSi-Music-{version}-{edition}.zip", dsi),
        (True, ws.ds_name(ds_version), ntr),
    ):
        path = SOURCE / archive
        print("Installed", archive, ws.verify_archive(path, entries))
        files = {dest: h for dest, (_, h) in entries.items()
                 if dest.startswith(("roms/", "_dsmusic/", "_dsimusic/"))}
        result[ds] = (path, files)
    return result


class Layout(NamedTuple):
    name: str
    size: int
    cluster: int = 0
    start: int = 63

    def check(self, path):
        # A format error may otherwise quietly leave a working default card.
        with (path / "card.img.idx").open() as index:
            assert index.readline().split() == ["SIZE", str(self.size)]
        with (path / "card.img").open("rb") as image:
            if self.start:
                mbr = image.read(512)
                assert mbr[510:] == b"\x55\xaa" and int.from_bytes(mbr[454:458], "little") == self.start
            image.seek(self.start * 512)
            boot = image.read(512)
        assert boot[510:] == b"\x55\xaa" and int.from_bytes(boot[11:13], "little") == 512
        assert int.from_bytes(boot[28:32], "little") == self.start
        assert boot[16] == (2 if self.cluster else 1)
        assert not self.cluster or boot[13] * 512 == self.cluster
        fat32 = boot[17:19] == b"\0\0"
        assert fat32 == (self.size >= 1 << 30)
        return f"FAT{32 if fat32 else 16}, tables={boot[16]}, cluster={boot[13] * 512} B, LBA={self.start}"


def layouts():
    yield Layout("256mb", 256 << 20)
    yield Layout("32gb", 32_000_000_000)
    if os.environ.get("FLIPTUNE_CARD_MATRIX") == "1":
        for gb in (1, 2, 4, 8, 16, 64, 128):
            yield Layout(f"{gb}gb", gb * 1_000_000_000)
        for kib, lba in ((4, 2048), (8, 16384), (16, 8192), (32, 2048), (64, 2048), (32, 0)):
            yield Layout(f"32gb-{kib}k-{lba}", 32_000_000_000, kib * 1024, lba)


class Boot(Card):
    def __init__(self, ds, layout, package=None):
        self.name = ("ds-" if ds else "dsi-") + layout.name
        self.path = HERE / self.name
        self.out = OUTPUT / self.name
        self.out.mkdir()
        self.root = self.path / "sd"
        self.layout = layout
        self.ds = ds
        loader = self.root / "_nds/nds-bootstrap-hb-release.nds"
        loader.parent.mkdir(parents=True)
        shutil.copyfile(os.environ["NDS_BOOTSTRAP_HB"], loader)
        # melonDS's cartridge type detector requires #### on newer
        # homebrew. Tag only the throwaway cartridge copy of the loader.
        cart = self.path / "dsi_music.nds"
        shutil.copyfile(MENU or loader, cart)
        with cart.open("r+b") as f:
            header = bytearray(f.read(0x160))
            assert len(header) == 0x160 and header[18] & 2
            assert int.from_bytes(header[0x15e:], "little") == crc16(header[:0x15e])
            header[12:16] = b"####"
            header[0x15e:] = crc16(header[:0x15e]).to_bytes(2, "little")
            f.seek(0)
            f.write(header)
        relative = Path("roms/nds/Fliptune.nds")
        rom = Path(os.environ["NTR_ROM"]) if ds else ROM
        cursor = 0
        if package:
            # Select the intended ROM by content with all other launch
            # paths still in place. Directories are hidden in this menu.
            wanted = digest(rom)
            relative, = (Path(n) for n,h in package[1].items() if n.endswith(".nds") and h == wanted)
            assert relative.parts[0] == "roms"
            siblings = sorted((Path(n) for n in package[1] if n.endswith(".nds") and
                               Path(n).parent == relative.parent), key=lambda p:p.name.lower())
            cursor = siblings.index(relative)
        if MENU:
            menu = loader.parent / "TWiLightMenu"
            (menu / "gamesettings").mkdir(parents=True)
            shutil.copyfile(MENU, menu / "dsimenu.srldr")
            # Placeholders keep the menu from searching for these
            # unrelated applications on the (absent) system NAND.
            for app in ("pictochat.nds", "dlplay.nds"):
                (loader.parent / app).touch()
            (menu / "settings.ini").write_text(
                f"[SRLOADER]\nROM_FOLDER = sd:/{relative.parent.as_posix()}\nCURSOR_POSITION = {cursor}\n"
                "SHOW_DIRECTORIES = 0\nSHOW_BOX_ART = 0\nSHOW_MAIN_MENU = 0\nLANGUAGE = 1\n")
        else:
            (loader.parent / "nds-bootstrap.ini").write_text(
                f"[NDS-BOOTSTRAP]\nNDS_PATH = sd:/{relative.as_posix()}\n"
                f"SAV_PATH = sd:/{relative.with_suffix('.sav').as_posix()}\nHOMEBREW_ARG = \n"
                "GUI_LANGUAGE = en\nLANGUAGE = -1\nREGION = -1\nRAM_DRIVE_PATH = sd:/null.img\n"
                f"DSI_MODE = {int(not ds)}\nBOOST_CPU = {int(not ds)}\nBOOST_VRAM = 0\n"
                "DEBUG = 0\nLOGGING = 0\n")
        target = self.root / relative
        self.keep = {}
        if package:
            # Extract only paths from the source inventory, and keep the
            # hashes of every companion file across both launches.
            path, files = package
            with ZipFile(path) as z:
                for name, expected in files.items():
                    dest = self.root / name
                    dest.parent.mkdir(parents=True, exist_ok=True)
                    with z.open(name) as src, dest.open("xb") as out:
                        shutil.copyfileobj(src, out)
                    assert digest(dest) == expected, name
                    self.keep[dest] = expected
            assert self.keep[target] == digest(rom)
        else:
            target.parent.mkdir(parents=True)
            shutil.copyfile(rom, target)
            if ds:
                shutil.copytree(rom.parent / "codecs", self.root / "_dsmusic/codecs")
                shutil.copyfile(rom.parent / "languages.bin", self.root / "_dsmusic/languages.bin")
            else:
                shutil.copytree(SOURCE / "themes/crystal", self.root / "_dsimusic/themes/crystal")
            self.keep[target] = digest(rom)
        song = self.root / "test.flac"
        shutil.copyfile(HERE / "drawer.flac", song)
        guard = target.with_name("keep.dat")
        guard.write_bytes(bytes(range(256)) * 7)
        self.keep.update({p: digest(p) for p in (loader, song, guard)})
        if MENU:
            self.keep[menu / "dsimenu.srldr"] = digest(Path(MENU))

    def play(self, label, seq, shots):
        if MENU:
            # Count the menu launch separately from the player actions.
            select = Sequence(580)
            select.press(420, A)
            seq.frames[:0] = select.frames
            shots = [390, 570] + [i + len(select.frames) for i in shots]
        with (self.path / "sequence.txt").open("w") as f:
            for i, row in enumerate(seq.frames):
                row[4] = int(i in shots)
                print(*row, file=f)
        env = dict(os.environ, OPENING="1")
        env["FLIPTUNE_SD_BYTES"] = str(self.layout.size)
        env.pop("FLIPTUNE_SD_CLUSTER", None)
        env.pop("FLIPTUNE_SD_LBA", None)
        if self.layout.cluster:
            env["FLIPTUNE_SD_CLUSTER"] = str(self.layout.cluster)
            if self.layout.start:
                env["FLIPTUNE_SD_LBA"] = str(self.layout.start)
        with (self.out / f"{label}.log").open("wb") as log:
            subprocess.run([HERE / "run", "sd"], cwd=self.path, timeout=300, check=True,
                           stdout=log, stderr=log, env=env)
        self.frames = np.loadtxt(self.path / "frames.txt", dtype=np.int64)
        self.pcm = np.fromfile(self.path / "out.s16", "<i2").reshape(-1, 2)
        assert len(self.frames) == len(seq.frames) and len(self.pcm) == self.frames[-1]
        if MENU:
            self.frames = self.frames[len(select.frames):]
        for i in shots:
            raw = (self.path / f"shot-{i}.raw").read_bytes()
            img = Image.frombytes("RGB", (256, 384), raw, "raw", "BGRX")
            img.save(self.out / f"{label}-{i}.png")
        for p, before in self.keep.items():
            assert digest(p) == before, p

    def position(self, volume):
        if not self.ds:
            cfg = self.config()
            assert cfg["path"] == "sd:/test.flac", cfg
            return int(cfg["pos_ms"])
        saved = (self.root / "_dsmusic/settings.bin").read_bytes()
        slots = [saved[i:i+540] for i in (0, 1024)]
        for row in slots:
            assert len(row) == 540 and row[:4] == b"NDSM"
            h = 2166136261
            for byte in row[:536]:
                h = (h ^ byte) * 16777619 & 0xffffffff
            assert h == int.from_bytes(row[536:], "little")
        latest = max(slots, key=lambda s: int.from_bytes(s[18:20], "little"))
        assert latest[8] == volume and latest[280:290] == b"test.flac\0", (
            self.name, "volume", latest[8], "expected", volume, "path", latest[280:290])
        if NTR_LANG:
            assert latest[12] == NTR_ID, (self.name, NTR_LANG, latest[:24])
        return int.from_bytes(latest[20:24], "little")


def test(ds, layout, package=None):
    card = Boot(ds, layout, package)
    # The two emulator instances otherwise start with the same RTC. The
    # folder mirror skips fixed-size saves written within the same two-
    # second FAT time slot, even when the sectors themselves have changed.
    clock = card.path / "clock.txt"
    clock.write_text("2026 12 23 10\n")
    # NTR writes the first resume point once the queue is full enough.
    # On a card with both packs the initial read may still be completing
    # at frame 700. Change the volume after the measured signal window,
    # then allow its two-second settings debounce to finish before reboot.
    together = ds and bool(package) and "roms/dsi_music.nds" in package[1]
    # Fresh cards open the language list. Selection returns to root row 0.
    keys = [A]
    if ds and NTR_LANG:
        delta = PICKER.index(NTR_LANG) - PICKER.index("en")
        pages, rows = divmod(abs(delta), 6)
        keys = [RIGHT if delta > 0 else LEFT] * pages + [DOWN if delta > 0 else UP] * rows + [A]
    shift = len(keys) * 40 + 180
    seq = Sequence((1290 if together else 1170) + shift)
    for n, key in enumerate(keys):
        seq.press(365 + n * 40, key)
    rows = 5 if ds else 2
    for n in range(rows):
        seq.press(365 + shift + n * 40, DOWN)
    seq.press(600 + shift, A)
    if ds:
        # On the 32 GB card with 4 KiB clusters a read can cover a whole
        # tap. The VBlank queue must preserve it exactly once, through save
        # and reboot. Keep the usual five-frame input on the other layouts.
        seq.press((940 if together else 700) + shift, X, 2 if layout.cluster == 4096 else 5)
    else:
        seq.press(940 + shift, A)
    shots = [320, 365 + shift - 60]
    card.play("first", seq, shots + [i + shift for i in (560, 810, 1120)])
    geometry = layout.check(card.path)
    # With unbuffered output, concurrent print calls can splice two
    # card names or a FAT record and the next launch into one line.
    with report_lock:
        print(card.name, geometry)
    gap = card.signal(755 + shift, 910 + shift, [601, 1103])
    first = card.position(25)
    assert 1000 < first < 9500, first
    # Start a fresh console on the very same virtual SD, resume from
    # pause, then save another position. The NTR volume must also persist.
    clock.write_text("2026 12 23 11\n")
    seq = Sequence(1080 if together else 960)
    seq.press(425, START if ds else A)
    if ds:
        seq.press(810 if together else 550, X)
    else:
        seq.press(810, A)
    card.play("again", seq, [390, 740])
    card.silence(345, 410)
    gap = max(gap, card.signal(600, 775, [601, 1103]))
    again = card.position(26)
    assert first + 1500 < again < first + 9500, (first, again)
    with report_lock:
        print(f"{card.name} {'menu' if MENU else 'bootstrap'} PASS: two starts, FLAC 24/96, 601/1103 Hz, gap {gap} samples, "
              f"resume {first} -> {again} ms, ROM and card files unchanged")


if __name__ == "__main__":
    print("nds-bootstrap", digest(Path(os.environ["NDS_BOOTSTRAP_HB"])))
    high_wram = MENU and os.environ.get("FLIPTUNE_HIGH_WRAM")
    print("ARM7 SCFG", "locked" if high_wram or os.environ.get("FLIPTUNE_MENU_LOCKED") else "open")
    if high_wram:
        print("ARM7 WRAM-A at 0x037c0000")
    if MENU:
        print("TWiLight Menu++", digest(Path(MENU)))
    print("NTR", digest(Path(os.environ["NTR_ROM"])))
    if NTR_LANG:
        print("NTR settings language", NTR_LANG, NTR_ID)
    print("TWL", digest(ROM))
    cards = packages()
    make_stress("drawer.flac", 32)
    with ThreadPoolExecutor(4) as pool:
        for job in [pool.submit(test, ds, layout, cards.get(ds)) for layout in layouts() for ds in (False, True)]:
            job.result()
