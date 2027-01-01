#!/usr/bin/env python3
"""Compare read-only native checkpoint fingerprints with matching GBA frames.

No ROM bytes, native RAM bytes, credentials, saves or achievement definitions
are written by this tool. Fingerprints are for local diagnostics, not secrecy
or proof of equivalent gameplay. Both sides must represent the same state.
"""
from __future__ import annotations

import re
from pathlib import Path

from ra_gba_reference import RAM, ROM_MD5

LIMIT = 0x48000
DYNAMIC = (
    ("gSaveblock1", "gSaveBlock1Ptr", 0x3D88),
    ("gSaveblock2", "gSaveBlock2Ptr", 0xF2C),
    ("gPokemonStorage", "gPokemonStoragePtr", 0x83D0),
)
MINIGAMES = {0xADE0: ("slot", 1), 0xADEE: ("slot", 2),
             0xAE43: ("blender", 1), 0xAE5C: ("blender", 2)}


def fingerprint(data):
    h = 14695981039346656037
    for byte in data:
        h = ((h ^ byte) * 1099511628211) & ((1 << 64) - 1)
    return h


def flatten(addr, size):
    for base, limit in RAM.items():
        if 0 <= addr-base < limit and 0 < size <= limit-(addr-base):
            return addr-base + (0 if base == 0x03000000 else 0x8000)
    raise ValueError("out of original work RAM")


def guest(flat, size):
    if 0 <= flat < 0x8000 and 0 < size <= 0x8000-flat:
        return 0x03000000 + flat
    if 0x8000 <= flat < LIMIT and 0 < size <= LIMIT-flat:
        return 0x02000000 + flat - 0x8000
    raise ValueError("invalid flattened region")


def read_checkpoint(path: Path):
    if path.stat().st_size > 32768:
        raise ValueError("checkpoint too large")
    lines = path.read_text(encoding="ascii").splitlines()
    if len(lines) < 3:
        raise ValueError("incomplete checkpoint")
    header = lines[0].split()
    if (len(header) != 9 or header[:2] != ["RA_CHECKPOINT", "1"]
            or not re.fullmatch(r"[A-Za-z0-9_-]{1,32}", header[2])
            or header[3] != ROM_MD5 or header[4] not in ("slot", "blender", "other")):
        raise ValueError("invalid checkpoint header")
    label, scene, count = header[2], header[4], int(header[5])
    if not 0 < count <= 128 or len(lines) != count+2 or lines[-1] != f"END {label} {count}":
        raise ValueError("incomplete checkpoint")
    pointers = tuple(int(x,16) for x in header[6:])
    regs = []
    for line in lines[1:-1]:
        if not re.fullmatch(r"R [0-9a-fA-F]{8} [0-9a-fA-F]{8} [0-9a-fA-F]{16}", line):
            raise ValueError("invalid checkpoint region")
        a,n,h = (int(x,16) for x in line.split()[1:])
        guest(a,n)
        regs.append((a,n,h))
    regs.sort()
    if any(a+n > b for (a,n,_),(b,_,_) in zip(regs,regs[1:])):
        raise ValueError("overlapping checkpoint regions")
    return label, scene, pointers, regs


def validate_pointer(symbols, allocation, block_size, ptr):
    base, size = symbols[allocation]
    if ptr & 3 or not base <= ptr <= base+size-block_size:
        raise ValueError(f"{allocation}: invalid relocated pointer")
    flatten(ptr, block_size)


def compare(reference, symbols, checkpoint):
    label, scene, native_ptrs, regions = checkpoint
    reference_ptrs = []
    for (allocation, ptr_name, size), p in zip(DYNAMIC, native_ptrs):
        validate_pointer(symbols, allocation, size, p)
        a,n = symbols[ptr_name]
        q = int.from_bytes(reference.read(a,n),"little")
        validate_pointer(symbols, allocation, size, q)
        reference_ptrs.append(q)
    result = {"checkpoint": label, "matched": 0, "mismatched": 0,
              "pointer_slots_verified": 0, "inactive_minigame_skipped": 0,
              "regions": []}
    allocs = {x[0] for x in DYNAMIC}
    ptr_slots = {x[1] for x in DYNAMIC}
    fixed = {name:(flatten(a,n),n) for name,(a,n) in symbols.items()
             if name not in allocs}
    for a,n,h in regions:
        target = None
        tag = None
        for i,(allocation,ptr_name,size) in enumerate(DYNAMIC):
            start = flatten(native_ptrs[i], size)
            if start <= a and n <= start+size-a:
                target, tag = reference_ptrs[i]+a-start, f"{allocation}+0x{a-start:X}"
                break
        if tag is None:
            for name,(start,length) in fixed.items():
                if start <= a and n <= start+length-a:
                    tag = f"{name}+0x{a-start:X}"
                    if name in ptr_slots:
                        if a != start or n != length:
                            raise ValueError("partial translated pointer region")
                        index = next(i for i, (_, ptr_name, _) in enumerate(DYNAMIC) if ptr_name == name)
                        if fingerprint(native_ptrs[index].to_bytes(4, "little")) != h:
                            raise ValueError("translated pointer fingerprint disagrees with checkpoint")
                        result["pointer_slots_verified"] += 1
                    else:
                        target = guest(a,n)
                    break
        if tag is None and a in MINIGAMES:
            expected,nbytes = MINIGAMES[a]
            if n != nbytes:
                raise ValueError("invalid minigame field width")
            tag = f"{expected}:0x{a:X}"
            if scene != expected:
                result["inactive_minigame_skipped"] += 1
            else:
                target = guest(a,n)
        if tag is None:
            raise ValueError("native checkpoint includes an unreviewed range")
        if target is not None:
            matched = fingerprint(reference.read(target,n)) == h
            result["matched" if matched else "mismatched"] += 1
            result["regions"].append({"field":tag,"bytes":n,"match":matched})
    return result
