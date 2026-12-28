#!/usr/bin/env python3
"""Generate DS menu data from the shared texts, DS-specific strings and 3DS faces.

Generate with --ctr PATH. Verification and a normal ROM build require only
the files in this tree. See player/lang/README.md for the layout.
"""
import argparse
import ast
import hashlib
import json
import re
import struct
import sys
import tempfile
import zlib
from pathlib import Path

DS = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(DS.parent / 'tools'))
from locale_catalog import CALL, FIELD, LITERAL, PLAYER, key
from locale_build import LAYOUT, arranger, inputs, shape, valid
from locale_fonts import native, world
from locale_keys import keyboard
from locale_order import picker_table

DATA = DS / 'data'
PACK = DATA / 'languages.bin'
HEADER = DS / 'arm9/locale_data.inc'
FONT = DS / 'arm9/extra12.inc'
STAMP = DATA / 'languages.sha256'
TABLE = DATA / 'labels.tsv'
COMPACT = DATA / 'compact.tsv'
# Short equivalents or compositions of translated DSi labels. Braces enclose
# complete resource keys. Button legends, formats and paths stay literal.
SHORT = {
    'Song notes: open': '♪ {Note} · {On}',
    'Song notes: corner': '♪ {Note} ↘',
    'Song notes: hide': '♪ {Note} · {Off}',
    '1 min': '1 {min}', '3 min': '3 {min}', '30 s': '30 s',
    'A  Open      B  Up': 'A  {Open}    B  {Up}',
    'CPU': 'CPU', 'OK': 'OK', 'English': 'English',
    'Cannot open it': '{Cannot open file}',
    'Cannot play this file': '{Cannot play it}',
    'Cannot read the card (DLDI)': '{Read error} (DLDI)',
    'Check _dsmusic/codecs': '{Check} _dsmusic/codecs',
    'Check launcher': '{Check} DLDI',
    'Could not save to the card': '{Save failed}',
    'Favorites are full': '{Favorites} · {Full}',
    'Finding the position. A button stops it': '{Seek}  ·  A/B/X/Y  {Stop}',
    'Flipbooks: view only': '{Flipbook} · {Read only}',
    'Hangul initials': 'ㄱㄴㄷ · {Search}', 'Letters and digits': 'ABC · 123',
    'LOW                         HIGH': '{Bass}                         {Treble}',
    'Memory card': '{Card}', 'My Music': '{Music}',
    'No favorites yet': '{No favorites}', 'No matching .lrc file': '{No lyrics} (.lrc)',
    'No matching tracks': '{No matches}', 'No music files': '{No tracks}',
    'No playable music': '{No tracks}', 'No storage': '{Read error}',
    'Photos: view only': '{Photo} · {Read only}', 'Play the song': '{Play song}',
    'Press B to go up.': 'B  {Up}', 'Press Play': '▶  {Play}',
    'Reading folder   %lu': '{Reading}   %lu',
    'Recordings: listen only': '{Voice} · {Read only}',
    'Repeat all': '{Loop all}', 'Repeat off': '{Repeat} · {Off}',
    'Repeat one': '{Loop one}', 'Resumed': '{Resume}',
    'SELECT + Up   Find': 'SELECT + ↑   {Find}',
    'SELECT + Y   Theme': 'SELECT + Y   {Theme}',
    'SELECT Player    B Close': 'SELECT  {Player}    B  {Close}',
    'Saver off': '{Saver} · {Off}', 'Screen saver': '{Saver}',
    'Shuffle off': '{Shuffle} · {Off}', 'Shuffle on': '{Shuffle} · {On}',
    'Sleep in %d min': '{Sleep} · {In %d min}', 'Sleep off': '{Sleep} · {Off}',
    'Sleep timer': '{Sleep}', 'Starlight': '{Stars}',
    'The card is reading slowly': '{A slow card}', 'To the bin': '{Into the bin}',
    'Track %02u': '{Track} %02u', 'Tracks in folder': '{Folder}',
    '◀ ▶ Pages    SELECT+X Mark': '◀▶ {Pages}  SELECT+X {Bookmarks}',
}


