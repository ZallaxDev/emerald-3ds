#!/usr/bin/env python3
"""Resolve denied RA reads from a developer preview log to original GBA ELF
symbols. No save data, account data or live service requests are used.
A logged range is evidence of a missing mapping, not of complete coverage."""
import argparse
import re
import subprocess
from pathlib import Path

def guest_address(address):
    if 0 <= address < 0x8000:
        return 0x03000000 + address
    if 0x8000 <= address < 0x48000:
        return 0x02000000 + address - 0x8000
    if 0x48000 <= address < 0x58000:
        return 0x0E000000 + address - 0x48000
    return None

def resolve(address, size, symbols):
    guest = guest_address(address)
    if guest is None:
        return "outside GBA memory"
    matches = [(base, length, name) for base, length, name in symbols
               if base <= guest and size <= base + length - guest]
    if not matches:
        return "unresolved range"
    return " / ".join(f"{name}+0x{guest-base:X}" for base, length, name in
                      sorted(matches, key=lambda row: (row[1], row[2])))

def parse_nm(text):
    out = []
    for line in text.splitlines():
        p = line.split()
        if len(p) != 4 or p[2] not in "bBdDsS":
            continue
        try:
            start, length = int(p[0], 16), int(p[1], 16)
        except ValueError:
            continue
        if length:
            out.append((start, length, p[3]))
    return out

def parse_log(text):
    return sorted({(int(a, 16), int(s)) for a, s in
                   re.findall(r"RA preview unmapped: ([0-9a-fA-F]{8}) size ([0-9]+)", text)})

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    parser.add_argument("elf", type=Path)
    parser.add_argument("--nm", default="arm-none-eabi-nm")
    args = parser.parse_args()
    symbols = parse_nm(subprocess.check_output(
        [args.nm, "-S", "--defined-only", str(args.elf)], text=True))
    log = args.log.read_text(errors="replace")
    ranges = parse_log(log)
    print("RA offset    Bytes  Original symbol (candidate, inspect manually)")
    for address, size in ranges:
        print(f"0x{address:08X} {size:5d}  {resolve(address, size, symbols)}")
    print(f"{len(ranges)} distinct denied ranges; absence does not prove compatibility.")
    if "RA preview coverage report saturated" in log:
        print("WARNING: report saturated; collect additional shorter test scenarios.")
    return 0

if __name__ == "__main__":
    raise SystemExit(main())
