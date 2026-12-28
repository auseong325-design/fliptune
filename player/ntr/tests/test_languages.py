#!/usr/bin/env python3
"""DS slot boot, pocket keyboard, language persistence and card fallback.

Usage: python3 test_languages.py WORKDIR EVIDENCE [codes ...]
WORKDIR has the same disposable melonDS runner and ROM as test_ntr.py.
"""
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import os
import shutil
import sys

from test_ntr import A, B, DOWN, LEFT, RIGHT, UP, X, Boot, Seq, save_png, tone, settings_record

PLAYER = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(PLAYER / 'tools'))
from locale_order import PICKER

LOCALES = [s.split('\t')[0] for s in (PLAYER / 'lang/languages.tsv').read_text(encoding='utf8').splitlines()[1:]]
BOARDS = defaultdict(list)
for line in (PLAYER / 'tools/keyboards.tsv').read_text(encoding='utf8').splitlines()[1:]:
    code, start, name, base, shifted = line.split('\t')
    BOARDS[code].append((start, base.replace('/', ''), shifted.replace('/', '')))


def settings(code):
    return settings_record(LOCALES.index(code), resume=0)


def sample(code):
    # (filename stem, X presses, zero-based keys). A different file sorts
    # first: an empty query, or no match, cannot accidentally pass.
    if code == 'ko':
        return '바다', 0, [10, 27]
    if code == 'en':
        return 'quartz', 0, [10]
    if code == 'zh-Hans':
        return '中国', 0, [30, 24]  # ZG
    start, keys, _ = BOARDS[code][0]
    word = {'zh-Hant': 'ㄓㄍ', 'ar': 'سلام', 'fa': 'سلام', 'he': 'שלום',
            'ja': 'あい', 'es': 'ñ', 'th': 'ดี'}.get(code)
    if word is None:
        word = next(c for c in keys if ord(c) > 127 and c.isalpha())
    target = {'zh-Hant': '中國', 'es': 'mañana'}.get(code, word)
    return target, int(start == 'abc'), [keys.index(c) for c in word]


def save(b, evidence, prefix):
    for key, frame in b.seq.shots.items():
        save_png((b.out / f'shot-{frame}.raw').read_bytes(), evidence / f'{prefix}-{key}.png')


