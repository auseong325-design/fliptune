#!/usr/bin/env python3
"""DS title menu and two-LCD credits on the same NTR harness as test_ntr.py."""
from pathlib import Path
import os
import shutil
import sys

import numpy as np
from PIL import Image

from test_ntr import A, B, START, RIGHT, LEFT, UP, DOWN, L, R, Y, RATE, Boot, Seq, tone
from test_languages import settings, save
from test_drawer import DESK, Pen

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from roll_audio import arrangement, hz


def capture(work, evidence, case, s):
    b = Boot(work, case, 'result', s)
    save(b, evidence, case)
    print(b.summary)
    last = b.rows[-1]
    for k in ('underruns', 'ack_timeouts', 'decode_errors', 'open_failures', 'save_failures', 'bad_frames'):
        assert not last[k], (case, k, last[k])
    return b


def screen(b, shot):
    return (b.out / f'shot-{b.seq.shots[shot]}.raw').read_bytes()


def tools(work, evidence):
    sd = work / 'tools' / 'sd' / 'Album'
    sd.mkdir(parents=True)
    for i in range(9):
        shutil.copyfile(work / 'tone.mp3', sd / f'{i:02}-Song.mp3')
    s = Seq()
    s.wait(175)
    s.files()
    s.press(A)
    s.wait(30)
    s.press(A)
    s.wait(90)
    s.shot('player')

    def title():
        s.tap(88, 11)

    # A drag off a button shouldn't select the underlying file on lift.
    title()
    s.wait(12)
    s.shot('menu')
    s.wait(5, touch=(192, 40))
    s.wait(5, touch=(64, 72))
    s.wait(15)
    s.shot('cancel')
    s.tap(190, 40)
    s.wait(15)
    s.shot('queue')
    s.tap(248, 147)
    s.wait(10)
    s.shot('last')
    s.tap(90, 139)
    s.tap(90, 139)
    s.wait(40)
    s.shot('chosen')
    s.press(B)
    s.wait(15)
    s.shot('back')
    for name in ('mute', 'restore'):
        title()
        s.tap(190, 102)
        s.wait(30)
        s.shot(name)
    title()
    s.tap(60, 134)
    s.wait(90)
    s.shot('timer')
    for _ in range(3):
        s.tap(60, 134)
    s.wait(20)
    s.shot('off')
    s.press(B)
    title()
    s.tap(64, 40)
    s.wait(20)
    s.shot('find')
    s.tap(240, 14)
    s.wait(12)
    s.shot('next')
    s.tap(220, 174)
    s.wait(60)
    s.shot('end')
    title()
    s.tap(60, 103)
    s.wait(30)
    s.shot('spectrum')
    s.press(B)
    title()
    s.tap(190, 134)    # Select tracks
    s.wait(25)
    s.shot('select')
    for action, y in (('empty_play', 40), ('empty_save', 72)):
        title()
        s.tap(60, y)
        s.wait(24)
        s.shot(action)
    title()
    s.tap(190, 103)    # Memory card in the selection menu
    s.wait(30)
    s.shot('root')
    title()
    s.tap(190, 134)    # Cancel selection
    title()
    s.tap(60, 72)      # Now playing
    s.wait(45)
    s.shot('located')
    title()
    s.tap(190, 134)
    s.press(A)
    s.press(DOWN)
    s.press(A)
    title()
    s.tap(60, 72)      # Save the two selected songs in order.
    s.wait(90)
    s.shot('saved')
    b = capture(work, evidence, 'tools', s)
    q = b.shot
    assert q('player')['count'] == 9 and q('player')['state'] == 2
    assert screen(b, 'cancel')[192*1024:] == screen(b, 'menu')[192*1024:]
    assert q('queue')['list_kind'] == 5 and q('queue')['list_count'] == 9
    assert q('last')['list_top'] == 3 and q('chosen')['order'] == 9
    assert q('back')['list_kind'] == 0 and q('back')['cursor'] == q('player')['cursor']
    assert q('mute')['volume'] == 0 and q('restore')['volume'] == q('player')['volume'] > 0
    assert screen(b, 'timer')[192*1024:] != screen(b, 'off')[192*1024:]
    assert screen(b, 'find')[:192*1024] != screen(b, 'next')[:192*1024]
    assert q('end')['path'] == 'fat:/Album/01-Song.mp3' and q('end')['state'] == 2
    assert q('root')['list_count'] == 4 and q('located')['cursor'] == q('end')['cursor']
    assert q('located')['list_count'] == 9 and q('located')['serial'] == q('end')['serial']
    for name in ('select', 'empty_play', 'empty_save', 'root', 'located', 'saved'):
        assert q(name)['state'] == 2 and q(name)['serial'] == q('end')['serial'], name
    saved = list((sd.parent / '_dsimusic').glob('*.m3u8'))
    assert len(saved) == 1, saved
    assert saved[0].read_text(encoding='utf8').splitlines() == [
        '#EXTM3U', '#FLIPTUNE-LIST-1', '/Album/01-Song.mp3', '/Album/02-Song.mp3']
    print('PASS title, drag cancellation, queue, return, mute, timer, touch search in folder, root and locate')
    print('PASS empty selection keeps playback, cancel, two ordered songs saved in one M3U8')


