"""Generated WebM/Matroska and Switch packet streams, including lacing and trim."""
import shutil
import struct
import subprocess
from functools import partial

import numpy as np

from common import SAN, WORK, check, decode, ff, fuzz, info, noise, reference, source, stress


def music(path, codec, seconds=5.123, channels=2):
    fmt = "webm" if path.suffix == ".weba" else "matroska"
    rate = 44100 if codec == "vorbis" else 48000
    ff("-i", source(rate, seconds, channels), "-map_metadata", "-1", "-metadata", "title=Light",
       "-metadata", "artist=테스트", "-codec:a", "lib" + codec, "-cluster_time_limit", 660, "-f", fmt, path)
    return path


def compare(codec, ext, seconds, channels):
    path = music(WORK / f"audio-{codec}-{seconds}.{ext}", codec, seconds, channels)
    ref = reference(path, before=("-c:a", "libopus") if codec == "opus" else ())
    pcm, fields = decode(path)
    check(len(pcm) == len(ref) and noise(pcm, ref) < -71,
          f"{len(pcm)} vs {len(ref)} frames, error {noise(pcm, ref)} dB")
    check(fields["title"] == "Light" and fields["artist"] == "테스트", fields)
    check(info(path, "probe")["codec"] == fields["codec"] == codec.upper(), fields)
    if path.stat().st_size < 256 * 1024:
        check(len(pcm) == int(fields["frames"]), fields)
    result = stress(path, int(seconds) + 1)
    check(result["moved"] == 0 and result["worst"] < 0.003 and result["compared"] > 80000, result)
    return f"{len(pcm)} frames, error {noise(pcm, ref):.1f} dBFS, seek peak {result['worst']:.6f}"


def opus_data(name, cbr=False, channels=2, seconds=6):
    path = WORK / f"from-{name}.opus"
    ff("-i", source(48000, seconds, channels), "-c:a", "libopus", "-b:a", "112k", "-vbr", "off" if cbr else "on", path)
    data = path.read_bytes()
    pos, current, packets = 0, b"", []
    while pos < len(data):
        count = data[pos + 26]
        laces = data[pos + 27:pos + 27 + count]
        pos += 27 + count
        for n in laces:
            current += data[pos:pos + n]
            pos += n
            if n != 255:
                packets.append(current)
                current = b""
    return path, packets[0], packets[2:]


def wrappers(header, packets, frames):
    payload = b"".join(struct.pack(">II", len(p), 0) + p for p in packets)
    channels = header[9]
    skip = struct.unpack_from("<H", header, 10)[0]
    basic = struct.pack("<IIBBHIIIIHH", 0x80000001, 24, 0, channels, 0, 48000, 32, 0, 0, skip, 0)
    stream = basic + struct.pack("<II", 0x80000004, len(payload)) + payload
    nop = bytearray(128)
    struct.pack_into("<4sI4sI4sI", nop, 0, b"sadf", len(stream) + 128, b"opus", 1, b"head", 128)
    struct.pack_into("<IIIII", nop, 24, channels, 128, len(stream), 48000, frames)
    ktss = bytearray(128)
    struct.pack_into("<4sI", ktss, 0, b"KTSS", len(payload) + 128)
    struct.pack_into("<IIHHII", ktss, 32, 9, 96, 1 + channels * 256, 0, 48000, frames)
    struct.pack_into("<II", ktss, 64, 128, len(payload))
    struct.pack_into("<H", ktss, 88, skip)
    return {"lopus": stream, "opus": stream, "nop": nop + stream, "ktss": ktss + payload}


def nintendo():
    original, header, packets = opus_data("nx")
    pcm, _ = decode(original)
    for ext, data in wrappers(header, packets, len(pcm)).items():
        path = WORK / ("switch." + ext)
        path.write_bytes(data)
        audio, meta = decode(path)
        check(np.array_equal(pcm, audio[:len(pcm)]) and meta["codec"] == "OPUS", meta)
        check(len(audio) == (len(pcm) if ext in ("ktss", "nop") else len(packets) * 960 - 312), "trim")
        state = stress(path)
        check(state["moved"] == 0 and state["worst"] < 0.003 and state["compared"] > 90000, state)
    return "Nintendo .opus/.lopus, sadf .nop and KTSS type 9 match Ogg audio"


def vint(n):
    width = next(k for k in range(1, 9) if n < (1 << (7 * k)) - 1)
    return ((1 << (7 * width)) | n).to_bytes(width, "big")


