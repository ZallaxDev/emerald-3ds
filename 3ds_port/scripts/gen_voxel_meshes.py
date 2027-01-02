#!/usr/bin/env python3
"""Maps modelled by hand as a mesh (Blender) -> romfs/voxel/meshes.bin.

A map listed here is drawn from its own mesh instead of its relief: the relief
still gives every cell its height (where the player stands, the camera, the
light), the mesh is only what is seen. Docs: assets/voxel/meshes/README.md.

Input: assets/voxel/meshes/<LAYOUT_ID>.obj, written by Blender's OBJ export
(scripts/blender_mesh_export.py) with its axes as Blender has them: x east,
y north, z up, one unit a tile (16 px). Each face's material says how it is
textured:

  art      the map's own drawing, by the GBA's projection: a point (x, h, z)
           (engine space: z south, h up) shows the drawing's pixel
           (16 x, 16 (z - h)) - whatever the model's shape, it is the drawing
           at 45 degrees. Its UVs are ignored.
  art_whileXXX, art_unlessXXX
           art that is there only while its cell holds metatile 0xXXX, or only
           while it does not: what a script changes with setmetatile (the
           stairs of Sootopolis's gym over the ice before them). On the
           console every art face shows what its cell holds at the moment.
  art_bareXXX
           art that shows metatile 0xXXX, the clean floor, where a model stands
           on its cell (a gym's statue) instead of that model's own drawing.
  tXXX     metatile 0xXXX repeated: the face's UVs count tiles (one unit a
           metatile), for what the drawing never shows (side walls, under a
           bridge).
  tXXX_lit the same with no shade of its own: a face beside the drawing's own
           that must match it (what a wall goes on as behind a ladder).
  any of them + _upN
           stands upright on ground N px high (a multiple of 8, to 240), as
           the models of furniture do, instead of leaning with the ground.

Every face is cut along the tile grid of its texture, since the console's
atlas holds each metatile once and cannot repeat it inside a triangle. The
pieces are triangles in the engine's unleaned space (the builder leans them as
it leans the relief), each tied to the cell of the drawing it shows, so the
chunk that owns that cell draws it.

Format (little endian):
  "VXM2" u16 layouts u16 0
  per layout, 16 bytes: u16 layoutId (1-based, as gMapLayouts) u16 width
      u16 height u16 0 u32 index offset u32 triangles offset
  index: width*height+1 u32, the first triangle of each cell (row major)
  triangle, 28 bytes: 3 x (s16 x, y, z) in 1/16 px from the map's corner
      (y up from its base, z south), 3 x (u8 s, t) inside the metatile
      (15 a px, 0..240, from its top left: a whole px is exact, so a
      straight line of the drawing stays straight), u16 metatile, u8 shade (255 = 1.0),
      u8 flags (bit 0: drawn by the drawing; with it, bit 1: there only while
      its cell holds `metatile`, bit 2: only while it does not,
      both: always, and `metatile` is the floor under a model standing there; bits 3-7: 0
      leans with the ground, n upright on ground (n - 1) * 8 px high)
"""
import argparse
import glob
import math
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PORT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import voxel_relief_fixes as vrf  # noqa: E402

MESH_DIR = os.path.join(PORT, "assets", "voxel", "meshes")
EPS = 1e-6
DRAWN, WHILE, UNLESS, BARE = 1, 2, 4, 6     # voxel_relief.h VOXEL_MESH_*
CONDITION = re.compile(r"art_(while|unless|bare)([0-9a-f]{3})(\.|$)")
UPRIGHT = re.compile(r"_up(\d+)(?=\.|$)")

# Shades of the faces the drawing does not paint, by where they face; the
# drawn ones carry their own light (1.0), as the relief's do.
SHADE_TOP, SHADE_SOUTH, SHADE_WEST, SHADE_EAST, SHADE_NORTH = 1.0, 0.85, 0.8, 0.7, 0.6