def pages(work, evidence):
    sd = work / 'pages' / 'sd'
    sd.mkdir(parents=True)
    shutil.copyfile(work / 'tone.mp3', sd / 'A.mp3')
    (sd / 'A.lrc').write_text('[00:00.00]Evening\n[00:06.00]Rain on the leaves\n')
    (sd / 'B.txt').write_text(''.join(f'{i} A letter from the shore\n' for i in range(1, 51)))
    Image.new('RGB', (240, 180), (225, 69, 71)).save(sd / 'C.png')
    Image.new('RGB', (190, 130), (90, 122, 254)).save(sd / 'D.jpg')
    s = Seq()
    s.wait(172)
    s.files()
    s.press(A)
    s.wait(94)

    def take(name):
        s.wait(21)
        s.shot(name)

    def title():
        s.tap(85, 11)

    title()
    s.tap(190, 70)
    take('lyrics')
    title()
    s.tap(190, 70)
    take('back')
    s.press(DOWN)
    s.press(A)
    take('book')
    title()
    take('tools')
    s.tap(192, 72)       # Nothing to recall yet. Keep the tools visible.
    take('empty')
    s.tap(192, 41)
    take('two')
    s.tap(64, 72)
    take('mark')
    title()
    take('marked')
    s.tap(192, 41)
    take('three')
    s.tap(192, 72)
    take('recalled')
    title()
    s.tap(64, 72)
    take('cleared')
    s.press(B)
    s.press(DOWN)
    s.press(A)
    take('picture')
    title()
    take('gallery')
    s.tap(190, 70)
    take('slides')
    title()
    take('sliding')
    s.press(B)
    s.wait(315)
    take('next')
    b = capture(work, evidence, 'pages', s)
    top = lambda name: screen(b, name)[:192*1024]
    bottom = lambda name: screen(b, name)[192*1024:]
    assert top('lyrics') != top('back')
    assert bottom('tools') == bottom('empty')
    assert top('two') == top('cleared') and top('three') != top('two')
    assert top('mark') == top('recalled') and top('mark') != top('cleared')
    assert bottom('tools')[60*1024:87*1024] != bottom('marked')[60*1024:87*1024]
    assert bottom('gallery') != bottom('sliding')
    assert top('picture') == top('slides') and top('picture') != top('next')
    assert b.shot('next')['cursor'] == 6 and b.shot('next')['state'] == 2
    assert b.shot('next')['serial'] == b.shot('lyrics')['serial']
    print('PASS touch lyrics, page, save/recall/remove bookmark, gallery and slide show')


def credit_row(s):
    s.press(A)
    s.wait(20)
    for _ in range(4):
        s.press(UP)
    s.wait(16)
    s.shot('row')


