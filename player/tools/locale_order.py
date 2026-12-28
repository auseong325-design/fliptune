"""Shared display order, independent of the append-only settings IDs.

Sort the logical autonyms in lang/languages.tsv, before Arabic shaping.
This is the ICU root order, pinned so neither the build machine's locale
nor the currently selected language can shuffle the menu. The player
stores only one byte per entry. Run this module to check it against ICU.
"""
from pathlib import Path

PICKER = """
af az id ms ca cs cy da de et en es eo eu fil fr ga gl hr is it sw lv lt
hu nl nb uz pl pt-BR pt-PT ro sq sk sl fi sv vi tr el be bg kk mk mn ru
sr uk ka hy he ar fa th ko ja zh-Hans zh-Hant
""".split()


def picker_table(metadata):
    codes = [row[0] for row in metadata]
    if len(set(codes)) != len(codes) or sorted(codes) != sorted(PICKER):
        raise ValueError('Update the language picker order')
    ids = [str(codes.index(code)) for code in PICKER]
    return ['static const uint8_t language_order[] = {',
            *['    ' + ', '.join(ids[i:i+12]) + ',' for i in range(0, len(ids), 12)], '};']


if __name__ == '__main__':
    # Optional maintainer check. Normal builds and tests need no ICU.
    import ctypes as c
    import ctypes.util
    import os
    import re
    import sys

    path = 'icu.dll' if os.name == 'nt' else ctypes.util.find_library('icui18n')
    if not path:
        raise SystemExit('Install ICU to regenerate the picker order')
    lib = c.CDLL(path)
    version = re.search(r'\.(\d+)(?:\.dylib)?$', path)

    def api(name):
        if version and not hasattr(lib, name):
            name += '_' + version[1]
        return getattr(lib, name)

    def sortkey(row):
        raw = row[1].encode('utf-16-le' if sys.byteorder == 'little' else 'utf-16-be')
        buf = c.create_string_buffer(512)
        used = api('ucol_getSortKey')(collator, raw, len(raw)//2, buf, len(buf))
        if not 0 < used <= len(buf):
            raise ValueError(row)
        return buf.raw[:used]

    names = Path(__file__).resolve().parents[1] / 'lang/languages.tsv'
    rows = [line.split('\t') for line in names.read_text(encoding='utf8').splitlines()[1:]]
    error = c.c_int32()
    api('ucol_open').restype = c.c_void_p
    collator = c.c_void_p(api('ucol_open')(b'root', c.byref(error)))
    if not collator or error.value > 0:
        raise SystemExit('Cannot open ICU root collation')
    try:
        order = [r[0] for r in sorted(rows, key=sortkey)]
    finally:
        api('ucol_close')(collator)
    print(' '.join(order))
    if order != PICKER:
        raise SystemExit('ICU root order differs from PICKER. Review before updating.')
