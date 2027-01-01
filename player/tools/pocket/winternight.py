# SPDX-License-Identifier: MIT
"""Snowfall 2027. A winter town under glass, built from small drawing primitives.

The village, toy train and inlaid controls have separate plates. The full-size
globe is designed at 200 px, the small sleeve is framed on its own axis.
"""
from math import sin, cos, pi, sqrt
from random import Random

from .paint import Sheet, alpha, blend
from .firstlight import year

MIDNIGHT = "11172f"
BLUE = "293861"
INK = "090f23"
PLUM = "302142"
SKY = "536e9f"
SNOW = "eef9fb"
ICE = "aacbe8"
GOLD = "ffd18a"
BRASS = "b88346"
WINE = "6e2537"
BERRY = "d24447"


def oval(c, x, y, rx, ry, tone):
    c.oval(x, y, rx, ry, tone)


def star(c, x, y, r, color=GOLD, points=4):
    c.poly([(x+sin(pi*i/points)*r*(.33 if i%2 else 1), y-cos(pi*i/points)*r*(.33 if i%2 else 1))
            for i in range(points*2)],color)


def spruce(c, x, y, h, *, far=False, lights=False):
    dark = "314270" if far else "102143"
    c.box(x-h*.031,y-h*.4,h*.062,h*.42,dark)
    for i in range(4):
        f = (.51+i*.158)*h
        r = h*(.212-i*.036)
        snow = "84a6d2" if far else ("c9dcf0" if i<3 else "fff8ec")
        c.poly([(x,y-f),(x-r,y-f+.394*h),(x-r*.6,y-f+.381*h),
                (x,y-f+.429*h),(x+r*.58,y-f+.38*h),(x+r,y-f+.41*h)],dark)
        c.poly([(x,y-f),(x-r*.89,y-f+.307*h),(x-r*.43,y-f+.268*h),
                (x,y-f+.328*h),(x+r*.19,y-f+.263*h),
                (x+r*.78,y-f+.307*h)],snow)
        if not far:
            c.poly([(x,y-f),(x-r*.89,y-f+.307*h),(x-r*.44,y-f+.268*h)], "6b90c0")
        if lights:
            for j in range(4):
                u=(j-1.4)*.42
                c.circle(x+r*u, y-f+h*(.337-.046*abs(u)), h*.02,
                         ["ffe984","e95746","a8ffee","ffc562"][(j+2*i)%4])
    if lights:
        star(c,x,y-h*1.012,.094*h,"fff0a0",5)


def chalet(c, x, y, w, floors, color, windows, door=True, smoke=False):
    """Three-quarter view with a steep gable facing left and side under eaves."""
    z=w/23
    def box(i,j,a,b,shade):
        c.box(x+i*z,y-j*z,a*z,b*z,shade)
    def poly(pts,shade):
        c.poly([(x+i*z,y-j*z) for i,j in pts],shade)
    h=9*floors+2
    poly([(0,0),(0,h),(6,h+8),(12,h),(12,0)],color)
    box(12,h,11,h,blend(color,INK,.44))
    box(16,h+10,3,8,"723947")
    box(15.6,h+11,4,1.6,SNOW)
    poly([(5,h+9),(18,h+9),(25,h),(11,h)],"233357")
    poly([(5,h+9),(18,h+9),(24,h+2),(19,h+3),(14,h+1.6),(9,h+4)],SNOW)
    poly([(-2,h),(5.6,h+9.7),(13,h),(11,h),(5.7,h+6),(0,h-1)],"b0cae5")
    poly([(-2,h),(5.6,h+9.7),(13,h),(5.6,h+7)],SNOW)
    box(5,h+4,2,2,"ffd07a")
    for n in range(floors):
        for i in range(4):
            xx=[1.5,7.3,13.7,18.4][i]
            yy=n*8+7.7
            if i==1 and n==0 and door:
                box(7,7,3.8,7,INK)
                box(7.9,6.5,2.4,2.6,GOLD)
                continue
            box(xx-.65,yy+.65,3.9,5.7,INK)
            lit=windows & (1<<((4*n+i)%8))
            box(xx,yy,2.7,4.3,["fff495","ff9835"] if lit else "547aa2")
            if lit:
                box(xx,yy-2,2.7,.4,"985031")
                box(xx+1.18,yy,.4,4.3,"985031")
                box(xx-.2,yy-4.3,3.1,.63,ICE)
    if smoke:
        for i in range(4):
            c.circle(x+(17+i*i*.58)*z,y-(h+13+i*2.7)*z,z*(1+i*.41),alpha(SNOW,118-22*i))