def pin_check(b):
    """Find every cylinder pin in actual mixed PCM, including simultaneous notes."""
    pitches, pins, end = arrangement()
    first = next(r['frame'] for r in b.rows if r['drawer'] & 1)
    t0 = int(b.frames[first])
    n = 3400
    hann = np.hanning(n)
    for at, key, _ in pins:
        start = t0 + round((at + 35) * RATE / 1000)
        mono = b.pcm[start:start+n].mean(axis=1)
        spectrum = np.abs(np.fft.rfft(mono * hann, 16384))
        k = round(hz(pitches[key]) * 16384 / RATE)
        local = spectrum[k-3:k+4]
        assert max(local) > 5*n and abs(np.argmax(local)-3) <= 2, (at, key, local/n)
    assert len(pins) == 184 and end == 90901
    print(f'PASS {len(pins)} pin frequencies in {end} ms, both LCDs, ending and replay')


def complete_roll(work, evidence):
    sd = work / 'roll' / 'sd'
    sd.mkdir(parents=True)
    shutil.copyfile(work / 'tone.mp3', sd / 'Tone.mp3')
    s = Seq()
    s.wait(170)
    s.files()
    s.press(A)
    s.wait(90)
    s.press(UP)
    s.press(UP)
    credit_row(s)
    s.press(A)
    origin = s.frame
    for i in (1, 10, 27, 45, 63, 82, 94, 96):
        s.wait(origin + 60*i - s.frame)
        s.shot(str(i))
    s.press(A)
    s.wait(160)
    s.shot('encore')
    s.press(B)
    s.wait(80)
    s.shot('back')
    b = capture(work, evidence, 'roll', s)
    start, end, back = b.shot('1'), b.shot('96'), b.shot('back')
    assert all(r['state'] == 3 and r['elapsed_ms'] == start['elapsed_ms'] and r['drawer'] & 1
               for r in b.between(start['frame'], end['frame']))
    assert start['drawer'] == 3 and end['drawer'] == 1 and b.shot('encore')['drawer'] == 3
    for side in range(2):
        frames = {screen(b, str(i))[side*192*1024:(side+1)*192*1024] for i in (1, 10, 27, 45, 63, 82, 94)}
        assert len(frames) == 7, side
    assert screen(b, '94') == screen(b, '96')
    assert not back['drawer'] and back['state'] == 2 and back['list_kind'] == 2 and back['cursor'] == 12
    assert back['serial'] == start['serial'] and 800 < back['elapsed_ms']-start['elapsed_ms'] < 2000
    assert b.tones(back['frame']-42, back['frame'], [632]) == [632]
    assert not (sd / 'Drawer').exists() and not (sd / '_dsimusic').exists()
    pin_check(b)
    print(f"PASS resumed at {start['elapsed_ms']} ms, {end['ui_frames']-start['ui_frames']} frames, "
          f"additional heap {start['heap_used']-back['heap_used']} B")


def transport(work, evidence, code, state):
    case = 'roll-' + code
    sd = work / case / 'sd'
    (sd / '_dsmusic').mkdir(parents=True)
    (sd / '_dsmusic/settings.bin').write_bytes(settings(code))
    shutil.copyfile(work / 'tone.mp3', sd / 'Tone.mp3')
    s = Seq()
    s.wait(190)
    if state:
        s.files()
        s.press(A)
        s.wait(110)
        if state == 3:
            s.press(START)
            s.wait(40)
        s.press(UP)
        s.press(UP)
    else:
        s.press(DOWN)
    credit_row(s)
    s.tap(100, 78)
    s.wait(230)
    s.shot('begin')
    s.tap(125, 112)
    s.wait(30)
    s.shot('pause')
    s.wait(55)
    s.set_lid(True)
    s.wait(90)
    s.set_lid(False)
    s.wait(66)
    s.shot('woke')
    s.tap(125, 174)
    s.wait(128)
    s.shot('resumed')
    s.tap(141, 157)
    s.wait(50)
    s.shot('seek')
    s.press(RIGHT)
    s.wait(18)
    s.shot('right')
    s.press(LEFT)
    s.press(DOWN)
    s.wait(15)
    s.shot('quieter')
    s.press(UP)
    s.tap(230, 175)
    s.wait(117)
    s.shot('replay')
    s.tap(23, 173)
    s.wait(60)
    s.shot('back')
    s.press(A)
    s.wait(115)
    s.press(Y)
    s.wait(92)
    s.press(START)
    s.wait(55)
    s.shot('back2')
    b = capture(work, evidence, case, s)
    q = b.shot
    assert q('begin')['drawer'] == q('resumed')['drawer'] == 3
    assert q('pause')['drawer'] == 1 and screen(b, 'pause') == screen(b, 'woke')
    assert max(w[2] for w in b.windows(s.shots['pause'], s.shots['pause']+50)) < 2
    assert len({screen(b, k)[:192*1024] for k in ('begin', 'seek', 'right', 'replay')}) == 4
    assert q('quieter')['volume'] == 23 and q('replay')['volume'] == 24
    for key in ('back', 'back2'):
        assert q(key)['cursor'] == 12 and not q(key)['drawer'] and q(key)['state'] == state
        assert q(key)['serial'] == q('row')['serial']
        assert q(key)['heap_used'] <= q('row')['heap_used'] + 1024
        if state != 2:
            assert q(key)['elapsed_ms'] == q('row')['elapsed_ms']
    print(f'PASS {code} touch, volume, lid, pause, seek, restart, repeat open/close, original state {state}')


