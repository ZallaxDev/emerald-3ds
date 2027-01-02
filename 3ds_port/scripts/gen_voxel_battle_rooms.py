#!/usr/bin/env python3
"""The rooms 3D battles are fought in where no shot fits in the real one.

assets/voxel/battle_rooms.json says, for each cramped room, which cells of its
own map to cut: a plain square of floor, the row at the foot of a wall, and a
stretch of that wall between two pixel rows, so that no floor, roof or piece
of furniture gets in. A wall one tile high is stacked `repeat` rows high, as the
caves' own cliffs are. `pool` is rows of water between the floor and the wall,
the furthest first, and `foot` is then the shore. `also` names more maps of the
same tilesets, which then have the same metatiles; and `crowd` is the share of
the ground round the battlers, in hundredths, that has to be shut for the room
to be used (15, and far more in a cave, whose walls are its scenery). `line` is
the row of the screen the wall's foot is on: the further down, the nearer the
wall (36; a cave's, CAVE_LINE). `decor` is what the real room has in it, always
whole, in tiles from the picture's middle and from the wall: `wall`, [x,
foot_row, columns, at] a stretch of wall with something on it; `floor`, [x, z,
width, height, at, row] a piece of floor; and `props`, [x, z, at, row] the
voxel model whose top-left cell that is; or, of a map modelled as a mesh,
`pieces`, [x, z, width, height, at, row] what stands on those cells. This turns the cells into metatile
ids (voxel_room.h).
"""
import argparse
import json
import struct
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
HERE = Path(__file__).resolve().parents[1]
LINE, CAVE_LINE = 36, 70
ROWS, COLUMNS, POOL = 3, 4, 6  # ROOM_WALL_ROWS, ROOM_WALL_COLUMNS, ROOM_POOL_ROWS


def build(rooms, root=ROOT):
    layouts = {l["id"]: l for l in json.loads((root / "data/layouts/layouts.json").read_text())["layouts"] if "id" in l}
    out = {}
    for room in rooms:
        name = room["map"]
        layout = json.loads((root / "data/maps" / name / "map.json").read_text())["layout"]
        width, height = layouts[layout]["width"], layouts[layout]["height"]
        blocks = struct.unpack("<%dH" % (width * height),
                               (root / layouts[layout]["blockdata_filepath"]).read_bytes()[:width * height * 2])

        def cell(x, z):
            if not (0 <= x < width and 0 <= z < height):
                raise SystemExit(f"{name}: no cell {x},{z}")
            return blocks[z * width + x] & 0x3FF

        def solid(x, z):
            return blocks[z * width + x] >> 10 & 3

        for what in ("floor", "foot"):
            if solid(*room[what]):
                raise SystemExit(f"{name}: its {what} {room[what]} is not walked on")
        if layout in out:
            raise SystemExit(f"{name}: a second room for {layout}")
        wall, rows, top, bottom, columns = room.get("wall"), [], 0, 0, 0
        if wall:
            top, bottom, columns = wall["top"], wall["bottom"], wall["columns"]
            if not (0 <= bottom < top <= ROWS * 16 and 0 < columns <= COLUMNS):
                raise SystemExit(f"{name}: a wall of {columns} columns from {bottom} to {top} px")
            rows = [[cell(wall["x"] + x, wall["foot_row"] - 1 - y) for x in range(columns)]
                    for y in range((top + 15) // 16 // wall.get("repeat", 1))] * wall.get("repeat", 1)
        pool = [cell(*at) for at in room.get("pool", [])]
        if len(pool) > POOL or pool and not wall:
            raise SystemExit(f"{name}: a pool of {len(pool)} rows")
        decor, spots = room.get("decor", {}), {}
        for x, foot, count, at in decor.get("wall", []):
            for row in range(len(rows)):
                for i in range(count):
                    spots[at + i, -1 - row] = cell(x + i, foot - 1 - row)
        for x, z, w, h, at, row in decor.get("floor", []):
            for i in range(w * h):
                if solid(x + i % w, z + i // w) and [x, z] not in decor.get("solid", []):
                    raise SystemExit(f"{name}: {x + i % w},{z + i // w} is not floor")
                spots[at + i % w, row + i // w] = cell(x + i % w, z + i // w)
        props = [(x, z, at, row, 0, 0) for x, z, at, row in decor.get("props", [])]
        props += [(x, z, at, row, w, h) for x, z, w, h, at, row in decor.get("pieces", [])]
        cave = room.get("crowd", 15) > 50
        art = "%d, %d, %d, %d, {%s}, %d, %d, %d, {%s}, %d, %s, %d, %d, %s, %s" % (
            room.get("crowd", 15), cell(*room["floor"]), cell(*room["foot"]), len(pool),
            ", ".join(map(str, pool)) or "0", columns, bottom, top,
            ", ".join("{%s}" % ", ".join(map(str, row)) for row in rows) or "{0}",
            room.get("line", CAVE_LINE if cave else LINE), "true" if cave else "false", len(spots), len(props),
            "(const RoomSpot[]){%s}" % ", ".join("{%d, %d, %d}" % (*k, v) for k, v in sorted(spots.items())) if spots else "0",
            "(const RoomProp[]){%s}" % ", ".join("{%d, %d, %d, %d, %d, %d}" % p for p in props) if props else "0")
        for other in [name] + room.get("also", []):
            theirs = json.loads((root / "data/maps" / other / "map.json").read_text())["layout"]
            if any(layouts[theirs][k] != layouts[layout][k] for k in ("primary_tileset", "secondary_tileset")):
                raise SystemExit(f"{other}: not the tilesets of {name}")
            if theirs in out and other != name:
                continue
            out[theirs] = "{%s, %s}, // %s" % (theirs, art, other)
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rooms", type=Path, default=HERE / "assets/voxel/battle_rooms.json")
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    rows = build(json.loads(args.rooms.read_text()))
    args.output.write_text("/* By scripts/gen_voxel_battle_rooms.py. */\n" + "\n".join(rows.values()) + "\n")


if __name__ == "__main__":
    main()
