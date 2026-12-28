#!/usr/bin/env python3
"""Check BlocksDS relocation of external DLDIs on disposable ROMs.

Pass a local driver folder and one or more built ROMs. No driver, patched
application or personal path goes into the package. No code in a supplied
driver runs here. A successful relocation does not test a physical card.
"""
import argparse
import collections
import hashlib
import os
from pathlib import Path
import struct
import subprocess
import tempfile

MAGIC = b'\xed\xa5\x8d\xbf Chishm\0'


def driver_set(folder):
    drivers = {}
    placeholders = 0
    for path in sorted(folder.rglob('*')):
        if not path.is_file() or path.suffix.lower() != '.dldi':
            continue
        data = path.read_bytes()
        if not data.startswith(MAGIC) or len(data) < 128 or data[12] != 1:
            raise ValueError('Expected a version 1 DLDI')
        if not 7 <= data[13] <= 15 or len(data) > (1 << data[13]):
            raise ValueError('Driver exceeds its advertised space or the 32 KiB slot')
        if data[96:100] == b'DLDI':
            placeholders += 1
            continue
        drivers[hashlib.sha256(data).digest()] = data
    if not drivers:
        raise ValueError('No usable DLDI drivers found')
    print(f'{len(drivers)} distinct drivers, {placeholders} empty DLDI slots excluded')
    print('Reserved sizes in KiB', dict(sorted(collections.Counter((1 << d[13]) // 1024 for d in drivers.values()).items())))
    return drivers


def check(rom, drivers, patcher):
    image = rom.read_bytes()
    off, _, addr, size = struct.unpack_from('<4I', image, 0x20)
    pos = image.index(MAGIC)
    start = addr + pos - off
    end = pos + 32768
    if (image.count(MAGIC) != 1 or pos < off or end > off + size or
            image[pos + 15] != 15 or image[pos + 96:pos + 100] != b'DLDI'):
        raise ValueError('Expected an unpatched ROM with one 32 KiB slot in ARM9')
    with tempfile.TemporaryDirectory() as tmp:
        driver, copy = Path(tmp) / 'driver.dldi', Path(tmp) / 'copy.nds'
        for digest, data in drivers.items():
            copy.write_bytes(image)
            driver.write_bytes(data)
            result = subprocess.run([patcher, 'patch', driver, copy], capture_output=True)
            patched = copy.read_bytes()
            header = patched[pos:pos + 128]
            issue = f'{rom.name} driver {digest.hex()[:12]}'
            if result.returncode or len(patched) != len(image):
                raise ValueError(f'{issue} patcher failed')
            if patched[:pos] != image[:pos] or patched[end:] != image[end:]:
                raise ValueError(f'{issue} changed bytes outside the slot')
            if header[:14] != data[:14] or header[96:104] != data[96:104] or header[15] != 15:
                raise ValueError(f'{issue} driver identification or allocation')
            if struct.unpack_from('<I', header, 64)[0] != start:
                raise ValueError(f'{issue} base address')
            for entry in struct.unpack_from('<6I', header, 104):
                if not start + 128 <= (entry & ~1) < start + (1 << data[13]):
                    raise ValueError(f'{issue} entry point outside driver')
        if rom.read_bytes() != image:
            raise ValueError('Original ROM changed during check')
    print(f'PASS {rom.name} {hashlib.sha256(image).hexdigest()[:12]} '
          f'{len(drivers)} patches, 32 KiB bounds, driver IDs and six entry points')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('drivers', type=Path)
    parser.add_argument('roms', type=Path, nargs='+')
    sdk = Path(os.environ.get('BLOCKSDS', '/opt/wonderful/thirdparty/blocksds/core'))
    parser.add_argument('--patcher', type=Path, default=sdk / 'tools/dldipatch/dldipatch')
    args = parser.parse_args()
    drivers = driver_set(args.drivers)
    for rom in args.roms:
        check(rom, drivers, args.patcher)