def folder_art(work, evidence):
    """Change albums mid-search, then return to a folder larger than 128 KiB."""
    sd = work / 'art' / 'sd'
    for key in ('First', 'Second'):
        folder = sd / key
        folder.mkdir(parents=True)
        shutil.copyfile(work / 'tone.mp3', folder / '00.mp3')
    for i in range(2000):
        (sd / 'First' / ('01-' + 'archive-' * 12 + f'{i:04d}.txt')).touch()
    Image.new('RGB', (128, 128), (211, 16, 19)).save(sd / 'First' / 'Front.PNG')
    Image.new('RGB', (128, 128), (14, 211, 23)).save(sd / 'Second' / 'CoVeR.JPG')
    (sd / 'mix.m3u8').write_text('First/00.mp3\nSecond/00.mp3\nFirst/00.mp3\n', encoding='utf8')
    s = Seq()
    s.wait(200)
    s.files()
    s.press(DOWN)
    s.press(DOWN)
    s.press(A)
    s.wait(48)
    s.shot('playlist')
    s.press(A)
    s.wait(122)
    s.shot('first')
    s.press(R)
    s.wait(180)
    s.shot('second')
    s.press(R)
    s.wait(620)
    s.shot('again')
    b = capture(work, evidence, 'art', s)
    assert b.shot('playlist')['list_count'] == 3
    assert b.shot('first')['order'] == 1
    for name, order, channel in [('second', 2, 1), ('again', 3, 0)]:
        row = b.shot(name)
        assert row['order'] == order and row['state'] == 2, (name, row['path'], row['order'])
        rgb = np.frombuffer(screen(b, name), np.uint8).reshape(384, 256, 4)[72, 56, 2::-1]
        assert rgb[channel] > 175 and rgb[1-channel] < 60, (name, rgb)
    print('PASS cover search across a playlist, mixed-case names and a large album folder')


