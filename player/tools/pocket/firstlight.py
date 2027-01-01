# SPDX-License-Identifier: MIT
"""Dawn 2027. Geometric printing plates shared between the DS and 3DS generators.

Every shape is drawn in the destination's coordinates. The sleeve has its own
composition so the beacon and numerals survive at 64 px. No system typefaces.
"""
from math import sin, cos, pi, radians
from random import Random

from .paint import Sheet, alpha, blend


INK = "102c3c"
BLUE = "154a56"
JADE = "297980"
RED = "be3825"
ORANGE = "ee5d32"
PAPER = "fff1ce"
SHELL = "f5dca7"
GOLD = "ffc367"


def year(c, x, y, height, col=PAPER):
    """A narrow sign-painted 2027 cut from four strokes. The zero is a porthole."""
    def path(points, width):
        c.line([(x + (u + .09*(10-v))*height/10, y + v*height/10) for u, v in points],
               col, height*width/10)

    def curve(a, b, d, e):
        return [tuple((1-u)**3*a[i]+3*(1-u)**2*u*b[i]+3*(1-u)*u*u*d[i]+u**3*e[i]
                      for i in (0, 1)) for u in (j/16 for j in range(17))]

    stroke = 1.88
    two = (curve((1, 3.6), (1, -.38), (6.6, .1), (6.25, 3.5))
           + curve((6.25, 3.5), (6.1, 5.5), (1, 6.6), (.92, 9.08)) + [(6.95, 9.08)])
    for offset in (0, 16.35):
        path([(offset+u, v) for u, v in two], stroke)
    path([(11.85+2.88*cos(i*pi/32), 5+4.04*sin(i*pi/32)) for i in range(66)], stroke)
    path([(24.35, 1), (30.7, 1), (26.23, 9.62)], stroke)
    path([(25.6, 5.55), (30.2, 5.55)], 1.05)


def bird(c, x, y, size, tone):
    c.poly([(x+u*size, y+v*size) for u, v in
            [(-1, -.33), (-.34, -.25), (.01, .02), (.48, -.4), (1, -.42),
             (.5, -.22), (.02, .27), (-.46, -.1)]], tone)


def yacht(c, x, y, h):
    def poly(points, color):
        c.poly([(x+u*h, y+v*h) for u, v in points], color)
    poly([(-.44, -.04), (.48, -.07), (.26, .05), (-.34, .05)], INK)
    poly([(-.08, -.99), (-.08, -.13), (-.39, -.13)], PAPER)
    poly([(-.016, -.87), (.115, -.72), (.25, -.48), (.35, -.15), (-.016, -.14)], ORANGE)
    poly([(-.016, -.45), (.26, -.47), (.29, -.38), (-.016, -.36)], PAPER)
    c.line([(x-h*.05, y-.96*h), (x-h*.05, y-.02*h)], INK, max(.5, .035*h))
    c.line([(x-.6*h, y+h*.095), (x+.29*h, y+h*.095)], "f9c982", max(.55, .045*h))


def tower(c, x, foot, ht):
    def shape(vertices, color):
        c.poly([(x+u*ht, foot-v*ht) for u, v in vertices], color)

    def block(left, top, w, h, color):
        c.box(x+left*ht, foot-top*ht, w*ht, h*ht, color)

    # The keeper's house catches the same light as the left of the tower.
    block(.055, .158, .29, .17, "edb66b")
    block(.21, .14, .139, .16, "aa5140")
    shape([(.015, .14), (.07, .232), (.316, .232), (.376, .14)], RED)
    block(.13, .109, .044, .057, INK)
    block(.26, .11, .045, .114, BLUE)
    shape([(-.165, 0), (-.091, .668), (.09, .668), (.166, 0)], "fff3c9")
    for z in (.117, .416):
        r = .163-.11*z
        shape([(-r, z), (.99*r, z), (r-.014, z+.138), (-r+.014, z+.138)], "d84027")
    shape([(.039, .66), (.09, .668), (.166, 0), (.065, 0)], alpha("69253a", 97))
    for z in (.07, .37, .627):
        block(-.028, z, .042, .064, INK)
    block(-.149, .71, .298, .064, INK)
    block(-.089, .843, .178, .142, BLUE)
    block(-.061, .822, .121, .099, "ffb842")
    block(-.058, .806, .077, .081, "fffbe1")
    shape([(-.137, .841), (0, .962), (.136, .841)], INK)
    block(-.01, 1.045, .018, .121, INK)
    block(-.17, .776, .34, .018, INK)
    for dx in (-.17, -.113, .094, .153):
        block(dx, .77, .017, .089, INK)
    shape([(.004, 1.035), (.133, 1.008), (.004, .981)], RED)


