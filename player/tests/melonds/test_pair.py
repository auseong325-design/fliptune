"""Synthetic or absent cameras on a new disposable card. No AP or identity required."""
import sys
import shutil
from test_rom import A, B, X, Y, Card, Sequence, make_song, Image, np


def run(mode, eye):
    card=Card(mode,"pair-"+eye,song="B.flac")
    if eye in ("inner","outer"):
        shutil.copyfile("synthetic.pgm",card.path / ("camera1.pgm" if eye=="inner" else "camera0.pgm"))
    seq=Sequence(1410)
    shots={147:"menu",201:"panel",280:"draw",446:"ink",737:"method"}
    for frame,key in [(120,X),(166,Y),(219,X)]:
        seq.press(frame,key)
    for j in range(420):
        # Natural turns, all inside the panel, no long stationary contacts.
        seq.touch(295+j, 30+abs((j*3)%384-192), 62+abs(j%118-59), 1)
    seq.press(760,Y if eye=="pin" else A)
    shots.update({801:"start",907:"outer",979:"search"})
    if eye in ("inner","switch"):
        seq.press(985,X)
        shots[1120]="inner"
    if eye=="switch":
        seq.press(1140,Y)
    shots.update({1200:"end",1280:"final"})
    seq.press(1310,B)
    shots[1396]="exit"
    card.run("setup",seq,shots)
    assert not (card.data/"wifi"/"pairing.dat").exists()
    assert not (card.data/"wifi"/"random.dat").exists()
    def bottom(shot):
        return np.asarray(Image.open(card.out / (shot+".png")))[192:]
    assert not np.array_equal(bottom("ink"),bottom("draw"))
    assert not np.array_equal(bottom("draw"),bottom("method"))
    if eye=="switch":
        assert not np.array_equal(bottom("outer"),bottom("inner"))
        assert not np.array_equal(bottom("inner"),bottom("final"))
    if eye=="inner":
        assert not np.array_equal(bottom("outer"),bottom("final"))
    assert not np.array_equal(bottom("method"),bottom("final"))
    assert not np.array_equal(bottom("final"),bottom("exit"))
    print(mode,eye,"finished without saving an identity offline")
    return bottom("final")


if __name__=="__main__":
    make_song("B.flac",44100,5,"0.24*sin(2*PI*601*t)","0.24*sin(2*PI*1103*t)","Pair")
    cases=sys.argv[3:] or ["sd/switch","sd/outer","slot/inner","sd/pin"]
    results=[run(*command.split("/")) for command in cases]
    assert all(np.array_equal(view,results[0]) for view in results)
    print("PASS QR in both camera slots, manual fallback and direct PIN reach the same network search")