def read_obj(path):
    vs, vts, faces = [], [], []
    mat = None
    with open(path) as f:
        for line in f:
            p = line.split()
            if not p:
                continue
            if p[0] == "v":
                bx, by, bz = map(float, p[1:4])
                vs.append((bx, bz, -by))          # engine: x east, y up, z south
            elif p[0] == "vt":
                vts.append((float(p[1]), float(p[2])))
            elif p[0] == "usemtl":
                mat = p[1]
            elif p[0] == "f":
                idx = []
                for t in p[1:]:
                    a = t.split("/")
                    vi = int(a[0])
                    ti = int(a[1]) if len(a) > 1 and a[1] else 0
                    idx.append((vi - 1 if vi > 0 else len(vs) + vi,
                                (ti - 1 if ti > 0 else len(vts) + ti) if ti else None))
                faces.append((mat, idx))
    return vs, vts, faces


def clip(poly, k, axis, keep_greater):
    """poly: list of (pos3, (a, b)); keep the side of param[axis] = k"""
    out = []
    n = len(poly)
    for i in range(n):
        p, q = poly[i], poly[(i + 1) % n]
        dp = p[1][axis] - k
        dq = q[1][axis] - k
        ip = dp >= -EPS if keep_greater else dp <= EPS
        iq = dq >= -EPS if keep_greater else dq <= EPS
        if ip:
            out.append(p)
        if ip != iq:
            t = dp / (dp - dq)
            pos = tuple(p[0][j] + (q[0][j] - p[0][j]) * t for j in range(3))
            par = tuple(p[1][j] + (q[1][j] - p[1][j]) * t for j in range(2))
            par = tuple(float(k) if j == axis else par[j] for j in range(2))
            out.append((pos, par))
    return out


def grid_pieces(poly):
    """cut a convex polygon at every integer of both parameters"""
    a = [v[1][0] for v in poly]
    b = [v[1][1] for v in poly]
    pieces = []
    for ka in range(math.floor(min(a) + EPS), math.ceil(max(a) - EPS)):
        sa = clip(clip(poly, ka, 0, True), ka + 1, 0, False)
        if len(sa) < 3:
            continue
        bb = [v[1][1] for v in sa]
        for kb in range(math.floor(min(bb) + EPS), math.ceil(max(bb) - EPS)):
            sb = clip(clip(sa, kb, 1, True), kb + 1, 1, False)
            if len(sb) >= 3:
                pieces.append((ka, kb, sb))
    return pieces


def normal(p0, p1, p2):
    ux, uy, uz = (p1[i] - p0[i] for i in range(3))
    vx, vy, vz = (p2[i] - p0[i] for i in range(3))
    n = (uy * vz - uz * vy, uz * vx - ux * vz, ux * vy - uy * vx)
    m = math.sqrt(sum(c * c for c in n))
    return (n[0] / m, n[1] / m, n[2] / m) if m > 1e-9 else None


def shade_of(n):
    x, y, z = n
    if y > 0.7:
        return SHADE_TOP
    if abs(x) >= abs(z):
        return SHADE_EAST if x > 0 else SHADE_WEST
    return SHADE_SOUTH if z > 0 else SHADE_NORTH


UNIT = 256          # positions are stored in 1/256 tile (1/16 px)


def q(p):
    """a position on the stored grid, so pieces that share a point share it exactly"""
    return tuple(round(v * UNIT) / UNIT for v in p)


