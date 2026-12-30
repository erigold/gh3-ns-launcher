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
    if end != size or end + 56 > len(data):
        raise ValueError('size')
    magic, version, icon_off, icon_size, nacp_off, nacp_size, romfs_off, romfs_size = (
        struct.unpack_from('<4sI6Q', data, end)
    )
    if (
        magic != b'ASET'
        or version != 0
        or icon_off != 56
        or icon_size == 0
        or nacp_off != 56 + icon_size
        or nacp_size != 16384
        or romfs_off != 0
        or romfs_size != 0
    ):
        raise ValueError('asset bounds')
    if size + 56 + icon_size + nacp_size != len(data):
        raise ValueError('size')
    icon = data[end + icon_off : end + icon_off + icon_size]
    if not (icon.startswith(b'\xff\xd8\xff') and icon.endswith(b'\xff\xd9')):
        raise ValueError('icon')
    if not data[end + nacp_off :].startswith(b'GH3-NS Launcher\0'):
        raise ValueError('title')
    return hashlib.sha256(data).hexdigest()


if __name__ == '__main__':
    path = Path(sys.argv[1])
    elf = path.with_suffix('.elf').read_bytes()
    if elf[:6] != b'\x7fELF\x02\x01' or elf[18:20] != b'\xb7\x00':
        raise ValueError('not AArch64 ELF64')
    nro = path.read_bytes()
    print(path, len(nro), validate(nro))