def belfry(c, x, base, h):
    z=h/55
    def box(dx,dy,w,a,col):
        c.box(x+dx*z,base-dy*z,w*z,a*z,col)
    def poly(pts, col):
        c.poly([(x+dx*z,base-dy*z) for dx,dy in pts],col)
    box(-6,33,12,33,"bc6551")
    box(2,33,5,33,"6e3d54")
    for t in (8,16,25):
        box(-6.5,t,13,.94,"f2bea0")
    for t in (6,14,22):
        for dx in (-4,-.5,3.5):
            box(dx,t,1.8,4.4,"ffbe5a")
    box(-7.5,35,15,2.3,"322744")
    c.circle(x-1*z,base-29*z,4.6*z,INK)
    c.circle(x-1*z,base-29*z,3.64*z,"ffe996")
    c.line([(x-z,base-32*z),(x-z,base-29*z),(x+.8*z,base-28.35*z)],INK,.94*z)
    poly([(-8,35),(0,52),(8,35)],"263054")
    poly([(-8,35),(0,52),(-2.5,36)],SNOW)
    poly([(0,52),(8,35),(4,37)],"6c8dc0")
    box(-7.9,35.7,15.8,1.5,SNOW)
    box(-.36,56, .72, 6,GOLD)
    c.circle(x,base-55*z,1.25*z,"ffca67")


