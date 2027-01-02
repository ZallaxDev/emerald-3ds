#!/usr/bin/env python3
"""Every battle of the game in front of the voxel world, measured: where the
3D battle's stage search (src/voxel/voxel_stage.inc) puts its camera from each
place a battle starts at, and what the shot shows.

    python voxel_stage_scan.py [--stage DIR] [--json OUT] [--worst 30]
                               [--maps NAME ...] [--jobs N]

The places: the cells wild Pokemon come out of in every map that has them
(WILD of them a map, spread over it), and the cells round every trainer whose
script or sight starts a battle, and the floor of the Battle Frontier's rooms.
The cells are what the console reads (tests/voxel_stage_cells.c: the engine's
relief, buildings and trees over romfs/voxel), the maps joined to one another
round them, and the search is the console's own (tests/voxel_stage_scan.c).
--stage DIR takes voxel_stage.inc and voxel_battle.h from another folder: two
versions compared.

What is measured of each shot: pixels a tile at either battler's feet and at
the bottom of the picture, feet inside something or over nothing, how much of
each side's picture something standing in front covers, the share of the
picture with nothing drawn, the size of the nearest standing thing.
"""
import argparse
import concurrent.futures as futures
import json
import multiprocessing
import os
import re
import shutil
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PORT = os.path.dirname(HERE)
sys.path.insert(0, HERE)

import voxel_building as vb  # noqa: E402
import voxel_cells as vc  # noqa: E402
import voxel_engine_view as ev  # noqa: E402
import voxel_relief_lines as vl  # noqa: E402

BUILD = os.path.join(PORT, "build")
PLAIN, GRASS, SAND, WATER, VOID = range(5)          # voxel_stage.inc
MB = vc.MB
FIELDS = ("shot", "scored", "score", "x", "z", "read", "near", "far", "front", "feet0", "feet1", "cover0", "cover1",
          "black", "biggest", "away", "crowd", "way", "room", "level", "shut0", "shut1", "hid")
WILD = 40
# The voxel data the cells are read from.
ROMFS = os.environ.get("VOXEL_ROMFS", "romfs/voxel")
# voxel_world.h VoxelVisualShape
SHAPES = {}


def shapes():
    text = open(os.path.join(PORT, "src/voxel/voxel_world.h"), encoding="utf-8").read()
    body = re.search(r"enum[^{]*\{([^}]*VOXEL_SHAPE_COUNT[^}]*)\}", text).group(1)
    body = re.sub(r"/\*.*?\*/", "", body, flags=re.S)
    for i, name in enumerate(n.split("=")[0].strip() for n in body.split(",")):
        if name:
            SHAPES[name.replace("VOXEL_SHAPE_", "")] = i


def flags():
    """Behaviours with encounters, and the surfable ones (metatile_behavior.c)."""
    text = open(os.path.join(vc.ROOT, "src/metatile_behavior.c"), encoding="utf-8").read()
    enc, surf = set(), set()
    for name, value in re.findall(r"\[(MB_\w+)\]\s*=\s*([^\n]*),", text):
        if name in MB:
            if "TILE_FLAG_HAS_ENCOUNTERS" in value:
                enc.add(MB[name])
            if "TILE_FLAG_SURFABLE" in value:
                surf.add(MB[name])
    return enc, surf


def compile_tools(stage):
    os.makedirs(BUILD, exist_ok=True)
    ev.build_dump()                 # its hostinc
    cells = os.path.join(BUILD, "voxel_stage_cells")
    srcs = ["tests/voxel_stage_cells.c"] + [s for s in ev.SOURCES if not s.startswith("tests/")]
    subprocess.run(["gcc", "-std=c99", "-O2", "-D_POSIX_C_SOURCE=200809L", "-I" + os.path.join(BUILD, "hostinc"),
                    "-Iinclude", "-Isrc/voxel", "-Itests", "-DPORT_LOG(...)=((void)0)", "-DCTR_VOXEL_LIGHTING=1",
                    "-DVOXEL_HOST_FILES"] + ['-D%s_PATH="%s/%s.bin"' % (d, ROMFS, f) for d, f in (
                        ("VOXEL_BUILDINGS", "buildings"), ("VOXEL_RELIEF", "relief"), ("VOXEL_REGIONS", "regions"),
                        ("SIGN_MASK", "signposts"))] + srcs + ["-lm", "-o", cells],
                   cwd=PORT, check=True)
    scan = os.path.join(BUILD, "voxel_stage_scan_%d" % os.getpid())
    subprocess.run(["gcc", "-std=gnu99", "-O2", "-Iinclude"] + (["-I" + stage] if stage else [])
                   + ["-Isrc/voxel", "tests/voxel_stage_scan.c", "-lm", "-o", scan], cwd=PORT, check=True)
    return cells, scan