def pine(c, x, y, ht, tone):
    c.box(x-.022*ht, y-ht*.55, .05*ht, .56*ht, tone)
    for level in range(3):
        h = (1-.209*level)*ht
        a = ht*(.143+.056*level)
        c.poly([(x, y-h), (x+a, y-h+ht*.432), (x-a, y-h+ht*.432)], tone)


def coast(c, x, y, w, h, *, square=False, still=False):
    """Horizon print on a New Year postcard. The high tide line is 62% down."""
    def poly(pts, col):
        c.poly([(x+u*w, y+v*h) for u, v in pts], col)
    def bar(u, v, a, b, col):
        c.box(x+u*w, y+v*h, a*w, b*h, col)
    sky = ["112e48", "20556a", "52868b", "efaf79", "ffbe72", "ff8550", "ffb95b"]
    bar(0, 0, 1, .635, sky)
    sx, sy, radius = x+w*(.365 if square else .475), y+h*.515, h*(.158 if square else .218)
    for step, strength in [(1.37, 24), (1.17, 38), (1.059, 78)]:
        c.circle(sx, sy, radius*step, alpha("ffc159", strength))
    c.circle(sx, sy, radius, ["fffbd4", "fff097", "ffcd58"])
    for level, length in [(.12, 1.82), (.22, 1.84), (.35, 1.8), (.5, 1.69)]:
        c.box(sx-radius*length/2, sy+radius*level, radius*length, max(.42, .031*radius), "ffb24e")
    # Wind-swept cloud bands taper in the direction of the light.
    for u, v, a, col in [(.604,.26,.204,"f6bc83"),(.64,.305,.19,"ffd895"),
                         (.018,.366,.308,"ffd48a"),(.184,.414,.19,"ffb566"),
                         (.709,.422,.235,"ffca78"),(.285,.494,.103,"ffe07d")]:
        poly([(u, v), (u+a*.54, v-.012), (u+a*.84, v-.009), (u+a, v+.006),
              (u+a*.5, v+.006)], col)
    # Distant islands at distinct elevations, snow on the ridges.
    poly([(0,.518),(.107,.411),(.21,.514),(.248,.465),(.342,.57),(.435,.616),
          (.557,.54),(.61,.547),(.694,.443),(.729,.485),(.762,.431),(1,.57),
          (1,.658),(0,.658)], "a46159")
    poly([(0,.5),(.083,.465),(.123,.481),(.166,.435),(.224,.514),(.333,.588),
          (.378,.626),(.197,.65),(0,.63)], "435873")
    poly([(.122,.482),(.166,.435),(.215,.502),(.173,.475),(.18,.496),(.155,.467)], "f4c18c")
    poly([(.542,.619),(.67,.536),(.71,.557),(.824,.476),(1,.53),(1,.63)], "65566a")
    bar(0, .62, 1, .38, ["ffa95c","df7351","498884","216975","174956","0d334b"])
    rng = Random(2027)
    for j in range(49):
        v = .631+.357*rng.random()
        u = .014 + .917*rng.random()
        a = min(.99-u, .012+rng.random()*.106)
        bar(u, v, a, .0035, blend("102d45","ffbc72",min(1., .22+2.24*(1-v) + rng.uniform(-.25,.12))))
    for j in range(22):
        f = j/23
        reach = (1.24-f*.79)*radius
        tx = sx+reach*(rng.random()-.5)*1.3
        length = reach*(.27+.84*rng.random())
        c.box(tx-length*.5, y+h*(.626+j*.0148), length, max(.6,h*.0062),
              blend("ffef93", "f38543", f))
    poly([(0,.521),(.065,.527),(.146,.557),(.186,.589),(.26,.611),(.329,.678),(0,.681)], "245163")
    poly([(0,.632),(.068,.602),(.137,.62),(.183,.66),(.19,.681),(.272,.71),(0,.711)], INK)
    poly([(.57,.73),(.616,.707),(.653,.659),(.685,.64),(.741,.591),(.807,.594),
          (.823,.63),(.86,.608),(.933,.53),(1,.517),(1,.73)], "244757")
    poly([(.578,.73),(.659,.659),(.746,.592),(.8,.598),(.699,.647),(.65,.716)], "c96642")
    poly([(.613,.755),(.731,.686),(.784,.677),(.835,.636),(.895,.68),(1,.601),(1,.754)], "112f43")
    tower(c, x+.77*w, y+.624*h, (.405 if square else .507)*h)
    for u, v, ht in [(0.862,.641,.118),(.9,.628,.194),(.937,.595,.145),(.958,.59,.25),(.987,.593,.304)]:
        pine(c, x+u*w, y+h*v, ht*h, INK)
    if still:
        yacht(c, x+w*.479, y+h*.883, h*.193)
    poly([(0,.804),(.065,.805),(.085,.86),(.138,.862),(.189,.918),(.253,.947),(.308,1),(0,1)], INK)
    poly([(.663,1),(.758,.93),(.862,.9),(.906,.862),(.923,.824),(1,.766),(1,1)], INK)
    for u, v, ht in [(.033,.855,.298),(.069,.851,.154),(.12,.903,.235),(.149,.938,.12),
                     (.882,.965,.163),(.933,.91,.227),(.976,.867,.187)]:
        pine(c, x+w*u, y+v*h, h*ht, "0e2e40")
    # Brass rail on the edge of the headland and a separate shadow print.
    for u in (.689, .71, .73):
        bar(u, .587, .0027, .041, INK)
    bar(.687, .594, .048, .005, INK)
    tx, ty, em = ((.059, .067, .175) if square else (.051, .12, .231))
    year(c, x+w*tx+.005*h, y+h*(ty+.011), h*em, "20475a")
    year(c, x+w*tx, y+h*ty, h*em)
    if not square:
        for u,v,a in [(.036,.486,.017),(.068,.475,.034),(.122,.47,.063),(.244,.434,.031)]:
            bar(u,v,a,.006,"ffcf82")
    for u,v,a in ([(.7,.1,.013),(.636,.046,.009),(.868,.145,.009)] if square else
                  [(.678,.134,.01),(.594,.195,.019),(.71,.091,.005),(.464,.095,.005)]):
        c.sparkle(x+w*u, y+h*v, h*a, PAPER)
    if still:
        for u,v,a in [(.482,.304,.037),(.568,.331,.029),(.583,.267,.02)]:
            bird(c, x+w*u, y+h*v, h*a, INK)


