"""Read the 3DS Fliptune pixel fonts. Only missing glyphs used by the DSi
interface go into the extra tables. The first-party format is documented
in crates/draw/src/text.rs of 3DS Fliptune (MIT, see player/fonts).
"""
import gzip
import struct
import zipfile
from pathlib import Path

from locale_catalog import PLAYER


def rows(data, odds, width, height):
    """Decode the 12-neighbour binary range code from an FTF glyph."""
    last, second, third = 0, 0, 0
    at, size = int.from_bytes(data[:4].ljust(4, b'\0'), 'big'), 0xffffffff
    stream = iter(data[4:])
    for _ in range(height):
        row = 0
        a, b, c = last >> 2, second >> 1, third
        for _ in range(width):
            context = (row & 7) | (a >> 24 & 248) | (b >> 21 & 1792) | (c >> 20 & 2048)
            no = (size >> 8) * odds[context]
            yes = at >= no
            if yes:
                at -= no
                size -= no
            else:
                size = no
            while size < 1 << 24:
                at = (at << 8) | next(stream, 0)
                size <<= 8
            row = (row << 1) | yes
            a, b, c = a << 1, b << 1, c << 1
        yield row
        last, second, third = row << (32 - width), last, second


def lookup(c, data, addr):
    byte, bit = divmod(c & 255, 8)
    if not (data[addr + byte] >> bit) & 1:
        return None
    return sum(b.bit_count() for b in data[addr:addr + byte]) + (data[addr + byte] % (1 << bit)).bit_count()


