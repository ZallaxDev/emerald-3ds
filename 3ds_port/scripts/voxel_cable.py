#!/usr/bin/env python3
"""The cable car's poles and cable (Route 112, Mt. Chimney), as models.

The Lavaridge tileset draws them on the upper layer over the mountain: a
pole is three cells tall (its crossbar, its post, its foot with a shadow
round it) and the cable a line across the rock, from the map's edge to a
pole's crossbar, from one pole to the next, from the last to the station's
wall. Painted flat on the relief they lay on the ground; here they stand.

What of their tiles the lower layer does not draw alike is theirs: their
tiles repeat the rock under them, so the pole and the cable are the pixels
that differ from it. The relief goes on under both (relief_bare: the cells
are drawn less the quarters they are drawn on, the rock of the lower
layer behind them).

A pole stands on the cell under its foot, like any model. The cable is a
thin tube hung between two cells (gen_voxel_buildings' `span`, the
console's spans table): at each end it stands on that end's cell - the
pole's foot, the cell at the map's edge - and between them on both, by how
far along it is. The heights of the ground under the poles differ by whole
levels (Route 112's are 240, 160 and 48 pixels up) and are the relief's,
known only to the console: no single lift would join them.

Its heights: at a pole, the crossbar's (a cable drawn at row v there stands
as far over the pole's foot as v is above the foot's row: the point drawn
there is the crossbar's, over the pole); at the map's edge, as far over the
ground there as at its pole; at the station, level with its pole.

    python voxel_cable.py          lists the poles and spans of every map
"""

import json
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import voxel_building as vb  # noqa: E402

SECONDARY = "gTileset_Lavaridge"
PALETTE = 8
POLE_TILES = {521, 522, 537, 538, 553, 554, 569, 570}
CABLE_TILES = {768, 769, 784, 785, 786}

# the pole, read off its drawing (16 x 48 from the cell over its crossbar's
# first row): the crossbar a bar along x of RADIUS_BAR, its centre drawn
# BAR_DROP rows under its first; the post RADIUS_POST across, a sleeve of
# RADIUS_FOOT round its foot SLEEVE rows tall (drawn from SLEEVE_AT rows
# under the crossbar's first); its plan SQUASH as deep as wide; the foot's
# front drawn FRONT rows over the drawing's last (the shadow's)
RADIUS_BAR = 2.5
BAR_DROP = 3.0
RADIUS_POST = 3.0
RADIUS_FOOT = 4.0
SLEEVE_AT = 23
SQUASH = 0.75
FRONT = 1.0
# the cable: a tube of this radius (drawn 3 rows across at 45 degrees)
RADIUS_CABLE = 1.25


def _layouts():
    with open(os.path.join(vb.ROOT, "data", "layouts", "layouts.json"), encoding="utf-8") as f:
        return [e for e in json.load(f)["layouts"]
                if e.get("id") and e.get("secondary_tileset") == SECONDARY and "blockdata_filepath" in e]


