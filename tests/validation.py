import json
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, "tools")
from catalog import compile_catalog
from check import validate
from compare import inventory
from pair import read_run
from tempfile import TemporaryDirectory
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

    def test_stock_recount(self):
        with TemporaryDirectory() as directory:
            root = Path(directory)
            (root / "delay_ms").write_text("-105")
            (root / "metrics.json").write_text(json.dumps(dict(
                handheld_720p=True, effective_mhz=[1020, 460.8, 1331.2],
                clock_samples=1, nro_sha256="fixture",
                reps=[dict(fresh_fps=2, fresh_frames=2)])))
            (root / "playback_rep1.json").write_text(json.dumps(dict(
                song="test", pixelpeek=0, cue_tick_ns=2, first_note_ms=0, last_note_ms=1000)))
            data = struct.pack("<8s4Q", b"GH3SWAP1", 0, 0, 5, 0)
            for tick, status in [(1, 2), (2, 2), (3, 1), (4, 2), (1000000002, 2)]:
                data += struct.pack("<QII", tick, 0, status)
            swaps = root / "swaps.bin"
            swaps.write_bytes(data)
            self.assertEqual(read_run(root)[1]["fresh"], 2)
            for bad in (data[:-1], data[:32] + bytes([1]) + data[33:]):
                swaps.write_bytes(bad)
                with self.assertRaises(ValueError):
                    read_run(root)

    def test_nro(self):
        icon = Path("resources/icon.jpg").read_bytes()
        self.assertTrue(icon.startswith(b"\xff\xd8\xff") and icon.endswith(b"\xff\xd9"))
        nacp_off = 56 + len(icon)
        sample = bytearray(12288 + nacp_off + 16384)
        sample[16:20] = b"NRO0"
        struct.pack_into("<I", sample, 24, 12288)
        struct.pack_into("<6I", sample, 32, 0, 4096, 4096, 4096, 8192, 4096)
        struct.pack_into("<4sI6Q", sample, 12288, b"ASET", 0, 56, len(icon), nacp_off, 16384, 0, 0)
        sample[12288 + 56 : 12288 + nacp_off] = icon
        sample[12288 + nacp_off : 12288 + nacp_off + 15] = b"GH3-NS Launcher"
        validate(sample)
        for offset in (16, 24, 32, 36, 40, 52, 12288, 12312, 12288 + 56, 12288 + nacp_off):
            broken = sample.copy()
            broken[offset] ^= 1
            with self.assertRaises(ValueError):
                validate(broken)
        with self.assertRaises(ValueError):
            validate(sample[:-1])


if __name__ == "__main__":
    unittest.main()
