"""Keep the PC transfer rules, the card browser and the two decoders in sync."""
from pathlib import Path
import re


def check(root):
    def source(path):
        return (root / path).read_text(encoding="utf8")

    reader = source("player/rust/queue/src/reader.rs").split("/// # Safety", 1)[0]
    wire = source("tools/wifi/Wire.cs")
    rules = wire.split("internal static string Classify", 1)[1].split("};", 1)[0]
    types = set(re.findall(r'b"([a-z0-9]+)"', reader))
    missing = types - set(re.findall(r'"\.([a-z0-9]+)"', rules))
    if missing or not types:
        raise SystemExit(f"Missing Wi-Fi classifications: {sorted(missing)}")

    header = source("player/engine/formats.h").split("#define MUSIC_FORMATS", 1)[1].split("#define SONG_MARK", 1)[0]
    entries = re.findall(r'X\("([^"]+)",\s*\w+,\s*(F_ALL|F_DSI)(?:\s*\|\s*F_SONGS)?\)', header)
    if not entries or len(entries) != header.count('X("') or len(dict(entries)) != len(entries):
        raise SystemExit("Unrecognized or duplicate music format in formats.h")
    rust = source("player/rust/queue/src/formats.rs")
    # Extract literal values so the plus in "mp+" survives C# string concatenation.
    block = wire.split("formats = new(", 1)[1].split(").Split", 1)[0]
    pc = "".join(re.findall(r'"([^"]*)"', block)).split()
    for label, expected, found in (
        ("BOTH", [ext for ext, flag in entries if flag == "F_ALL"], rust_list(rust, "BOTH")),
        ("DSI", [ext for ext, flag in entries if flag == "F_DSI"], rust_list(rust, "DSI")),
        ("Wire.cs", [ext for ext, _ in entries], pc),
    ):
        if sorted(found) != sorted(expected):
            raise SystemExit(f"Music extensions differ in {label}: missing {sorted(set(expected)-set(found))}, "
                             f"extra {sorted(set(found)-set(expected))}, duplicates {len(found)-len(set(found))}")
    print(f"PASS {len(types)} reader extensions classified, {len(entries)} music extensions agree")


def rust_list(text, name):
    block = text.split("const " + name + ":", 1)[1].split("];", 1)[0]
    return re.findall(r'"([^"]+)"', block)


if __name__ == "__main__":
    check(Path(__file__).resolve().parents[1])