def black_metatiles(entry, ids):
    """The metatiles that draw nothing but black (voxel_atlas.c VoidBits)."""
    art = vb.LayoutArt(entry["id"])
    out = set()
    for m in ids:
        px = art.cell_image(m).convert("RGB").tobytes()
        if not any(px):
            out.add(m)
    return out


def read_layout(job):
    """The layout's cells: (w, h, bytes of Cell a row after another)."""
    tool, entry, index, surf = job
    w, h = entry["width"], entry["height"]
    if entry["primary_tileset"] in ("0", "NULL") or entry["secondary_tileset"] in ("0", "NULL"):
        return entry["id"], None, False
    layout = vc.Layout(entry, EVENTS)
    indoor = entry["id"] not in EVENTS.outdoor
    n = w * h
    ids = [b & 0x3FF for b in layout.blocks[:n]]
    water = surf | {MB[k] for k in ("MB_PUDDLE", "MB_SHALLOW_WATER", "MB_HOT_SPRINGS", "MB_REFLECTION_UNDER_BRIDGE")
                    if k in MB}
    furniture = {MB[k] for k in ("MB_PC", "MB_SECRET_BASE_PC", "MB_PLAYER_ROOM_PC_ON", "MB_SECRET_BASE_REGISTER_PC",
                                 "MB_TELEVISION", "MB_CABLE_BOX_RESULTS_1") if k in MB}
    beh = [layout.attributes(m) & 0xFF for m in ids]
    shape = bytes(SHAPES["WATER"] if b in water else SHAPES["COUNTER"] if b == MB["MB_COUNTER"]
                  else SHAPES["FURNITURE"] if b in furniture else SHAPES["FLAT"] for b in beh)
    black = black_metatiles(entry, set(ids)) if indoor else set()
    general = entry["primary_tileset"] == "gTileset_General"
    head = struct.pack("<HHHH", index, w, h, (1 if indoor else 0) | (2 if general else 0)
                       | ev.TREE_TILESETS.get(entry["secondary_tileset"], 0) << 2)
    tmp = os.path.join(BUILD, "stagecells_%s" % entry["id"])
    with open(tmp + ".in", "wb") as f:
        f.write(head + struct.pack("<%dH" % n, *ids) + shape)
    r = subprocess.run([tool, tmp + ".in", tmp + ".out"], cwd=PORT)
    if r.returncode:
        raise SystemExit("voxel_stage_cells failed on " + entry["id"])
    data = open(tmp + ".out", "rb").read()
    os.remove(tmp + ".in")
    os.remove(tmp + ".out")
    cells = []
    for i in range(n):
        top, lift, deck, slope = struct.unpack_from("<fffI", data, 16 * i)
        b = beh[i]
        kind = GRASS if b in (MB["MB_TALL_GRASS"], MB["MB_LONG_GRASS"]) else SAND if b in (MB["MB_SAND"], MB["MB_DEEP_SAND"]) \
            else WATER if b in surf else PLAIN
        blocked = (layout.blocks[i] >> 10) & 3 != 0
        if ids[i] in black and top == 0.0:
            kind, blocked = VOID, True
        if b == MB["MB_BRIDGE_OVER_OCEAN"]:
            kind = WATER
        cells.append((kind, blocked, slope != 0, top, lift, b, ids[i], deck))
    border = struct.unpack("<4H", open(os.path.join(vc.ROOT, entry["border_filepath"]), "rb").read()[:8])
    if black_metatiles(entry, {b & 0x3FF for b in border}):
        return entry["id"], (w, h, cells), True
    return entry["id"], (w, h, cells), False


