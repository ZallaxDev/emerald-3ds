#!/usr/bin/env python3
"""Synthetic original-symbol metadata: never use this as a real GBA map."""
import argparse
from pathlib import Path
import sys
import unittest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
from gen_ra_memory_map import SYMBOLS, parse_symbols, ram_offset, render, verify_image


def mock_symbols():
    # Invented, nonoverlapping offsets for compile-only layout and parser tests.
    addr = 0x02000100
    records = []
    for name, size in SYMBOLS.items():
        records.append(f"{addr:08x} {size:08x} B {name}")
        addr += (size + 3) & ~3
    return "\n".join(records)


class Tests(unittest.TestCase):
    def test_roundtrip(self):
        data = parse_symbols(mock_symbols())
        self.assertEqual(len(data), len(SYMBOLS))
        text = render(data, "0" * 32)
        for name in SYMBOLS:
            self.assertIn("RA_ADDR_" + name, text)
            self.assertIn("RA_SIZE_" + name, text)
        self.assertEqual(text, render(dict(reversed(list(data.items()))), "0" * 32))

    def test_reject_missing_duplicate_size_overlap_type_and_bounds(self):
        lines = mock_symbols().splitlines()
        with self.assertRaisesRegex(ValueError, "missing"):
            parse_symbols("\n".join(lines[1:]))
        with self.assertRaisesRegex(ValueError, "duplicate"):
            parse_symbols("\n".join(lines + [lines[0]]))
        for index, replace, error in [(1, "00000001", "size"), (2, "T", "not a defined"),
                                       (0, "02000000", "overlap"), (0, "08000000", "outside")]:
            parts = lines[1].split()
            parts[index] = replace
            # Force overlap with the first record, not merely adjacent.
            if error == "overlap":
                parts[index] = lines[0].split()[0]
            with self.assertRaisesRegex(ValueError, error):
                parse_symbols("\n".join([lines[0], " ".join(parts), *lines[2:]]))
        with self.assertRaises(ValueError):
            ram_offset(0x03007FFF, 2)

    def test_image_match(self):
        for rom in [b"abc", b"abc\0\0", b"abc\xff\xff"]:
            verify_image(rom, b"abc")
        for rom, image in [(b"abc", b"abx"), (b"abc", b"abcd"), (b"abc", b""),
                           (b"abcd", b"abc"), (b"abc\x00\xff", b"abc")]:
            with self.assertRaises(ValueError):
                verify_image(rom, image)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compile-only-fixture", type=Path)
    args, rest = parser.parse_known_args()
    if args.compile_only_fixture:
        args.compile_only_fixture.parent.mkdir(parents=True, exist_ok=True)
        args.compile_only_fixture.write_text(
            "/* SYNTHETIC TEST ONLY - DO NOT USE IN A GAME BUILD */\n"
            + render(parse_symbols(mock_symbols()), "0" * 32), encoding="ascii")
    unittest.main(argv=[sys.argv[0], *rest])