# Postal stationery: wove stock, indigo cancellations, stamps with die-cut edges.
POST = "116775"
MINT = "cae8e5"
CARD = "f4f8ed"
NAVY = "123b5c"
VERMILION = "c03939"


def trim(c, x, y, w, h):
    c.box(x,y,w,h,POST)
    for i in range(0,int(w),9):
        c.poly([(x+i, y+h), (x+i+min(3,w-i), y), (x+i+min(5,w-i), y),
                (x+i+min(2,w-i), y+h)], "47b7b6")


def selvage(c, x, y, w, h):
    c.box(x,y,w,h,"f4f7ea")
    for i in range(0,int(w)-7,16):
        for k,color in [(0,VERMILION),(8,NAVY)]:
            v = i+k
            if v+h+4 <= w:
                c.poly([(x+v,y+h), (x+v+h,y), (x+v+h+4,y), (x+v+4,y+h)],color)


def cancellation(c, x, y, width, r=8, tone=POST):
    c.circle(x,y,r+1,CARD)
    c.arc(x,y,r,r,0,360,tone,.9)
    c.arc(x,y,r-2.25,r-2.25,19,163,tone,.48)
    c.arc(x,y,r-2.25,r-2.25,198,341,tone,.48)
    c.box(x-r*.92,y-r*.225,1.84*r,.55,tone)
    c.box(x-r*.92,y+r*.229,1.84*r,.55,tone)
    year(c,x-r*.511,y-r*.161,r*.316,tone)
    for j in range(-1,2):
        c.line([(x+r+1.2+i,y+j*3.3+1.22*sin(.42*i)) for i in range(width)],tone,.64)


