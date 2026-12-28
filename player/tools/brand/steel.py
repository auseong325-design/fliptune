"""Steel tongues, case resonance and the ratchet. No recording is used."""
from bisect import bisect_left
import math
from pathlib import Path
import struct
import sys

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from chimes import CODES, DELTAS, NEXT, RATE


def encode(sample):
    # Use the sound chip's predictor, quantizing to the nearest delta.
    # Solve ahead through the first 64 nibbles, when
    # the escapement releases a tine from silence.
    a=np.rint(np.clip(sample,-.96,.96)*32767).astype(int).tolist()
    a.extend([0]*(-len(a)%8))
    def run(index, count):
        p=a[0]
        error=0
        codes=bytearray()
        for x in a[:count]:
            table=DELTAS[index]
            delta=x-p
            i=bisect_left(table,delta)
            if i==16 or (i>0 and delta-table[i-1]<table[i]-delta):
                i-=1
            p=max(-32767,min(32767,p+table[i]))
            index=NEXT[index][i]
            codes.append(CODES[i])
            error+=(p-x)**2
        return error,codes
    start=min(range(0,89,4),key=lambda k:run(k,64)[0])
    err,raw=run(start,len(a))
    energy=sum(v*v for v in a)
    assert err < energy*.018
    return struct.pack('<hH',a[0],start)+bytes(l|(r<<4) for l,r in zip(raw[::2],raw[1::2]))


def tine(midi):
    f=440*2**((midi-69)/12)
    reg=(midi-54)/37
    rng=np.random.default_rng(315+midi)
    length=2.62-.79*reg
    t=np.arange(round(RATE*length))/RATE
    def mode(hz, level, decay, angle=0, attack=.00054):
        if hz>RATE*.442:
            return 0
        rise=1-np.exp(-t/attack)
        return level*rise*np.exp(-t/decay)*np.sin(2*math.pi*hz*t+angle)
    # First bending mode and a slightly detuned sympathetic vibration.
    # The lower tongues have brass weights, making a higher second mode.
    decay=.47-.155*reg
    cantilever=6.267+3.88*(1-reg)**3
    direct=mode(f,.88,decay,.05,.0009)
    direct+=mode(f*(1.0018-.0009*reg),.24,decay*1.37,-.73,.013)
    direct+=mode(f*2.001,.27-.15*reg,.17,1.46)
    direct+=mode(f*3.022,.085,.071,.37)
    direct+=mode(f*cantilever,.28-.04*reg,.042,1.1)
    direct+=mode(f*17.55,.12,.009,-.53)
    # Soundboard response. The click has different colour for each tooth.
    for hz,level in ((266,.08),(479,.065),(1245,.04),(2010,.055),(3483,.034)):
        direct+=mode(hz*(1+rng.normal(0,.006)),level,.022,rng.uniform(-1,1),.00024)
    direct+=.035*rng.standard_normal(len(t))*np.exp(-t/.0038)
    # Short reflections: the lid first, then the empty house beyond it.
    mix=direct.copy()
    for ms,level in ((4.7,.10),(12,.08),(28.3,.07),(57.5,.046),(83.6,.037),
                     (103,.031),(144,.028),(186.2,.023),(224.4,.018),(292,.011)):
        n=round(ms*.001*RATE)
        mix[n:]+=direct[:-n]*level
    mix*=np.minimum(1,t/.0004)*np.minimum(1,(length-t)/.19)**2
    return mix*((.925-.13*reg)/np.max(np.abs(mix)))


def mechanism(kind):
    rng=np.random.default_rng(207+kind)
    t=np.arange(round(RATE*(.095,.16,.21)[kind]))/RATE
    x=np.zeros_like(t)
    for start,amp in (((0,1),(.008,.49)), ((0,.56),(.017,1)), ((0,.4),(.024,1),(.046,.25)))[kind]:
        u=np.maximum(0,t-start)
        y=rng.normal(0,.22,len(t))*np.exp(-u/.003)
        for hz,scale in ((260,.63),(700,.35),(2950,.24),(4632,.15)):
            y+=np.sin(2*math.pi*hz*(1.65-kind*.46)*u)*scale*np.exp(-u/(.006+.003*kind))
        x+=amp*y*np.minimum(1,u/.00022)
    return x*(.68/np.max(np.abs(x)))


def ringing(pitch):
    """An attack followed by a phase-matched loop and a hardware release.

    Loop offsets count 32-bit words, including the predictor word. Match
    whole cycles on an eight-sample boundary, then crossfade at the join.
    The hardware level takes over the exponential decay from this point.
    """
    f=440*2**((pitch-69)/12)
    reg=(pitch-54)/37
    tau=.47-.155*reg
    start=round((.42-.11*reg)*RATE/8)*8
    def tuning(n):
        return abs(round(n*f/RATE)*RATE/n-f)
    span=min(range(1648,3665,8), key=tuning)
    assert tuning(span)<.25
    sound=tine(pitch)
    segment=sound[start:start+span]*np.exp(np.arange(span)/(RATE*tau))
    overlap=round(.041*RATE)
    fade=.5-.5*np.cos(np.linspace(0,np.pi,overlap))
    beginning=sound[start-overlap:start]*np.exp(np.arange(-overlap,0)/(RATE*tau))
    segment[-overlap:]+=fade*(beginning-segment[-overlap:])
    clip=encode(np.concatenate((sound[:start],segment)))
    point=1+start//8
    assert len(clip)==point*4+span//2
    return clip,(point,round(1024*math.exp(-1/(59.8261*tau))))


def bank(pitches):
    strings=[ringing(p) for p in pitches]
    clips=[(clip,118) for clip,_ in strings]
    for i in range(3):
        clips.append((encode(mechanism(i)),(40,56,58)[i]))
    return clips, [tail for _,tail in strings]