class Face:
    def __init__(self, base, face):
        d = self.d = (base / (face + '.ftf')).read_bytes()
        magic, self.line, self.foot, top, smooth, npages, nshapes, count, size = struct.unpack_from('<4sBBBBHHII', d)
        assert magic == b'FTF1' and not smooth and len(d) == size
        off = 276 + 44 * npages
        self.odds = d[off:off + 4096]
        self.shapes = off + 4096
        self.at = self.shapes + 6 * nshapes + 4 * ((count + 15) // 16)
        self.offsets = [self.at + 3 * count]
        for n in d[self.at + 2 * count:self.offsets[0]]:
            self.offsets.append(self.offsets[-1] + n)
        assert self.offsets[-1] == size
        b = self.b = (base / ('more-' + face + '.ftf')).read_bytes()
        magic, end, pages, widths, far, blocks, count = struct.unpack_from('<4sIHHHHI', b)
        assert magic == b'FTM1'
        self.extra = {struct.unpack_from('<H', b, i)[0]: i for i in range(20, 20 + 40 * pages, 40)}
        self.blocks = struct.unpack_from(f'<{blocks + 1}I', b, 20 + 40 * pages + 4 * far)
        self.widths = end - widths
        assert self.blocks[0] == end and self.blocks[-1] == len(b)

    def glyph(self, c):
        if c > 0xffff:
            return None
        page = self.d[20 + (c >> 8)]
        pos = 276 + 44 * (page - 1)
        offset = lookup(c, self.d, pos + 12) if page else None
        if offset is not None:
            index = struct.unpack_from('<H', self.d, pos)[0] + offset
            shape = struct.unpack_from('<H', self.d, self.at + index * 2)[0]
            w, h, x, y, step = struct.unpack_from('<BBbbB', self.d, self.shapes + 6 * shape)
            code = self.d[self.offsets[index]:self.offsets[index + 1]]
        else:
            pos = self.extra.get(c >> 8)
            if pos is None or (offset := lookup(c, self.b, pos + 8)) is None:
                return None
            first, wide = struct.unpack_from('<HH', self.b, pos + 2)
            step = wide if wide < 256 else self.b[self.widths + wide - 256 + offset]
            block, letter = divmod(first + offset, 128)
            pos = self.blocks[block]
            shapes, count = self.b[pos:pos + 2]
            table = pos + 2 + 4 * shapes
            shape, length = self.b[table + letter * 2:table + letter * 2 + 2]
            w, h, x, y = struct.unpack_from('<BBbb', self.b, pos + 2 + 4 * shape)
            start = table + 2 * count + sum(self.b[table + 1:table + letter * 2:2])
            code = self.b[start:start + length]
        return w, h, x, y, step, list(rows(code, self.odds, w, h))


def native(height):
    data = (PLAYER / f'arm9/data/font{height}.bin').read_bytes()
    count, h, offset, widths = struct.unpack_from('<4I', data, 4)
    assert data[:4] == b'UF12' and h == height
    return dict(zip(struct.unpack_from(f'<{count}H', data, offset), data[widths:widths + count]))


def additional_han(ctr, codes):
    """DSi-exclusive labels use a few hundred more Chinese characters.
    Read the same OFL sources fetched by 3DS Fliptune's tools/fonts.sh."""
    from fontTools.ttLib import TTFont

    root = Path(ctr).resolve().parent / "fonts/more"
    small, large = {}, {}
    with gzip.open(root / 'unifont_all-18.0.02.hex.gz', 'rt') as f:
        for line in f:
            cp, bits = line.strip().split(':')
            c = int(cp, 16)
            if c in codes and len(bits) == 64:
                large[c] = (16, 16, 0, 0, 16, list(struct.unpack('>16H', bytes.fromhex(bits))))
    with zipfile.ZipFile(root / 'fusion-pixel-font-12px-proportional-otb-v2026.11.10.zip') as z:
        font = TTFont(z.open('fusion-pixel-12px-proportional-zh_hans.otb'))
        boxes = {name: t.metrics for t in font['EBLC'].strikes[0].indexSubTables
                 if hasattr(t, 'metrics') for name in t.names}
        glyphs = font['EBDT'].strikeData[0]
        cmap = font.getBestCmap()
        for c in codes:
            name = cmap.get(c)
            if name not in glyphs:
                continue
            g = glyphs[name]
            m = getattr(g, 'metrics', None) or boxes[name]
            ink = [int.from_bytes(g.getRow(y, metrics=m), 'big') >> (-m.width % 8) for y in range(m.height)]
            small[c] = (m.width, m.height, 0, 0, 12, ink)
    return small, large


def world(ctr, codes):
    """Sorted UTF-16 codes, then a 12 and a 16 pixel record per code.
    The bearing can be negative on a Thai mark with zero advance."""
    base = Path(ctr) / 'assets/fonts'
    small, body, title = (Face(base, name) for name in ('small', 'body', 'title'))
    # The original 12 px face uses full size fallback glyphs in the middle
    # of words. Match the Latin x-height in accented, Greek and Slavic text.
    compact = {c for c in codes if 0x100 <= c < 0x530 and small.glyph(c)}
    chars = sorted(compact | (set(codes) - (native(12).keys() & native(16).keys())))
    han = {c for c in chars if 0x3400 <= c <= 0x9fff and not body.glyph(c)}
    added, big = additional_han(ctr, han) if han else ({}, {})
    missing = []
    result = bytearray(struct.pack('<I', len(chars)))
    for c in chars:
        for height in (12, 16):
            # Match Galmuri9/14 in Latin text and Galmuri11/14 in CJK.
            # Keep a common baseline throughout the joined scripts.
            cjk = 0x3000 <= c <= 0x9fff
            face = (body if cjk else small) if height == 12 else (
                title if c < 0x500 or 0x1e00 <= c <= 0x1eff or cjk else body)
            glyph = face.glyph(c) or body.glyph(c)
            if not glyph and c in han:
                glyph = (big.get(c) if height == 16 else added.get(c)) or added.get(c)
            if glyph is None:
                missing.append(chr(c))
                break
            w, h, x, y, step, ink = glyph
            if height == 16 and face is title:
                y -= 1
            # Stacked accents can exceed one cell. Merge the least
            # different pair of rows, retaining all their lit pixels.
            while h > height:
                at = min(range(h-1), key=lambda i: ((ink[i] ^ ink[i+1]).bit_count(), abs(i-h//2)))
                ink[at:at+2] = [ink[at] | ink[at+1]]
                h -= 1
            if w > 16:
                raise ValueError((hex(c), chr(c), w, h, height))
            if not any(ink) and not chr(c).isspace():
                raise ValueError(f"Empty glyph U+{c:04X}")
            y = min(max(0, y), height - h)
            bits = [0] * height
            bits[y:y + h] = [row << (16 - w) for row in ink]
            if height == 12:
                result += struct.pack('<H', c)
            result += struct.pack(f'<bB{height}H', x, step, *bits)
    if missing:
        raise ValueError(f"Not in 3DS fonts ({len(missing)}): {''.join(missing)!r}")
    assert len(result) == 4 + 62 * len(chars)
    return bytes(result)