def postage(c, x, y, w, h, down, direction):
    """Torn-off stamps. Each perforation is visible against the envelope."""
    s = min(w/52, h/47)
    r = max(.78, s*1.17)
    color = VERMILION if not direction else POST
    y += (1.25 if down else -.42)*s
    def shape(dy, tone):
        left, right = x-w/2+1.4*s, x+w/2-1.4*s
        top, bottom = y+dy-h/2+1.4*s, y+dy+h/2-1.4*s
        c.box(left,top,right-left,bottom-top,tone)
        for start, end, horizontal in [(left,right,True),(top,bottom,False)]:
            steps = round((end-start)/(2.85*r))
            for i in range(steps):
                p = start+(end-start)*(i+.5)/steps
                if horizontal:
                    for v in (top,bottom):
                        c.circle(p,v,r*1.27,tone)
                else:
                    for u in (left,right):
                        c.circle(u,p,r*1.27,tone)
    shape(.7*s if down else 2.2*s, "568484")
    shape(0,"e1ebe1" if down else "fffdf0")
    iw,ih=w*.5-4*s,h*.5-4*s
    c.box(x-iw,y-ih,2*iw,2*ih, color)
    c.box(x-iw+1.05*s,y-ih+1.05*s,2*iw-2.1*s,2*ih-2.1*s,"cff0df" if direction else "ffe9bd")
    c.box(x-iw+1.72*s,y-ih+1.72*s,2*iw-3.44*s,2*ih-3.44*s,
          [color, ("164861" if direction else "9b2336")] if not down else ("163854" if direction else "8b2430"))
    for sign in (-1,1):
        for u in (-1,1):
            c.sparkle(x+sign*(iw-4*s), y+u*(ih-4*s), 2*s, CARD)
    if direction:
        skip_mark(c,x,y,13*s,direction,CARD)
        for i in range(2):
            c.line([(x-9*s+k*s,y+(10+i*2+sin(k*.56)*.55)*s) for k in range(19)],"85cbbb",.62*s)
        bird(c,x,y-10*s,4*s,"bce4d9")
    else:
        year(c,x-8.5*s,y+ih-7.6*s,5*s,"ffebbf")
        for sign in (-1,1):
            c.box(x+sign*11*s-3*s, y-ih+5*s, 6*s, .76*s,"ffca92")
        bird(c,x,y-ih+5.45*s,4.5*s,CARD)


def skip_mark(c, x, y, unit, direction, col=CARD):
    def poly(points):
        c.poly([(x+u*unit*direction,y+v*unit) for u,v in points], col)
    for offset in (-.82, -.165):
        poly([(offset, -.515), (offset+.696,0), (offset,.515)])
    poly([(.58,-.515), (.78,-.515), (.78,.515), (.58,.515)])


def dial_border(c, x, y, w, h, tone):
    c.box(x+1, y+1, w-1, h-1, "82aeb3", 1)
    c.box(x, y, w-1, h-1, "598d97", 1)
    c.box(x+.7, y+.7, w-2.4, h-2.4, tone, .5)


def backdrop(c, player):
    c.box(0,0,c.w,c.h,MINT)
    if not player:
        return
    c.box(0,22,256,170,CARD)
    c.box(0,73,256,65,"89b6b4")
    c.box(0,74,256,62,"aed7d6")
    c.poly([(0,74),(128,123),(256,74)], "769ba1")
    c.poly([(0,74),(128,121),(256,74)], "d7eeea")
    for sign in (-1,1):
        c.line([(128,120),(128+sign*127,136)], "709fa2",1)
        for row in range(3):
            c.line([(128+sign*(23+i), 104+4*row+1.8*sin(i*.34)) for i in range(39)],"4f939a",.9)
    selvage(c,0,188,256,4)
    for x in (9,201):
        c.box(x,145,46,.65,"62969b")
        c.box(x,148,46,.7,"62969b")


def label_strip(c, x, y, w, h):
    """A small harbour. Foreground motion occupies the channel at water level."""
    c.box(x,y,w,h,["ffc97f","fff3bd","e9c584"])
    c.circle(x+w*.715,y+h*.556,h*.415,"fff9d7")
    c.poly([(x,y+8),(x+15,y+5),(x+30,y+9),(x+46,y+6),(x+76,y+13),(x,y+14)],"cd7752")
    c.poly([(x+w-40,y+13),(x+w-14,y+7),(x+w,y+8),(x+w,y+15)],"cd7752")
    c.box(x,y+12,w,h-12,["629893","175264"])
    c.poly([(x,y+9),(x+15,y+7),(x+31,y+14),(x,y+14)], BLUE)
    c.poly([(x+w-22,y+13),(x+w-8,y+10),(x+w,y+9),(x+w,y+13)], INK)
    for i in range(5):
        c.box(x+w*.715-5+i*.65, y+12+i*1.44, 9-i, .6, "ffe8a1")
    tower(c,x+w-10,y+11,9)
    bird(c,x+56,y+4,2.4,INK)
    bird(c,x+64,y+5.8,1.8,INK)