def keys(catalog):
    # Files linked into the two DS overlays, including DSi source directly
    # included by a wrapper. Never bring the TWL-only toys into the DS ROM.
    mk = (DS / 'drawer.mk').read_text(encoding='utf8')
    studio = mk.split('twl.c,')[1].split(')')[0]
    files = {name + '.twl.c' for name in re.findall(r'\w+', studio)}
    files.update({'browser.c', 'playlist.c', 'music_queue.c', 'storage.c'})
    words = set()
    for folder in (DS, DS / 'drawer', DS / 'arm9'):
        for path in folder.glob('*.[ch]'):
            text = path.read_text(encoding='utf8')
            files.update(re.findall(r'/studio/([^/"]+\.twl\.c)"', text))
            words.update(ast.literal_eval(e) for _, e in CALL.findall(text.replace('TR(', 'TX(')))
            words.update(ast.literal_eval(e) for _, _, e in FIELD.findall(text))
            words.update(ast.literal_eval(e) for e in re.findall(r'PAGE\(\w+, "[^"]*", ('+LITERAL+r')\)', text))
    source = (DS / 'arm9/lang.c').read_text(encoding='utf8').split(' en[T_COUNT] = {')[1].split('};')[0]
    words.update(ast.literal_eval(e) for e in re.findall(LITERAL, source))
    words.update(e for _, e, paths in catalog.values() if paths & files)
    words.discard('')
    if len({key(e) for e in words}) != len(words):
        raise ValueError('DS word hash collision')
    return sorted(words, key=key)


def labels(locales, words):
    first, *rows = TABLE.read_text(encoding='utf8').splitlines()
    names = first.split('\t')[1:]
    if len(set(names)) != len(names):
        raise ValueError('DS label repeated')
    needed = set(words) | {label for pattern in SHORT.values() for label in re.findall(r'\{([^}]+)\}', pattern)}
    if set(SHORT) - set(words) or set(names) - needed:
        raise ValueError('Unused DS menu key or compact template')
    result = {}
    for line, (code, _, _) in zip(rows, locales[2:], strict=True):
        language, *values = line.split('\t')
        if language != code or len(names) != len(values):
            raise ValueError((language, code, len(names), len(values)))
        result[code] = dict(zip(names, values))
        for en, value in result[code].items():
            if not valid(en, value):
                raise ValueError((code, en, value))
    for line in COMPACT.read_text(encoding='utf8').splitlines()[1:]:
        code, en, text = line.split('\t')
        if en not in needed or en in result[code] or en in SHORT or not valid(en, text):
            raise ValueError((code, en, text))
        result[code][en] = text
    return result


def translate(words, catalog, base, additional):
    def value(en):
        if en in additional:
            return additional[en]
        if key(en) not in catalog or catalog[key(en)][1] != en:
            raise ValueError(f'Missing DS text {en!r}')
        return base[key(en)]

    result = []
    for en in words:
        if en in SHORT:
            text = re.sub(r'\{([^}]+)\}', lambda m: value(m[1]), SHORT[en])
        else:
            text = value(en)
        if not valid(en, text) or 'QShortcut' in text:
            raise ValueError((en, text))
        result.append(text)
    return result


def compress(data):
    """LZ10 tokens. One candidate per three-byte prefix, window of 4096."""
    recent, result, pos = {}, bytearray(), 0
    while pos < len(data):
        flags = len(result)
        result.append(0)
        for i in range(8):
            if pos == len(data):
                break
            other = recent.get(data[pos:pos+3], -4097)
            n = 0
            if pos - other <= 4096:
                while n < 18 and pos+n < len(data) and data[other+n] == data[pos+n]:
                    n += 1
            if n >= 3:
                result[flags] |= 128 >> i
                result.extend(struct.pack('>H', (n-3) << 12 | (pos-other-1)))
            else:
                result.append(data[pos])
                n = 1
            for k in range(pos, pos+n):
                recent[data[k:k+3]] = k
            pos += n
    return bytes(result)