def locale(work, evidence, code):
    target, presses, keys = sample(code)
    sd = work / code / 'sd'
    card = sd / '_dsmusic'
    card.mkdir(parents=True)
    (card / 'settings.bin').write_bytes(settings(code))
    for name in ('00', '99-' + target):
        shutil.copyfile(work / 'tone.mp3', sd / (name + '.mp3'))
    s = Seq()
    s.wait(180)
    s.shot('home')
    s.press(DOWN)
    s.press(A)
    s.wait(18)
    s.shot('settings')
    s.press(A)
    s.wait(12)
    s.shot('languages')
    s.press(B)
    s.press(B)
    s.wait(16)
    s.combo(UP)
    s.wait(16)
    for _ in range(presses):
        s.press(X)
    s.wait(12)
    s.shot('pad')
    for k in keys:
        s.tap(15 + k % 10 * 25, 47 + k // 10 * 31)
    s.wait(14)
    s.shot('typed')
    s.press(A)
    s.wait(85)
    s.shot('play')
    b = Boot(work, code, 'boot', s)
    save(b, evidence, code)
    before, menu, end = b.shot('home'), b.shot('languages'), b.shot('play')
    ok = (before['dsi_mode'] == 0 and before['card_ok'] == 1 and before['english'] == LOCALES.index(code)
          and menu['list_kind'] == 4 and menu['list_count'] == len(LOCALES)
          and menu['cursor'] == PICKER.index(code) and end['english'] == before['english']
          and end['state'] == 2 and end['path'] == 'fat:/99-' + target + '.mp3'
          and end['elapsed_ms'] > 300 and not end['underruns'] and not end['decode_errors'])
    return ok, f"{code} language {before['english']}, picker {menu['cursor']}, {end['path']}, state {end['state']}"


def memo(work, evidence, code):
    # Exercise the overlay's separate full keyboard. Check stored bytes,
    # not just the legend: Shift, secondary pages and right-to-left text.
    folder = 'memo-' + code
    sd = work / folder / 'sd'
    card = sd / '_dsmusic'
    card.mkdir(parents=True)
    (card / 'settings.bin').write_bytes(settings(code))
    s = Seq()
    s.wait(175)
    for key in (DOWN, DOWN, A):
        s.press(key)
    s.wait(95)
    s.shot('drawer')
    s.tap(44, 45)
    s.wait(65)

    def put(i):
        if i < 30:
            s.tap(15 + (i % 10) * 25, (64, 89, 116)[i // 10])
        else:
            s.tap(52 + (i - 30) * 25, 144)

    if code in ('ko', 'en'):
        put(10)
        if code == 'ko':
            put(27)
            expected = '바'
        else:
            s.tap(20, 143)
            put(10)
            expected = 'qQ'
    else:
        expected = ''
        if BOARDS[code][0][0] == 'abc':
            s.press(X)
        for i, (_, base, shifted) in enumerate(BOARDS[code]):
            if i:
                s.press(X)
            word = {'ar': 'سلام', 'fa': 'سلام', 'he': 'שלום', 'th': 'ดี'}.get(code)
            if word:
                for c in word:
                    put(base.index(c))
                expected += word
            else:
                at = next(j for j, ch in enumerate(base) if ord(ch) > 127 and ch.isalpha())
                put(at)
                s.tap(20, 143)
                put(at)
                expected += base[at] + shifted[at]
    s.wait(20)
    s.shot('input')
    s.tap(230, 10)
    s.wait(135)
    s.press(B)
    s.wait(65)
    b = Boot(work, folder, 'write', s)
    save(b, evidence, folder)
    files = [p.read_text(encoding='utf8') for p in (sd / 'Drawer').rglob('*.txt')]
    ok = files == [expected] and not b.rows[-1]['save_failures']
    return ok, f'{code} drawer expected {expected!r}, saved {files!r}'


def first_use(work, evidence):
    for code in ('en', 'es'):
        case = 'new-' + code
        sd = work / case / 'sd'
        sd.mkdir(parents=True)
        s = Seq()
        s.wait(180)
        s.shot('welcome')
        s.wait(15)
        if code == 'es':
            s.tap(88, 97)  # one tap on the row below English
        else:
            s.press(A)
        s.wait(80)
        s.shot('home')
        b = Boot(work, case, 'select', s, first_use=True)
        save(b, evidence, case)
        assert b.shot('welcome')['cursor'] == PICKER.index('en')
        assert b.shot('welcome')['list_count'] == len(LOCALES)
        assert b.shot('home')['list_kind'] == 0
        assert (sd / '_dsmusic/settings.bin').read_bytes()[12] == LOCALES.index(code)
        s = Seq()
        s.wait(180)
        b = Boot(work, case, 'reboot', s, first_use=True)
        assert b.rows[-1]['list_kind'] == 0 and b.rows[-1]['english'] == LOCALES.index(code)
        print('PASS first run and reboot', code)


def switch(work, evidence):
    sd = work / 'switch' / 'sd'
    sd.mkdir(parents=True)
    shutil.copyfile(work / 'tone.mp3', sd / 'play.mp3')
    s = Seq()
    s.wait(165)
    s.files()
    s.press(A)
    s.wait(90)
    s.press(UP)
    s.press(UP)
    s.press(A)
    s.wait(18)
    s.shot('fresh')
    s.tap(228, 34)   # English -> Spanish, then back with the other arrow
    s.wait(18)
    s.shot('touch-es')
    s.tap(92, 34)
    s.wait(16)
    s.shot('touch-en')
    s.press(RIGHT)
    s.wait(18)
    s.shot('key-es')
    s.press(LEFT)
    s.wait(16)
    s.tap(154, 34)   # name opens list on current language
    s.wait(14)
    s.shot('choose')
    s.press(DOWN)
    s.tap(88, 97)    # English opens on row 2, Spanish just below
    s.wait(30)
    s.shot('es')
    current = PICKER.index('es')
    other = ['nl', 'pt-PT', 'pt-BR', 'ru', 'zh-Hans', 'zh-Hant']
    for code in other:
        s.press(A)
        target = PICKER.index(code)
        pages, rows = divmod(abs(target-current), 6)
        for _ in range(pages):
            s.press(RIGHT if target > current else LEFT)
        for _ in range(rows):
            s.press(DOWN if target > current else UP)
        current = target
        s.press(A)
        s.wait(20)
        s.shot(code)
    s.wait(250)
    b = Boot(work, 'switch', 'save', s)
    save(b, evidence, 'switch')
    for shot, code in [('fresh', 'en'), ('touch-es', 'es'), ('touch-en', 'en'), ('key-es', 'es')]:
        r = b.shot(shot)
        assert r['list_kind'] == 2 and r['english'] == LOCALES.index(code), (shot,r['english'])
    assert b.shot('choose')['cursor'] == PICKER.index('en')
    for code in ['es', *other]:
        r = b.shot(code)
        assert r['english'] == LOCALES.index(code) and r['list_kind'] == 2 and r['state'] == 2, code
    last = b.rows[-1]
    assert not last['underruns'] and not last['save_failures'] and last['saves'] and not last['decode_errors']
    s = Seq()
    s.wait(190)
    s.shot('restored')
    b = Boot(work, 'switch', 'restart', s)
    assert b.shot('restored')['english'] == LOCALES.index('zh-Hant')
    save(b, evidence, 'switch')
    print('PASS touch, page navigation, switching during MP3 playback, save and restart')


def fallback(work, evidence):
    # Only a test copy is altered. The ROM header, file tables, program and
    # compressed blocks on the real card are never modified.
    base = work / 'fallback'
    card = base / 'sd/_dsmusic'
    card.mkdir(parents=True)
    saved = settings('es')
    (card / 'settings.bin').write_bytes(saved)
    pack = (PLAYER / 'ntr/data/languages.bin').read_bytes()
    rom = (work / 'ds_music.nds').read_bytes()
    assert rom.count(pack) == 1
    (base / 'ds_music.nds').write_bytes(rom.replace(pack, bytes(len(pack))))
    for name, body, expected in [('missing', None, 1), ('short', pack[:100], 1), ('card', pack, LOCALES.index('es'))]:
        if body:
            (card / 'languages.bin').write_bytes(body)
        s = Seq()
        s.wait(200)
        s.shot(name)
        b = Boot(work, 'fallback', name, s)
        save(b, evidence, 'fallback')
        assert b.rows[-1]['english'] == expected, name
        assert (card / 'settings.bin').read_bytes() == saved
    print('PASS missing and truncated data, SD fallback, saved language preserved')


def loader_paths(work, evidence):
    # A working DLDI is independent of argv[0]. Never probe a second
    # cartridge if a menu omits the path or concatenates the last component.
    for case, mode, embedded, mirror in [('repair', 'joined', True, False),
                                          ('external', 'joined', False, True),
                                          ('no-path', 'noargv', False, True),
                                          ('no-data', 'noargv', False, False)]:
        base = work / case
        card = base / 'sd/_dsmusic'
        card.mkdir(parents=True)
        saved = settings('es')
        (card / 'settings.bin').write_bytes(saved)
        if embedded:
            (base / 'sd/roms').mkdir()
            shutil.copyfile(work / 'ds_music.nds', base / 'sd/roms/ds_music.nds')
        if mirror:
            shutil.copyfile(PLAYER / 'ntr/data/languages.bin', card / 'languages.bin')
        s = Seq()
        s.wait(200)
        s.shot('root')
        s.press(DOWN)
        s.press(A)
        s.wait(60)
        s.shot('settings')
        b = Boot(work, case, 'run', s, mode=mode)
        save(b, evidence, case)
        last = b.shot('settings')
        assert last['card_ok'] and last['list_kind'] == 2, case
        assert last['english'] == (LOCALES.index('es') if embedded or mirror else 1), case
        assert (card / 'settings.bin').read_bytes() == saved, case
        print('PASS launcher path', case, 'language', last['english'])


def main():
    work, evidence = Path(sys.argv[1]), Path(sys.argv[2])
    evidence.mkdir(exist_ok=True, parents=True)
    tone(work / 'tone.mp3', 632, 44100, 22, 'libmp3lame', extra=['-b:a', '128k'])
    with ThreadPoolExecutor(max_workers=min(6, os.cpu_count() or 1)) as pool:
        codes = sys.argv[3:] or LOCALES
        results = list(pool.map(lambda c: locale(work, evidence, c), codes))
        results += list(pool.map(lambda c: memo(work, evidence, c), codes))
    for ok, line in results:
        print(('PASS ' if ok else 'FAIL ') + line)
    first_use(work, evidence)
    switch(work, evidence)
    fallback(work, evidence)
    loader_paths(work, evidence)
    if not all(ok for ok, _ in results) or sys.argv[3:]:
        raise SystemExit('Failed or partial language run')
    print(f'all {len(codes)} language boots, searches, playback and drawer writes passed')


if __name__ == '__main__':
    main()