def drawn(layout):
    """{(x, y): (rgb, kind)} in the layout's pixels: what its pole and cable
    tiles draw that the lower layer under them does not ('pole', 'cable')."""
    out = {}
    for cy in range(layout.h):
        for cx in range(layout.w):
            m = layout.metatile(cx, cy)
            ent = layout.entries(m)
            kinds = []
            for q in range(4):
                e = ent[4 + q]
                t, pal = e & 0x3FF, (e >> 12) & 0xF
                kinds.append("pole" if t in POLE_TILES and pal == PALETTE else
                             "cable" if t in CABLE_TILES and pal == PALETTE else None)
            if not any(kinds):
                continue
            up = layout.cell_image(m, (1,)).convert("RGBA").load()
            lo = layout.cell_image(m, (0,)).convert("RGBA").load()
            for j in range(16):
                for i in range(16):
                    kind = kinds[(j // 8) * 2 + i // 8]
                    if kind and up[i, j][3] >= 128 and up[i, j][:3] != lo[i, j][:3]:
                        out[(cx * 16 + i, cy * 16 + j)] = (up[i, j][:3], kind)
    return out


def _components(pixels):
    left, out = set(pixels), []
    while left:
        start = left.pop()
        comp, todo = {start}, [start]
        while todo:
            x, y = todo.pop()
            for n in ((x + dx, y + dy) for dx in (-1, 0, 1) for dy in (-1, 0, 1)):
                if n in left:
                    left.discard(n)
                    comp.add(n)
                    todo.append(n)
        out.append(comp)
    return out


def find(layout_id):
    """(poles, spans) of a layout. A pole: dict(cell (x, y) of its foot,
    rect, top, bottom - its drawing's first and last rows, map pixels -
    axis x, foot z). A span: dict(pixels, a/b ends: (kind, x, h, anchor
    cell)), its line v = a + b x."""
    layout = vb.LayoutArt(layout_id)
    px = drawn(layout)
    if not px:
        return [], []
    poles = []
    for comp in _components([p for p, (_, k) in px.items() if k == "pole"]):
        xs, ys = [p[0] for p in comp], [p[1] for p in comp]
        cx = (min(xs) + max(xs)) // 2 // 16
        fy = max(ys) // 16
        poles.append({"cell": (cx, fy), "rect": (cx, fy - 2, 1, 3), "pixels": comp,
                      "top": min(ys), "bottom": max(ys), "axis": cx * 16 + 8.0,
                      "foot": max(ys) - FRONT - RADIUS_FOOT * SQUASH + 0.5,
                      "x0": cx * 16, "x1": cx * 16 + 16})
    poles.sort(key=lambda p: p["axis"])
    cable = [p for p, (_, k) in px.items() if k == "cable"]
    W = layout.w * 16
    # the cable between the map's west edge, each pole's crossbar and the east
    bounds = [(-1, None)] + [(p["x0"], p) for p in poles] + [(W + 1, None)]
    spans = []
    for (xa, pa), (xb, pb) in zip(bounds, bounds[1:]):
        lo = pa["x1"] if pa else 0
        hi = xb
        pts = [p for p in cable if lo <= p[0] < hi]
        if not pts:
            continue
        cols = {}
        for (x, y) in pts:
            cols.setdefault(x, []).append(y)
        xs = sorted(cols)
        vs = [sum(cols[x]) / len(cols[x]) + 0.5 for x in xs]
        cxs = [x + 0.5 for x in xs]
        n = len(xs)
        mx, mv = sum(cxs) / n, sum(vs) / n
        sxx = sum((x - mx) ** 2 for x in cxs)
        b = sum((x - mx) * (v - mv) for x, v in zip(cxs, vs)) / sxx if sxx else 0.0
        a = mv - b * mx

        def end(pole, side):
            if pole is not None:
                x = pole["axis"]
                return ("pole", x, pole["foot"] - (a + b * x), pole["cell"])
            if (side == 0 and min(xs) == 0) or (side == 1 and max(xs) == W - 1):
                x = 0.0 if side == 0 else float(W)
                X = 0 if side == 0 else layout.w - 1
                return ("edge", x, None, (X, int(min(max(a + b * x, 0), layout.h * 16 - 1)) // 16))
            return ("free", float(min(xs) if side == 0 else max(xs) + 1), None, None)
        ea, eb = end(pa, 0), end(pb, 1)
        if ea[0] != "pole" and eb[0] != "pole":
            continue        # a cable no pole holds: none such
        # the end no pole holds: at the edge as high over its ground as the
        # other over its pole's; at the station, level with its pole (and
        # hung from it alone)
        if ea[0] != "pole":
            ea = (ea[0], ea[1], eb[2], ea[3] if ea[0] == "edge" else eb[3])
        if eb[0] != "pole":
            eb = (eb[0], eb[1], ea[2], eb[3] if eb[0] == "edge" else ea[3])
        spans.append({"pixels": pts, "line": (a, b), "a": ea, "b": eb,
                      "x0": min(xs), "x1": max(xs) + 1})
    return poles, spans


_TWINS = {}


def overlay_twins(art):
    """{metatile: twin} of a layout's tilesets: each metatile that draws a
    pole or the cable over the rock, and the metatile its lower layer is
    drawn as (the rock alone, 0x271, 0x272...) - the most used of them in
    the layout, the lowest id on a tie."""
    key = (art.primary, art.secondary, getattr(art, "id", None))
    if key in _TWINS:
        return _TWINS[key]
    out = {}
    if art.secondary == SECONDARY:
        count = {}
        for b in art.blocks:
            count[b & 0x3FF] = count.get(b & 0x3FF, 0) + 1
        ids = list(range(vb.NUM_PRIMARY)) + list(range(vb.NUM_PRIMARY, vb.NUM_PRIMARY + len(art.sm) // 8))
        overlays = [m for m in ids
                    if any((e & 0x3FF) in POLE_TILES | CABLE_TILES and (e >> 12) & 0xF == PALETTE
                           for e in art.entries(m)[4:])]
        if overlays:
            drawn_as = {}
            for m in ids:
                if m not in overlays:
                    drawn_as.setdefault(vb.LayoutArt.cell_image(art, m).convert("RGB").tobytes(), []).append(m)
            for m in overlays:
                twins = drawn_as.get(vb.LayoutArt.cell_image(art, m, (0,)).convert("RGB").tobytes())
                if twins:
                    out[m] = max(twins, key=lambda t: (count.get(t, 0), -t))
    _TWINS[key] = out
    return out


def plain(art):
    """A layout's drawing as the relief reads it: a pole's or the cable's
    cell read as the rock its lower layer draws (their models stand there,
    the relief goes on under them - read with them, the cable's pixels were
    the ground behind a cut tile, holes along its line). The art itself,
    its blocks changed."""
    twins = overlay_twins(art)
    if twins:
        art.blocks = [(b & ~0x3FF) | twins[b & 0x3FF] if (b & 0x3FF) in twins else b
                      for b in art.blocks]
    return art


class PoleBar:
    """A pole's crossbar: a bar along x through (y, z), round, its drawing
    projected (x, z - y)."""

    def __init__(self, name, x0, x1, y, z, r, seg=8):
        self.name, self.x0, self.x1, self.y, self.z, self.r, self.seg = name, x0, x1, y, z, r, seg

    def emit(self, mesh):
        r = self.r / math.cos(math.pi / self.seg)
        tag = self.name + "~proj"

        def ring(x):
            out = []
            for i in range(self.seg):
                a = 2 * math.pi * i / self.seg
                y, z = self.y + r * math.cos(a), self.z + r * math.sin(a)
                out.append((x, y, z, x, z - y))
            return out
        lo, hi = ring(self.x0), ring(self.x1)
        n = self.seg
        for i in range(n):
            mesh.poly([lo[i], lo[(i + 1) % n], hi[(i + 1) % n], hi[i]], 1.0, tag)
        mesh.poly(lo[::-1], 1.0, tag)
        mesh.poly(hi, 1.0, tag)


class Decal:
    """The shadow drawn round a pole's foot: the drawing laid flat on the
    ground (a hair over it), over the rectangle x0-x1, z0-z1."""

    def __init__(self, name, x0, x1, z0, z1, y=0.1):
        self.name, self.x0, self.x1, self.z0, self.z1, self.y = name, x0, x1, z0, z1, y

    def emit(self, mesh):
        y = self.y
        pts = [(self.x0, y, self.z0), (self.x1, y, self.z0), (self.x1, y, self.z1), (self.x0, y, self.z1)]
        mesh.poly([(x, y_, z, x, z - y_) for (x, y_, z) in pts], 1.0, self.name + "~proj")


class Cable:
    """A cable: a straight tube from (x0, h0) to (x1, h1) over its drawn
    line v = a + b x (model pixels), each point (x, h, v + h): the 45-degree
    view sees it on its line whatever h is. Its drawing projected."""

    def __init__(self, name, x0, x1, line, h0, h1, r=RADIUS_CABLE, seg=6):
        self.name, self.x0, self.x1, self.line = name, x0, x1, line
        self.h0, self.h1, self.r, self.seg = h0, h1, r, seg

    def point(self, x):
        a, b = self.line
        f = (x - self.x0) / (self.x1 - self.x0)
        h = self.h0 + (self.h1 - self.h0) * f
        return (x, h, a + b * x + h)

    def emit(self, mesh):
        p0, p1 = self.point(self.x0), self.point(self.x1)
        d = [p1[k] - p0[k] for k in range(3)]
        L = math.sqrt(sum(c * c for c in d))
        d = [c / L for c in d]
        # two directions across the tube
        up = (0.0, 1.0, 0.0)
        e1 = [up[1] * d[2] - up[2] * d[1], up[2] * d[0] - up[0] * d[2], up[0] * d[1] - up[1] * d[0]]
        n1 = math.sqrt(sum(c * c for c in e1))
        e1 = [c / n1 for c in e1]
        e2 = [d[1] * e1[2] - d[2] * e1[1], d[2] * e1[0] - d[0] * e1[2], d[0] * e1[1] - d[1] * e1[0]]
        r = self.r / math.cos(math.pi / self.seg)
        tag = self.name + "~proj"

        def ring(p):
            out = []
            for i in range(self.seg):
                t = 2 * math.pi * (i + 0.5) / self.seg
                q = [p[k] + r * (math.cos(t) * e1[k] + math.sin(t) * e2[k]) for k in range(3)]
                out.append((q[0], q[1], q[2], q[0], q[2] - q[1]))
            return out
        lo, hi = ring(p0), ring(p1)
        n = self.seg
        for i in range(n):
            mesh.poly([lo[i], lo[(i + 1) % n], hi[(i + 1) % n], hi[i]], 1.0, tag)
        mesh.poly(lo[::-1], 1.0, tag)
        mesh.poly(hi, 1.0, tag)


def _art(pixels, rect):
    x, y, w, h = rect
    art = vb.Image.new("RGBA", (w * 16, h * 16), (0, 0, 0, 0))
    apx = art.load()
    for (px, py), rgb in pixels.items():
        apx[px - x * 16, py - y * 16] = rgb + (255,)
    return art


def _rect_of(points):
    xs, ys = [p[0] // 16 for p in points], [p[1] // 16 for p in points]
    return (min(xs), min(ys), max(xs) - min(xs) + 1, max(ys) - min(ys) + 1)


def specs(spec):
    """The models of every cable car (gen_voxel_buildings' expander): a
    pole per pole, a cable per span, each standing where it is drawn."""
    out = []
    for entry in _layouts():
        lid = entry["id"]
        layout = vb.LayoutArt(lid)
        px = drawn(layout)
        poles, spans = find(lid)
        short = lid[len("LAYOUT_"):].lower()
        for pole in poles:
            x, y, w, h = pole["rect"]
            art = _art({p: px[p][0] for p in pole["pixels"]}, pole["rect"])
            ox, oy = x * 16, y * 16
            top = pole["top"] - oy
            cx, cz = pole["axis"] - ox, pole["foot"] - oy
            bar_y = cz - (top + BAR_DROP)
            sleeve = cz + RADIUS_FOOT * SQUASH - (top + SLEEVE_AT)
            parts = (lambda cx, cz, bar_y, sleeve: (lambda: [
                vb.ProjLathe("post", cx, cz, [(0.0, RADIUS_FOOT), (sleeve, RADIUS_FOOT),
                                              (sleeve, RADIUS_POST), (bar_y, RADIUS_POST)],
                             squash=SQUASH, seg=12),
                PoleBar("bar", cx - 7.5, cx + 7.5, bar_y, cz, RADIUS_BAR),
                Decal("shadow", cx - 5.5, cx + 5.5, cz - 1.0, h * 16.0)]))(cx, cz, bar_y, sleeve)
            out.append(_model(spec, "%s_pole_%s_%d_%d" % (spec["name"], short, x, y), lid,
                              pole["rect"], art, parts))
        for s in spans:
            rect = _rect_of(s["pixels"])
            x, y, w, h = rect
            ox, oy = x * 16, y * 16
            art = _art({p: px[p][0] for p in s["pixels"]}, rect)
            a, b = s["line"]
            line = (a + b * ox - oy, b)
            (ka, xa, ha, ca), (kb, xb, hb, cb) = s["a"], s["b"]
            # the tube from its drawing's first column to its last (into
            # the crossbar at a pole)
            t0 = (s["x0"] - (2 if ka == "pole" else 0)) - ox
            t1 = (s["x1"] + (2 if kb == "pole" else 0)) - ox
            hA = ha + (hb - ha) * (t0 + ox - xa) / (xb - xa)
            hB = ha + (hb - ha) * (t1 + ox - xa) / (xb - xa)
            parts = (lambda t0, t1, line, hA, hB: (lambda: [Cable("cable", t0, t1, line, hA, hB)]))(
                t0, t1, line, hA, hB)
            m = _model(spec, "%s_cable_%s_%d_%d" % (spec["name"], short, x, y), lid, rect, art, parts)
            # hung from the end cells: the pole's foot or the edge's cell
            # (the station's end from its pole alone)
            m["span"] = (ca[0] - x, ca[1] - y, cb[0] - x, cb[1] - y,
                         int(round(xa - ox)), int(round(xb - ox)) if cb != ca else int(round(xa - ox)) + 16)
            out.append(m)
    return out


def _model(spec, name, lid, rect, art, parts):
    x, y, w, h = rect
    apx = art.load()
    owned = {(i, j) for j in range(h) for i in range(w)
             if any(apx[i * 16 + u, j * 16 + v][3] for v in range(16) for u in range(16))}
    return {"name": name, "layout": lid, "rect": rect, "ground": spec["ground"], "art": art,
            "drawing": art, "parts": parts, "exact": [(0, 0, w * 16, h * 16)],
            "at": [(lid, x, y)], "owned": owned, "relief_bare": True,
            # it takes no cell: the relief goes on under it, the walkers'
            # heights are the ground's
            "tops": [0] * (w * h), "clip_art": True}


def main():
    for entry in _layouts():
        poles, spans = find(entry["id"])
        if not poles:
            continue
        print(entry["id"])
        for p in poles:
            print("  pole foot %s rows %d-%d" % (p["cell"], p["top"], p["bottom"]))
        for s in spans:
            print("  span %s -> %s  x %d-%d  slope %.3f" % (
                s["a"][0] + str(s["a"][3]) + " h%.1f" % s["a"][2],
                s["b"][0] + str(s["b"][3]) + " h%.1f" % s["b"][2], s["x0"], s["x1"], s["line"][1]))


if __name__ == "__main__":
    main()
