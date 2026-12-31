#!/usr/bin/env python3
"""The outdoor maps' chunks built ahead of time: romfs/voxel/baked.bin.

    python gen_voxel_baked.py --baker build/voxel_bake --output romfs/voxel/baked.bin
                              [--jobs N] [--only LAYOUT_ROUTE101 ...]
    python gen_voxel_baked.py --world build/voxel_bake_maps.bin

The console's own builder (src/voxel, compiled for this machine with
src/voxel/bake) stands the game in every outdoor map and builds each of its
chunks under every hour's sun; src/voxel/voxel_baked_format.h is what comes
out. This writes the maps, layouts and tilesets the builder reads, runs it a
layout at a time on `--jobs` processors, and puts the blocks together. No
picture or colour of the game is read or written.

A map is baked in the layout its header names and in each one a script or a
flag swaps in (Route 111 without the Mirage Tower, Route 130 with Mirage
Island...). A layout several maps use is baked in the first of them: every
chunk carries the guard of what stood round it, and the console builds the
chunk itself where that is not so.
"""

import argparse
import concurrent.futures
import json
import os
import struct
import subprocess
import sys
import tempfile
import time
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import voxel_cells as vc  # noqa: E402

PORT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
MAGIC = b"VXB1"
FILE_HEADER = "<4s5I2H4B5I12x"
LAYOUT_ROW = "<3I2H"
SOURCES = ("relief.bin", "buildings.bin", "regions.bin", "signposts.bin")
MADE_FROM = SOURCES + ("meshes.bin",)
# voxel_world.c FillInstance: lit from inside, left to the builder
INDOOR = {"MAP_TYPE_INDOOR", "MAP_TYPE_SECRET_BASE"}
DIRECTIONS = {"down": 1, "up": 2, "left": 3, "right": 4, "dive": 5, "emerge": 6}
NONE = 0xFFFF       # no tileset


def read_maps():
    """[(group, num, map.json's data)] in the game's numbering."""
    with open(os.path.join(vc.ROOT, "data", "maps", "map_groups.json"), encoding="utf-8") as f:
        groups = json.load(f)
    out = []
    for g, name in enumerate(groups["group_order"]):
        for n, folder in enumerate(groups[name]):
            with open(os.path.join(vc.ROOT, "data", "maps", folder, "map.json"), encoding="utf-8") as f:
                out.append((g, n, json.load(f)))
    return out


def map_types():
    """MAP_TYPE_* by name (include/constants/map_types.h)."""
    out = {}
    with open(os.path.join(vc.ROOT, "include", "constants", "map_types.h"), encoding="utf-8") as f:
        for line in f:
            part = line.split()
            if len(part) >= 3 and part[0] == "#define" and part[1].startswith("MAP_TYPE_"):
                out[part[1]] = int(part[2], 0)
    return out


def world(maps, layouts):
    """The baker's input (voxel_bake_game.c VoxelBakeGame_Load)."""
    tilesets = sorted({entry[key] for entry in layouts if entry.get("id")
                       for key in ("primary_tileset", "secondary_tileset")
                       if entry.get(key, "NULL") not in ("NULL", "0", None)})
    number = {name: i for i, name in enumerate(tilesets)}
    index = {entry["id"]: i + 1 for i, entry in enumerate(layouts) if entry.get("id")}
    where = {m["id"]: (g, n) for g, n, m in maps}
    types = map_types()
    out = bytearray(b"VBW1" + struct.pack("<3H", len(tilesets), len(layouts), len(maps)))
    for name in tilesets:
        attributes = vc.read_u16(vc.ATTRIBUTES[name]) if name in vc.ATTRIBUTES else []
        attributes = attributes[:512]
        out += struct.pack("<48sH", name.encode(), len(attributes)) + struct.pack("<%dH" % len(attributes), *attributes)
    for entry in layouts:
        if not entry.get("id"):
            out += struct.pack("<8H", 0, 0, NONE, NONE, 0, 0, 0, 0)
            continue
        border = (vc.read_u16(os.path.join(vc.ROOT, entry["border_filepath"])) + [0] * 4)[:4]
        blocks = vc.read_u16(os.path.join(vc.ROOT, entry["blockdata_filepath"]))
        size = entry["width"] * entry["height"]
        blocks = (blocks + [0] * size)[:size]
        out += struct.pack("<8H", entry["width"], entry["height"], number.get(entry["primary_tileset"], NONE),
                           number.get(entry["secondary_tileset"], NONE), *border)
        out += struct.pack("<%dH" % size, *blocks)
    for g, n, m in maps:
        connections = [c for c in m.get("connections") or [] if c["map"] in where]
        out += struct.pack("<4H", g << 8 | n, index[m["layout"]], types[m["map_type"]], len(connections))
        for c in connections:
            out += struct.pack("<4i", DIRECTIONS[c["direction"]], int(c["offset"]), *where[c["map"]])
    # the layouts a script puts in a map's place
    first = {}
    for i, (_, _, m) in enumerate(maps):
        first.setdefault(m["layout"], i)
    swaps = sorted((first[base], index[alt]) for alt, base in vc.alternate_layouts(set(first)).items())
    out += struct.pack("<H", len(swaps))
    for swap in swaps:
        out += struct.pack("<2H", *swap)
    return bytes(out), index