def village(c, x, y, r, *, train=False):
    """Clip-free layered print in a glass lens. All dimensions relate to the radius."""
    def circ(dx,dy,radius,tone):
        c.circle(x+dx*r,y+dy*r,radius*r,tone)
    def poly(pts,col):
        c.poly([(x+a*r,y+b*r) for a,b in pts],col)
    def line(pts,col,a):
        c.line([(x+u*r,y+v*r) for u,v in pts],col,a*r)
    rng=Random(2718)
    circ(0,0,1,["0c1943","172657","374789","9569a0","ffa786","7a84c1","3263a0"])
    # Thin luminous ribbon behind the northern peaks.
    for i in range(10):
        pts=[(-.86+j*.046,-.32+.108*sin(j*.193+.7)+.028*i + .067*sin(j*.34)) for j in range(37)]
        line(pts,alpha("71ddd8",13-i),.051)
    for i in range(84):
        dx=rng.uniform(-.96,.96)
        dy=rng.uniform(-.935,.28)
        if dx*dx+dy*dy<.872:
            circ(dx,dy,rng.uniform(.003,.009),rng.choice(["fff7db","adcaf1","7da7dc"]))
    for u,v,a in [(-.38,-.56,.037),(.056,-.748,.056),(.72,-.35,.026),(-.84,-.18,.026),(-.107,-.45,.025)]:
        star(c,x+u*r,y+v*r,a*r)
    # A crescent, cut with a second arc (the sky shows through).
    moonx,moony=.385,-.492
    for a in [.232,.206,.184]:
        circ(moonx,moony,a,alpha("ffca86",20))
    poly([(moonx+.145*cos(a*pi/180),moony+.145*sin(a*pi/180)) for a in range(19,271,2)]+
         [(moonx+.065+.118*cos(a*pi/180),moony-.046+.118*sin(a*pi/180)) for a in range(-123,-309,-2)], "ffeca9")
    poly([(-.975,.025),(-.764,-.174),(-.6,-.035),(-.38,-.25),(-.22,-.066),
          (.126,-.14),(.28,-.079),(.54,-.26),(.86,-.077),(.97,.031),(.91,.34),(-.92,.34)],"445689")
    for dx,dy in [(-.764,-.174),(-.38,-.25),(.54,-.26)]:
        poly([(dx-.142,dy+.151),(dx,dy),(dx+.159,dy+.138),(dx+.025,dy+.079),
              (dx+.055,dy+.145),(dx-.06,dy+.068)],"95b8db")
    for i in range(32):
        u=-.886+.057*i
        spruce(c,x+r*u,y+r*.253,r*rng.uniform(.21,.398),far=True)
    poly([(-.951,.128),(-.65,.019),(-.24,.172),(.04,.06),(.67,.05),(.96,.2),
          (.77,.611),(-.71,.69)],"a2c2e2")
    belfry(c, x-.219*r,y+.199*r,.727*r)
    for i,(dx,base,wid,floors,tone) in enumerate([
           (-.678,.19,.185,1,"aa616a"),(-.491,.257,.228,2,"95516d"),
           (-.105,.226,.213,2,"864855"),(.446,.17,.233,2,"c46a57"),
           (.231,.238,.264,1,"ad5549"),(-.331,.295,.256,1,"ac5037"),
           (.003,.337,.251,2,"ce7258"),(.562,.338,.225,1,"97495f")]):
        chalet(c, x+dx*r,y+base*r,r*wid,floors,tone,[11,117,94,235,15,9,189,13][i],smoke=i in (1,2,6))
    for u,v,a,lit in [(-.765,.297,.538,False),(-.585,.316,.38,False),(.782,.27,.456,False),
                      (.397,.36,.654,True),(.693,.4,.343,False),(-.88,.237,.307,False)]:
        spruce(c,x+u*r,y+v*r,r*a,lights=lit)
    poly([(-.914,.306),(-.624,.229),(-.259,.321),(-.063,.302),(.101,.367),
          (.187,.334),(.402,.314),(.69,.339),(.914,.269),(.76,.615),(-.768,.621)],SNOW)
    poly([(-.936,.31),(-.607,.256),(-.271,.365),(-.468,.345),(-.79,.45)],"a7c2de")
    # Masonry viaduct along the lower edge, just over a frozen lake.
    poly([(-.838,.484),(.838,.484),(.672,.72),(-.674,.72)],"344976")
    for i in range(-3,4):
        u=i*.214
        circ(u,.664,.085,"85aace")
        circ(u,.675,.076,"19284f")
    c.box(x-.84*r,y+.467*r,1.68*r,.02*r,"19203c")
    c.box(x-.81*r,y+.491*r,1.62*r,.016*r,"d69d75")
    c.box(x-.79*r,y+.513*r,1.58*r,.015*r,"95accd")
    poly([(-.727,.654),(-.34,.693),(.394,.707),(.704,.659),(.488,.817),
          (.23,.932),(0,.966),(-.3,.917),(-.498,.845)],"89a8d2")
    for j in range(17):
        dx = rng.uniform(-.38,.38)
        v = rng.uniform(.738,.877)
        line([(dx-.057,v),(dx+.065,v)],rng.choice(["517fb7","a6d9f1","ffe1a5"]),.007)
    if train:
        railway(c,x-.425*r,y+.463*r,r*.17)
    for u,v,a in [(-.681,.71,.41),(.687,.675,.396),(-.546,.783,.307),(.55,.764,.285)]:
        spruce(c,x+u*r,y+v*r,r*a)
    poly([(-.727,.652),(-.379,.776),(-.234,.853),(.16,.879),(.451,.802),(.705,.671),
          (.446,.865),(.181,.95),(0,.982),(-.28,.927),(-.533,.817)],"ddeaf7")
    if train:
        for i in range(41):
            a=rng.random()*2*pi
            rad=.922*sqrt(rng.random())
            circ(cos(a)*rad,sin(a)*rad,.006+rng.random()*.007,alpha(SNOW,rng.randrange(141,245)))