def battles(name, m, data, enc, surf, wild):
    """[(x, z, want0, want1, what)] of a map."""
    w, h, cells = data
    out = []

    def cell(x, z):
        return cells[z * w + x] if 0 <= x < w and 0 <= z < h else None

    spots = []
    if m["id"] in wild:
        land, water = wild[m["id"]]
        spots = [(x, z) for z in range(h) for x in range(w)
                 if (c := cell(x, z)) and not c[1] and c[5] in enc and (water if c[5] in surf else land)]
    for i in range(min(WILD, len(spots))):
        x, z = spots[(2 * i + 1) * len(spots) // (2 * min(WILD, len(spots)))]
        k = cell(x, z)[0]
        out.append((x, z, k, k, "wild", 0))
    path = os.path.join(vc.ROOT, "data/maps", name, "scripts.inc")
    script = open(path, encoding="utf-8").read() if os.path.exists(path) else ""
    blocks = dict(re.findall(r"^(\w+)::?\n(.*?)(?=^\w+::?\n|\Z)", script, re.S | re.M))
    for o in m.get("object_events") or []:
        body = blocks.get(o.get("script", ""), "")
        if o.get("trainer_type", "TRAINER_TYPE_NONE") == "TRAINER_TYPE_NONE" and "trainerbattle" not in body:
            continue
        for dx, dz in ((0, 1), (0, -1), (1, 0), (-1, 0)):
            x, z = o["x"] + dx, o["y"] + dz
            c, t = cell(x, z), cell(o["x"], o["y"])
            if c and t and not c[1]:
                out.append((x, z, c[0], t[0], "trainer", "trainerbattle_double" in body))
    for o in m.get("coord_events") or []:
        body = blocks.get(o.get("script", ""), "")
        c = cell(o["x"], o["y"])
        if "trainerbattle" in body and c and not c[1]:
            out.append((o["x"], o["y"], c[0], c[0], "trainer", "trainerbattle_double" in body))
    if re.search(r"^BattleFrontier_(Battle\w*(Room|Arena|Floor)|\w*BattleRoom\w*|BattlePike(Room|Three)\w*)|^BattlePyramidSquare", name):
        floor = [(x, z) for z in range(h) for x in range(w) if (c := cell(x, z)) and not c[1] and c[0] != VOID]
        for i in range(min(12, len(floor))):
            x, z = floor[(2 * i + 1) * len(floor) // (2 * min(12, len(floor)))]
            out.append((x, z, cell(x, z)[0], cell(x, z)[0], "frontier", 0))
    return out


def scan_map(job):
    tool, name, layout, outdoor, indoor, around, todo = job
    # Who is up on a bridge's deck and who is not see two worlds.
    w, _, cells = CELLS[layout]
    up = [cells[t[1] * w + t[0]][7] != 0.0 for t in todo]
    out = []
    for deck in (False, True):
        mine = [t for t, u in zip(todo, up) if u == deck]
        if mine:
            out += scan_level(tool, name, layout, outdoor, indoor, around, mine, deck)
    return out


def scan_level(tool, name, layout, outdoor, indoor, around, todo, deck):
    reach = 40 if outdoor else 20
    w, h, _ = CELLS[layout]
    x0, z0, W, H = -reach, -reach, w + 2 * reach, h + 2 * reach
    void = struct.pack("<BBBxffI", VOID, 1, 0, 0.0, 0.0, 0)
    border = struct.pack("<BBBxffI", PLAIN, 1, 0, 2.0, 0.0, 0)
    grid = [void if indoor or layout in BLACK_BORDER else border] * (W * H)
    for lay, ox, oz in around + [(layout, 0, 0)]:
        lw, lh, cells = CELLS[lay]
        for z in range(max(oz, z0), min(oz + lh, z0 + H)):
            for x in range(max(ox, x0), min(ox + lw, x0 + W)):
                k, b, s, top, lift, beh, tile, up = cells[(z - oz) * lw + x - ox]
                if deck and up:
                    k, top, lift = PLAIN, max(RAILING if b else 0.0, top - up), lift + up
                grid[(z - z0) * W + x - x0] = struct.pack("<BBBBffI", k, b, s, beh in (MB["MB_NORMAL"], MB["MB_CAVE"], MB["MB_INDOOR_ENCOUNTER"]), top, lift, tile)
    tmp = os.path.join(BUILD, "stagescan_%d_%s" % (os.getpid(), name))
    with open(tmp + ".in", "wb") as f:
        f.write(struct.pack("<4i", x0, z0, W, H) + b"".join(grid) + struct.pack("<I", len(todo)))
        for x, z, a, b, _, two in todo:
            f.write(struct.pack("<iiIII", x, z, PLAIN if deck else a, PLAIN if deck else b,
                                bool(two) | 2 * (layout in ROOMS) | ROOMS.get(layout, 0) << 8))
    subprocess.run([tool, tmp + ".in", tmp + ".out"], check=True)
    data = open(tmp + ".out", "rb").read()
    if KEEP: shutil.move(tmp + ".in", os.path.join(KEEP, name + ".in"))
    else: os.remove(tmp + ".in")
    os.remove(tmp + ".out")
    size = 4 * len(FIELDS)
    return [dict(zip(FIELDS, struct.unpack_from("<%df" % len(FIELDS), data, size * i)), map=name, indoor=not outdoor, px=t[0], pz=t[1],
                 what=t[4], deck=deck) for i, t in enumerate(todo)]


KEEP = os.environ.get("KEEP")
EVENTS = vc.MapEvents()
CELLS = {}
RAILING = 0.8  # voxel_battle.c, BATTLE_RAILING
BLACK_BORDER = set()  # the layouts with black past the edge
ROOMS = {}  # the layouts with a room of their own, and its crowd


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--stage")
    p.add_argument("--json")
    p.add_argument("--worst", type=int, default=30)
    p.add_argument("--maps", nargs="*")
    p.add_argument("--jobs", type=int, default=8)
    a = p.parse_args()
    shapes()
    enc, surf = flags()
    cells_tool, scan_tool = compile_tools(a.stage and os.path.abspath(a.stage))
    maps = {}
    root = os.path.join(vc.ROOT, "data/maps")
    for name in sorted(os.listdir(root)):
        path = os.path.join(root, name, "map.json")
        if os.path.exists(path):
            maps[name] = json.load(open(path, encoding="utf-8"))
    by_id = {m["id"]: (n, m) for n, m in maps.items()}
    wild = {}
    for group in json.load(open(os.path.join(vc.ROOT, "src/data/wild_encounters.json"), encoding="utf-8"))["wild_encounter_groups"]:
        for e in group["encounters"]:
            if "map" in e:
                wild[e["map"]] = ("land_mons" in e, "water_mons" in e)
    L = vl.layouts()
    for r in json.load(open(os.path.join(PORT, "assets/voxel/battle_rooms.json"), encoding="utf-8")):
        for name in [r["map"]] + r.get("also", []):
            if name == r["map"] or maps[name]["layout"] not in ROOMS:
                ROOMS[maps[name]["layout"]] = r.get("crowd", 15)
    with futures.ProcessPoolExecutor(a.jobs, multiprocessing.get_context("fork")) as pool:
        for lay, data, black in pool.map(read_layout, [(cells_tool, e, i + 1, surf) for i, e in enumerate(L) if e.get("id")],
                                  chunksize=8):
            if data:
                CELLS[lay] = data
            if black:
                BLACK_BORDER.add(lay)
    jobs = []
    for name, m in maps.items():
        if m["layout"] not in CELLS or a.maps and name not in a.maps:
            continue
        w, h = CELLS[m["layout"]][:2]
        around = []
        for c in m.get("connections") or []:
            if c["map"] not in by_id or by_id[c["map"]][1]["layout"] not in CELLS:
                continue
            lay = by_id[c["map"]][1]["layout"]
            cw, ch = CELLS[lay][:2]
            at = {"up": (c["offset"], -ch), "down": (c["offset"], h), "left": (-cw, c["offset"]),
                  "right": (w, c["offset"])}.get(c["direction"])
            if at:
                around.append((lay, *at))
        todo = battles(name, m, CELLS[m["layout"]], enc, surf, wild)
        if todo:
            jobs.append((scan_tool, name, m["layout"], m.get("map_type") in vc.OUTDOOR_MAP_TYPES,
                         m.get("map_type") in ("MAP_TYPE_INDOOR", "MAP_TYPE_SECRET_BASE"), around, todo))
    out = []
    with futures.ProcessPoolExecutor(a.jobs, multiprocessing.get_context("fork")) as pool:
        for r in pool.map(scan_map, jobs, chunksize=2):
            out += r
    os.remove(scan_tool)
    if a.json:
        json.dump(out, open(a.json, "w"))
    report(out, a.worst)


def fault(r):
    """How bad a shot is, for the list of the worst."""
    return 100 * max(r["feet0"], r["feet1"]) + max(0, r["near"] - 50) + 60 * r["black"] + 60 * (r["cover0"] + r["cover1"])


def report(out, worst):
    n = len(out)
    print("%d battles in %d maps" % (n, len({r["map"] for r in out})))

    def share(what, test):
        bad = [r for r in out if test(r)]
        print("  %5.1f%%  %4d maps  %s" % (100.0 * len(bad) / n, len({r["map"] for r in bad}), what))
    share("in a room made of its own tiles (not counted below)", lambda r: r["room"])
    out = [r for r in out if not r["room"]]
    n = len(out)
    for v in sorted({r["shot"] for r in out}):
        rows = [r for r in out if r["shot"] == v]
        print("  shot %d: %5.1f%%  near %.0f far %.0f front %.0f px a tile" % (
            v, 100.0 * len(rows) / n, max(r["near"] for r in rows), min(r["far"] for r in rows), max(r["front"] for r in rows)))
    share("over 50 px a tile at the near battler", lambda r: r["near"] > 50)
    share("something over 60 px a tile standing in the picture", lambda r: r["biggest"] > 60)
    share("a battler inside something", lambda r: max(r["feet0"], r["feet1"]) == 2)
    share("the battlers at two heights", lambda r: max(r["feet0"], r["feet1"]) == 1)
    share("a battler over nothing", lambda r: max(r["feet0"], r["feet1"]) == 3)
    share("over 15% of a side's picture covered", lambda r: max(r["cover0"], r["cover1"]) > 0.15)
    share("over 20% of the ground between the battlers broken", lambda r: r["way"] > 0.20)
    share("off the floor the player stands on", lambda r: r["level"])
    share("a battler whose feet are out of sight", lambda r: r["hid"])
    share("a battler on a shut cell", lambda r: r["shut0"] or r["shut1"])
    share("over 10% of the picture black", lambda r: r["black"] > 0.10)
    share("over 30% of the picture black", lambda r: r["black"] > 0.30)
    share("over 6 tiles from the player", lambda r: r["away"] > 6)
    print("  search: cells read %d mean, %d most; spots scored %d mean, %d most" % (
        sum(r["read"] for r in out) / n, max(r["read"] for r in out),
        sum(r["scored"] for r in out) / n, max(r["scored"] for r in out)))
    seen = set()
    for r in sorted(out, key=fault, reverse=True):
        if r["map"] in seen or len(seen) >= worst:
            continue
        seen.add(r["map"])
        print("  %-44s %3d,%-3d %-8s shot %d near %3.0f front %3.0f biggest %3.0f feet %d/%d cover %.2f/%.2f black %.2f" % (
            r["map"], r["px"], r["pz"], r["what"], r["shot"], r["near"], r["front"], r["biggest"], r["feet0"], r["feet1"],
            r["cover0"], r["cover1"], r["black"]))


if __name__ == "__main__":
    main()
