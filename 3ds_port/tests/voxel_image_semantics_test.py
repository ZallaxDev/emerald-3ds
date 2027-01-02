#!/usr/bin/env python3
"""Pixel-for-pixel regression tests for voxel image construction and proofs.

Extract the production functions directly from source so this synthetic suite
does not need a bootstrapped pokeemerald ROM, graphics, or devkitARM.
"""
import ast
import math
from itertools import compress
import random
import re
import sys
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[1] / "scripts"


def function(filename, name, namespace):
    path = ROOT / filename
    tree = ast.parse(path.read_text(encoding="utf-8"), str(path))
    node = next(x for x in tree.body
                if isinstance(x, ast.FunctionDef) and x.name == name)
    exec(compile(ast.Module(body=[node], type_ignores=[]), str(path), "exec"),
         namespace)
    return namespace[name]


def class_methods(filename, class_name, methods, namespace):
    path = ROOT / filename
    tree = ast.parse(path.read_text(encoding="utf-8"), str(path))
    node = next(x for x in tree.body
                if isinstance(x, ast.ClassDef) and x.name == class_name)
    body = [x for x in node.body
            if isinstance(x, ast.FunctionDef) and x.name in methods]
    for fn in body:
        exec(compile(ast.Module(body=[fn], type_ignores=[]), str(path), "exec"),
             namespace)
    return [namespace[x] for x in methods]


def old_cell_image(self, m, layers):
    image = Image.new("RGBA", (16, 16), (0, 0, 0, 255))
    px = image.load()
    low, high = self.subtiles(m, 0), self.subtiles(m, 1)
    for q in range(4):
        for k in range(64):
            x = (q & 1) * 8 + k % 8
            y = (q >> 1) * 8 + k // 8
            rgb1, i1 = high[q][k]
            px[x, y] = (rgb1 if i1 and 1 in layers else low[q][k][0]) + (255,)
    return image


def old_building_art(self, x0, y0, w, h, ground, cells=None, ground_px=None,
                     upper=False, swap=None):
    image = Image.new("RGBA", (w * 16, h * 16), (0, 0, 0, 0))
    px = image.load()
    for cy in range(h):
        for cx in range(w):
            if cells is not None and (cx, cy) not in cells:
                continue
            m = self.metatile(x0 + cx, y0 + cy)
            if swap:
                m = swap.get(m, m)
            low, high = self.subtiles(m, 0), self.subtiles(m, 1)
            for q in range(4):
                is_ground = tuple(rgb for rgb, _ in low[q]) in ground
                for k in range(64):
                    lx, ly = (q & 1) * 8 + k % 8, (q >> 1) * 8 + k // 8
                    x, y = cx * 16 + lx, cy * 16 + ly
                    rgb1, i1 = high[q][k]
                    rgb0, _ = low[q][k]
                    if i1:
                        px[x, y] = rgb1 + (255,)
                    elif upper:
                        continue
                    elif not is_ground:
                        if ground_px and any(g[ly][lx] == rgb0 for g in ground_px):
                            continue
                        px[x, y] = rgb0 + (255,)
    return image


class FakeArt:
    def __init__(self, rng):
        palette = [(0, 0, 0), (23, 44, 65), (88, 99, 121),
                   (124, 16, 98), (255, 255, 255)]
        self.parts = {}
        for m in range(4):
            for layer in (0, 1):
                self.parts[m, layer] = [
                    [(palette[rng.randrange(len(palette))],
                      rng.choice([0, 0, 0, 1, 2, 3, 8, 15]))
                     for _ in range(64)] for _ in range(4)
                ]

    def metatile(self, x, y):
        return (x + y * 7) % 4

    def subtiles(self, m, layer):
        return self.parts[m, layer]