def railway(c,x,y,h):
    """Two lit carriages and a short tank engine. Origin is the back axle line."""
    s=h/14
    def box(a,b,w,t,color):
        c.box(x+a*s,y-b*s,w*s,t*s,color)
    box(0,3,68,1.6,INK)
    for i in (0,23):
        box(i,11,21,8,"a72a3a")
        box(i,5,21,1,GOLD)
        for j in range(4):
            box(i+1.3+j*5,10,3.45,4,["fff6c4","ffb02a"])
        box(i-.45,12,22,1.3,INK)
        box(i,12.8,21,1,SNOW)
        for j in (4,16):
            c.circle(x+(i+j)*s,y-1.6*s,1.6*s,INK)
    box(46,12,9,9,"c23234")
    box(48,10.7,5,4,"ffdf80")
    box(45,13,11,1.65,INK)
    box(45,13.86,11,1,SNOW)
    box(55,8.7,12,6,"15182c")
    box(56,7.7,10,1.4,"d62b36")
    box(62,12,3,5,INK)
    box(61,13.4,5,1.51,INK)
    box(57,10.5,3,2,"e29952")
    for i in (50,57,64):
        c.circle(x+i*s,y-2*s,2.5*s,INK)
        c.circle(x+i*s,y-2*s,1.28*s,"ab4741")
    c.circle(x+67.5*s,y-6*s,1.83*s,"fff490")


def glass(c, x, y, r):
    c.arc(x,y,r,r,0,360,"899ab7",.012*r)
    for start,end,col,wide in [(205,317,"ccf5ff",.02),(314,356,"6f9dcc",.021),
            (-10,48,"d1f4ff",.015),(150,209,"84bfe2",.022),(53,129,"e2f5ff",.025)]:
        c.arc(x,y,r*.988,r*.988,start,end,col,wide*r)
    for start,end,opacity,wide,offset in [(179,204,92,.021,.926),(207,247,180,.034,.924),
                         (218,236,158,.023,.881),(260,294,96,.019,.929),
                         (-53,-3,110,.025,.913),(-31,-12,49,.04,.873),(15,26,163,.012,.929),
                         (116,147,85,.026,.934),(141,161,110,.015,.877)]:
        c.arc(x,y,r*offset,r*offset,start,end,alpha("edffff",opacity),wide*r)
    c.oval(x-.699*r,y-.573*r,.057*r,.033*r,alpha("ecffff",181))
    c.oval(x-.639*r,y-.635*r,.022*r,.016*r,alpha("ecffff",161))
    star(c,x+.751*r,y-.548*r,r*.055,SNOW)
    star(c,x-.884*r,y+.281*r,r*.034,SNOW)


def foot(c, x, y, r, date=True):
    """Walnut, fluted brass band and a black lacquer cartouche."""
    def rct(w, y0, h0, col, roundness):
        c.box(x-r*w*.5,y+r*y0,w*r,h0*r,col,r*roundness)
    rct(1.49,.19,.174,INK,.066)
    rct(1.393,.022,.26,["56243a","ac563b","612837","32182c"],.054)
    rct(1.462,.237,.076,["ecb776","9a5e3c","6e3033"],.032)
    rct(1.44,0,.086,["fff2aa","cc8954","704130"],.04)
    for j in [-1,1]:
        for i in range(8):
            c.box(x+j*r*(.381+i*.036),y+.099*r,.011*r,.119*r,"d99150")
            c.box(x+j*r*(.371+i*.036),y+.106*r,.01*r,.103*r,"371932")
    if date:
        rct(.703,.045,.239,INK,.062)
        rct(.665,.033,.213,["ffe6a5","cc8052"],.048)
        rct(.616,.053,.17,"251a32",.037)
        year(c,x-.208*r,y+.074*r,.127*r,GOLD)
        for j in (-1,1):
            c.circle(x+j*.261*r,y+.143*r,.017*r,GOLD)


def sleeve(side, folder):
    c=Sheet(192,192,MIDNIGHT)
    c.box(0,0,192,192,["0d1127","151e46","342855","131734"])
    for dx in range(10,190,19):
        star(c,dx,9+(dx*13)%24,1+(dx%3),ICE)
    c.box(0,158,192,34,["5d3546","331e32","13142b"])
    c.oval(96,179,74,9,"121328")
    if folder:
        c.circle(96,93,78,["323459","5871a5"])
        c.arc(96,93,78,78,0,360,GOLD,2)
        c.dial(96,93,73,60,6,SNOW)
        belfry(c,93,144,112)
        for dx in (61,133):
            spruce(c,dx,141,64,lights=True)
        c.box(43,144,106,16,INK,4)
        year(c,77,146,12)
    else:
        r=83
        village(c,96,86,r,train=True)
        glass(c,96,86,r)
        foot(c,96,146,104)
    return c.finish((side,side))


