"""Backdrops of the DSi credits. All lights and board marks are made here."""
import numpy as np

from wordmark import colours, wordmark


def saturate(x):
    return np.clip(x, 0, 1)


def smooth(x):
    x = saturate(x)
    return x * x * (3 - 2 * x)


def lcd(pixels, noise):
    # Use one threshold for R G B so low lights don't sparkle with false colour.
    rgb = np.floor(saturate(pixels / 255.) * 31 + noise[..., None]).astype(np.uint16)
    return (0x8000 | rgb[..., 0] | rgb[..., 1] << 5 | rgb[..., 2] << 10).astype('<u2')


def packed(plate):
    """Lossless 256-colour rows. Repaint one line of text without a scratch bitmap."""
    colours, pixels = np.unique(plate, return_inverse=True)
    assert plate.shape == (192,256) and len(colours) <= 256
    palette = np.zeros(256,dtype='<u2')
    palette[:len(colours)] = colours
    row = []
    data = bytearray()
    for line in pixels.reshape(192,256).astype('uint8'):
        row.append(len(data))
        b = line.tobytes()
        i = 0
        while i < 256:
            if b[i:i+4] == b[i:i+1]*4:
                n = 4
                while n < 128 and i+n < 256 and b[i+n] == b[i]:
                    n += 1
                data.extend((127+n,b[i]))
            else:
                n = 1
                while n < 128 and i+n < 256 and b[i+n:i+n+4] != b[i+n:i+n+1]*4:
                    n += 1
                data.append(n-1)
                data.extend(b[i:i+n])
            i += n
    assert len(data) < 65536
    return palette.tobytes() + np.array(row,dtype='<u2').tobytes() + data


def boards():
    """Top-down pool of amber on an old, thinly varnished stage."""
    rng = np.random.default_rng(374)
    y, x = np.mgrid[:192, :256] + .5
    # Work in the plane of the floor. The nearest boards look wider.
    z = 1 + (y - 129) * .0047
    u = (x - 131) / z
    v = (y - 126) / z + u * .055
    v += .17 * np.sin(u / 22) + .06 * np.sin(u / 3)
    i = (v / 13.7 + 21).astype(int)
    a = rng.random((64, 8))[i % 64]
    seam = v - (i - 21) * 13.7
    # Stagger the cuts. A few joints have a nail with its head worn bright.
    end = np.mod(u + a[..., 1]*171, 122 + a[..., 2]*98)
    nail = np.hypot((end-4.1)*.70, np.abs(seam-6.9)-3.6)
    knot = np.hypot((end-64*a[..., 5]-15)*.25, seam-7)
    wave = .42*np.sin(u/31 + i) + .24*np.sin(u/9 + 2*i) + .05*np.sin(u/3)
    grain = seam + wave + 2.2*np.exp(-knot*.38)
    value = .82 + a[..., 0]*.24 + .035*np.sin(grain*4.6) + .04*np.sin(grain*1.6)
    value *= (1 - .45*np.exp(-knot) + .11*np.cos(knot*4)*np.exp(-knot*.35))
    value += .052 * rng.standard_normal(x.shape)
    # Old black seams, split fibres on one side and scattered scratches.
    value *= 1-.64*saturate(1.0-seam) - .28*saturate(seam-13.1)
    value *= 1-.54*saturate(1.1-end)
    value += .12*saturate(1.0-abs(seam-1.05)) + .09*saturate(1-abs(end-1.5))
    value *= 1-.67*saturate(1.15-nail)
    value += .21*saturate(1-abs(nail-1.45)*2.3)
    for _ in range(240):
        py, px = rng.uniform(-68, 60), rng.uniform(-115, 115)
        long = rng.uniform(1.8, 12)
        scratch = np.abs(v - py + (u-px)*rng.normal(0,.10)) * 2.3 + np.abs(u-px)/long
        value += rng.uniform(-.32, .24) * saturate(1-scratch)
    # A hard but feathered shutter at the rim. Nothing is visible off stage.
    radius = np.hypot(u/116, (v+6)/61)
    edge = .89*smooth((1.06-radius)*7.5) + .11*smooth((1.24-radius)*3.6)
    light = value * edge * (.94 - .33 * saturate(radius)**2)
    floor = light[..., None] * [203, 145, 85]
    floor += (edge * (1-saturate(radius))**2)[..., None] * [38, 53, 61]
    # The light passes through a little dust. Rays spread out from the same
    # spot as the brass lamp on the upper screen. The wings stay black.
    slope = (x-128) / (y+20)
    haze = smooth((.81-abs(slope))*7) * smooth((141-y)/67)
    rays = .76 + .055*np.sin(21*slope) + .06*np.sin(37*slope+.6)
    rays += .19 * (1-saturate(np.abs(slope)*2))
    light = haze * rays * (1.32 - y/115) + .13*np.exp(-slope*slope*4-y/59)
    fog = light[..., None] * [39, 31, 19]
    return lcd(floor + fog, rng.random(x.shape))


def proscenium():
    """The actual DSi wordmark above the credits, and a lamp at the hinge."""
    rng = np.random.default_rng(721)
    y, x = np.mgrid[:192, :256] + .5
    d = np.abs(x-128)
    halo = np.exp(-((x-128)/74)**2-((y-24)/19)**2)
    wall = halo[..., None]*[16, 12, 6]
    # Three short turned rings and the emitter inside its black hood.
    wall += np.exp(-d[..., None]/19 - (192-y[..., None])/7)*[84, 53, 20]
    for top, bottom, w, slope, colour in (
            (171,174,4,0,[97,70,35]), (174,178,8,0,[113,82,46]),
            (178,186,8,1.25,[75,52,29]), (178,179,9,0,[172,130,72]),
            (185,187,20,0,[126,91,53]), (187,189,19,0,[232,178,89])):
        radius = w + (y-top)*slope
        metal = .4 + .68*np.exp(-((x-123)/4.0)**2) + .24*np.cos(x*.78)
        here = (y>=top) & (y<bottom) & (d<radius)
        wall[here] = metal[here, None]*colour
    lamp = smooth((22-d)/7)*smooth((y-187)/3)
    wall += lamp[..., None]*[255, 218, 119]
    wall += np.exp(-d[..., None]/10 - (192-y[..., None])/2.4)*[114,104,92]
    art = wordmark('dsi')
    h, w = art.shape
    mid = (256-w)//2
    for key, colour in colours('dsi').items():
        wall[8:8+h, mid:mid+w][art==key] = list(bytes.fromhex(colour))
    return lcd(wall, rng.random(y.shape))