def weld_t_junctions(pieces):
    """insert into every piece's edges the corners of other pieces lying on
    them (strictly inside, on the stored grid); returns how many"""
    grid = {}
    for poly, *_ in pieces:
        for p, _ in poly:
            grid.setdefault(tuple(int(math.floor(v)) for v in p), set()).add(p)
    tol = 1.5 / UNIT     # both ends and the point are rounded to the grid
    added = 0
    for n, (poly, *rest) in enumerate(pieces):
        out = []
        for i in range(len(poly)):
            (a, pa), (b, pb) = poly[i], poly[(i + 1) % len(poly)]
            out.append((a, pa))
            d = [b[k] - a[k] for k in range(3)]
            dd = sum(c * c for c in d)
            if dd < 1e-12:
                continue
            lo = [int(math.floor(min(a[k], b[k]) - tol)) for k in range(3)]
            hi = [int(math.floor(max(a[k], b[k]) + tol)) for k in range(3)]
            found = []
            for gx in range(lo[0], hi[0] + 1):
                for gy in range(lo[1], hi[1] + 1):
                    for gz in range(lo[2], hi[2] + 1):
                        for p in grid.get((gx, gy, gz), ()):
                            if p == a or p == b:
                                continue
                            t = sum((p[k] - a[k]) * d[k] for k in range(3)) / dd
                            if t <= 1e-6 or t >= 1 - 1e-6:
                                continue
                            off = [a[k] + d[k] * t - p[k] for k in range(3)]
                            if sum(c * c for c in off) <= tol * tol:
                                found.append((t, p))
            for t, p in sorted(found):
                out.append((p, tuple(pa[k] + (pb[k] - pa[k]) * t for k in range(2))))
                added += 1
        pieces[n] = (out, *rest)
    return added


def fan(poly):
    """triangles of a convex polygon whose edges may hold extra points: fanned
    from a corner none of whose two edges holds one when there is such a corner
    (n - 2 triangles), else from the centre (n triangles); never a sliver of
    no area, which would leave the point it holds unjoined"""
    n = len(poly)
    def flat(i):
        # the point lies on the line of its two neighbours (to the grid's rounding)
        a, b, c = poly[i - 1][0], poly[i][0], poly[(i + 1) % n][0]
        d = [c[k] - a[k] for k in range(3)]
        dd = sum(x * x for x in d)
        if dd < 1e-12:
            return True
        t = sum((b[k] - a[k]) * d[k] for k in range(3)) / dd
        return sum((a[k] + d[k] * t - b[k]) ** 2 for k in range(3)) <= (1.5 / UNIT) ** 2
    corners = [i for i in range(n) if not flat(i)]
    for i in corners:
        if not flat((i + 1) % n) and not flat(i - 1):
            # neither edge at corner i holds an extra point
            order = poly[i:] + poly[:i]
            tris = [[order[0], order[j], order[j + 1]] for j in range(1, n - 1)]
            if not any(flat_tri(t) for t in tris):
                return tris
    cp = tuple(sum(v[0][k] for v in poly) / n for k in range(3))
    cs = tuple(sum(v[1][k] for v in poly) / n for k in range(2))
    tris = [[(cp, cs), poly[i], poly[(i + 1) % n]] for i in range(n)]
    return [t for t in tris if normal(*[v[0] for v in t]) is not None]


def flat_tri(t):
    """a sliver: one corner on the line of the other two"""
    for i in range(3):
        a, b, c = t[i - 1][0], t[i][0], t[(i + 1) % 3][0]
        d = [c[k] - a[k] for k in range(3)]
        dd = sum(x * x for x in d)
        if dd < 1e-12:
            return True
        s = sum((b[k] - a[k]) * d[k] for k in range(3)) / dd
        if sum((a[k] + d[k] * s - b[k]) ** 2 for k in range(3)) <= (1.5 / UNIT) ** 2:
            return True
    return False


def q8(f):
    return max(0, min(255, int(round(f * 255))))


