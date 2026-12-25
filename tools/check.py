"""Check the exact standalone NRO + NACP layout built by the Makefile."""
import hashlib
import struct
import sys
from pathlib import Path


def validate(data):
    if len(data) < 128 or data[16:20] != b'NRO0':
        raise ValueError('NRO header')
    size, = struct.unpack_from('<I', data, 24)
    end = 0
    for offset, length in struct.iter_unpack('<II', data[32:56]):
        if offset != end or not length or length % 4096:
            raise ValueError('segment overlap, gap or alignment')
        end += length
    if end != size or size + 56 + 16384 != len(data):
        raise ValueError('size')
    if struct.unpack_from('<4sI6Q', data, end) != (b'ASET', 0, 0, 0, 56, 16384, 0, 0):
        raise ValueError('asset bounds')
    if not data[end+56:].startswith(b'GH3-NS Launcher\0'):
        raise ValueError('title')
    return hashlib.sha256(data).hexdigest()


if __name__ == '__main__':
    path = Path(sys.argv[1])
    elf = path.with_suffix('.elf').read_bytes()
    if elf[:6] != b'\x7fELF\x02\x01' or elf[18:20] != b'\xb7\x00':
        raise ValueError('not AArch64 ELF64')
    nro = path.read_bytes()
    print(path, len(nro), validate(nro))