class OldRaster:
    def __init__(self, w, h, bg=(40, 44, 60)):
        self.w, self.h = w, h
        self.color = [bg] * (w * h)
        self.depth = [-1e30] * (w * h)
        self.owner = [None] * (w * h)

    def draw(self, verts, tex, shade, owner=None):
        (x0, y0, d0, w0, u0, v0), (x1, y1, d1, w1, u1, v1), (x2, y2, d2, w2, u2, v2) = verts
        area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0)
        if abs(area) < 1e-9:
            return
        minx = max(0, int(math.floor(min(x0, x1, x2))))
        maxx = min(self.w - 1, int(math.ceil(max(x0, x1, x2))))
        miny = max(0, int(math.floor(min(y0, y1, y2))))
        maxy = min(self.h - 1, int(math.ceil(max(y0, y1, y2))))
        tw, th = tex.size
        tpx = tex.load()
        inv = 1.0 / area
        for py in range(miny, maxy + 1):
            cy = py + 0.5
            for px_ in range(minx, maxx + 1):
                cx = px_ + 0.5
                a = ((x1 - cx) * (y2 - cy) - (x2 - cx) * (y1 - cy)) * inv
                b = ((x2 - cx) * (y0 - cy) - (x0 - cx) * (y2 - cy)) * inv
                c = 1.0 - a - b
                if a < -1e-7 or b < -1e-7 or c < -1e-7:
                    continue
                d = a * d0 + b * d1 + c * d2
                idx = py * self.w + px_
                if d <= self.depth[idx]:
                    continue
                iw = a * w0 + b * w1 + c * w2
                u = (a * u0 + b * u1 + c * u2) / iw
                v = (a * v0 + b * v1 + c * v2) / iw
                tu = int(math.floor(u))
                tv = int(math.floor(v))
                if tu < 0 or tv < 0 or tu >= tw or tv >= th:
                    continue
                r, g, bb, al = tpx[tu, tv]
                if al < 128:
                    continue
                self.depth[idx] = d
                self.owner[idx] = owner
                self.color[idx] = (int(r * shade), int(g * shade), int(bb * shade))


def old_differences(ras, apx, regions, M, dpx=None):
    wrong = missing = extra = 0
    for region in regions:
        rx0, ry0, rx1, ry1 = region[:4]
        behind = len(region) > 4 and region[4]
        for y in range(ry0, ry1):
            for x in range(rx0, rx1):
                r, g, b, a = apx[x, y]
                idx = (y + M) * ras.w + x + M
                got = ras.owner[idx]
                col = ras.color[idx]
                if a >= 128:
                    if got is None:
                        missing += 1
                        if dpx is not None:
                            dpx[x + M, y + M] = (255, 0, 255)
                    elif col != (r, g, b):
                        wrong += 1
                        if dpx is not None:
                            dpx[x + M, y + M] = (255, 0, 0)
                    elif dpx is not None:
                        dpx[x + M, y + M] = (r, g, b)
                elif got is not None and not behind:
                    extra += 1
                    if dpx is not None:
                        dpx[x + M, y + M] = (0, 255, 255)
    return wrong, missing, extra


def old_under(owners, ground, opened, art, y, x):
    found = []
    for step in (-1, 1):
        xx = x
        while 0 <= xx < len(owners) and owners[xx] is not None:
            xx += step
        if not (0 <= xx < len(owners)) or ground[xx] or opened[xx]:
            return None
        found.append(art[xx, y])
    return found[0] if found[0] == found[1] else None


def old_rim_gaps(kind, W, H, reach=4):
    out = set()
    for y in range(H):
        row = kind[y]
        for x in range(W):
            if row[x] not in (1, 0):
                continue
            for dx, dy in ((1, 0), (0, 1), (1, 1), (1, -1)):
                if (any(0 <= x - k * dx < W and 0 <= y - k * dy < H
                        and kind[y - k * dy][x - k * dx] == 4
                        for k in range(1, reach + 1))
                        and any(0 <= x + k * dx < W and 0 <= y + k * dy < H
                                and kind[y + k * dy][x + k * dx] == 4
                                for k in range(1, reach + 1))):
                    out.add((x, y))
                    break
    return out


