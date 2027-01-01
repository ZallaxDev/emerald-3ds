#!/usr/bin/env python3
"""Check real GPU/heap resource accounting without ROM data or a 3DS.

The fixture models libctru's documented 6 MiB/two-bank VRAM mapping and uses
the actual port's arena/cache budgets. Linear/heap capacities and pressure are
synthetic; tests cannot establish free physical memory or FPS on real hardware.
"""
import argparse
import os
import re
import shlex
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BUDGETS = (
    "VOXEL_CHUNK_SLOTS",
    "VOXEL_CHUNK_VRAM_BUDGET",
    "VOXEL_BUILDING_PAGES",
    "VOXEL_PAGE_VRAM_BUDGET",
    "VOXEL_ATLAS_BORROW_MAX",
    "VOXEL_PAGE_PIECES",
    "VOXEL_COLD_BYTES",
    "VOXEL_COLD_MESHES",
    "VOXEL_COLD_HEAP_MARGIN",
    "VOXEL_COLD_HOLD_FRAMES",
)


def extract(text, begin, end):
    start = text.index(begin)
    return text[start:text.index(end, start)]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc", default=os.environ.get("CC", "cc"))
    parser.add_argument("--sanitize", action="store_true",
                        help="enable AddressSanitizer and UndefinedBehaviorSanitizer")
    args = parser.parse_args()
    voxel = (ROOT / "src/voxel/ctr_voxel.c").read_text(encoding="utf-8")
    platform = (ROOT / "src/3ds_platform.c").read_text(encoding="utf-8")
    defines = []
    for name in BUDGETS:
        lines = re.findall(rf"^#define\s+{name}\b[^\n]*", voxel, re.M)
        if len(lines) != 1:
            raise RuntimeError(f"Expected one production definition of {name}, found {len(lines)}")
        defines.extend(lines)
    with tempfile.TemporaryDirectory(prefix="em-resource-budget-") as temp:
        temp = Path(temp)
        (temp / "resource_budgets.h").write_text("\n".join(defines) + "\n", encoding="utf-8")
        (temp / "heap_yield.inc").write_text(extract(
            platform, "static bool (*volatile sHeapYield", "_Static_assert(sizeof(CtrLock)"),
            encoding="utf-8")
        (temp / "cold_cache.inc").write_text(extract(
            voxel, "static unsigned ColdDropLocked(void)\n{",
            "/* The square's cold mesh"), encoding="utf-8")
        extra = ["-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-fno-omit-frame-pointer", "-fno-pie", "-no-pie", "-O1"] if args.sanitize else []
        for name in ("gpu_resource_budget", "heap_resource_budget"):
            exe = temp / name
            command = shlex.split(args.cc) + [
                "-std=c11", "-D_POSIX_C_SOURCE=200809L", "-O2",
                "-Wall", "-Wextra", "-Werror",
                "-I", str(temp), "-I", str(ROOT / "tests/gpumem_host"), "-I", str(ROOT / "include"),
                str(ROOT / f"tests/{name}_test.c"), str(ROOT / "src/voxel/voxel_arena.c"),
                "-o", str(exe),
            ] + extra
            subprocess.run(command, check=True, timeout=60)
            subprocess.run([str(exe)], check=True, timeout=30)


if __name__ == "__main__":
    main()
