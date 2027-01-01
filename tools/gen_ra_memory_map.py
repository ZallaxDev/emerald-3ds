#!/usr/bin/env python3
"""Generate the development-only RetroAchievements map from the player's
verified clean English ROM and the *unpatched matching GBA ELF*.

The header contains only symbol addresses/sizes and an identity hash. No ROM
bytes are stored or published. Normally the ELF's objcopy image must match
the ROM (trailing zero/FF padding is permitted). Metadata-only reference
files can instead be explicitly checked against ROM code references for
read-only diagnostics; this is intentionally not full binary verification.
"""
from __future__ import annotations

import argparse
import hashlib
from pathlib import Path
import subprocess
import struct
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


# These upstream routines contain independent references to the reviewed
# original state. A symbol-only ELF cannot establish a byte-for-byte build;
# these witnesses qualify only for a read-only diagnostic reference.
REFERENCE_WITNESSES = {
    "gSaveblock1": ("SetSaveBlocksPointers",),
    "gSaveblock2": ("SetSaveBlocksPointers",),
    "gPokemonStorage": ("SetSaveBlocksPointers",),
    "gSaveBlock1Ptr": ("SetSaveBlocksPointers", "SavePlayerParty"),
    "gSaveBlock2Ptr": ("SetSaveBlocksPointers", "PlayTimeCounter_Reset"),
    "gPokemonStoragePtr": ("SetSaveBlocksPointers", "GetBoxMonDataAt"),
    "gPlayerParty": ("SavePlayerParty", "CalculatePlayerPartyCount"),
    "gPlayerPartyCount": ("SavePlayerParty", "CalculatePlayerPartyCount"),
    "gEnemyParty": ("CalculateEnemyPartyCount",),
    "gEnemyPartyCount": ("CalculateEnemyPartyCount",),
    "gBattleTypeFlags": ("BattleMainCB2",),
    "gBattleOutcome": ("BattleMainCB2", "GetBattleOutcome"),
    "gBattlerPartyIndexes": ("BattleIntroDrawTrainersOrMonsSprites", "SwitchPartyOrder"),
    "gBattleMons": ("BattleIntroDrawTrainersOrMonsSprites", "SwitchInClearSetData"),
    "sPlayTimeCounterState": ("PlayTimeCounter_Reset", "PlayTimeCounter_Start",
                              "PlayTimeCounter_Stop", "PlayTimeCounter_Update"),
    "sCutSquareSide": ("SetUpFieldMove_Cut",),
    "sCurrentMapMusic": ("GetCurrentMapMusic",),
    "gTrainerBattleOpponent_A": ("GetTrainerBattleTransition",),
    "gSpecialVar_ContestCategory": ("GetContestEntryEligibility", "SaveContestWinner"),
    "gSpecialVar_ContestRank": ("GetContestEntryEligibility", "SaveContestWinner"),
}


def parse_symbol_only_elf(data: bytes) -> dict[str, tuple[int, int]]:
    """Accept only the metadata-only ARM ELF format; do not load sections."""
    if not 52 <= len(data) <= 16 * 1024 * 1024:
        raise ValueError("unexpected symbol ELF size")
    hdr = struct.unpack_from("<16sHHIIIIIHHHHHH", data)
    ident, kind, machine, version, entry, phoff, shoff, flags, ehsize, phentsize, phnum, shentsize, shnum, shstr = hdr
    if (ident[:7] != b"\x7fELF\x01\x01\x01" or kind != 1 or machine != 40
            or version != 1 or entry or phoff or phnum or ehsize != 52
            or shentsize != 40 or shnum != 4 or not 0 < shstr < shnum
            or shoff < ehsize or shoff + shnum * shentsize > len(data)):
        raise ValueError("expected metadata-only little-endian ARM ELF")
    sections = [struct.unpack_from("<10I", data, shoff + i * shentsize) for i in range(shnum)]
    if sorted(s[1] for s in sections) != [0, 2, 3, 3]:
        raise ValueError("symbol ELF contains unexpected sections")
    ranges = []
    if sections[0] != (0,) * 10:
        raise ValueError("invalid null ELF section")
    for sec in sections[1:]:
        _, typ, flags, address, offset, size, link, info, align, entsize = sec
        if flags or address or offset < ehsize or size <= 0 or offset + size > shoff:
            raise ValueError("invalid symbol ELF section")
        ranges.append((offset, offset + size))
    ranges.sort()
    if any(end > start for (_, end), (start, _) in zip(ranges, ranges[1:])):
        raise ValueError("overlapping symbol ELF sections")
    sym = next(s for s in sections if s[1] == 2)
    _, _, _, _, offset, size, link, _, _, entsize = sym
    if entsize != 16 or size % entsize or not 0 < link < shnum or sections[link][1] != 3:
        raise ValueError("invalid symbol ELF table")
    stroff, strlen = sections[link][4:6]
    strings = data[stroff:stroff + strlen]
    if not strings.startswith(b"\0") or not strings.endswith(b"\0"):
        raise ValueError("invalid symbol ELF string table")
    wanted = set(SYMBOLS) | {name for names in REFERENCE_WITNESSES.values() for name in names}
    result = {}
    for pos in range(offset, offset + size, entsize):
        nameoff, addr, n, info, other, index = struct.unpack_from("<IIIBBH", data, pos)
        if index != 0xFFF1 or info & 15 not in (1, 2) or not n:
            continue
        if nameoff >= len(strings):
            raise ValueError("invalid symbol ELF name offset")
        end = strings.find(b"\0", nameoff)
        if end < 0:
            raise ValueError("unterminated symbol ELF name")
        try:
            name = strings[nameoff:end].decode("ascii")
        except UnicodeDecodeError:
            continue
        if name not in wanted:
            continue
        if name in result:
            raise ValueError(f"duplicate symbol {name}")
        result[name] = (addr, n)
    missing = wanted - result.keys()
    if missing:
        raise ValueError("missing reference symbols: " + ", ".join(sorted(missing)))
    return result


