import json
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, "tools")
from catalog import compile_catalog
from check import validate
from compare import inventory
from unittest.mock import Mock


class Resources(unittest.TestCase):
    def test_catalog(self):
        raw = Path("resources/i18n/en.json").read_bytes()
        self.assertEqual(list(Path("resources/i18n").glob("*.json")), [Path("resources/i18n/en.json")])
        compile_catalog(raw)
        for bad in (b"\xff", b"{}", b"[]", b'{"title":"x",'+raw[1:]):
            with self.assertRaises(ValueError):
                compile_catalog(bad)
        for value in ["", "  ", "\x00", "{unbound}", "x"*77, None, 1]:
            with self.assertRaises(ValueError):
                compile_catalog(json.dumps(dict(json.loads(raw), title=value)).encode())

    def test_inventory(self):
        path = Mock()
        rows = ["FILE " + "0"*64 + " 1 sdmc:/switch/gh3-nx/" + name
                for name in ("gh3-nx.nro", "gh3.toml", "game/default.xex")]
        path.read_text.return_value = "\n".join(["BEGIN", *rows, "COMPLETE"])
        self.assertEqual(len(inventory(path)), 3)
        for invalid in (["BEGIN", *rows], ["BEGIN", *rows, *rows, "COMPLETE"],
                        ["BEGIN", *rows, "ERROR", "COMPLETE"], ["BEGIN", "COMPLETE"]):
            path.read_text.return_value = "\n".join(invalid)
            with self.assertRaises(ValueError):
                inventory(path)

    def test_nro(self):
        sample = bytearray(12288 + 56 + 16384)
        sample[16:20] = b"NRO0"
        struct.pack_into("<I", sample, 24, 12288)
        struct.pack_into("<6I", sample, 32, 0, 4096, 4096, 4096, 8192, 4096)
        struct.pack_into("<4sI6Q", sample, 12288, b"ASET", 0, 0, 0, 56, 16384, 0, 0)
        sample[12344:12359] = b"GH3-NS Launcher"
        validate(sample)
        for offset in (16, 24, 32, 36, 40, 52, 12288, 12312, 12344):
            broken = sample.copy()
            broken[offset] ^= 1
            with self.assertRaises(ValueError):
                validate(broken)
        with self.assertRaises(ValueError):
            validate(sample[:-1])


if __name__ == "__main__":
    unittest.main()
