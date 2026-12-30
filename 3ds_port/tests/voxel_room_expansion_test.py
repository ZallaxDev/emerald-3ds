#!/usr/bin/env python3
"""Exact room expansion and furniture matching fixtures (no game assets)."""
import ast
import collections
from functools import lru_cache
from itertools import compress
import math
from pathlib import Path
import random

ROOT = Path(__file__).resolve().parents[1] / "scripts"
names = {"_inside", "_inside_grid", "_grid_points", "_flood", "_hex_lum",
         "_leave_connected", "_cell_drawn", "_loose_starts", "_exact_starts",
         "_drawn_at", "fill_hidden", "support_left", "commonest"}
tree = ast.parse((ROOT / "gen_voxel_buildings.py").read_text(encoding="utf-8"))
body = [n for n in tree.body if isinstance(n, ast.FunctionDef) and n.name in names]
assert {n.name for n in body} == names
exec(compile(ast.Module(body=body, type_ignores=[]), str(ROOT), "exec"), globals())


def old_leave(inside, rows, colours):
    """The original room-wide connected component search."""
    h, w = len(rows), len(rows[0])
    seen, left = set(), set()
    for y in range(h):
        for x in range(w):
            if (x, y) in seen or rows[y][x] not in colours:
                continue
            seen.add((x, y))
            part, todo = [], [(x, y)]
            while todo:
                px, py = todo.pop()
                part.append((px, py))
                for nx, ny in ((px + 1, py), (px - 1, py), (px, py + 1), (px, py - 1)):
                    if (0 <= nx < w and 0 <= ny < h and (nx, ny) not in seen
                            and rows[ny][nx] in colours):
                        seen.add((nx, ny))
                        todo.append((nx, ny))
            if any(not inside[yy][xx] for xx, yy in part):
                left.update((xx, yy) for xx, yy in part if inside[yy][xx])
    return left


def old_fill(pc, k, owner, pixels, walls):
    h, w = len(owner), len(owner[0])
    period = pc["fill"]
    out = {}
    for y in range(h):
        for x in range(w):
            o = owner[y][x]
            if o is None or o >= k or not _inside(pc["shape"], x, y):
                continue
            if period == "column":
                src = next(((x, yy) for d in range(1, h) for yy in (y-d, y+d)
                            if 0 <= yy < h and owner[yy][x] == k), None)
            else:
                src = next(((xx, y) for d in range(period, w, period) for xx in (x-d, x+d)
                            if 0 <= xx < w and owner[y][xx] in walls), None)
            if src:
                out[(x, y)] = pixels[src]
    return out