def key(t, w, h, on):
    c = t.sheet(w, h)
    c.box(0,0,w,h,"376973",2.7)
    c.box(.75,.55,w-1.5,h-2,["498f96","145668"] if on else ["fbfff5","d6eee8"],2)
    c.box(1,1,w-2,1,"82bebf" if on else "ffffff",.6)
    c.box(2,h-2.9,w-4,.9,"0a4158" if on else "9dc3bb",.45)
    return c


def tab(c, x, on):
    c.box(x,0,64,22, INK)
    c.box(x,1,63,20,["30747a","154b59"] if on else ["f6fcf4","c2e5de"])
    c.box(x,1,63,1,"74a7a3" if on else "fffefa")
    c.box(x,20,63,1,"97dfcb" if on else "679599")
    if on:
        c.box(x+13,19,37,2,"ef6550")


def sleeve(side, folder):
    c = Sheet(96,96,CARD)
    if folder:
        c.box(2,2,92,92,INK)
        c.box(4,4,88,88,"f0b862")
        c.box(4,4,88,47, ["155665","90b2a0","ffc878"])
        c.circle(45,42,20,"ffea92")
        c.box(4,48,88,44,["57a493","154452"])
        yacht(c,43,75,40)
        bird(c,72,22,7,PAPER)
        bird(c,59,17,4,PAPER)
        c.box(7,79,82,9,INK)
        year(c,36,80,6.5)
    else:
        c.box(1.5,1.5,93,93,INK)
        coast(c,3,3,90,90,square=True,still=True)
    return c.finish((side,side))


def chrome(t, part, down, controls):
    c = t.sheet(256,192,t.bg)
    backdrop(c,part=="bot_play")
    if part.startswith("top"):
        c.box(0,0,256,16,["276674",INK])
        c.box(0,15,256,1,"94cfc5")
        selvage(c,0,16,256,3)
        c.box(222,4,24,9,"ffffff",1.5)
        c.box(223,5,22,7,t.status,1)
        c.box(246,7,2,3,"ffffff")
        if part=="top_now":
            dial_border(c,4,20,104,105,INK)
            dial_border(c,110,20,142,105,t.panel)
            label_strip(c,114,98,134,21)
            c.box(112,97,137,.75,"92b8b3")
            c.box(7,127,242,8,BLUE,1)
            c.box(8,128,240,6,INK)
            dial_border(c,5,156,246,33,t.panel)
            selvage(c,0,189,256,3)
        else:
            dial_border(c,4,38,248,151,t.panel)
            selvage(c,0,188,256,4)
        return c
    for x in range(0,256,64):
        tab(c,x,False)
    if part=="bot_play":
        c.box(11,43,234,10,BLUE,1.5)
        c.box(12,44,232,8,INK,1)
        if controls:
            postage(c,128,106,51,56,down,0)
            for x,d in ((44,-1),(212,1)):
                postage(c,x,106,52,43,down,d)
    elif part in ("bot_list","bot_flow"):
        c.box(0,22,256,18,["f9fbef","c6e4df"])
        c.box(0,39,256,1,"5b919e")
        if part=="bot_list":
            c.box(0,40,246,152,t.panel)
            c.box(246,40,10,152,"5a9596")
            c.box(247,41,8,150,"c5e1da")
        else:
            c.box(0,40,256,105,["184455","368087","ffc884","e4754d","2d777e"])
            c.box(0,113,256,1,GOLD)
            dial_border(c,10,145,236,44,t.panel)
    else:
        dial_border(c,2,22,252,169,t.panel)
        if part=="bot_settings":
            for row in range(1,5):
                c.box(8,48+row*28,240,.8,t.line)
        elif part=="bot_eq":
            for y in (67,74,96,118,140,162):
                c.box(8,y,240,1,t.edge if y==118 else t.line)
            for x in range(20,240,24):
                c.box(x-3,71,6,94,BLUE,2)
                c.box(x-1,72,2,92,INK,1)
        else:
            raise ValueError(part)
    return c