def oldwrapped(region, kind, side, south, W, H):
    """{region: [(high end, low end)]} of faces with the same region at both
    ends: down a column (a south face: its top and its foot), along a row (a
    band turned west or east: its high edge and its low one), and of rims
    with the same top both sides."""
    out = {}
    for x in range(W):
        y = 0
        while y < H:
            if kind[y][x] != FACE:
                y += 1
                continue
            y0 = y
            while y < H and kind[y][x] == FACE:
                y += 1
            if (y0 and y < H and y - y0 >= WRAP_DROP and region[y][x] >= 0
                    and region[y0 - 1][x] == region[y][x]
                    and sum((x // 16, j // 16) in south for j in range(y0, y)) * 2 > y - y0):
                # (a south face drawn as one: down a band a column crosses
                # its diagonal, and a band's tip is drawn in a tile of its own)
                out.setdefault(region[y][x], []).append(((x, y0 - 1), (x, y)))
    # a rim with top on both sides of it, down a column: the edge of the
    # terrace in front drawn over the one behind, which it stands above
    for x in range(W):
        y = 0
        while y < H:
            if kind[y][x] != RIM:
                y += 1
                continue
            y0 = y
            while y < H and kind[y][x] == RIM:
                y += 1
            # (top a few pixels deep each side: not the pocket inside a scallop)
            r = region[y][x] if y < H else -1
            if (r >= 0 and y0 >= WRAP_DEEP and y + WRAP_DEEP <= H
                    and all(kind[y0 - k][x] == TOP and region[y0 - k][x] == r for k in range(1, WRAP_DEEP + 1))
                    and all(kind[y + k][x] == TOP and region[y + k][x] == r for k in range(WRAP_DEEP))):
                out.setdefault(r, []).append(((x, y), (x, y0 - 1)))
    for y in range(H):
        row = kind[y]
        x = 0
        while x < W:
            if row[x] != FACE:
                x += 1
                continue
            x0 = x
            while x < W and row[x] == FACE:
                x += 1
            if (x0 and x < W and x - x0 >= WRAP_DROP and region[y][x] >= 0
                    and region[y][x0 - 1] == region[y][x]
                    and side[y // 16][x0 // 16] and side[y // 16][(x - 1) // 16]):
                # the high edge first: a band turned west (+1) rises to the east
                hi, lo = ((x, y), (x0 - 1, y)) if side[y // 16][x0 // 16] > 0 else ((x0 - 1, y), (x, y))
                out.setdefault(region[y][x], []).append((hi, lo))
    return out


def oldraise_pits(h):
    """A boulder standing in open ground, as a mound and not a pit.

    Every rock cell of a drawn solve hangs a level under the ground it hangs
    from. A boulder with ground on every side (Route 120's, among its ponds)
    has nothing to hang over, so its lattice dipped a level into the ground:
    the rock sat sunk in a hole, and past the hole's back rim the camera saw
    the clear colour. A dip closed all round by ground at one level, two cells
    across at most and exactly a level deep, is mirrored up - the shape a
    rock at sea is given. Larger dips are something else (Mt Chimney's ash
    pile raised is a spike) and stay. Returns how many were raised.
    """
    LH, LW = len(h), len(h[0])
    span = 2 * PER_CELL
    raised = 0
    done = [[False] * LW for _ in range(LH)]
    for j0 in range(1, LH - 1):
        for i0 in range(1, LW - 1):
            if done[j0][i0]:
                continue
            # the rim's level: the highest of the points round this one
            rim = max(h[j0 + b][i0 + a] for a in (-1, 0, 1) for b in (-1, 0, 1))
            if h[j0][i0] >= rim - 0.5:
                continue
            body, stack, ok = [(i0, j0)], [(i0, j0)], True
            seen = {(i0, j0)}
            lo_i = hi_i = i0
            lo_j = hi_j = j0
            while stack and ok:
                i, j = stack.pop()
                for a in (-1, 0, 1):
                    for b in (-1, 0, 1):
                        q = (i + a, j + b)
                        if q in seen:
                            continue
                        if not (0 <= q[0] < LW and 0 <= q[1] < LH):
                            ok = False
                            break
                        v = h[q[1]][q[0]]
                        if v < rim - 0.5:
                            seen.add(q)
                            body.append(q)
                            stack.append(q)
                            lo_i, hi_i = min(lo_i, q[0]), max(hi_i, q[0])
                            lo_j, hi_j = min(lo_j, q[1]), max(hi_j, q[1])
                            if hi_i - lo_i >= span or hi_j - lo_j >= span:
                                ok = False
                                break
                        elif abs(v - rim) > 0.5:
                            ok = False      # the rim is not one level: a terrace's edge
                            break
                    if not ok:
                        break
            if not ok:
                continue
            for (i, j) in body:
                done[j][i] = True
            if abs(min(h[j][i] for (i, j) in body) - (rim - LEVEL)) > 0.5:
                continue
            for (i, j) in body:
                h[j][i] = 2 * rim - h[j][i]
            raised += 1
    return raised


def check_geometry_hotspots(rng):
    inside = function("gen_voxel_buildings.py", "_inside", {})
    shape_grid = function("gen_voxel_buildings.py", "_inside_grid", {"math": math, "_inside": inside})
    for W, H in ((1, 1), (16, 17), (63, 41)):
        shapes = [[], [(0, 0, W, H)], [("ellipse", W / 2, H / 2, 3, 4)],
                  [[(0, 0), (7, 2), (3, 9)], (10, 5, 14, 12)],
                  [(math.nextafter(.5, 1), -.5, math.nextafter(3.5, 4), H - .5)]]
        for _ in range(30):
            shapes.append([tuple(rng.randrange(-8, 2 * max(W, H)) / 4 for _ in range(4))
                           for _ in range(rng.randrange(1, 5))])
        for shape in shapes:
            expected = [[inside(shape, x, y) for x in range(W)] for y in range(H)]
            assert shape_grid(shape, W, H) == expected, (W, H, shape)
    points = function("gen_voxel_buildings.py", "_grid_points", {"compress": compress})
    for w, h in ((1, 1), (16, 17), (129, 37), (256, 128)):
        for density in (0, .01, .10, .25, .5, 1):
            rows = [bytes(int(rng.random() < density) for x in range(w)) for y in range(h)]
            expected = [(x, y) for y in range(h) for x in range(w) if rows[y][x]]
            assert list(points(rows)) == expected
            assert list(points([list(row) for row in rows])) == expected
    assert list(points([b"\x00\x00\x00\x02", b"", [False, True]])) == [(3, 0), (1, 2)]

    gaps = function("gen_voxel_relief.py", "_rim_gaps", {"TOP": 1, "GROUND": 0, "RIM": 4})
    for w, h in ((1, 1), (1, 13), (17, 1), (13, 17), (40, 35), (127, 77)):
        for reach in (0, 1, 2, 4, 8):
            for _ in range(5):
                kind = [[rng.randrange(7) for x in range(w)] for y in range(h)]
                expected = old_rim_gaps(kind, w, h, reach)
                got = gaps(kind, w, h, reach)
                assert got == expected, (w, h, reach)
                assert list(got) == list(expected), "changed deterministic set traversal"

    constants = {"FACE": 2, "RIM": 4, "TOP": 1, "WRAP_DROP": 3, "WRAP_DEEP": 2,
                 "_ROW_FACES": re.compile(b"\x02+"), "_ROW_RIMS": re.compile(b"\x04+")}
    globals().update({k: v for k, v in constants.items() if not k.startswith("_")})
    wrapped = function("gen_voxel_relief.py", "_wrapped", constants)
    for W, H in ((16, 16), (32, 48), (64, 32)):
        for _ in range(10):
            kind = [[rng.choices(range(7), weights=(20, 30, 30, 2, 12, 2, 4))[0]
                     for x in range(W)] for y in range(H)]
            regions = [[rng.randrange(-1, 3) for x in range(W)] for y in range(H)]
            side = [[rng.choice((-1, 0, 1)) for _ in range(W // 16)] for _ in range(H // 16)]
            south = {(x, y) for y in range(H // 16) for x in range(W // 16) if rng.random() < .5}
            expected = oldwrapped(regions, kind, side, south, W, H)
            actual = wrapped(regions, kind, side, south, W, H)
            assert list(actual.items()) == list(expected.items())

    globals().update({"PER_CELL": 4, "LEVEL": 16})
    pits = function("gen_voxel_relief.py", "raise_pits", {"PER_CELL": 4, "LEVEL": 16})
    for _ in range(30):
        original = [[rng.choice((0.0, 0.0, 0.0, -16.0, 16.0)) for _ in range(22)] for _ in range(16)]
        a, b = [row[:] for row in original], [row[:] for row in original]
        assert oldraise_pits(a) == pits(b)
        assert a == b

    # A closed, level-deep dip should actually be raised, not just skipped.
    a = [[0.0] * 20 for _ in range(20)]
    for j in range(6, 10):
        a[j][6:10] = [-16.0] * 4
    b = [row[:] for row in a]
    assert oldraise_pits(a) == pits(b) == 1
    assert a == b and all(b[j][i] == 16.0 for j in range(6, 10) for i in range(6, 10))

    cell = function("gen_voxel_relief.py", "cell_grid", {"PER_CELL": 4})
    for kind in (list, tuple):
        h = [kind(rng.randrange(-256, 256) / 2 for _ in range(33)) for _ in range(21)]
        for y in range(5):
            for x in range(8):
                expected = [[h[y * 4 + j][x * 4 + i] for i in range(5)] for j in range(5)]
                assert cell(h, x, y) == expected


def main():
    rng = random.Random(3032026)
    check_geometry_hotspots(random.Random(71492))
    namespace = {"Image": Image, "math": math}
    art_fn, cell_fn = class_methods(
        "voxel_building.py", "LayoutArt",
        ["building_art", "_cell_image"], namespace)
    fake = FakeArt(rng)
    for m in range(4):
        for layers in ((0,), (0, 1), (1,), ()):
            got = cell_fn(fake, m, layers)
            expected = old_cell_image(fake, m, layers)
            assert got.mode == expected.mode and got.tobytes() == expected.tobytes(), (
                "cell image", m, layers)
    grounds = {tuple(rgb for rgb, _ in fake.subtiles(0, 0)[0])}
    grids = [
        [[rng.choice([(0, 0, 0), (23, 44, 65), (88, 99, 121), (255, 255, 255)])
          for x in range(16)] for y in range(16)]
        for _ in range(3)]
    for _ in range(100):
        w, h = rng.randrange(1, 5), rng.randrange(1, 5)
        cells = (None if rng.random() < .33 else
                 {(x, y) for x in range(w) for y in range(h) if rng.random() < .6})
        ground_px = rng.choice((None, [], grids[:1], grids[:2], grids))
        swap = rng.choice((None, {1: 2, 3: 0}))
        opts = dict(cells=cells, ground_px=ground_px, upper=bool(rng.getrandbits(1)),
                    swap=swap)
        got = art_fn(fake, 0, 0, w, h, grounds, **opts)
        expected = old_building_art(fake, 0, 0, w, h, grounds, **opts)
        assert got.tobytes() == expected.tobytes(), ("building art", w, h, opts)

    compare = function("voxel_building.py", "_ortho_differences", namespace)
    path = ROOT / "voxel_building.py"
    tree = ast.parse(path.read_text(encoding="utf-8"), str(path))
    cls = next(x for x in tree.body if isinstance(x, ast.ClassDef) and x.name == "Raster")
    exec(compile(ast.Module(body=[cls], type_ignores=[]), str(path), "exec"), namespace)
    Raster = namespace["Raster"]
    for case in range(15):
        w, h, margin = 27, 23, 4
        target = Raster(w + 2 * margin, h + margin)
        expected = OldRaster(w + 2 * margin, h + margin)
        tex = Image.frombytes("RGBA", (20, 20), rng.randbytes(1600))
        for tri in range(45):
            verts = [(
                rng.uniform(-10, 40), rng.uniform(-10, 30),
                rng.uniform(-2, 12), 1.0,
                rng.uniform(0, 19), rng.uniform(0, 19)) for _ in range(3)]
            if tri == 0:
                verts[1] = verts[0]  # degenerate triangle
            shade = rng.choice([0.0, .66, .72, .9, 1.0, 1.2])
            target.draw(verts, tex, shade, f"triangle-{tri}")
            expected.draw(verts, tex, shade, f"triangle-{tri}")
        assert target.color == expected.color, ("raster colors", case)
        assert target.depth == expected.depth, ("raster depth", case)
        assert target.owner == expected.owner, ("raster owners", case)

        art = Image.frombytes("RGBA", (w, h), rng.randbytes(w * h * 4))
        regions = [(0, 0, w, h), (2, 2, w - 3, h - 3, True)]
        diff1 = Image.new("RGB", (target.w, target.h), (4, 5, 6))
        diff2 = diff1.copy()
        got = compare(target, art.load(), regions, margin, diff1.load())
        want = old_differences(expected, art.load(), regions, margin, diff2.load())
        assert got == want and diff1.tobytes() == diff2.tobytes(), (
            "proof comparison", case)

    under = function("gen_voxel_buildings.py", "_row_under_colours", namespace)
    width, height = 91, 6
    image = Image.frombytes("RGBA", (width, height), rng.randbytes(width * height * 4))
    art = image.load()
    for y in range(height):
        owners = [rng.choice([None, None, 0, 1, -1]) for _ in range(width)]
        ground = [rng.random() < .1 for _ in range(width)]
        opened = [rng.random() < .07 for _ in range(width)]
        got = under(owners, ground, opened, art, y)
        want = [old_under(owners, ground, opened, art, y, x)
                for x in range(width)]
        assert all(w is None or g == w for g, w in zip(got, want)), ("under-floor mark", y)
    # a rug of two colours by cells of 16, a chair's shadow on it, the bare
    # floor past it: under the furniture the rug goes on with its pattern
    row = [(9 if x % 16 < 5 else 7, 0, 0, 255) for x in range(64)]
    art = Image.new("RGBA", (64, 1))
    for x, colour in enumerate(row):
        art.putpixel((x, 0), (3, 0, 0, 255) if x == 30 else colour)
    owners = [0 if 18 <= x < 30 else None for x in range(64)]
    bare = [x >= 50 for x in range(64)]
    got = under(owners, bare, [False] * 64, art.load(), 0)
    assert got[18:30] == row[18:30], "a patterned rug under furniture"
    assert got[30:] == [None if x >= 50 else art.getpixel((x, 0)) for x in range(30, 64)]
    owners[17:30] = [0] * 13
    got = under(owners, [x < 17 for x in range(64)], [False] * 64, art.load(), 0)
    assert got[17:30] == [None] * 13, "bare floor on one side"

    print("PASS image composition, raster depth/pixels, exact/behind comparisons, and cached floor marks")


if __name__ == "__main__":
    main()
