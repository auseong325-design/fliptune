#!/usr/bin/env python3
"""Compile DSi menu tables. Rebuilding translations needs a local copy of
3DS Fliptune; verifying or building the player needs only the files here."""
import argparse
import hashlib
import json
import re
import struct
import subprocess
import tempfile
import unicodedata
import zlib
from pathlib import Path

from locale_catalog import LANG, PLAYER, SPEC, collect, key
from locale_fonts import native, world
from locale_keys import KEYS, PAGES, keyboard
from locale_order import picker_table

ASSETS = PLAYER / 'assets/lang'
DATA = PLAYER / 'arm9/source/language_data.inc'
GLYPHS = PLAYER / 'arm9/data/world.twl.bin'
STAMP = LANG / 'manifest.sha256'
RTL = {'ar', 'he', 'fa'}
LAYOUT = RTL | {'th'}


def read(path):
    return [line.split('\t') for line in path.read_text(encoding='utf8').splitlines()
            if line and not line.startswith('#')][1:]


def valid(source, translated):
    return (bool(translated.strip()) and not any(unicodedata.category(c) == 'Cc' for c in translated)
            and SPEC.findall(source) == SPEC.findall(translated)
            and not re.search(r'@\s*(info|action|option|title|item|label)\s*:', translated, re.I)
            and not re.search(r'[\uFFFD\u202A-\u202E\u2066-\u2069]', translated)
            and source.count('|') == translated.count('|'))


def inputs():
    locales = read(LANG / 'languages.tsv')
    codes = [r[0] for r in locales]
    if len(set(codes)) != len(codes) or len(locales) != 58 or codes[:2] != ['ko', 'en']:
        raise ValueError('Keep the language IDs shared with preferences.h and settings.rs')
    catalog = collect()
    tables = {}
    for code in codes[2:]:
        table = tables[code] = {}
        for k, english, text in read(LANG / (code + '.tsv')):
            n = int(k, 16)
            if n in table or n != key(english) or n not in catalog or catalog[n][1] != english or not valid(english, text):
                raise ValueError(f'{code}: invalid key, text or format: {english!r}, {text!r}')
            # The four prefixes used before a number or title end in a
            # separator. Keep it even when a TSV editor trims line ends.
            table[n] = text.rstrip(' ') + english[len(english.rstrip(' ')):]
        if table.keys() != catalog.keys():
            missed = [catalog[n][1] for n in catalog.keys() - table.keys()]
            raise ValueError(f'{code}: missing menu text {missed[:10]}')
    return locales, catalog, tables


def arranger(ctr, work):
    """Compile the same line-order and joining routines as the 3DS edition
    on the host. No Rust strings or Unicode work in the DSi display loop."""
    folder = Path(ctr).resolve() / 'crates/text/src'
    main = work / 'arrange.rs'
    mods = ''.join(f'#[path="{(folder / (m + ".rs")).as_posix()}"] mod {m};\n'
                   for m in ('turn', 'fold', 'hangul'))
    main.write_text('extern crate alloc;\n' + mods + '\n' + """
use std::io;
fn main() {
    for line in io::stdin().lines() {
        println!("{}", turn::seen(&line.unwrap()));
    }
}
""", encoding='utf8')
    exe = work / 'arrange'
    subprocess.run(['rustc', '--edition=2024', '-Adead_code', '-O', main, '-o', exe], check=True)
    return exe


def shape(exe, strings):
    # Keep button legends, the two columns of a toy hint, and printf
    # arguments in their original order. Treat a single argument within a
    # right-to-left phrase as one Latin word during bidirectional layout.
    lines = set()
    forms = []
    for s in strings:
        fields = re.split(r'(\s{2,}|\|)', s)
        for i in range(0, len(fields), 2):
            text = fields[i]
            specs = SPEC.findall(text)
            if specs == ['%'] and text.endswith('%'):
                # A raw percentage label such as "Dots 25%" is not a
                # printf format. Keep the numeric suffix intact.
                parts = re.split(r'(\s*\d+%$)', text)
                lines.update(parts[::2])
                specs = []
            elif len(specs) > 1:
                parts = re.split('(' + SPEC.pattern + ')', text)
                lines.update(parts[::2])
            else:
                parts = [SPEC.sub('FTnumber', text) if specs else text]
                lines.update(parts)
            fields[i] = (parts, specs)
        forms.append(fields)
    lines = sorted(lines)
    output = subprocess.check_output([exe], input=''.join(t + '\n' for t in lines), encoding='utf8')
    visual = dict(zip(lines, output.splitlines(), strict=True))
    result = []
    for fields in forms:
        for i in range(0, len(fields), 2):
            parts, specs = fields[i]
            parts[::2] = [visual[t] for t in parts[::2]]
            fields[i] = ''.join(parts)
            if len(specs) == 1:
                fields[i] = fields[i].replace('FTnumber', specs[0])
        # Joining controls have already served their purpose in turn::seen.
        result.append(''.join(fields).replace('\u200c', '').replace('\u200d', ''))
    return result


def pack(catalog, table):
    buf = bytearray(len(table) * 4)
    pool = {}
    for i, n in enumerate(sorted(catalog)):
        text = table[n]
        if text == catalog[n][1]:
            continue
        if text not in pool:
            pool[text] = len(buf)
            buf += text.encode() + b'\0'
        struct.pack_into('<I', buf, i * 4, pool[text])
    buf += b'\0' * (-len(buf) % 32)
    return struct.pack('<4sI24x', b'FTL1', zlib.crc32(buf)) + buf