def build_layout(layout_id, path):
    entry = vrf.layout_entry(layout_id)
    if entry is None:
        raise SystemExit("%s: no layout %s" % (path, layout_id))
    w, h = entry["width"], entry["height"]
    blocks = vrf.blocks(entry)
    vs, vts, faces = read_obj(path)
    cells = [[] for _ in range(w * h)]
    pieces = []
    stats = {"faces": len(faces), "tris": 0, "skipped": 0}
    for mat, idx in faces:
        if mat is None:
            raise SystemExit("%s: a face without a material" % path)
        stands = UPRIGHT.search(mat)
        if stands and (int(stands.group(1)) % 8 or int(stands.group(1)) > 240):
            raise SystemExit("%s: material %r: a multiple of 8 up to 240" % (path, mat))
        stands = int(stands.group(1)) // 8 + 1 if stands else 0
        mat = UPRIGHT.sub("", mat)
        cond = CONDITION.match(mat)
        drawn = mat == "art" or mat.startswith("art.") or cond is not None
        flags = (DRAWN | ({"while": WHILE, "unless": UNLESS, "bare": BARE}[cond.group(1)] if cond else 0)) if drawn else 0
        flags |= stands << 3
        if not drawn:
            if not (mat[0] == "t" and len(mat) >= 4):
                raise SystemExit("%s: material %r is neither art nor tXXX" % (path, mat))
            metatile = int(mat[1:4], 16)
        # triangles (a convex polygon each), the OBJ's own n-gons fanned
        for k in range(1, len(idx) - 1):
            tri = [idx[0], idx[k], idx[k + 1]]
            pos = [vs[v] for v, _ in tri]
            n = normal(*pos)
            if n is None:
                stats["skipped"] += 1
                continue
            if drawn:
                par = [(p[0], p[2] - p[1]) for p in pos]       # drawing's (u, v) in tiles
            else:
                if any(t is None for _, t in tri):
                    raise SystemExit("%s: tiled face (%s) without UVs" % (path, mat))
                par = [(vts[t][0], -vts[t][1]) for _, t in tri]  # rows count down
            shade = 1.0 if drawn or mat.startswith("_lit", 4) else shade_of(n)
            for ka, kb, piece in grid_pieces(list(zip(pos, par))):
                if drawn:
                    if not (0 <= ka < w and 0 <= kb < h):
                        stats["skipped"] += 1
                        continue
                    mt = int(cond.group(2), 16) if cond else blocks[kb * w + ka] & 0x3FF
                    cx, cy = ka, kb
                else:
                    mt = metatile
                    c = [sum(v[0][j] for v in piece) / len(piece) for j in range(3)]
                    cx = min(w - 1, max(0, int(math.floor(c[0]))))
                    cy = min(h - 1, max(0, int(math.floor(c[2] - c[1]))))
                pieces.append(([(q(p), (a - ka, b - kb)) for p, (a, b) in piece], mt, shade,
                               flags, cy * w + cx))
    # A corner of one piece in the middle of another's edge (a T-junction)
    # leaves a crack the console's rasteriser shows as a line of background:
    # every such corner becomes a corner of that edge too.
    welded = weld_t_junctions(pieces)
    stats["welded"] = welded
    for poly, mt, shade, flags, cell in pieces:
        for t3 in fan(poly):
            cells[cell].append((t3, mt, shade, flags))
            stats["tris"] += 1
    index = [0]
    tris = []
    for c in cells:
        tris.extend(c)
        index.append(len(tris))
    blob_tris = bytearray()
    for verts, mt, shade, flags in tris:
        for p, _ in verts:
            blob_tris += struct.pack("<3h", *(int(round(v * 256)) for v in p))
        for _, (s, t) in verts:
            blob_tris += struct.pack("<2B", *(max(0, min(240, int(round(k * 240)))) for k in (s, t)))
        blob_tris += struct.pack("<HBB", mt, q8(shade), flags)
    assert len(blob_tris) == 28 * len(tris)
    return (vrf.layout_index(layout_id), w, h, index, bytes(blob_tris), stats)


def pack(layouts):
    head = 8 + 16 * len(layouts)
    out = bytearray(b"VXM2" + struct.pack("<HH", len(layouts), 0))
    body = bytearray()
    for lid, w, h, index, tris, _ in layouts:
        ioff = head + len(body)
        body += struct.pack("<%dI" % len(index), *index)
        while (head + len(body)) % 4:
            body += b"\0"
        toff = head + len(body)
        body += tris
        out += struct.pack("<HHHHII", lid, w, h, 0, ioff, toff)
    return bytes(out + body)