def expand(data):
    raw = bytearray()
    at = 0
    while at < len(data):
        flags = data[at]
        at += 1
        for bit in range(7, -1, -1):
            if at == len(data):
                if flags & ((2 << bit) - 1):
                    raise ValueError('short block')
                break
            if flags & (1 << bit):
                pair, = struct.unpack_from('>H', data, at)
                at += 2
                for _ in range(3 + (pair >> 12)):
                    raw.append(raw[-1 - (pair & 4095)])
            else:
                raw.append(data[at])
                at += 1
            if len(raw) > 65535:
                raise ValueError('oversized table')
    return bytes(raw)


def encode(words, strings):
    data = bytearray(2 * len(words))
    offsets = {}
    for i, (en, text) in enumerate(zip(words, strings, strict=True)):
        if not valid(en, text):
            raise ValueError((en, text))
        if en == text:
            continue
        if text not in offsets:
            offsets[text] = len(data)
            data += text.encode() + b'\0'
        struct.pack_into('<H', data, 2*i, offsets[text])
    if len(data) > 65535:
        raise ValueError('16-bit offsets exceeded')
    return bytes(data)


def header(words, metadata):
    lines = ['// Generated by ntr/tools/locales.py. Do not reorder persistent IDs.',
             'static const language_t languages[] = {']
    for code, name, english, at, crc, packed, size in metadata:
        quote = ', '.join(json.dumps(t, ensure_ascii=False) for t in (code, name, english))
        lines.append(f'    {{{quote}, {at}, 0x{crc:08x}u, {packed}, {size}}},')
    lines += ['};', *picker_table(metadata), f'enum {{ LANGUAGE_BYTES = {max(row[-1] for row in metadata)} }};',
              'static const uint32_t word_keys[] = {']
    for i in range(0, len(words), 8):
        lines.append('    ' + ', '.join(f'0x{key(t):08x}u' for t in words[i:i+8]) + ',')
    return '\n'.join(lines + ['};', '']).encode()


def font(records):
    lines = ['// Generated by ntr/tools/locales.py. 12 px face only.',
             'static const struct { uint16_t code; int8_t bearing; uint8_t advance; uint16_t rows[12]; } extra12[] = {']
    for cp, x, step, *bits in records:
        rows = ','.join(hex(v) for v in bits)
        lines.append(f'    {{0x{cp:04x},{x},{step},{{{rows}}}}},')
    return '\n'.join(lines + ['};', '']).encode()


def stamp():
    paths = [TABLE, COMPACT, PACK, HEADER, FONT, Path(__file__).resolve(), PLAYER / 'lang/manifest.sha256',
             PLAYER / 'arm9/data/font12.bin', PLAYER / 'arm9/source/keyboard_data.inc']
    return ''.join(f'{hashlib.sha256(p.read_bytes()).hexdigest()}  {p.relative_to(PLAYER).as_posix()}\n'
                   for p in sorted(paths))


def build(ctr):
    locales, catalog, tables = inputs()
    words = keys(catalog)
    extra = labels(locales, words)
    metadata, pack = [], bytearray(b'FTDS\x01\x00\x00\x00')
    _, chars = keyboard(locales)
    with tempfile.TemporaryDirectory() as folder:
        exe = arranger(ctr, Path(folder))
        names = shape(exe, [name for _, name, _ in locales])
        for (code, _, english), name in zip(locales, names, strict=True):
            chars.update(map(ord, name))
            at = crc = packed = size = 0
            if code in tables:
                strings = translate(words, catalog, tables[code], extra[code])
                if code in LAYOUT:
                    strings = shape(exe, strings)
                chars.update(map(ord, ''.join(strings)))
                raw = encode(words, strings)
                block = compress(raw)
                pack += bytes(-len(pack) % 32)
                at, crc, packed, size = len(pack), zlib.crc32(raw), len(block), len(raw)
                pack.extend(block)
            metadata.append((code, name, english, at, crc, packed, size))
    # Keep the keyboard repertoire and all menu characters, including any
    # extra Han glyphs needed only on DS. Leave the 16 px face on the DSi.
    faces = world(ctr, chars)
    rows = [struct.unpack_from('<HbB12H', faces, off) for off in range(4, len(faces), 62)]
    for path, content in ((HEADER, header(words, metadata)), (PACK, pack), (FONT, font(rows))):
        path.write_bytes(content)
    STAMP.write_text(stamp(), encoding='ascii', newline='\n')