def gleam(c, x, y, w, h, on=False, deep=False):
    """Gold fillet on a chamfered lacquer case, suitable for nine-slicing."""
    frame="fff2a6" if on else "ac805d" if deep else "5e7fa6"
    c.box(x,y,w,h,INK,2.5)
    c.box(x+.5,y+.5,w-1,h-1.45,frame,2.1)
    c.box(x+1.23,y+1.2,w-2.46,h-2.9,
          ["ffeeaf","d5a462"] if on else ["202949","131b36"] if deep else ["3b5077","27355c"],1.3)
    c.box(x+2,y+1.5,w-4,.66,"fff9d2" if on else "6688ac")


def gem(c, x, y, w, h, down, direction):
    """Faceted glass over silver leaf. Buttons fit both the SD pressure
    rectangles and the independent PC transport without moving the setting."""
    def facet(w, h, dy, corner, palette):
        half=w*.5
        tall=h*.5
        pts=[(-half+corner,-tall),(half-corner,-tall),(half,-tall+corner),
             (half,tall-corner),(half-corner,tall),(-half+corner,tall),(-half,tall-corner),(-half,-tall+corner)]
        pts=[(x+u,y+v+dy) for u,v in pts]
        if isinstance(palette,str):
            c.poly(pts,palette)
        else:
            for j in range(8):
                a,b=pts[j],pts[(j+1)%8]
                c.poly([a,b,(x,y+dy)],palette[j])
    s=min(w/54,h/48)
    corner=min(w,h)*(.2 if direction else .29)
    off=s*(.94 if down else -.55)
    facet(w,h,0,corner,INK)
    facet(w-2*s,h-2*s,-.48*s,corner-.5*s,["ffe184","ffc67a","aa7647","684631",
          "94533b","885138","d99862","fff8c6"])
    facet(w-5*s,h-5*s,0,corner-1.5*s,INK)
    facet(w-7*s,h-8*s,off,corner-2*s,
          ["678bba","48699a","3b5082","1c2c50","142649","26365d","5479a2","b0c6dd"]
          if direction else ["d47773","c46169","a42f5a","6f244c","451836","962740","b84761","ffc399"])
    facet(w-14*s,h-15*s,off,corner*.63,"102140" if direction else "772647")
    facet(w-15*s,h-16*s,off,corner*.61,("132340" if down else "283e6a") if direction
          else ("682046" if down else "ac3956"))
    if direction:
        y+=off
        for a in (-.51,.19):
            x1=x+a*12.4*s*direction
            c.poly([(x1-4*s*direction,y-6.5*s),(x1+5*s*direction,y),(x1-4*s*direction,y+6.5*s)],SNOW)
        c.box(x+(8 if direction>0 else -10)*s,y-6.5*s,2.2*s,13*s,SNOW)
        for i in (-1,1):
            c.box(x-3*s,y+i*10*s-.5*s,6*s,s,GOLD)
    else:
        for i in (-1,1):
            star(c,x,y+off+i*.274*h,2.5*s,GOLD)
            for j in (-1,1):
                c.box(x+j*.118*w-2.1*s,y+off+i*.274*h-.4*s,4.2*s,.8*s,GOLD)


def key(t,w,h,on):
    c=t.sheet(w,h)
    gleam(c,0,0,w,h,on)
    return c


def tab(c,x,on):
    c.box(x,0,64,22,INK)
    c.box(x,1,63,20,["ffeca8","d89960"] if on else ["39476b","222942"])
    c.box(x,1,63,1,"fffae2" if on else "587196")
    c.box(x,20,63,1,"f1ac57" if on else "534263")


def wires(c,x,y,w):
    # The lamps hang from two catenaries, never directly over type.
    for side in range(2):
        pts=[]
        for i in range(41):
            t=i/40
            px=x+(t+side)*w*.5
            py=y+5+13*(1-(2*t-1)**2)
            pts.append((px,py))
        c.line(pts,INK,1.3)
        for j,(px,py) in enumerate(pts[2:-1:5]):
            color=["ffc373","cfdfff","ec937b","ffd76f"][(j+side)%4]
            c.box(px-.5,py-.6,1.2,3,INK)
            c.circle(px,py+2.8,3.55,alpha(color,33))
            c.circle(px,py+2.8,1.66,color)
            c.circle(px-.26,py+2.3,.75,SNOW)