def large_queue(work, evidence):
    """Browse the largest queue without allocating another copy of its names."""
    sd = work / 'large' / 'sd'
    (sd / '_dsmusic').mkdir(parents=True)
    (sd / '_dsmusic/settings.bin').write_bytes(settings('es'))
    album = sd / 'Years'
    album.mkdir()
    stem = 'Radio Archives - ' + 'Cloudy nights on the avenue - ' * 2 + 'Late edition - '
    for i in range(4096):
        track = album / f'{stem}{i+1:04d}.mp3'
        if i in (0, 4095):
            tone(track, 440 if not i else 880, 44100, 80, 'libmp3lame', extra=['-b:a', '128k'])
        else:
            track.touch()
    s = Seq()
    s.wait(200)
    s.files()
    s.press(A)
    s.wait(1980)  # read and sort the directory
    s.shot('folder')
    s.press(A)
    s.wait(140)
    s.shot('start')
    s.tap(88, 11)
    s.wait(18)
    s.tap(190, 40)
    s.wait(33)
    s.shot('queue')
    # A pixel separates volume up from the bottom of the scroll strip.
    for y, name in [(150, 'volume'), (149, 'tail')]:
        s.tap(248, y)
        s.wait(15)
        s.shot(name)
    s.tap(90, 139)
    s.tap(90, 139)
    s.wait(125)
    s.shot('chosen')
    for name in ('shuffle', 'normal'):
        s.tap(206, 12)
        s.wait(60)
        s.shot(name)
    s.press(B)
    s.wait(18)
    s.shot('back')
    s.press(B)
    s.wait(100)
    s.press(UP)
    s.press(UP)
    credit_row(s)
    for i in range(2):
        s.press(A)
        s.wait(275)
        s.shot(f'roll{i}')
        s.press(B)
        s.wait(120)
        s.shot(f'resumed{i}')
    b = capture(work, evidence, 'large', s)
    q = b.shot
    assert q('start')['state'] == 2 and q('start')['count'] == 4096
    assert q('queue')['list_kind'] == 5 and q('queue')['heap_used'] <= q('start')['heap_used'] + 1024
    assert q('volume')['volume'] == q('queue')['volume'] + 1 and not q('volume')['list_top']
    assert q('tail')['list_top'] == 4090 and q('tail')['volume'] == q('volume')['volume']
    assert q('chosen')['order'] == 4096 and q('chosen')['state'] == 2
    assert q('shuffle')['order'] == 1 and q('normal')['order'] == 4096
    assert q('back')['cursor'] == 0 and q('back')['list_kind'] == 0
    for i in range(2):
        first, back = q(f'roll{i}'), q(f'resumed{i}')
        assert first['drawer'] == 3 and first['state'] == 3 and first['cursor'] == 12
        assert not back['drawer'] and back['state'] == 2 and back['count'] == 4096
        assert back['serial'] == q('chosen')['serial'] and back['heap_used'] <= q('row')['heap_used'] + 1024
        assert b.tones(back['frame'] - 45, back['frame'], [880]) == [880]
    print('PASS 4096 entries, scroll/volume boundary, last track, shuffle, 2 credits visits and heap recovery')


def timer(work, evidence):
    # The reminder must still fire if it expires while the credits are open.
    tone(work / 'bell/sd/M/1.mp3', 440, 44100, 120, 'libmp3lame', extra=['-b:a', '128k'])
    s = Pen()
    s.play()
    s.drawer()
    s.home_tap(*DESK, 60)
    s.press(L)
    s.wait(30)
    s.tap(38, 34)
    s.tap(56, 69)
    s.tap(56, 69)
    s.wait(20)
    s.tap(80, 112)
    s.wait(60)
    s.press(B)
    s.wait(30)
    s.press(B)
    s.wait(60)
    s.press(UP)
    credit_row(s)
    s.press(A)
    s.wait(3250)
    s.shot('near')
    s.wait(340)
    s.shot('ring')
    s.press(A)
    s.wait(60)
    s.press(B)
    s.wait(65)
    s.shot('back')
    b = capture(work, evidence, 'bell', s)
    assert b.shot('near')['state'] == 3 and b.shot('near')['drawer'] == 3
    assert b.shot('ring')['state'] == 2 and b.shot('ring')['drawer'] & 1
    assert b.shot('back')['cursor'] == 12 and not b.shot('back')['drawer']
    print('PASS desk timer interrupts credits, returns to settings')


if __name__ == '__main__':
    work, evidence = map(Path, sys.argv[1:])
    evidence.mkdir(parents=True, exist_ok=True)
    tone(work / 'tone.mp3', 632, 44100, 40, 'libmp3lame', extra=['-b:a', '128k'])
    tools(work, evidence)
    pages(work, evidence)
    complete_roll(work, evidence)
    for code, state in [('ar', 0), ('ko', 3), ('es', 2)]:
        transport(work, evidence, code, state)
    timer(work, evidence)
    if os.environ.get('NTR_LONG_TESTS') == '1':
        large_queue(work, evidence)
        folder_art(work, evidence)