def header(locale_data, ids):
    keys = [f'0x{n:08x}u' for n in ids]
    lines = ['// Generated by player/tools/locale_build.py. Language IDs are persistent.',
             'static const language_t languages[] = {']
    for code, name, english, size, crc in locale_data:
        quoted = ', '.join(json.dumps(s, ensure_ascii=False) for s in (code, name, english))
        lines.append(f'    {{{quoted}, {size}, 0x{crc:08x}u}},')
    lines += ['};', *picker_table(locale_data), f'enum {{ LANGUAGE_BYTES = {max(r[3] for r in locale_data)} }};',
              'static const uint32_t word_keys[] = {']
    for i in range(0, len(keys), 8):
        lines.append('    ' + ', '.join(keys[i:i+8]) + ',')
    return '\n'.join(lines + ['};', ''])


def stamp():
    paths = [*LANG.glob('*.tsv'), *ASSETS.glob('*.bin'), DATA, GLYPHS, KEYS, PAGES,
             PLAYER / 'rust/queue/src/han.bin']
    return ''.join(f'{hashlib.sha256(p.read_bytes()).hexdigest()}  {p.relative_to(PLAYER).as_posix()}\n'
                   for p in sorted(paths))


def build(ctr):
    locales, catalog, tables = inputs()
    with tempfile.TemporaryDirectory() as d:
        exe = arranger(ctr, Path(d))
        names = shape(exe, [name for _, name, _ in locales])
        for code in sorted(LAYOUT):
            table = tables[code]
            table.update(zip(table, shape(exe, list(table.values())), strict=True))
    output = {}
    metadata = []
    chars = set(map(ord, ''.join(names)))
    for i, (code, _, english) in enumerate(locales):
        size = crc = 0
        if code in tables:
            for n, text in tables[code].items():
                if not valid(catalog[n][1], text):
                    raise ValueError((code, n, text, catalog[n][1]))
                chars.update(map(ord, text))
            data = output[ASSETS / (code + '.bin')] = pack(catalog, tables[code])
            size = len(data) - 32
            crc = zlib.crc32(data[32:])
        metadata.append((code, names[i], english, size, crc))
    output[KEYS], key_chars = keyboard(locales)
    output[GLYPHS] = world(ctr, chars | key_chars)
    output[DATA] = header(metadata, sorted(catalog)).encode()
    ASSETS.mkdir(exist_ok=True)
    for path, content in output.items():
        if not path.exists() or path.read_bytes() != content:
            path.write_bytes(content)
    STAMP.write_text(stamp(), encoding='ascii', newline='\n')


def check():
    locales, catalog, tables = inputs()
    if {p.name for p in ASSETS.iterdir()} != {code + '.bin' for code in tables}:
        raise ValueError('Unexpected or missing NitroFS menu files')
    if stamp() != STAMP.read_text(encoding='ascii'):
        raise ValueError('Menu sources or data have changed. Rebuild with --ctr.')
    keys = sorted(catalog)
    data = GLYPHS.read_bytes()
    count, = struct.unpack_from('<I', data)
    assert len(data) == 4 + count * 62
    extra = [struct.unpack_from('<H', data, 4 + i * 62)[0] for i in range(count)]
    assert sorted(set(extra)) == extra
    available = (native(12).keys() & native(16).keys()) | set(extra)
    pads, key_chars = keyboard(locales)
    assert pads == KEYS.read_bytes() and key_chars <= available
    han = (PLAYER / 'rust/queue/src/han.bin').read_bytes()
    assert hashlib.sha256(han).hexdigest() == '59c4cf4eea392f7947101814371cc1bf544f6870869868b43d43a8ddddf5c71e'
    # Prove that the compiled language table, offsets, bytes and glyphs
    # agree without needing the source fonts or an ARM cross compiler.
    meta = []
    names = []
    for row in DATA.read_text(encoding='utf8').splitlines():
        if row.startswith('    {"'):
            names.append(json.JSONDecoder().raw_decode(row.split(', ', 1)[1])[0])
    assert len(names) == len(locales)
    for name, (code, logical, english) in zip(names, locales):
        assert name and (code in LAYOUT or name == logical)
        assert all(ord(c) in available for c in name + english)
        buf = (ASSETS / (code + '.bin')).read_bytes()[32:] if code in tables else b''
        meta.append((code, name, english, len(buf), zlib.crc32(buf)))
    assert DATA.read_bytes() == header(meta, keys).encode()
    total = largest = 0
    for code, table in tables.items():
        data = (ASSETS / (code + '.bin')).read_bytes()
        magic, crc = struct.unpack_from('<4sI', data)
        buf = data[32:]
        assert magic == b'FTL1' and zlib.crc32(buf) == crc and not len(buf) % 32
        assert buf[-1] == 0
        largest = max(largest, len(buf))
        for n, start in zip(keys, struct.unpack_from(f'<{len(keys)}I', buf)):
            source = catalog[n][1]
            if start:
                assert len(keys)*4 <= start < len(buf) and (start == len(keys)*4 or buf[start-1] == 0)
                text = buf[start:buf.index(0, start)].decode()
                total += 1
            else:
                text = source
            assert valid(source, text) and (code in LAYOUT or text == table[n]), (code, source, text)
            assert all(ord(c) in available for c in text), (code, text)
    print(f'Menus PASS: {len(locales)} languages, {len(catalog)} keys, {total} localized entries, '
          f'{count} supplemental glyphs, largest table {largest} bytes')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument('--ctr', type=Path, help='3DS Fliptune sources and assets for regeneration')
    group.add_argument('--check', action='store_true', help='verify the checked-in files offline')
    args = parser.parse_args()
    if args.ctr:
        build(args.ctr)
    check()
