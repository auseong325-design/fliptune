"""The green DSi intro box, rebuilt as independent DS geometry lists.

The model uses the intro's axes (z up), centimetres and original hinge
position. Its card has the beamed notes of box.txt and the same six
broad teeth as the icon.
"""
from pathlib import Path
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "toys"))
from kit3d import Mat, Mesh, R, T, Tex, box as plate, cap, cube, lathe, quad, rrect, torus
from mold import Set

W, D, H, RADIUS = 9.7, 6.9, 2.75, .85
GREEN = Mat((19, 99, 86), .42, .22)
ENAMEL = Mat((28, 111, 93), .42, .45, gloss=5)
FOOT = Mat((12, 72, 63), .31, .14)
LINER = Mat((91, 24, 47), .40)
VELVET = Mat((111, 30, 56), .40)
GOLD = Mat((165, 122, 69), .33, .42)
GILT = Mat((210, 162, 94), .35, .60, .04)
WARM = Mat((166, 104, 39), .38, .38)
BRONZE = Mat((96, 56, 23), .32, .24)
SHAFT = Mat((120, 131, 151), .35, .19)
BRASS = Mat((237, 183, 84), .46, .54, .055)
# Closed coordinates of the 3DS room's hinge in the DSi lid frame.
# Here the lid pivots at y=3.40, z=2.72 and its front edge is at y=-3.50.
HASP_Y, HASP_Z = -D-.173, 3.086-2.72


def striped(m, loops, outside, k=2):
    """Between concentric outlines. Each step shares the previous edge.
    A hard edge supplies its own direction, a bevel blends the two sides.
    """
    def ring(inset, z, nz):
        xy, normals = rrect(W-2*inset, D-2*inset, max(.12, RADIUS-inset), k)
        pts = np.column_stack((xy, np.full(len(xy), z)))
        norm = np.column_stack((normals*np.sqrt(1-nz*nz)*outside, np.full(len(xy), nz)))
        return pts, norm

    for (inset, z, orien, _), (off, height, side, mat) in zip(loops, loops[1:]):
        a, n = ring(inset, z, orien)
        b, q = ring(off, height, side)
        for i in range(len(a)):
            j = (i+1) % len(a)
            m.add([a[i],a[j],b[j],b[i]], [n[i],n[j],q[j],q[i]], None, mat)


def shell(height, lid):
    m = Mesh()
    profile = [(.13,0,-.74,None), (0,.13,-.12,FOOT), (0,.36,0,GREEN),
               (-.04,.38,-.25,BRONZE), (-.04,.48,.25,GILT), (0,.50,0,GOLD)]
    if not lid:
        profile += [(0,height-.49,0,GREEN), (-.04,height-.47,-.35,BRONZE),
                    (-.04,height-.37,.44,GILT), (0,height-.35,0,GOLD)]
    profile += [(0,height-.10,.12,GREEN), (.10,height,1,ENAMEL),
                (.31,height,1,GREEN), (.4,height-.10,.28,ENAMEL)]
    striped(m, profile, 1)
    striped(m, [(.4,height-.10,.12,None), (.4,height-.31,0,FOOT),
                (.43,height-.35,0,GREEN), (.43,.39,0,LINER)], -1)
    pts = rrect(W-.86,D-.86,.42,2)[0]
    cap(m,pts,.39,1,VELVET)
    cap(m,rrect(W-.26,D-.26,.72,2)[0],0,-1,GREEN,puff=.32)
    return m


def ivory():
    # The two notes on the startup screen. Print them in brown on the paper,
    # keeping the border colour in the outer texel for subpixel positions.
    v,u = np.mgrid[:64,:128]+.5
    x,y = (u-64)*6.6/128, (v-32)*3.95/64
    note = (abs(x)<1.23)&(abs(y+1.12)<.33)
    for p in (-1.05,1.05):
        note |= (((x-p+.42)/.71)**2 + ((y-1.02)/.53)**2 < 1)
        note |= (abs(x-p-.06)<.18)&(abs(y+.05)<1.10)
    paper = np.array([232,216,190]) - ((x*x*.65 + y*y*2.4)[...,None])
    paper[note] = (85,59,43)
    return Tex(Image.fromarray(paper.astype('uint8')))


def lid(box):
    m = shell(1.4, True)
    # The velvet pad, with inlaid metal around the note card.
    cap(m, rrect(8.80,6.00,.39,2)[0], .44, 1, VELVET)
    outer, inner = rrect(7.60,4.80,.35,2)[0], rrect(7.40,4.60,.27,2)[0]
    for i in range(len(outer)):
        j=(i+1)%len(outer)
        m.flat([(*outer[i],.47),(*outer[j],.47),(*inner[j],.47),(*inner[i],.47)], GILT)
    card = ivory()
    box.texture(card)
    cap(m,rrect(6.6,3.95,.22,2)[0],.50,1,Mat((255,255,255),tex=card,light=False),
        lambda x,y: (64+x*127/6.6,32-y*63/3.95))
    m=m.at(T(0,-D/2,1.4) @ R('x',180))
    m += plate(1.09,.62,.16,WARM,.037,front=BRASS).at(T(0,-D-.04,HASP_Z+.20) @ R('x',90))
    for side in (-1,1):
        m += axle(.071,.052,6,GILT,'y').at(T(.36*side,-D-.13,HASP_Z+.324))
        m += axle(.096,.24,8,GOLD).at(T(.385*side,HASP_Y,HASP_Z))
    return m


