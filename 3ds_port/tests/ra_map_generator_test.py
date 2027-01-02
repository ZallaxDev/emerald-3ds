#!/usr/bin/env python3
"""Synthetic original-symbol metadata: never use this as a real GBA map."""
import argparse
from pathlib import Path
import sys
import struct
import unittest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
from gen_ra_memory_map import (SYMBOLS, REFERENCE_WITNESSES, parse_symbols,
    ram_offset, render, verify_image, parse_symbol_only_elf, verify_reference_witnesses)


def mock_symbols():
    # Invented, nonoverlapping offsets for compile-only layout and parser tests.
    addr = 0x02000100
    records = []
    for name, size in SYMBOLS.items():
        records.append(f"{addr:08x} {size:08x} B {name}")
        addr += (size + 3) & ~3
    return "\n".join(records)


def mock_reference():
    # Invented instructions and addresses, never an original game image.
    symbols = parse_symbols(mock_symbols())
    by_fn = {}
    for name, functions in REFERENCE_WITNESSES.items():
        for fn in functions:
            by_fn.setdefault(fn, []).append(symbols[name][0])
    rom = bytearray(4096)
    for i, (fn, addresses) in enumerate(sorted(by_fn.items())):
        start = i * 128
        symbols[fn] = (0x08000000 + start, 64)
        for j, address in enumerate(addresses):
            pc = start + j * 2
            literal = start + 64 + j * 4
            imm = (literal - ((pc + 4) & ~3)) // 4
            struct.pack_into("<H", rom, pc, 0x4800 | imm)
            struct.pack_into("<I", rom, literal, address)
    return symbols, bytes(rom)


def mock_symbol_elf(symbols):
    # ELF metadata only: four sections, no program data, no original bytes.
    strings = bytearray(b"\0")
    records = bytearray(16)
    for name, (address, size) in symbols.items():
        nameoff = len(strings)
        strings += name.encode("ascii") + b"\0"
        records += struct.pack("<IIIBBH", nameoff, address, size, 0x11, 0, 0xFFF1)
    names = b"\0.symtab\0.strtab\0.shstrtab\0"
    symoff = 52
    stroff = symoff + len(records)
    namesoff = stroff + len(strings)
    shoff = namesoff + len(names)
    header = struct.pack("<16sHHIIIIIHHHHHH", b"\x7fELF\x01\x01\x01", 1, 40, 1,
                         0, 0, shoff, 0, 52, 0, 0, 40, 4, 3)
    sections = [bytes(40), struct.pack("<10I", 1, 2, 0, 0, symoff, len(records), 2, 1, 4, 16),
                struct.pack("<10I", 9, 3, 0, 0, stroff, len(strings), 0, 0, 1, 0),
                struct.pack("<10I", 17, 3, 0, 0, namesoff, len(names), 0, 0, 1, 0)]
    return header + records + strings + names + b"".join(sections)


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

    def test_reference_witnesses_and_provenance(self):
        symbols, rom = mock_reference()
        elf = mock_symbol_elf(symbols)
        self.assertEqual(parse_symbol_only_elf(elf), symbols)
        mapped = verify_reference_witnesses(rom, symbols)
        self.assertEqual(set(mapped), set(SYMBOLS))
        header = render(mapped, "0" * 32, reference_checked=True)
        self.assertIn("RA_MAP_IS_VERIFIED 0", header)
        self.assertIn("RA_MAP_IS_REFERENCE_CHECKED 1", header)
        with self.assertRaises(ValueError):
            render(mapped, "0" * 32, verified=True, reference_checked=True)
        altered = dict(symbols)
        old, size = altered["sPlayTimeCounterState"]
        altered["sPlayTimeCounterState"] = (old + 0x10000, size)
        with self.assertRaises(ValueError):
            verify_reference_witnesses(rom, altered)
        with self.assertRaisesRegex(ValueError, "reference mismatch"):
            verify_reference_witnesses(bytes(len(rom)), symbols)
        with self.assertRaises(ValueError):
            parse_symbol_only_elf(elf[:-1])
        missing = dict(symbols)
        del missing["PlayTimeCounter_Reset"]
        with self.assertRaisesRegex(ValueError, "missing reference symbols"):
            parse_symbol_only_elf(mock_symbol_elf(missing))
        bad = bytearray(elf)
        struct.pack_into("<H", bad, 16, 2)  # executable rather than metadata-only
        with self.assertRaises(ValueError):
            parse_symbol_only_elf(bytes(bad))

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