def long_nintendo(cbr):
    _, header, packets = opus_data(f"long-{cbr}", cbr=cbr, seconds=28)
    path = WORK / f"switch-{cbr}.lopus"
    data = wrappers(header, packets, 0)["lopus"]
    check(len(data) > 256 * 1024, "must exceed the short-track index")
    path.write_bytes(data)
    expected = len(packets) * 960 - struct.unpack_from("<H", header, 10)[0]
    pcm, meta = decode(path)
    probe = info(path, "probe")
    check(len(pcm) == expected, f"early cutoff {len(pcm)} of {expected}")
    for m in [meta, probe]:
        hint = int(m["frames"])
        check(hint == expected if cbr else 0.5 * expected < hint < expected * 2, m)
    state = stress(path, 29)
    check(state["moved"] == 0 and state["worst"] < 0.003 and state["compared"] > 90000, state)
    return f"{expected} samples, UI estimate {hint}, seek peak {state['worst']:.6f}"


def elem(kind, data, live=False):
    return bytes.fromhex(kind) + (b"\xff" if live else vint(len(data))) + data


def container(header, clusters, extra=b""):
    track = elem("d7", b"\x01") + elem("83", b"\x02") + elem("86", b"A_OPUS") + elem("63a2", header) + extra
    return elem("1a45dfa3", elem("4282", b"webm")) + elem("18538067", elem("1654ae6b", elem("ae", track)) +
           b"".join(elem("1f43b675", elem("e7", bytes([i])) + b, True) for i, b in enumerate(clusters)), True)


def laced(packets, kind):
    h = bytearray([0x81, 0, 0, 0x80 + (kind << 1), len(packets) - 1])
    if kind == 1:
        for p in packets[:-1]:
            h += b"\xff" * (len(p) // 255) + bytes([len(p) % 255])
    if kind == 3:
        h += vint(len(packets[0]))
        for prev, p in zip(packets, packets[1:-1]):
            h += vint(len(p) - len(prev) + 8191).rjust(2, b"\0")
    return elem("a3", h + b"".join(packets))


def lacing(kind):
    original, header, packets = opus_data("lace" + str(kind), cbr=kind == 2)
    path = WORK / f"lace-{kind}.weba"
    path.write_bytes(container(header, [laced(packets[i:i + 13], kind) for i in range(0, len(packets), 13)]))
    pcm, _ = decode(original)
    audio, meta = decode(path)
    check(np.array_equal(pcm, audio[:len(pcm)]), meta)
    state = stress(path)
    check(state["moved"] == 0 and state["worst"] < 0.003, state)
    return f"{len(packets)} packets in unknown-size clusters"


def rejected():
    _, header, packets = opus_data("invalid", seconds=1)
    block = laced(packets[:5], 1)
    path = WORK / "invalid.weba"
    for data in (container(header, [block], elem("6d80", b"")), container(header, [elem("a3", b"\x81\0\0\x82\x04\xff")]),
                 container(header, [elem("a3", b"\x81\0\0\x84\x00\xab")]), container(header, [block])[:-4],
                 container(header[:18], [block]), container(header, [elem("a3", b"\x81\0\0\x86\x90\0")])):
        path.write_bytes(data)
        result = subprocess.run([SAN, "info", path], capture_output=True, timeout=5)
        check(result.returncode == 2, f"bad Matroska {result.returncode}")
    for fmt in (">f", ">d"):
        path.write_bytes(container(header, [block], elem("23314f", struct.pack(fmt, 1.0))))
        check(info(path)["codec"] == "OPUS", "explicit default time scale")
        path.write_bytes(container(header, [block], elem("23314f", struct.pack(fmt, 0.5))))
        check(subprocess.run([SAN, "info", path], capture_output=True).returncode == 2, "custom time scale")
    path.write_bytes(container(header, [block]))
    fuzz(path, 36)
    for ext, data in wrappers(header, packets, 48000).items():
        if ext != "opus":
            bad = path.with_suffix("." + ext)
            bad.write_bytes(data)
            fuzz(bad, 12)
    fuzz(music(WORK / "damage-vorbis.mka", "vorbis", 1), 45)
    return "content encodings, lengths, broken laces, headers and payloads"


def ringtone():
    path = WORK / "ringtone.m4r"
    ff("-i", source(), "-c:a", "alac", "-f", "ipod", path)
    m4a = path.with_suffix(".m4a")
    shutil.copyfile(path, m4a)
    check(np.array_equal(decode(path)[0], decode(m4a)[0]), "M4R alias")
    return "same audio as M4A"


def cases():
    return [("Nintendo Opus", nintendo), ("damaged packets", rejected), ("M4R", ringtone),
            ("Nintendo CBR", partial(long_nintendo, True)), ("Nintendo VBR", partial(long_nintendo, False))] + [
        (f"lacing {kind}", partial(lacing, kind)) for kind in (1, 2, 3)] + [
        (f"{c}/{e}/{length}", partial(compare, c, e, length, channels))
        for c, e, length, channels in [("opus", "weba", 5.123, 2), ("vorbis", "weba", 7.5, 2),
                                      ("opus", "mka", 6, 1), ("vorbis", "mka", 6.84, 1),
                                      ("opus", "weba", 29.678, 2), ("vorbis", "mka", 31.016, 2)]]
