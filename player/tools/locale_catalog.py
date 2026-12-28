#!/usr/bin/env python3
"""List screen text owned by the DSi player. The DS build has a separate UI."""
import ast
import re
from pathlib import Path

PLAYER = Path(__file__).resolve().parents[1]
LANG = PLAYER / "lang"
LITERAL = r'"(?:\\.|[^"\\])*"'
PAIR = rf'({LITERAL})\s*,\s*({LITERAL})'
CALL = re.compile(rf'\bTX\s*\(\s*{PAIR}\s*\)')
# Tables referenced by the shell, the preferences, the toys and the library.
FIELD = re.compile(rf'\.(\w*?)ko\s*=\s*({LITERAL})\s*,\s*\.\1en\s*=\s*({LITERAL})')
LISTS = re.compile(r'\b(\w*?)(ko|en)(?:\s*\[\w*\])?\s*=\s*\{([^{}]*)\}')
COLUMNS = re.compile(r'\b(?:home|names)\[2\]\[\w*\]\s*=\s*\{\s*\{([^{}]*)\},\s*\{([^{}]*)\}')
# % is also used for literal percentages. Preserve every conversion exactly.
SPEC = re.compile(r'%(?:%|[-+ #0]*\d*(?:\.\d+)?(?:hh|ll|[hljztL])?[diuoxXcspfFgGeE]|.)|%$')


def key(s):
    """Same FNV-1a as the ARM9. A collision fails generation."""
    h = 2166136261
    for c in s.encode():
        h = (h ^ c) * 16777619 & 0xffffffff
    return h


def collect(root=PLAYER):
    words = {}

    def add(k, e):
        ko, en = ast.literal_eval(k), ast.literal_eval(e)
        if ko == en or not en or not re.search('[a-zA-Z]', en):
            return
        if '\n' in en or '\t' in en:
            raise ValueError((path, en))
        if key(en) in words and words[key(en)][1] != en:
            raise ValueError(f"collision with {en!r}")
        words.setdefault(key(en), (ko, en, set()))[2].add(path.name)

    def parallel(k, e):
        kk, ee = (re.findall(LITERAL, s) for s in (k, e))
        if len(kk) == len(ee):
            for a, b in zip(kk, ee):
                add(a, b)

    for folder in ('arm9/source', 'toys.twl', 'studio.twl', 'experiments/usb/arm9', 'experiments/wifi'):
        for path in sorted((root / folder).rglob('*')):
            if path.suffix not in ('.inc', '.c', '.h') or 'gen' in path.parts or path.name == 'language_data.inc':
                continue
            source = path.read_text(encoding='utf-8')
            for k, e in CALL.findall(source):
                add(k, e)
            for _, k, e in FIELD.findall(source):
                add(k, e)
            for k, e in COLUMNS.findall(source):
                parallel(k, e)
            before = {}
            for stem, which, text in LISTS.findall(source):
                if which == 'ko':
                    before[stem] = text
                elif stem in before:
                    parallel(before.pop(stem), text)
            # Adjacent Korean and English labels in a record.
            for pair in re.finditer(rf'(?={PAIR})', source):
                k, e = pair.groups()
                if re.search('[가-힣]', k) and not re.search('[가-힣]', e) and path.name not in ('subtitle.twl.c',):
                    if re.search(r'\b(?:ko|en)\s*\[[^]]*\]\s*=\s*\{[^}]*$', source[max(0,pair.start()-500):pair.start()]):
                        continue
                    add(k, e)
    return words


if __name__ == '__main__':
    for n, (ko, en, places) in sorted(collect().items(), key=lambda e: e[1][1]):
        print(f"{n:08x}\t{ko}\t{en}\t{', '.join(sorted(places))}")