def hasp():
    # The knuckle is the local origin. Keep the opening clear on both
    # faces so the lower stud shows through when the lid closes.
    m=axle(.103,.53,8,BRASS,caps=False)
    def bar(x, z, w, h, metal):
        return plate(w,h,.133,metal,.022,front=BRASS).at(T(x,-.018,z-3.086) @ R('x',90))
    m += bar(0,2.68,.711,.75,GOLD)
    for x in (-.277,.277):
        m += bar(x,2.114,.157,.458,WARM)
    m += bar(0,1.863,.677,.134,BRASS)
    return m


def axle(rad, length, sides, metal, axis='x', caps=True):
    a=length/2
    edge=[(rad,-a),(rad,a)]
    if caps:
        edge=[(0,-a),(rad,-a)] + edge + [(rad,a),(0,a)]
    m = lathe(edge, sides, metal)
    return m.at(R('z',-90) if axis=='x' else R('x',90) if axis=='z' else T())


def case():
    m=shell(H,False)
    for x in (-3.1,3.1):
        m += axle(.155,1.2,7,GILT).at(T(x,D/2+.06,H+.05))
    m += cube(1,.15,.72,WARM).at(T(0,-D/2-.05,H-.62))
    m += axle(.14,.265,7,GILT,'y').at(T(0,-D/2-.2225,H-.70))
    m += cube(8.2,5,.22,BRONZE).at(T(0,.05,.95))
    for x in (-2.95,3.65):
        m += cube(.2,1.3,1.5,WARM).at(T(x,1,1.75))
    # The small intro icon has a plain steel comb with no blued screws.
    m += cube(5.35,1,.24,SHAFT).at(T(.35,-1.92,2.31))
    m += cube(4.9,.85,1.15,BRONZE).at(T(.35,-1.92,1.59))
    m += axle(.95,1.35,12,WARM,'z').at(T(-3.55,-.55,1.75))
    m += axle(.56,.11,10,GOLD,'z').at(T(-3.55,-.55,2.48))
    m += axle(.18,.23,7,SHAFT,'z').at(T(-3.55,-.55,2.55))
    m += cube(.75,1.5,.90,WARM).at(T(3.85,-1,1.5))
    m += axle(.08,.87,6,SHAFT,'z',False).at(T(3.85,-1,2.35))
    m += axle(.43,.14,10,WARM).at(T(-4.95,-.6,1.45))
    m += axle(.34,1.05,10,GOLD, caps=False).at(T(-5.40,-.6,1.45))
    return m


def barrel():
    # Axis at (.35, 1, 2.45). The moving pins and comb are drawn separately.
    m=lathe([(0,-2.6),(1.28,-2.6),(1.28,-2.6),(1.28,2.6),
             (1.28,2.6),(0,2.6)],20,GOLD).at(R('z',-90))
    for side in (-1,1):
        m += axle(1.33,.10,16,GILT).at(T(side*2.66))
        m += axle(.2,.8,8,SHAFT).at(T(side*3.05))
    m += axle(1,.11,12,WARM).at(T(3.01))
    for k in range(12):
        m += cube(.15,.18,.16,GILT).at(R('x',k*30) @ T(3.01,0,1.01))
    return m


def key():
    m=cube(.32,.64,.47,GOLD)
    for s in (-1,1):
        m += torus(.66,.30,12,5,GILT).at(T(-.10,.80*s,.10) @ R('y',90))
    return m


def contact(box):
    # This shadow goes round with the box. The narrow first lobe anchors
    # the foot, the other is the penumbra on the wood behind it.
    v,u=np.mgrid[:64,:64]+.5
    x,y=(u-32)*14/64,(v-32)*11/64
    r=np.hypot(np.maximum(0,abs(x)-4.04),np.maximum(0,abs(y)-2.66))
    a=.77*np.exp(-np.maximum(r-.82,0)*4.7)+.21*np.exp(-np.maximum(r-.82,0)*1.4)
    t=Tex(Image.fromarray(np.stack([x*0+8,x*0+3,x*0,a*255],axis=2).astype('uint8')),'a5i3')
    box.texture(t)
    return quad(14,11,Mat((255,255,255),tex=t,light=False),(0,0,64,64),-.022)


def build():
    box=Set('curtain')
    box.part('CASE',case())
    box.part('LID',lid(box))
    box.part('HASP',hasp())
    box.part('DRUM',barrel())
    box.part('KEY',key())
    box.part('FAN',cube(.85,.07,.40,GILT))
    box.part('SHADE',contact(box))
    return box
