"""A Light Left On / 불이 꺼진 뒤에도. Original cylinder for the DSi credits.

Six slots to the bar. A dot lets the last tooth ring. A slash makes a
little pair of sixteenths. The spring breathes with the phrasing, never
with the frame rate of the artwork. Times are 4 steps per DSi VBlank.
"""
import math
import re

HZ = 4 * 59.8261
LEAD = 1.26
# One eighth in milliseconds, level at the melody, treble, lower pins.
BARS = [
    # The winding key catches. A question in the empty room.
    (425, 70, ". . A5 D6 . E6",             "D4 . . . A4 ."),
    (397, 66, "C#6 . . B5 A5 .",           "C#4 . E5 . . E5"),
    (383, 64, "F#5 . . D5 . A5",           "B3 F#4 . A4 . ."),
    (422, 57, "E5 . . . . E5/F#5",         "A3 . B4 . A4 ."),
    # The two voices find each other.
    (371, 79, "B5 . A5 D6 . F#5",          "G3 D4 . B4 D5 ."),
    (356, 77, "E5/F#5 . . A5 . D6",        "F#3 A4 D5 . E5 ."),
    (374, 73, "B5 . G5 . E5 .",            "E4 . B4 G4 . B4"),
    (406, 67, "F#5 . E5 C#5 . .",          "A3 . . E4 . A4"),
    (353, 79, ". A5 D6 . E6 F#6",          "D4 A4 . F#5 . ."),
    (340, 83, "E6 . C#6 B5 . A5",          "C#4 E4 A4 . E5 ."),
    (355, 79, "B5 . D6 . A5 .",            "B3 F#4 . D5 . F#4"),
    (375, 72, "F#5 . . E5 . D5",           "F#3 . A4 . D4 ."),
    (353, 80, "G5 . B5 A5 . E6",           "G3 D4 . B4 . B4"),
    (374, 74, "D6 . . Bb5 . A5",           "G3 D4 G4 . D5 ."),
    (394, 68, "F#5 . E5 . D5 .",           "D4 . A4 . C#5 ."),
    (459, 58, ". . . . A4 C#5",            "A3 . E4 . . ."),
    # In the middle the answer begins below the tune.
    (354, 74, "D5 . . F#5 . A5",           "B3 F#4 . B4 . ."),
    (348, 76, "G5 F#5 . E5 . D5",          "G3 D4 A4 . B4 ."),
    (334, 81, "C#5 . E5 A5 . C#6",         "A3 . E4 . G4 ."),
    (350, 78, "B5 . . F#5 . .",            "D4 A4 D5 . C#5 A4"),
    (340, 82, "G5 . D6 . B5 D6",           "E4 B4 . G4 . B4"),
    (322, 88, "E6 D6 . A5 . B5",           "F#3 D4 A4 . D5 ."),
    (332, 91, "C6 . E6 . G6 .",            "G3 D4 G4 . E5 C5"),
    (360, 80, "F#6 . E6 C#6 . .",          "A3 . A4 E5 . E4"),
    # Return, with a high answer and a softer echo.
    (342, 94, "D6 . A5 D6 . E6",           "D4 A4 F#5 . D5 F#5"),
    (333, 89, "C#6 . . B5 A5 .",           "C#4 A4 E5 . E5 C#5"),
    (339, 87, "F#5 . A5 F#6 . E6",         "B3 F#4 D5 . B4 ."),
    (368, 80, "D6 . . A5 . E5/F#5",        "A3 . D5 F#5 . ."),
    (347, 88, "B5 . D6 E6 . F#6",          "G3 D4 B4 . D5 ."),
    (375, 76, "D6 . . Bb5 . F5",           "G3 D4 . Bb4 . G4"),
    (416, 71, "E5 . F#5 A5 . .",           "D4 . A4 . . D5"),
    (449, 61, ". . . . E5 .",              "A3 . . . C#5 ."),
    # The first question, very near. One last turn of the spring.
    (440, 65, ". . A5 D6 . E6",            "D4 . . . F#5 ."),
    (461, 54, "C#6 . . . B5 A5",           "C#4 . E5 . . ."),
    (488, 53, "G5 . . E5 . .",             "G3 D4 . . B4 ."),
    (503, 51, "F#5 . . . E5 .",            "A3 . A4 . C#5 ."),
    (548, 52, ". D5 . . . A5",             "D4 . A4 F#5 . ."),
    (654, 42, "D6 . . . . .",              ". . . . . ."),
]


def midi(name):
    pitch, sharp, octave = re.fullmatch(r'([A-G])([#b]?)(\d)', name).groups()
    return 12*(int(octave)+1) + 'C D EF G A B'.index(pitch) + {'':0, 'b':-1, '#':1}[sharp]


def score():
    # The bass starts just ahead of the upper tine, as if two pins in a
    # rolled chord had been set a fraction of a millimetre apart.
    events = []
    bars = []
    at = LEAD
    for i,(unit,dynamic,upper,lower) in enumerate(BARS):
        bars.append(round(at*HZ))
        parts = upper.split(), lower.split()
        assert all(len(v)==6 for v in parts)
        for k,stretch in enumerate((1.025,.968,.996,1.014,.977,1.020)):
            duration = unit*.001*stretch
            for v,rail in enumerate(parts):
                notes=rail[k].split('/')
                for j,name in enumerate(notes):
                    if name=='.':
                        continue
                    delay = .019 if not v and parts[1][k]!='.' else 0
                    t = at + duration*j/len(notes) + delay
                    weight = (1,.82,.91,.97,.79,.87)[k] if not v else (.74,.50,.46,.56,.46,.43)[k]
                    variation = 1+.035*math.sin(i*4.76+k*2.47+v)
                    events.append((round(t*HZ),midi(name),round(dynamic*weight*variation)))
            at += duration
    pitches=sorted({p for t,p,v in events})
    # The case can be brushed by hand even when the governor is stopped.
    scale=[pitches.index(midi(n)) for n in "D5 E5 F#5 A5 B5 D6".split()]
    # Fold 28 pitches into the six broad tracks of the intro. Give both
    # notes of a rolled chord their own pin, clear of the preceding one.
    pins=[]
    free=[0]*6
    for t,p,v in sorted(events):
        preferred=pitches.index(p)*5/(len(pitches)-1)
        lane=min((k for k in range(6) if t>=free[k]),key=lambda k:abs(k-preferred))
        free[lane]=t+95
        pins.append((t,pitches.index(p),v,lane))
    end=round(at*HZ)
    assert 0 < pins[0][0] < pins[-1][0] < end < 65535
    assert max(p[2] for p in pins)<128
    return pitches, pins, scale, bars, end