def check():
    locales, catalog, tables = inputs()
    words = keys(catalog)
    extra = labels(locales, words)
    if STAMP.read_text(encoding='ascii') != stamp():
        raise ValueError('DS language assets changed. Regenerate with --ctr.')
    pack = PACK.read_bytes()
    if pack[:8] != b'FTDS\x01\x00\x00\x00':
        raise ValueError('DS language file header')
    meta = []
    for line in HEADER.read_text(encoding='utf8').splitlines():
        if line.startswith('    {"'):
            meta.append(ast.literal_eval('(' + line.strip()[1:-2].replace('u, ', ', ') + ')'))
    rows = []
    for line in FONT.read_text(encoding='ascii').splitlines():
        if line.startswith('    {'):
            rows.append(ast.literal_eval('(' + line.strip()[1:-2].replace('{', '').replace('}', '') + ')'))
    if [r[0] for r in rows] != sorted({r[0] for r in rows}) or font(rows) != FONT.read_bytes():
        raise ValueError('glyph order')
    if any(len(row) != 15 or not -16 <= row[1] <= 16 or not 0 <= row[2] <= 16 or
           any(not 0 <= v <= 65535 for v in row[3:]) for row in rows):
        raise ValueError('glyph size')
    if header(words, meta) != HEADER.read_bytes():
        raise ValueError('DS catalog changed')
    available = set(native(12)) | {r[0] for r in rows}
    _, chars = keyboard(locales)
    at_end = 8
    translated = raw_total = 0
    for (code, _, english), row in zip(locales, meta, strict=True):
        tag, name, desc, at, crc, packed, size = row
        if (tag, desc) != (code, english):
            raise ValueError('language ID drift')
        chars.update(map(ord, name))
        if code not in tables:
            continue
        if at != (at_end + 31) & ~31 or at + packed > len(pack) or not 0 < packed <= 65535:
            raise ValueError((code, at, packed))
        at_end = at + packed
        raw = expand(pack[at:at_end])
        raw_total += len(raw)
        if len(raw) != size or zlib.crc32(raw) != crc:
            raise ValueError((code, 'CRC or length'))
        logical = translate(words, catalog, tables[code], extra[code])
        actual = []
        for i, (en, text) in enumerate(zip(words, logical, strict=True)):
            pos, = struct.unpack_from('<H', raw, 2*i)
            value = raw[pos:raw.index(0, pos)].decode() if pos else en
            if not valid(en, value) or (code not in LAYOUT and value != text):
                raise ValueError((code, en, text, value))
            translated += value != en
            chars.update(map(ord, value))
            actual.append(value)
        if encode(words, actual) != raw:
            raise ValueError((code, 'offset or string pool'))
    if at_end != len(pack) or chars - available:
        raise ValueError((at_end, len(pack), ''.join(map(chr, sorted(chars-available)))))
    print(f'DS menus PASS: {len(locales)} languages, {len(words)} keys, {translated} translated, '
          f'{len(rows)} extra glyphs, {len(pack)}/{raw_total} bytes, {max(r[-1] for r in meta)} resident')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--ctr', type=Path, help='rebuild with a local 3DS Fliptune checkout')
    args = parser.parse_args()
    if args.ctr:
        build(args.ctr)
    check()