def jobs_of(maps, layouts, index):
    """[(layout id, name, "group.num.layout", cells)] of every layout baked."""
    alternates = {}
    for alt, base in vc.alternate_layouts({m["layout"] for _, _, m in maps}).items():
        alternates.setdefault(base, []).append(alt)
    size = {entry["id"]: entry["width"] * entry["height"] for entry in layouts if entry.get("id")}
    out, done = [], set()
    for g, n, m in maps:
        if m["map_type"] in INDOOR:
            continue
        for name in [m["layout"]] + sorted(alternates.get(m["layout"], ())):
            if name not in done:
                done.add(name)
                out.append((index[name], name, "%d.%d.%d" % (g, n, index[name]), size[name]))
    return sorted(out)


def made_from(voxel):
    """The CRC-32 of each file the bake reads, in the folder `voxel`."""
    out = []
    for name in MADE_FROM:
        with open(os.path.join(voxel, name), "rb") as f:
            out.append(zlib.crc32(f.read()))
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--baker", default=None, help="the compiled src/voxel/bake")
    ap.add_argument("--output", default=os.path.join(PORT, "romfs", "voxel", "baked.bin"))
    ap.add_argument("--jobs", type=int, default=0, help="processors (0: all but one)")
    ap.add_argument("--only", nargs="*", default=None, metavar="LAYOUT", help="bake these alone (a test's file)")
    ap.add_argument("--world", default=None, help="write the baker's input alone (tests/voxel_baked_test.c)")
    ap.add_argument("--report", default=None, help="counts by layout, JSON")
    args = ap.parse_args()
    if not args.baker and not args.world:
        ap.error("--baker or --world")

    began = time.perf_counter()
    maps, layouts = read_maps(), vc.load_layouts()
    data, index = world(maps, layouts)
    if args.world:
        with open(args.world, "wb") as f:
            f.write(data)
        return
    jobs = jobs_of(maps, layouts, index)
    if args.only is not None:
        unknown = set(args.only) - {name for _, name, _, _ in jobs}
        if unknown:
            raise SystemExit("gen_voxel_baked: no outdoor layout %s" % ", ".join(sorted(unknown)))
        jobs = [j for j in jobs if j[1] in args.only]
    baker = os.path.abspath(args.baker)
    voxel = os.path.join(PORT, "romfs", "voxel")
    processors = args.jobs if args.jobs > 0 else max(1, (os.cpu_count() or 2) - 1)

    with tempfile.TemporaryDirectory(prefix="voxel_bake") as tmp:
        maps_path = os.path.join(tmp, "maps.bin")
        with open(maps_path, "wb") as f:
            f.write(data)

        def bake(job):
            _, name, what, _ = job
            out = os.path.join(tmp, name)
            run = subprocess.run([baker, maps_path, out, what], cwd=PORT, capture_output=True, text=True)
            if run.returncode != 0:
                raise SystemExit("gen_voxel_baked: %s: %s" % (name, run.stderr.strip() or run.returncode))
            for line in run.stderr.splitlines():
                print("gen_voxel_baked: %s: %s" % (name, line))
            with open(out, "rb") as f:
                block = f.read()
            os.unlink(out)
            return json.loads(run.stdout), block

        # the largest first: the last ones fill the processors evenly
        order = sorted(range(len(jobs)), key=lambda i: -jobs[i][3])
        results = [None] * len(jobs)
        with concurrent.futures.ThreadPoolExecutor(processors) as pool:
            waiting = {pool.submit(bake, jobs[i]): i for i in order}
            try:
                for n, future in enumerate(concurrent.futures.as_completed(waiting), 1):
                    results[waiting[future]] = future.result()
                    if n % 25 == 0:
                        print("gen_voxel_baked: %d of %d layouts, %.0f s" % (n, len(jobs), time.perf_counter() - began),
                              flush=True)
            except BaseException:
                pool.shutdown(wait=True, cancel_futures=True)
                raise

    head = subprocess.run([baker, "suns"], capture_output=True, text=True, check=True).stdout.split()
    version, north, south, west, east = map(int, head[:5])
    suns = [float(v) for v in head[5:]]
    blocks = [(job, row, block) for job, (row, block) in zip(jobs, results) if row["baked"]]
    crcs = made_from(voxel)
    sizes = [os.path.getsize(os.path.join(voxel, name)) for name in SOURCES]
    out = bytearray(struct.pack(FILE_HEADER, MAGIC, version, *sizes, len(suns) // 2, len(blocks),
                                north, south, west, east, *crcs))
    out += struct.pack("<%df" % len(suns), *suns)
    at = len(out) + struct.calcsize(LAYOUT_ROW) * len(blocks)
    for (number, _, _, _), _, block in blocks:
        out += struct.pack(LAYOUT_ROW, at, len(block), zlib.crc32(block), number, 0)
        at += len(block)
    for _, _, block in blocks:
        out += block
    os.makedirs(os.path.dirname(os.path.abspath(args.output)), exist_ok=True)
    with open(args.output + ".tmp", "wb") as f:
        f.write(out)
    os.replace(args.output + ".tmp", args.output)
    rows = [row for row, _ in results]
    if args.report:
        with open(args.report, "w", encoding="utf-8") as f:
            json.dump([dict(row, name=job[1]) for job, row in zip(jobs, rows)], f, indent=1)

    def total(key):
        return sum(row[key] for row in rows)

    print("gen_voxel_baked: %d layouts, %d chunks of %d (%d left to the console), %.1f MB of %.1f, "
          "largest layout %d KB, %d drawings by id, %.0f s"
          % (len(blocks), total("baked"), total("chunks"), total("refused"), len(out) / 1e6, total("raw") / 1e6,
             max([len(b) for _, _, b in blocks] or [0]) // 1024, total("literals"), time.perf_counter() - began))


if __name__ == "__main__":
    main()
