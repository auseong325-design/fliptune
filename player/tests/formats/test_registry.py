"""The two browser builds must agree with the C decoder tables, including subsets."""
import re

from common import HERE, check


def verify():
    player = HERE.parents[1]
    defs = (player / "engine/formats.h").read_text()
    rust = (player / "rust/queue/src/formats.rs").read_text()
    c = re.findall(r'X\("([^"]+)",\s*\w+,\s*(F_[A-Z]+)', defs)
    check(len(c) == len({ext.lower() for ext, _ in c}) > 100, "duplicate music extensions")
    for name, flag in (("BOTH", "F_ALL"), ("DSI", "F_DSI")):
        group = re.search(r"const " + name + r": &\[&str\] = &\[(.*?)\];", rust, re.DOTALL)
        check(group and re.findall(r'"([^"]+)"', group[1]) == [x for x, f in c if f == flag], name)
    check(all(f in ("F_ALL", "F_DSI") for _, f in c), "missing Rust extension list")
    # The same guide ships in the card bundle and all standalone packages.
    guide = (player.parent / "docs/DSi-Music/Formats.md").read_text()
    for lang, yes, no in [("한국어", "○", "—"), ("English", "Yes", "No")]:
        section = guide.split("\n## " + lang + "\n", 1)[1].split("\n## ", 1)[0]
        documented = {}
        for line in section.splitlines():
            fields = [p.strip() for p in line.split("|")]
            if len(fields) != 6 or fields[3] != yes or fields[4] not in (yes, no):
                continue
            for ext in fields[2].replace("mmd0–mmd3", "mmd0 mmd1 mmd2 mmd3").split():
                check(ext not in documented, f"repeated {lang} file type {ext}")
                documented[ext] = "F_ALL" if fields[4] == yes else "F_DSI"
        diff = set(documented.items()) ^ set(c)
        check(not diff, f"{lang} format guide differs from the registry: {sorted(diff)}")
    return f"{sum(f == 'F_ALL' for _, f in c)} DS, {len(c)} DSi"


def cases():
    return [("extension order and platform flags", verify)]
