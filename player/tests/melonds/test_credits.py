"""Run the DSi credits as a user would, without a toy or language folder."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import sys
import zlib

import numpy as np
from PIL import Image

from test_rom import A, B, L, RIGHT, START, UP, X, Y, Card, ROM, Sequence, make_stress

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/brand"))
import encore


def setup(mode, name, language):
    c = Card(mode, name, song='credits.flac')
    cfg = (f"english={language}\neffects=0\neconomy={language}\ntheme_id=crystal\n"
           f"path={c.label}:/A.flac\n").encode()
    (c.root / '_dsimusic.cfg').write_bytes(b'#DSM1 %08X %08X\n' % (len(cfg), zlib.crc32(cfg)) + cfg)
    return c


def image(c, name):
    with Image.open(c.out / (name+".png")) as img:
        return np.asarray(img, dtype=int)


def stage(c, name):
    # Identify both screens: wordmark, black wings, wood and green enamel.
    a = image(c, name)
    assert (a[8:42, 50:205, 1] > 155).sum() > 600
    assert np.mean(a[192:255, :28]) < 4 and np.mean(a[192:255, -28:]) < 4
    assert np.mean(a[315:354, 30:65, 0]) > 72
    r, g, b = a[202:370, 46:218].transpose(2, 0, 1)
    assert ((g-r > 30) & (g-b > 4)).sum() > 800, name
    return a


def no_extras(c):
    assert not (c.data / "toys").exists() and not (c.data / "lang").exists()
    assert not (c.root / "Drawer").exists()
    assert (c.root / "A.flac").read_bytes() == Path('credits.flac').read_bytes()


def rms(c, begin, end):
    return np.sqrt(np.mean(c.pcm[c.frames[begin]:c.frames[end]].astype(float)**2))


def listen():
    c = setup('sd', 'listen', 0)
    seq = Sequence(6260)
    for i, b in enumerate([START, X, X, X, UP, A]):
        seq.press(135+30*i, b)
    seq.press(5975, A)          # replay from the end
    seq.press(6160, B)
    shots = {275: "device", 292: "opening", 5840: "over", 6030: "again", 6211: "return"}
    # Capture each card after its fade-in, away from the next bar change.
    bars = encore.score()[3]
    cues = [0] + [bars[i] for i in range(4, 35, 3)]
    assert len(cues) == 12
    for i, cue in enumerate(cues):
        f = 390 + round(cue * 60 / encore.HZ)
        shots[f] = f"card-{i}"
    c.run('song', seq, shots)
    cards = [stage(c, f'card-{i}') for i in range(len(cues))]
    assert len({a[48:133].tobytes() for a in cards}) == len(cues)
    assert np.mean(abs(image(c, 'opening')[204:290] - cards[0][204:290])) > 5
    assert np.array_equal(cards[0][46:130], stage(c, 'again')[46:130])
    assert np.array_equal(cards[-1][46:130], stage(c, 'over')[46:130])
    assert np.array_equal(image(c, 'device')[192:], image(c, 'return')[192:])

    # Correlate a short window at each strike against its intended pitch.
    # Keys, ratchet and the mechanism are deliberately absent between songs.
    tones, notes, _, _, end = encore.score()
    mix = c.pcm.astype(float).mean(axis=1)
    w = np.hanning(5640)
    waves = [w*np.exp((2j*np.pi*440*2**((n-69)/12)/48000)*np.arange(len(w))) for n in tones]
    for tick, tone, force, _ in notes:
        start = c.frames[285] + round(tick*48000/encore.HZ)
        level = abs(mix[start:start+len(w)] @ waves[tone]) * 2 / w.sum()
        assert level > 26*force, (tick, tones[tone], level, force)
    peak = abs(c.pcm.astype(int)).max()
    assert 9000 < peak < 32000
    c.silence(285 + round(end/4) + 6, 5970)
    assert rms(c, 6060, 6135) > 600
    c.silence(6180, 6240)
    no_extras(c)
    print(f'SD credits PASS: {len(cards)} cards, {len(notes)} strikes, {end/encore.HZ:.2f} s, peak {peak}, end, replay and exit')


def touch():
    c = setup('slot', 'touch', 1)
    seq = Sequence(2010)
    for i, b in enumerate([A, START, X, X, X]):
        seq.press(140+30*i, b)
    seq.touch(292, 158, 174)
    seq.touch(434, 118, 59)               # shut the lid
    seq.touch(596, 80, 145)               # wind with the stylus
    seq.press(697, A)
    for i in range(24):
        seq.touch(794+i, 120+2*i, 135-i, 1)    # sweep all six teeth
    seq.touch(906, 142, 105)              # play at the drum
    seq.press(942, RIGHT)
    seq.press(976, L, 29)
    seq.press(1045, Y)
    seq.lid(1160, 72)
    seq.press(1370, B)
    seq.press(1500, START)
    seq.press(1540, A)                    # pause before entering again
    for i, b in enumerate([START, X, X, X, UP, A]):
        seq.press(1590+28*i, b)
    seq.touch(1879, 17, 173)
    shots = {280:'playing', 394:'box', 500:'shut', 661:'wound', 824:'brush',
             955:'next', 1025:'turned', 1130:'rewound', 1320:'wake',
             1476:'resumed', 1810:'second', 1940:'back'}
    c.run('gesture', seq, shots)
    box = stage(c, 'box')
    for name in ('shut','turned'):
        assert np.mean(abs(stage(c, name)[210:346, 65:192]-box[210:346, 65:192])) > 20
    # Compare the ink on the card itself. The flecks of dust in the beam
    # around the lid keep moving, and the hand-wound key has turned.
    assert np.array_equal(stage(c, 'wound')[236:267,87:140], box[236:267,87:140])
    assert not np.array_equal(stage(c, 'next')[46:130], box[46:130])
    assert np.array_equal(stage(c, 'rewound')[46:130], box[46:130])
    assert np.array_equal(stage(c, 'wake')[46:130], box[46:130])
    assert np.array_equal(image(c,'back')[192:],image(c,'resumed')[192:])
    c.signal(179, 269, [601,1103])
    c.silence(569, 590)
    assert rms(c,620,689) > 450 and rms(c,795,826) > 1800
    c.silence(1192,1225)
    assert rms(c,1257,1356) > 500
    c.signal(1395, 1485, [601,1103])
    c.silence(1560,1700)
    assert rms(c,1820,1870) > 450
    c.silence(1903,1995)
    no_extras(c)
    print("Slot credits PASS: wind, brush, drum, turn, lid, sleep, wake, page, reset, resume and keep paused")


def clasp():
    c = setup('sd', 'clasp', 0)
    seq = Sequence(820)
    for i, b in enumerate([START, X, X, X, UP, A]):
        seq.press(135+30*i, b)
    seq.touch(416, 110, 19)   # brass tab projecting above the open lid
    seq.touch(532, 156, 136)  # tab seated over the stud
    seq.press(659, X)
    seq.press(765, B)
    c.run('clasp', seq, {400:'open', 494:'latched', 620:'raised', 742:'box-shut'})
    # The brass loop should stand out against the light above the rim.
    # When shut, the moving strap bridges the seam down to the lower stud.
    for name, y, x in [('open', 207, 105), ('raised', 207, 105),
                       ('latched', 319, 150), ('box-shut', 319, 150)]:
        a = stage(c, name)
        r, g, b = a[y:y+10, x:x+10].transpose(2, 0, 1)
        assert ((r > 100) & (r-g > 14) & (g-b > 20)).sum() >= 9, name
    assert np.mean(abs(image(c, 'open')[240:280]-image(c, 'latched')[240:280])) > 10
    no_extras(c)
    print("SD clasp PASS: tap open tab, close over stud, tap to reopen, close with X")


def sweep():
    c = setup('slot', 'sweep', 1)
    seq = Sequence(1270)
    for i, b in enumerate([START, X, X, X, UP, A]):
        seq.press(135+30*i, b)
    for i in range(190):
        # Pass the stylus back and forth as fast as the touchscreen
        # samples, then alternate the two outer teeth over the music.
        k = 5-i%6 if i//6%2 else i%6
        seq.touch(410+i, 120+9*k, 135-4*k, 1)
        k = 5*(i%2)
        seq.touch(640+i, 120+9*k, 135-4*k, 1)
    for i in range(130):
        seq.touch(874+i, 140, 105+(i%2)*57, 1)
    seq.press(1180, START)
    c.run('sweep', seq, {600:'sweep', 958:'scrub', 1210:'exit'})
    assert not np.array_equal(stage(c,'sweep')[294:328],stage(c,'scrub')[294:328])
    peak = np.abs(c.pcm[c.frames[410]:c.frames[1020]].astype(int)).max()
    assert 10000 < peak < 32000, peak
    c.silence(1200,1260)
    no_extras(c)
    print(f'Slot gestures PASS: rapid sweeps and scrubbing over music, peak {peak}, no clipping')


def teeth():
    c = setup('sd', 'teeth', 0)
    seq = Sequence(1680)
    for i, b in enumerate([START, X, X, X, UP, A]):
        seq.press(135+30*i, b)
    seq.press(324, A)  # stop before the first pin
    centres = [(124,129), (133,126), (142,123), (150,121), (158,118), (167,115)]
    for i, (x,y) in enumerate(centres):
        seq.touch(420+192*i, x, y)
    seq.press(1610, B)
    c.run('teeth', seq, {342:'ready', 441:'low', 1390:'high'})
    mix = c.pcm.astype(float).mean(axis=1)
    tones, _, scale, _, _ = encore.score()
    for i, key in enumerate(scale):
        hz = 440*2**((tones[key]-69)/12)
        start = c.frames[420+192*i]
        first = start + np.flatnonzero(abs(mix[start:start+4000]) > 150)[0]
        # The hardware release takes over after the attack. Verify that
        # the pitch stays put, the level falls and the loop actually ends.
        level = float('inf')
        for a,b in ((.02,.28), (.46,.82), (.82,1.46)):
            clip = mix[first+int(48000*a):first+int(48000*b)]
            power = np.mean(clip**2)
            peak = abs(np.fft.rfft(clip*np.hanning(len(clip)),192000)).argmax()/4
            assert abs(peak-hz) < 1 and 45**2 < power < level, (i, peak, hz, power)
            level = power
        assert not c.pcm[first+120000:first+124800].any()
    no_extras(c)
    print('SD comb PASS: six independent touch targets, attack and release within 1 Hz, silent by 2.5 s')


if __name__ == '__main__':
    make_stress('credits.flac', 25)
    assert int.from_bytes(ROM.read_bytes()[0x4c:0x50], "little"), "Expected built-in DSi assets"
    with ThreadPoolExecutor(2) as pool:
        jobs = [pool.submit(task) for task in (listen, touch, clasp, sweep, teeth)]
        for job in jobs:
            job.result()