def states(layout_id, built):
    """The map as it is drawn, {}, and once for each metatile the mesh has
    faces waiting for (art_whileXXX): {cell: metatile} with them laid."""
    _, w, h, index, tris, _ = built
    out = [{}]
    wait = {}
    for c in range(w * h):
        for k in range(index[c], index[c + 1]):
            mt, _, flags = struct.unpack_from("<HBB", tris, 28 * k + 24)
            if flags & BARE == WHILE:
                wait.setdefault(mt, set()).add((c % w, c // w))
    return out + [{c: mt for c in sorted(cells)} for mt, cells in sorted(wait.items())]


def gba_check(layout_id, built, out_png=None, state=None):
    """The mesh seen as the GBA sees the map (orthographic, 45 degrees: a
    point (x, h, z) lands on the drawing's pixel (16 x, 16 (z - h))), each
    triangle sampling its metatile as the console does, against the 2D map
    (with the metatiles of `state` laid on it, {cell: metatile}).
    Returns (pixels differing, pixels left uncovered)."""
    from PIL import Image
    import voxel_building as vb
    art = vb.LayoutArt(layout_id)
    _, w, h, index, tris, _ = built
    W, H = w * 16, h * 16
    state = state or {}
    now = {(x, y): state.get((x, y), art.metatile(x, y)) for y in range(h) for x in range(w)}
    cell_of = [(c % w, c // w) for c in range(w * h) for _ in range(index[c], index[c + 1])]
    ref = Image.new("RGBA", (W, H))
    tiles = {}

    def tile(m):
        if m not in tiles:
            tiles[m] = art.cell_image(m).convert("RGBA").load()
        return tiles[m]

    for y in range(h):
        for x in range(w):
            ref.paste(art.cell_image(now[(x, y)]), (x * 16, y * 16))
    got = Image.new("RGBA", (W, H), (255, 0, 255, 255))
    px = got.load()
    depth = [[-1e9] * W for _ in range(H)]
    drawn_at = [[False] * W for _ in range(H)]
    for k in range(len(tris) // 28):
        rec = struct.unpack_from("<9h6BHBB", tris, 28 * k)
        P = [(rec[3 * i] / 256.0, rec[3 * i + 1] / 256.0, rec[3 * i + 2] / 256.0) for i in range(3)]
        S = [(rec[9 + 2 * i] / 240.0, rec[10 + 2 * i] / 240.0) for i in range(3)]
        mt = rec[15]
        if rec[17] & DRAWN:
            here = now[cell_of[k]]
            when = rec[17] & BARE
            if (when == WHILE and here != mt) or (when == UNLESS and here == mt):
                continue
            mt = here
        A = [(p[0] * 16, (p[2] - p[1]) * 16) for p in P]
        area = (A[1][0] - A[0][0]) * (A[2][1] - A[0][1]) - (A[2][0] - A[0][0]) * (A[1][1] - A[0][1])
        if abs(area) <= 1e-6:       # edge on to the GBA's eye
            continue
        tex = tile(mt)
        x0, x1 = max(0, int(min(a[0] for a in A))), min(W - 1, int(max(a[0] for a in A)) + 1)
        y0, y1 = max(0, int(min(a[1] for a in A))), min(H - 1, int(max(a[1] for a in A)) + 1)
        for yy in range(y0, y1 + 1):
            for xx in range(x0, x1 + 1):
                cx, cy = xx + 0.5, yy + 0.5
                l1 = ((A[1][0] - cx) * (A[2][1] - cy) - (A[2][0] - cx) * (A[1][1] - cy)) / area
                l2 = ((A[2][0] - cx) * (A[0][1] - cy) - (A[0][0] - cx) * (A[2][1] - cy)) / area
                l3 = 1.0 - l1 - l2
                if min(l1, l2, l3) < -1e-6:
                    continue
                d = l1 * P[0][1] + l2 * P[1][1] + l3 * P[2][1]
                if d < depth[yy][xx] - 1e-4:
                    continue
                # a tie on an edge both share: the drawing's face is the one seen
                if d < depth[yy][xx] + 1e-4 and drawn_at[yy][xx] and not (rec[17] & 1):
                    continue
                depth[yy][xx] = d
                drawn_at[yy][xx] = bool(rec[17] & 1)
                s = l1 * S[0][0] + l2 * S[1][0] + l3 * S[2][0]
                t = l1 * S[0][1] + l2 * S[1][1] + l3 * S[2][1]
                px[xx, yy] = tex[min(15, int(s * 16)), min(15, int(t * 16))]
    rp = ref.load()
    diff = uncovered = 0
    bad = {}
    mask = Image.new("RGB", (W, H))
    mp = mask.load()
    for yy in range(H):
        for xx in range(W):
            if depth[yy][xx] == -1e9:
                uncovered += 1
                mp[xx, yy] = (255, 0, 255)
            elif px[xx, yy][:3] != rp[xx, yy][:3]:
                diff += 1
                mp[xx, yy] = (255, 0, 0)
                bad[(xx // 16, yy // 16)] = bad.get((xx // 16, yy // 16), 0) + 1
    if out_png:
        sheet = Image.new("RGB", (W * 3, H))
        sheet.paste(ref.convert("RGB"), (0, 0))
        sheet.paste(got.convert("RGB"), (W, 0))
        sheet.paste(Image.blend(ref.convert("RGB"), mask, 0.6), (2 * W, 0))
        sheet.save(out_png)
    if bad:
        print("  cells off (x, y): pixels: " + ", ".join(
            "%s: %d" % (c, n) for c, n in sorted(bad.items(), key=lambda t: (t[0][1], t[0][0]))))
    return diff, uncovered


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--output", required=True)
    ap.add_argument("--only", help="a layout id (LAYOUT_...)")
    ap.add_argument("--check", metavar="DIR",
                    help="compare each mesh at the GBA's 45 degrees with its 2D map; "
                         "writes DIR/<layout>_gba.png (2D | mesh | differences) and fails on any")
    args = ap.parse_args()
    found = []
    for path in sorted(glob.glob(os.path.join(MESH_DIR, "LAYOUT_*.obj"))):
        lid = os.path.splitext(os.path.basename(path))[0]
        if args.only and lid != args.only:
            continue
        built = build_layout(lid, path)
        print("mesh %s: %d faces -> %d triangles (%d skipped, %d T-junctions closed)"
              % (lid, built[5]["faces"], built[5]["tris"], built[5]["skipped"], built[5]["welded"]))
        found.append(built)
    if not found:
        # a tree exported without assets/voxel/meshes built a release whose
        # Meteor Falls was drawn from its old relief, and nothing said so
        raise SystemExit("no mesh %s in %s" % (args.only or "LAYOUT_*.obj", MESH_DIR))
    found.sort(key=lambda b: b[0])
    failed = []
    for built in found if args.check else ():
        lid = next(n for n in (os.path.splitext(os.path.basename(p))[0] for p in
                               glob.glob(os.path.join(MESH_DIR, "LAYOUT_*.obj")))
                   if vrf.layout_index(n) == built[0])
        os.makedirs(args.check, exist_ok=True)
        for state in states(lid, built):
            name = lid + "".join("_%03x" % m for m in sorted(set(state.values())))
            diff, hole = gba_check(lid, built, os.path.join(args.check, name + "_gba.png"), state)
            print("  %s at 45 degrees: %d pixels differ from the 2D map, %d uncovered" % (name, diff, hole))
            if (diff or hole) and lid not in failed:
                failed.append(lid)
    blob = pack(found)
    if failed:
        # kept beside it for a look, never where the build takes it from
        with open(args.output + ".rejected", "wb") as f:
            f.write(blob)
        raise SystemExit("meshes %s do not reproduce their 2D map (%s.rejected)"
                         % (", ".join(failed), args.output))
    with open(args.output + ".tmp", "wb") as f:
        f.write(blob)
    os.replace(args.output + ".tmp", args.output)


if __name__ == "__main__":
    main()
