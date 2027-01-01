#!/usr/bin/env python3
"""Generate the development-only RetroAchievements map from the player's
verified clean English ROM and the *unpatched matching GBA ELF*.

The header contains only symbol addresses/sizes and an identity hash. No ROM
bytes are stored or published. The ELF's objcopy image must match the ROM;
trailing cartridge padding (all zero or all FF) is permitted.
"""
from __future__ import annotations

import argparse
import hashlib
from pathlib import Path
import subprocess
import tempfile

ROM_SHA1 = "f3ae088181bf583e55daf962a92bb46f4f1d07b7"
# Names deliberately limited to native adapter's reviewed pointer-free data.
SYMBOLS = {
    "gSaveblock1": 0x3D88 + 128, "gSaveblock2": 0xF2C + 128,
    "gPokemonStorage": 0x83D0 + 128,
    "gSaveBlock1Ptr": 4, "gSaveBlock2Ptr": 4, "gPokemonStoragePtr": 4,
    "gPlayerParty": 600, "gEnemyParty": 600,
    "gPlayerPartyCount": 1, "gEnemyPartyCount": 1,
    "gBattleTypeFlags": 4, "gBattleOutcome": 1,
    "gBattlerPartyIndexes": 8, "gBattleMons": 352,
    "sPlayTimeCounterState": 1, "sCutSquareSide": 1,
    "sCurrentMapMusic": 2, "gTrainerBattleOpponent_A": 2,
    "gSpecialVar_ContestCategory": 2, "gSpecialVar_ContestRank": 2,
}


def ram_offset(address: int, size: int) -> int:
    for base, end, offset in [(0x03000000, 0x03008000, 0),
                              (0x02000000, 0x02040000, 0x8000)]:
        if size > 0 and base <= address < end and size <= end - address:
            return offset + address - base
    raise ValueError(f"outside original GBA work RAM: {address:#x}+{size:#x}")


def parse_symbols(text: str) -> dict[str, tuple[int, int]]:
    found: dict[str, tuple[int, int]] = {}
    for line in text.splitlines():
        parts = line.split()
        if len(parts) != 4 or parts[-1] not in SYMBOLS:
            continue
        address, size, kind, name = parts
        if kind not in "BDbDd":
            raise ValueError(f"{name}: not a defined data symbol ({kind})")
        if name in found:
            raise ValueError(f"duplicate symbol {name}")
        start, length = int(address, 16), int(size, 16)
        if length != SYMBOLS[name]:
            raise ValueError(f"{name}: size {length:#x} differs from expected {SYMBOLS[name]:#x}")
        ram_offset(start, length)
        found[name] = (start, length)
    missing = SYMBOLS.keys() - found.keys()
    if missing:
        raise ValueError("missing symbols: " + ", ".join(sorted(missing)))
    ranges = sorted((ram_offset(addr, size), size, name) for name, (addr, size) in found.items())
    for (start, size, name), (other, _, other_name) in zip(ranges, ranges[1:]):
        if start + size > other:
            raise ValueError(f"overlap: {name} and {other_name}")
    return found


def verify_image(rom: bytes, image: bytes) -> None:
    if not image or len(image) > len(rom) or rom[:len(image)] != image:
        raise ValueError("ELF binary does not match the original ROM")
    padding = rom[len(image):]
    if padding and not (all(x == 0 for x in padding) or all(x == 255 for x in padding)):
        raise ValueError("ELF binary lacks non-padding ROM content")


def render(symbols: dict[str, tuple[int, int]], md5: str, *, verified: bool = False) -> str:
    lines = ["/* Generated from a verified matching original GBA ELF. Do not edit. */",
             "#ifndef CTR_RA_VERIFIED_MAP_H", "#define CTR_RA_VERIFIED_MAP_H",
             f'#define RA_ROM_MD5 "{md5}"', f'#define RA_MAP_IS_VERIFIED {int(verified)}']
    for name in sorted(symbols):
        address, size = symbols[name]
        lines += [f"#define RA_ADDR_{name} 0x{address:08x}u", f"#define RA_SIZE_{name} 0x{size:x}u"]
    return "\n".join(lines + ["#endif", ""])


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, required=True)
    parser.add_argument("--elf", type=Path, required=True)
    parser.add_argument("--nm", default="arm-none-eabi-nm")
    parser.add_argument("--objcopy", default="arm-none-eabi-objcopy")
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    try:
        rom = args.rom.read_bytes()
        if len(rom) != 16 * 1024 * 1024 or hashlib.sha1(rom).hexdigest() != ROM_SHA1:
            raise ValueError("only the verified clean English Emerald ROM is supported")
        with tempfile.TemporaryDirectory() as tmp:
            image = Path(tmp) / "original.gba"
            subprocess.run([args.objcopy, "-O", "binary", str(args.elf), str(image)], check=True)
            verify_image(rom, image.read_bytes())
        symbols = parse_symbols(subprocess.check_output(
            [args.nm, "-S", "--defined-only", str(args.elf)], text=True))
        # RA uses an entire-ROM MD5 for this console; SHA-1 above is the
        # independent clean input check. MD5 is identification, not security.
        data = render(symbols, hashlib.md5(rom, usedforsecurity=False).hexdigest(), verified=True)
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(data, encoding="ascii")
    except (OSError, ValueError, subprocess.CalledProcessError) as exc:
        parser.exit(1, f"RA map not generated: {exc}\n")
    print(f"Generated {len(symbols)} original symbols; real achievement coverage is not yet verified.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