def backdrop(c,player):
    c.box(0,0,c.w,c.h,["1d2949",MIDNIGHT,"261a3b"])
    if not player:
        return
    gleam(c,3,22,250,51,deep=True)
    c.box(0,75,256,62,["1d2042","28345e","624979","ae657a"])
    rng=Random(26)
    for i in range(89):
        star(c,rng.uniform(1,255), rng.uniform(76,134), rng.uniform(.29,1.34), ICE)
    for i in range(24):
        spruce(c,5+i*10.9,137,rng.uniform(12,24),far=True)
    for i in [3,11,71,82,94,165,178,189,245,254]:
        spruce(c,i,136,rng.uniform(20,39),lights=i in (82,178))
    c.box(0,134,256,4,"c4d7ec")
    wires(c,0,74,256)
    for x in (4.5,251.5):
        star(c,x,146,2.5,GOLD)
    c.box(0,189,256,1,GOLD)
    c.box(0,190,256,2,INK)


def train_strip(c,x,y,w,h):
    c.box(x,y,w,h,["202653","645386","e6b18c"])
    for i in range(8):
        c.box(x+i*15+1,y+14,21,4,"3a4265")
    for i in range(14):
        spruce(c, x+6+i*9.2, y+14, 6+(13*i)%9,far=True)
    c.box(x,y+14,w,3,INK)
    c.box(x,y+15,w,.7,GOLD)
    for i in range(12):
        c.box(x+3+11*i,y+16.2,2,4.3,INK)
    c.box(x,y+h-1,w,1,ICE)


def chrome(t,part,down,controls):
    c=t.sheet(256,192,t.bg)
    backdrop(c, part=="bot_play")
    if part.startswith("top"):
        c.box(0,0,256,16,["553457","29213e"])
        c.box(0,15,256,1,GOLD)
        c.box(222,4,24,9,"ffffff",1.5)
        c.box(223,5,22,7,t.status,1)
        c.box(246,7,2,3,"ffffff")
        if part=="top_now":
            gleam(c,4,20,104,105,deep=True)
            gleam(c,110,20,142,105,deep=True)
            train_strip(c,114,98,134,21)
            c.box(7,127,242,8,"997e74",1)
            c.box(8,128,240,6,INK)
            gleam(c,5,156,246,33,deep=True)
        else:
            gleam(c,4,38,248,151,deep=True)
        return c
    for x in range(0,256,64):
        tab(c,x,False)
    if part=="bot_play":
        c.box(11,43,234,10,"696085",1.5)
        c.box(12,44,232,8,INK,1)
        for i in range(19):
            c.box(19+i*12,47,.8,3 if i%3==0 else 1.65,"c2a16a")
        if controls:
            gem(c,128,106,59,59,down,0)
            for x,d in ((44,-1),(212,1)):
                gem(c,x,106,56,45,down,d)
    elif part in ("bot_list","bot_flow"):
        c.box(0,22,256,18,["38345a","1d2747"])
        c.box(0,39,256,1,GOLD)
        if part=="bot_list":
            c.box(0,40,246,152,t.panel)
            c.box(246,40,10,152,"394774")
            c.box(248,41,6,150,INK)
        else:
            c.box(0,40,256,105,["142241","394a73","966984","3c3666","20233d"])
            c.box(0,113,256,1,GOLD)
            gleam(c,10,145,236,44,deep=True)
    else:
        gleam(c,2,22,252,169,deep=True)
        if part=="bot_settings":
            for row in range(1,5):
                c.box(8,48+row*28,240,.8,t.line)
        elif part=="bot_eq":
            for y in (67,74,96,118,140,162):
                c.box(8,y,240,1,t.edge if y==118 else t.line)
            for x in range(20,240,24):
                c.box(x-3,71,6,94,"54425f",2)
                c.box(x-1.5,72,3,92,INK,1)
        else:
            raise ValueError(part)
    return c
