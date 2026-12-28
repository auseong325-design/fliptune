#!/usr/bin/env python3
"""Make the DS music box for A Light Left On. Run with --check to verify it.

Only the original cylinder supplies pitches, times, dynamics and length.
The three little steel tongues are synthesized here. The DS plays each
one-shot at the rate of the corresponding key, directly from ARM7 IWRAM.
"""
import argparse
import math
from pathlib import Path
import struct
import sys

NTR = Path(__file__).resolve().parents[1]
TOOLS = NTR.parent / "tools"
sys.dont_write_bytecode = True
sys.path[:0] = [str(TOOLS / "brand"), str(TOOLS)]
import chimes
import encore

SPU = 33513982 / 2
# Last MIDI key in each register, root key, nominal rate, length in seconds.
TONGUES = ((69, 61, 14000, .69), (82, 75, 18600, .81), (91, 87, 23200, 1.03))

# Keep the bass pin at the start of each bar. Let a single quieter pin
# answer in a gap in the melody on these bars (bar number, eighth 1..6).
ANSWERS = {
    1: 5, 2: 3, 3: 2,
    5: 2, 6: 3, 7: 4, 8: 6,
    9: 4, 10: 5, 11: 6, 12: 5,
    13: 2, 14: 5, 16: 3,
    17: 2, 18: 3, 20: 3,
    21: 4, 22: 5, 23: 6, 24: 6,
    25: 2, 26: 3, 27: 5,
    29: 2, 30: 2,
    33: 5, 35: 2, 37: 3,
}


def arrangement():
    pitches, pins, _, _, end = encore.score()
    # In a rolled chord the lower pin precedes the melody. Read the real
    # pins in this order, retaining even the small offset on a thinned chord.
    chosen = []
    cursor = lead = 0
    for bar, (_, _, upper, lower) in enumerate(encore.BARS, 1):
        for step, (hi, lo) in enumerate(zip(upper.split(), lower.split()), 1):
            answer = ANSWERS.get(bar) == step
            if answer:
                assert hi == "." and lo != ".", (bar, step, hi, lo)
            for melody, part in ((False, lo), (True, hi)):
                for name in part.split("/"):
                    if name == ".":
                        continue
                    tick, tone, velocity, _ = pins[cursor]
                    cursor += 1
                    assert pitches[tone] == encore.midi(name)
                    if melody:
                        lead += 1
                    elif step == 1 or answer:
                        velocity = round(velocity * (.71 if step == 1 else .58))
                    else:
                        continue
                    chosen.append((round(tick * 1000 / encore.HZ), tone, velocity))
    assert cursor == len(pins) and lead == 118 and len(pitches) <= 128
    assert round(end * 1000 / encore.HZ) < 1 << 17
    assert all(0 < v < 128 for _, _, v in chosen)
    return pitches, chosen, round(end * 1000 / encore.HZ)


def hz(pitch):
    return 440 * 2 ** ((pitch - 69) / 12)


def tongue(register, rate):
    _, root, _, duration = TONGUES[register]
    f = hz(root)
    # A soft tip touches first. The higher modes of the small comb disappear
    # almost immediately, leaving two very slightly beating fundamentals.
    modes = (
        (f, .82, .195 + .018 * register, .0013, 0),
        (f * 1.0014, .19, .285, .014, -.47),
        (f * 2.008, .20 - .035 * register, .090, .0008, 1.05),
        (f * 3.031, .061, .045, .0006, .5),
        (f * (7.8 - .77 * register), .195, .024, .0004, -.78),
        (521, .06, .022, .0007, .53),
        (1847, .044, .014, .0005, -.62),
        (3650, .035, .008, .0005, 1.44),
    )
    raw = []
    count = round(rate * duration / 8) * 8
    for i in range(count):
        t = i / rate
        raw.append(sum(level * math.sin(math.tau * freq * t + phase) *
                       math.exp(-t / decay) * (1 - math.exp(-t / attack))
                       for freq, level, decay, attack, phase in modes))
    # Just the lid and the case, with a soft release to silence.
    out = raw.copy()
    for delay, amp in ((.0061, .081), (.0177, .054), (.042, .032)):
        for i, x in enumerate(raw[:-round(delay * rate)], round(delay * rate)):
            out[i] += x * amp
    scale = (27700 - 900 * register) / max(map(abs, out))
    samples = [round(x * scale * min(1, (count - 1 - i) / (.135 * rate)) ** 2)
               for i, x in enumerate(out)]
    data = chimes.encode(samples)
    decoded = chimes.decode(data)
    error = sum((x - y) ** 2 for x, y in zip(samples, decoded))
    assert error < .004 * sum(x * x for x in samples) and abs(decoded[-1]) < 8
    return data


def instrument(pitches):
    data = bytearray()
    keys = []
    for r, (top, root, nominal, _) in enumerate(TONGUES):
        group = [p for p in pitches[len(keys):] if p <= top]

        def tuning(rate):
            timers = [SPU / rate * hz(root) / hz(p) for p in group]
            return max(abs(1200 * math.log2(t / round(t))) for t in timers)

        # A small rate adjustment lets all the keys share one tongue with
        # less than one cent of pitch error after hardware timer rounding.
        rate = min(range(nominal - 240, nominal + 241), key=tuning)
        assert tuning(rate) < 1
        clip = tongue(r, rate)
        for pitch in group:
            timer = round(SPU / rate * hz(root) / hz(pitch))
            pan = round(64 + (pitch - 75) * .68)
            keys.append((len(data) // 4, len(clip) // 4, timer, pan))
        data.extend(clip)
    assert len(data) <= 25 * 1024 and len(keys) == len(pitches)
    return data, keys


def generate():
    pitches, pins, end = arrangement()
    data, keys = instrument(pitches)
    header = "// Generated by ntr/tools/roll_audio.py from tools/brand/encore.py.\n"
    gain = [0] + [max(1, round(127 * 10 ** ((v - 31) * 1.5 / 20))) for v in range(1, 32)]
    score = header + f"enum {{ ROLL_END_MS = {end} }};\n"
    score += "static const uint8_t roll_gain[32] = {\n    " + ", ".join(map(str, gain)) + "\n};\n"
    score += "static const struct { uint32_t ms:17, key:7, velocity:7; } roll_pins[] = {\n"
    score += "".join(f"    {{{ms}, {key}, {v}}},\n" for ms, key, v in pins) + "};\n"
    bank = header + "static const struct { uint16_t at, words, timer; uint8_t pan; } roll_keys[] = {\n"
    bank += "".join(f"    {{{at}, {n}, {t}, {p}}},\n" for at, n, t, p in keys) + "};\n"
    bank += "static const uint32_t roll_bank[] = {\n"
    words = [f"0x{w:08x}" for w, in struct.iter_unpack("<I", data)]
    bank += "".join("    " + ", ".join(words[i:i+8]) + ",\n" for i in range(0, len(words), 8)) + "};\n"
    print(f"{end} ms, 118 melody pins, {len(pins)-118} lower pins, {len(data)} bytes ADPCM")
    return [(NTR / "drawer/roll_audio_score.h", score.encode()),
            (NTR / "arm7/roll_audio_bank.h", bank.encode())]


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    for path, content in generate():
        if args.check:
            if path.read_bytes() != content:
                raise SystemExit(f"Regenerate {path.name} with {__file__}")
        else:
            path.write_bytes(content)