def verify_reference_witnesses(rom: bytes, symbols: dict[str, tuple[int, int]]) -> dict[str, tuple[int, int]]:
    """Check each reviewed address against named Thumb literal-load witnesses.
    Only metadata is returned. This is not a full binary equivalence check."""
    mapped = parse_symbols("\n".join(
        f"{symbols[name][0]:08x} {symbols[name][1]:08x} B {name}" for name in SYMBOLS))
    for name, witnesses in REFERENCE_WITNESSES.items():
        address = mapped[name][0]
        for fn in witnesses:
            start, size = symbols[fn]
            off = (start & ~1) - 0x08000000
            if not (0 <= off < len(rom) and 2 <= size <= 65536 and off + size <= len(rom)):
                raise ValueError(f"invalid reference function range: {fn}")
            # Thumb LDR Rd,[PC,#imm*4]. Do not output instruction or ROM data.
            matched = False
            for pc in range(off, off + size - 1, 2):
                insn = struct.unpack_from("<H", rom, pc)[0]
                if insn & 0xF800 != 0x4800:
                    continue
                lit = ((pc + 4) & ~3) + (insn & 255) * 4
                if lit + 4 <= len(rom) and struct.unpack_from("<I", rom, lit)[0] == address:
                    matched = True
                    break
            if not matched:
                raise ValueError(f"reference mismatch: {name} in {fn}")
    return mapped


def verify_image(rom: bytes, image: bytes) -> None:
    if not image or len(image) > len(rom) or rom[:len(image)] != image:
        raise ValueError("ELF binary does not match the original ROM")
    padding = rom[len(image):]
    if padding and not (all(x == 0 for x in padding) or all(x == 255 for x in padding)):
        raise ValueError("ELF binary lacks non-padding ROM content")


def render(symbols: dict[str, tuple[int, int]], md5: str, *, verified: bool = False, reference_checked: bool = False) -> str:
    if verified and reference_checked:
        raise ValueError("reference-only and byte-verified modes are distinct")
    provenance = ("Byte-verified original GBA ELF" if verified else
                  "ROM hash and symbol references checked; diagnostic only" if reference_checked
                  else "Unverified compile-only fixture")
    lines = [f"/* {provenance}. Do not edit. */",
             "#ifndef CTR_RA_VERIFIED_MAP_H", "#define CTR_RA_VERIFIED_MAP_H",
             f'#define RA_ROM_MD5 "{md5}"', f'#define RA_MAP_IS_VERIFIED {int(verified)}',
             f'#define RA_MAP_IS_REFERENCE_CHECKED {int(reference_checked)}']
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
    parser.add_argument("--reference-symbols-only", action="store_true",
                        help="check metadata-only ELF against matching ROM code references; diagnostic only")
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    try:
        rom = args.rom.read_bytes()
        if len(rom) != 16 * 1024 * 1024 or hashlib.sha1(rom).hexdigest() != ROM_SHA1:
            raise ValueError("only the verified clean English Emerald ROM is supported")
        if args.reference_symbols_only:
            symbols = verify_reference_witnesses(rom, parse_symbol_only_elf(args.elf.read_bytes()))
        else:
            with tempfile.TemporaryDirectory() as tmp:
                image = Path(tmp) / "original.gba"
                subprocess.run([args.objcopy, "-O", "binary", str(args.elf), str(image)], check=True)
                verify_image(rom, image.read_bytes())
            symbols = parse_symbols(subprocess.check_output(
                [args.nm, "-S", "--defined-only", str(args.elf)], text=True))
        # MD5 identifies the RA game; SHA-1 above checks the clean input.
        data = render(symbols, hashlib.md5(rom, usedforsecurity=False).hexdigest(),
                      verified=not args.reference_symbols_only,
                      reference_checked=args.reference_symbols_only)
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(data, encoding="ascii")
    except (OSError, ValueError, subprocess.CalledProcessError) as exc:
        parser.exit(1, f"RA map not generated: {exc}\n")
    mode = "ROM-reference-checked diagnostic-only" if args.reference_symbols_only else "byte-verified"
    print(f"Generated {len(symbols)} {mode} symbols; real achievement coverage is not yet verified.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