def test_rooms(rng):
    for w, h in ((1, 1), (11, 7), (64, 43)):
        for i in range(35):
            rows = [[rng.randrange(5) for _ in range(w)] for _ in range(h)]
            colours = set(rng.sample(range(5), rng.randrange(6)))
            # Sparse, disconnected, solid, hollow and real geometric masks.
            if i % 5 == 0:
                inside = [bytes([1] * w) for _ in range(h)]
            elif i % 5 == 1:
                inside = [bytes(x == w // 2 or y == h // 2 for x in range(w)) for y in range(h)]
            elif i % 5 == 2:
                inside = [bytes(rng.randrange(2) for _ in range(w)) for _ in range(h)]
            elif i % 5 == 3:
                inside = [bytes(row) for row in _inside_grid([(1, 1, w - 1, h - 1)], w, h)]
            else:
                inside = [bytes(row) for row in _inside_grid(
                    [("ellipse", w / 2, h / 2, max(1, w / 3), max(1, h / 3))], w, h)]
            assert _leave_connected(inside, rows, colours, w, h) == old_leave(inside, rows, colours)

            owner = [[rng.choice((None, -1, 0, 1, 2, 3)) for _ in range(w)] for _ in range(h)]
            shape = [(0, 0, w / 2, h), ("ellipse", w / 2, h / 2, max(1, w / 3), max(1, h / 3))]
            pixels = {(x, y): (x, y) for y in range(h) for x in range(w)}
            mask = [bytes(row) for row in _inside_grid(shape, w, h)]
            for period in ("column", 1, 4):
                pc = {"fill": period, "shape": shape}
                want = old_fill(pc, 2, owner, pixels, {2, 3})
                # Dict order is also material when later composing fill.
                assert list(fill_hidden(pc, 2, owner, pixels, {2, 3}).items()) == list(want.items())
                assert list(fill_hidden(pc, 2, owner, pixels, {2, 3}, inside=mask).items()) == list(want.items())


def old_support(k, s, grids, hexes, w, h, sibs=()):
    inside = {(x, y) for x, y in _grid_points(grids[k])}
    edge = {(x, y) for x, y in inside
            if any(n not in inside for n in ((x+1, y), (x-1, y), (x, y+1), (x, y-1)))}
    ours = collections.Counter(hexes[y][x] for x, y in inside)
    top = [[grids[s][y][x] and not grids[k][y][x] and not any(grids[j][y][x] for j in sibs)
            for x in range(w)] for y in range(h)]
    theirs = collections.Counter(hexes[y][x] for y in range(h) for x in range(w) if top[y][x])
    main = commonest(theirs)
    alike = {(x, y) for x, y in inside if hexes[y][x] in main
             and theirs[hexes[y][x]] > ours[hexes[y][x]] and _hex_lum(hexes[y][x]) >= 90}
    left = _flood(edge & alike, alike)
    if 2 * len(left) < len(inside):
        return left
    goes_on = set()
    for x, y in inside:
        c = hexes[y][x]
        if _hex_lum(c) < 90:
            continue
        for d in (2, 4, 6, 8):
            if any(0 <= xx < w and top[y][xx] and hexes[y][xx] == c for xx in (x-d, x+d)):
                goes_on.add((x, y))
                break
    left = _flood(edge & goes_on, goes_on)
    return left if 2 * len(left) < len(inside) else set()


def test_support(rng):
    w, h = 38, 26
    palette = ("333333", "aaaaaa", "ffffff", "aaaa00", "00aaaa")
    for _ in range(80):
        grids = []
        for k in range(4):
            x, y = rng.randrange(17), rng.randrange(11)
            grids.append([bytes(row) for row in _inside_grid(
                [(x, y, x + rng.randrange(1, 15), y + rng.randrange(1, 13))], w, h)])
        rows = [[rng.choice(palette) for _ in range(w)] for _ in range(h)]
        for sibs in ((), (2, 3)):
            assert support_left(0, 1, grids, rows, w, h, sibs) == old_support(
                0, 1, grids, rows, w, h, sibs)



def test_furniture(rng):
    palette = [rng.randbytes(32) for _ in range(10)]
    for _ in range(200):
        w, h = 12, 8
        grid = [[rng.choice(palette) for _ in range(w)] for _ in range(h)]
        # A common upper-left floor and rarer interior anchor.
        positions = collections.defaultdict(list)
        for y, row in enumerate(grid):
            for x, key in enumerate(row):
                positions[key].append((x, y))
        x, y = rng.randrange(w - 2), rng.randrange(h - 2)
        tile_grid = [row[x:x + 2] for row in grid[y:y + 2]]
        ai, aj = rng.randrange(2), rng.randrange(2)
        key = tile_grid[aj][ai]
        want = [(o, key[o:o+3]) for o in (0, 4, 8)]
        p = {"anchor": (ai, aj), "keys": tile_grid, "cells": {(ai, aj): want}}
        old = [(xx, yy) for xx, yy in positions[tile_grid[0][0]]
               if 0 <= xx <= w-2 and 0 <= yy <= h-2
               and all(grid[yy+j][xx:xx+2] == row for j, row in enumerate(tile_grid))]
        new = [(xx, yy) for xx, yy in _exact_starts(p, positions)
               if 0 <= xx <= w-2 and 0 <= yy <= h-2
               and all(grid[yy+j][xx:xx+2] == row for j, row in enumerate(tile_grid))]
        assert new == old
        index = {}
        assert _loose_starts(p, positions, index) == _loose_starts(p, positions)
        p["cells"][(ai, aj)] = [(0, b"bad")] + want[1:]
        assert _loose_starts(p, positions, index) == _loose_starts(p, positions)


if __name__ == "__main__":
    rng = random.Random(372)
    test_rooms(rng)
    test_furniture(rng)
    test_support(rng)
    print("PASS room leave connectivity, hidden fill order, support palette and furniture candidate order")
