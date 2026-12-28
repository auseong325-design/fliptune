#!/usr/bin/env python3
"""Lossless DSi and DS ROM storage for the two built-in UF12 bitmap fonts.

Each half of a glyph has height/2 16-bit rows, hence exactly height bytes.
Many Hangul syllables and CJK characters share a top or bottom half. Two
16-bit indices per glyph avoid both a decompression buffer and a linear
search. External themes and the PC still use original UF12.
"""
from pathlib import Path
import struct
import sys


def pack(raw):
    magic, count, height, codes, widths, start = struct.unpack_from('<4s5I', raw)
    if (magic != b'UF12' or height not in (12, 16) or not count
            or not (24 <= codes and codes + 2 * count <= widths and widths + count <= start)
            or start % 4 or len(raw) != start + 2 * count * height):
        raise ValueError('Invalid UF12 built-in font')
    # Insertion order makes the output independent of Python hash seeds.
    parts = {}
    indices = bytearray()
    for i in range(start, len(raw), height):
        piece = raw[i:i + height]
        index = parts.setdefault(piece, len(parts))
        if index >= 65536:
            raise ValueError('Too many distinct glyph halves')
        indices += struct.pack('<H', index)
    result = b'UFH2' + raw[4:start] + indices + b''.join(parts)
    # Check the exact offsets and byte order the ARM9 uses for every row.
    base = start + 4 * count
    for i in range(2 * count):
        item, = struct.unpack_from('<H', result, start + 2 * i)
        at, original = base + height * item, start + height * i
        if result[at:at + height] != raw[original:original + height]:
            raise ValueError(f'Glyph {i // 2} differs from the original')
    if len(result) >= len(raw):
        raise ValueError('Packed font did not save memory')
    return result


if __name__ == '__main__':
    source, target = map(Path, sys.argv[1:])
    data = source.read_bytes()
    packed = pack(data)
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(packed)
    print(f'{source.name}: all glyph halves verified, saved {len(data) - len(packed)} bytes')
