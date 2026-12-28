"""Visit every language from a renamed ROM."""
from concurrent.futures import ThreadPoolExecutor
import hashlib
from pathlib import Path
import shutil
import zlib

from PIL import Image

from test_rom import A, B, DOWN, RIGHT, START, X, Y, Card, ROM, Sequence, make_stress
from locale_order import PICKER

CODES = [s.split('\t')[0] for s in
         (Path(__file__).resolve().parents[2] / 'lang/languages.tsv').read_text(encoding='utf8').splitlines()[1:]]


def install(card):
    target = card.root / 'roms/nds/Fliptune.nds'
    target.parent.mkdir(parents=True)
    shutil.copyfile(ROM, target)
    return target


def first_use(mode):
    card = Card(mode, 'welcome', song='languages.flac', first_use=True)
    install(card)
    seq = Sequence(330)
    if mode == 'sd':
        seq.press(180, DOWN)
        seq.press(205, A)
    else:
        seq.press(180, A)
    card.run('first', seq, {160: 'welcome', 302: 'home'})
    saved = card.config()
    assert saved['english'] == '1'
    assert int(saved.get('language', 0)) == (CODES.index('es') if mode == 'sd' else 0)
    card.run('second', Sequence(310), {290: 'reboot'})
    def screen(name):
        with Image.open(card.out / f'{name}.png') as im:
            return im.crop((0, 220, 256, 340)).tobytes()
    assert screen('welcome') != screen('home') == screen('reboot')
    print(f'{mode} first run PASS: selection, immediate save, no prompt on reboot')


def shortcuts(mode):
    card = Card(mode, 'picker', song='languages.flac')
    target = install(card)
    seq = Sequence(850)
    for i, button in enumerate((START, X, X)):
        seq.press(145 + i * 30, button)
    seq.touch(255, 239, 62)   # next language
    seq.touch(310, 156, 62)   # current name opens the list
    seq.press(360, DOWN)
    seq.press(395, B)
    seq.touch(452, 92, 62)    # previous language
    seq.press(505, RIGHT, 60)  # no key repeat on a card read
    seq.press(625, START)
    card.run('fresh', seq, {240: 'fresh', 295: 'next', 343: 'picker', 432: 'cancel',
                            488: 'previous', 605: 'held'})

    def label(shot):
        with Image.open(card.out / f'{shot}.png') as im:
            return im.crop((116, 65, 248, 84)).tobytes()

    assert label('fresh') == label('previous') != label('next')
    assert label('next') == label('cancel') == label('held')
    assert PICKER[PICKER.index('en')+1] == 'es'
    assert card.config()['language'] == str(CODES.index('es'))
    assert hashlib.sha256(target.read_bytes()).digest() == hashlib.sha256(ROM.read_bytes()).digest()
    # Break the saved language only in the card's disposable ROM copy.
    # A failed restore and a failed switch must not erase the selection.
    saved = target.read_bytes()
    spanish = (Path(__file__).resolve().parents[2] / "assets/lang/es.bin").read_bytes()
    assert saved.count(spanish) == 1
    broken = saved.replace(spanish, bytes(len(spanish)))
    # Direct boot on Slot-1 injects the cartridge image into the virtual
    # volume on every launch. Damage the same table in that copy as well.
    cart = card.path / 'dsi_music.nds'
    assert cart.read_bytes() == saved
    target.write_bytes(broken)
    try:
        if mode == 'slot':
            cart.write_bytes(broken)
        seq = Sequence(560)
        for i, button in enumerate((START, X, X)):
            seq.press(145 + i * 30, button)
        seq.touch(260, 239, 62)
        seq.press(372, START)
        card.run('missing', seq, {240: 'missing', 329: 'failed'},
                 expected_rom=broken if mode == 'slot' else None)
        assert label('missing') == label('failed') == label('fresh')
        assert card.config()['language'] == str(CODES.index('es'))
    finally:
        target.write_bytes(saved)
        if mode == 'slot':
            cart.write_bytes(saved)
    seq = Sequence(330)
    for i, button in enumerate((START, X, X)):
        seq.press(145 + i * 30, button)
    card.run('restore', seq, {290: 'restore'})
    assert label('restore') == label('next')
    print(f'{mode} picker PASS: English, Spanish, arrows, cancel, hold, restore')


def visit(mode):
    card = Card(mode, 'languages', song='languages.flac')
    target = install(card)
    # Start from an old config without a language number.
    cfg = f"english=0\neffects=0\ntheme_id=crystal\npath={card.label}:/A.flac\n".encode()
    (card.root / '_dsimusic.cfg').write_bytes(b'#DSM1 %08X %08X\n' % (len(cfg), zlib.crc32(cfg)) + cfg)
    seq = Sequence(3840)
    for i, button in enumerate([A, START, X, X]):
        seq.press(140 + i * 30, button)
    shots = {193: 'start', 250: 'input-ko'}
    start = PICKER.index("ko")
    for i in range(1, len(PICKER)):
        row = (start+i) % len(PICKER)
        at = 260 + 56 * (i - 1)
        seq.press(at, A if i % 2 else Y)
        if not row % 6:
            seq.touch(at + 16, 226, 175)
        seq.touch(at + 32, 128, 33 + 22 * (row % 6))
        shots[at + 50] = 'input-' + PICKER[row]
    seq.press(3520, START)
    seq.press(3590, A)
    shots[3700] = 'last'
    card.run('all', seq, shots)
    config = card.config()
    last = PICKER[start-1]
    assert config['language'] == str(CODES.index(last)) and config['english'] == '1', config
    # The top right shows the current language name, below the bar.
    # Distinct names catch an English fallback masquerading as a switch.
    def name(code):
        with Image.open(card.out / f'input-{code}.png') as im:
            return im.crop((116, 65, 248, 84)).tobytes()
    seen = {}
    for code in CODES:
        label = name(code)
        assert label not in seen, (code, seen.get(label))
        seen[label] = code
    gap = max(card.signal(f, f+190, [601,1103]) for f in range(220, 3300, 175))
    seq = Sequence(390)
    for i, button in enumerate([START, X, X]):
        seq.press(155 + i * 30, button)
    card.run('restore', seq, {308: 'input-restore'})
    assert name('restore') == name(last)
    assert hashlib.sha256(target.read_bytes()).digest() == hashlib.sha256(ROM.read_bytes()).digest()
    assert not (card.data / 'lang').exists()
    print(f'{mode} languages PASS: {len(seen)} labels, renamed ROM, FLAC 24/96 gap {gap} samples, persisted after reboot')
    first_use(mode)
    shortcuts(mode)


if __name__ == '__main__':
    make_stress('languages.flac', 70)
    with ThreadPoolExecutor(2) as pool:
        list(pool.map(visit, ['sd', 'slot']))
