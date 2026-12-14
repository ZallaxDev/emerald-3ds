#!/usr/bin/env python3
"""What the hand marks teach the terraces (voxel_terraces.py, "7. hand marks").

Every mark the hand left in relief_fixes.json says how many levels stand
between two tiles drawn side by side: a face's tile over the ground's, a
band's beside its top's. The same two tiles drawn side by side on a map no
hand has marked stand the same levels apart. So the marks of every map are
read as one table,

    (tile, the tile east or south of it) -> the levels between them

and a map's levels are counted again from it: where the table knows a pair
(seen often enough, nearly always the same way) its levels hold; where it
does not, the levels the drawing's own reading gave (solve_auto) stand. No
map and no cell is named: a pair marked on Route 114 is read on every map
that draws it.

A tile is known by its tileset and its id (a face drawn in the Cave's tiles
is not the General's face) and by whether it is walked on (TIERS "tile+w",
"tile"). A pair of tiles never marked is read by how it is drawn ("look"):
the five marked pairs drawn most like it - each tile's colours, 8 x 8,
about its own mean - when they agree. So a town's own cliffs (Sootopolis's,
marked nowhere else) take the levels of the cliffs they are drawn like. Only
where one of the two tiles is rock: as the drawing's reading has it, or
drawn like the tiles the hand gave a face, a band or a corner (a street
beside its pavement looked like a marked quay, and a city sank a level).

Other ways to read a pair never seen (the tile the terraces read it as,
the piece the hand gave each tile, what the terraces class it as) mended
fewer edges and broke more maps (a waterfall laid flat by "water beside
water is level"): off unless VOXEL_TERRACE_LEARN_TIERS names them.

The order the levels are tied in: the seams with the next maps (never
moved), the pairs the table knows by their tiles, the ground walked from
one cell to the next and the water lying level as the drawing's reading has
them; and last the stretches those leave, each against the next by the
edges between them that agree - an edge known by its look worth three of
the drawing's reading.

The piece of a cell follows as the hand's own marks do: the piece that tile
was always given, where its levels allow it, or the one the levels round it
make (voxel_terraces.auto_piece).

Measured, each group of maps read from the marks of all the others
(tests/voxel_terrace_learn_test.py --report RELIEF): of the 57322 edges
beside a marked cell the drawing's reading has 10260 wrong and this 5630.
Cave of Origin's three floors 639 -> 18, Granite Cave B1F 111 -> 4, Mt
Chimney 777 -> 226, Sootopolis 1285 -> 461, Desert Underpass 1678 -> 743.
Two groups come out worse than the drawing's reading: the Battle Frontier
874 -> 1037 and Route 114 295 -> 410. It is no perfect reading: it is the
hand's marks, repeated where the same tiles, or tiles drawn like them, are
drawn.

Granite Cave B1F was the first map the hand corrected from this reading
(2026-12-07), and it was "very bad": edges known by their look, tied one by
one, lifted the whole walked floor two levels, and the bands beside it,
right before, came out flat. Hence the vote and the kept pieces above.

VOXEL_TERRACE_LEARN: "0" off (the default), "1" the groups no hand has
marked, "all" every group (the marks still lie over it)."""

import collections
import hashlib
import json
import os
import pickle
import tempfile

LEVEL = 16
# A pair seen this often, this share of the times the same way, is known.
MIN_N, PURITY = 3, 0.9
# ...and, read less closely than by the tiles themselves, this.
LOW_N, LOW_P = 10, 0.97
TIERS = ("tile+w", "tile", "alias+w", "alias", "piece", "kind")
CLOSE = 2               # the tiers that are the tiles themselves
USE = tuple(os.environ.get("VOXEL_TERRACE_LEARN_TIERS", "tile+w,tile,look").split(","))
try:
    import numpy  # noqa: F401
except ImportError:         # (no numpy: the tiles' own pairs alone)
    USE = tuple(t for t in USE if t != "look")
# "look": a pair of tiles never marked, read by how it is drawn - the LOOK_K
# marked pairs drawn most like it (each tile's colours, 8 x 8, about its own
# mean, and whether it is walked or water), when LOOK_P of them agree
LOOK_K, LOOK_P, LOOK_CAP = 5, 0.95, 20
LOOK_VOTE = float(os.environ.get("VOXEL_TERRACE_LEARN_LOOK_VOTE", "3"))
LOOK_ROCK = os.environ.get("VOXEL_TERRACE_LEARN_LOOK", "rock") == "rock"
BACK = os.environ.get("VOXEL_TERRACE_LEARN_BACK", "1")      # (measured: "0" off)
WALK_WORD = os.environ.get("VOXEL_TERRACE_LEARN_WALK_WORD", "1") != "0"
SHAPE = os.environ.get("VOXEL_TERRACE_LEARN_SHAPE", "1") != "0"
THING_ROCK = os.environ.get("VOXEL_TERRACE_LEARN_THING_ROCK", "1") != "0"
DOOR = os.environ.get("VOXEL_TERRACE_LEARN_DOOR", "1") != "0"
STEEP = float(os.environ.get("VOXEL_TERRACE_LEARN_STEEP", "0.6"))
ROCKS = ("R", "T")      # voxel_terraces.ROCK, TOP: what the drawing's reading takes for the mountain
FIRST = os.environ.get("VOXEL_TERRACE_LEARN_FIRST", "both")    # (measured: "walked", "table")
WALKED = 3              # an edge of the drawing's reading between two walked cells, or two of water
EDGES = (("E", (1, 0)), ("S", (0, 1)))
WORLD = ("world",)
# the sides a piece falls to: the neighbours that must lie lower for it
FALLS = {"S": ((0, 1),), "W": ((-1, 0),), "E": ((1, 0),),
         "cSW": ((0, 1), (-1, 0)), "cSE": ((0, 1), (1, 0)), "vSW": ((-1, 1),), "vSE": ((1, 1),)}


def mode():
    return os.environ.get("VOXEL_TERRACE_LEARN", "0").strip() or "0"


# -- what a cell is ------------------------------------------------------------

def features(c, cell):
    """What a cell is drawn as: its own tile, whether it is walked, and how
    the terraces read it."""
    import gen_voxel_relief as gr
    import voxel_building as vb
    lid, x, y = c.src[cell]
    own = gr.own_art(lid)
    m = own.metatile(x, y)
    t = (own.primary if m < vb.NUM_PRIMARY else own.secondary, m)
    walked, wet = bool(c.walked(cell)), bool(c.water(cell))
    return {"t": t, "v": _look(own, t, walked, wet) if "look" in USE else None,
            "w": walked, "wet": wet, "mt": c.metatile(cell), "rock": c.kind.get(cell) in ROCKS,
            "door": walked and (x, y) in c.roles_of[lid].warps,
            "k": (c.kind.get(cell), c.band.get(cell), cell in c.rim, c.role(cell))}


_LOOKS = {}


def _look(art, t, walked, wet):
    """How a tile is drawn, as numbers: its colours averaged 2 x 2 about
    their own mean, and whether it is walked on or water."""
    import numpy as np
    key = (t, walked, wet)
    if key not in _LOOKS:
        im = np.asarray(art.cell_image(t[1]).convert("RGB"), dtype=np.float32) / 255.0
        v = (im - im.mean()).reshape(8, 2, 8, 2, 3).mean(axis=(1, 3)).ravel()
        _LOOKS[key] = np.concatenate([v, [0.5 * walked, 0.5 * wet]]).astype(np.float32)
    return _LOOKS[key]


def keys(a, b, dr, pieces_of):
    pa, pb = pieces_of.get((a["t"], a["w"])), pieces_of.get((b["t"], b["w"]))
    ks = (("tile+w", a["t"], b["t"], dr, a["w"], b["w"]),
          ("tile", a["t"], b["t"], dr),
          ("alias+w", a["mt"], b["mt"], dr, a["w"], b["w"]),
          ("alias", a["mt"], b["mt"], dr),
          ("piece", pa, pb, dr, a["w"], b["w"]) if pa and pb else None,
          ("kind", a["k"], b["k"], dr))
    return [(i, k) for i, k in enumerate(ks) if k is not None and k[0] in USE]


def _known(counts, low):
    if not counts:
        return None
    best, n = counts.most_common(1)[0]
    total = sum(counts.values())
    if total >= (LOW_N if low else MIN_N) and n >= (LOW_P if low else PURITY) * total:
        return best, n
    return None


# -- the table -------------------------------------------------------------------

def marked_cells(c, fixes):
    """{canvas cell: (level in levels, piece)} of a group: its marks that
    give both (a level alone takes its piece from the cells round it, and
    may share its fall out with them: not what its tile is)."""
    import voxel_terraces as vt
    out = {}
    layouts = fixes.get("layouts", {})
    for lid, ox, oy in c.members:
        own = layouts.get(lid, {}).get("terraces") or layouts.get(vt.TWINS.get(lid), {}).get("terraces", {})
        for key, m in own.items():
            x, y = (int(v) for v in key.split(","))
            cell = (x + ox, y + oy)
            if m.get("level") is None or m.get("piece") in (None, "auto"):
                continue
            if cell not in c.src or cell in c.keep:
                continue
            out[cell] = (float(m["level"]), vt.split_kind(m["piece"])[0])
    return out


def train(exclude=(), fixes=None):
    """The table, read off every marked group but those of `exclude`
    (layout ids): {"pairs": {key: Counter(levels between)}, "pieces":
    {(tile, walked): piece}, "strict": the same, known well}."""
    import voxel_relief_fixes as vrf
    import voxel_terraces as vt
    fixes = vrf.load_fixes() if fixes is None else fixes
    groups, done = [], set()
    for lid in vt.marked_layouts(fixes):
        if lid in done:
            continue
        members = vt.group_of(lid)
        done.update(m[0] for m in members)
        if any(m[0] in exclude for m in members):
            continue
        c = vt.Cells(members)
        marks = marked_cells(c, fixes)
        feats = {cell: features(c, cell) for cell in marks}
        groups.append((marks, feats))
    by_tile = collections.defaultdict(collections.Counter)
    for marks, feats in groups:
        for cell, (_, piece) in marks.items():
            by_tile[(feats[cell]["t"], feats[cell]["w"])][piece] += 1
    pieces = {t: _known(n, False)[0] for t, n in by_tile.items() if _known(n, False)}
    strict = {t: _known(n, True)[0] for t, n in by_tile.items() if _known(n, True)}
    pairs = collections.defaultdict(collections.Counter)
    for marks, feats in groups:
        for cell in marks:
            for dr, (dx, dy) in EDGES:
                n = (cell[0] + dx, cell[1] + dy)
                if n not in marks:
                    continue
                d = marks[cell][0] - marks[n][0]
                for _, k in keys(feats[cell], feats[n], dr, pieces):
                    pairs[k][d] += 1
    looks = shapes = None
    if "look" in USE:
        import numpy as np
        seen = {dr: {} for dr, _ in EDGES}
        for marks, feats in groups:
            for cell in marks:
                for dr, (dx, dy) in EDGES:
                    n = (cell[0] + dx, cell[1] + dy)
                    if n not in marks:
                        continue
                    a, b = feats[cell], feats[n]
                    k = (a["t"], a["w"], a["wet"], b["t"], b["w"], b["wet"])
                    if k not in seen[dr]:
                        seen[dr][k] = (np.concatenate([a["v"], b["v"]]), collections.Counter())
                    seen[dr][k][1][marks[cell][0] - marks[n][0]] += 1
        tiles = {}
        for marks, feats in groups:
            for cell, (_, piece) in marks.items():
                a = feats[cell]
                tiles.setdefault((a["t"], a["w"], a["wet"]), (a["v"], collections.Counter()))[1][piece] += 1
        x = np.stack([v for v, _ in tiles.values()])
        shapes = (x, (x * x).sum(1), [n for _, n in tiles.values()])
        looks = {}
        for dr, got in seen.items():
            if got:
                x = np.stack([v for v, _ in got.values()])
                looks[dr] = (x, (x * x).sum(1), [n for _, n in got.values()])
    return {"pairs": dict(pairs), "pieces": pieces, "strict": strict, "looks": looks, "shapes": shapes}


_MODEL = {}


def model(fixes=None, exclude=()):
    """train() of every marked map but those of `exclude` (layout ids), kept
    (in memory, and on disk by the marks and the scripts it was read
    with)."""
    import voxel_relief_fixes as vrf
    fixes = vrf.load_fixes() if fixes is None else fixes
    here = os.path.dirname(os.path.abspath(__file__))
    h = hashlib.sha1()
    h.update(json.dumps({lid: spec.get("terraces") for lid, spec in sorted(fixes.get("layouts", {}).items())
                         if spec.get("terraces")}, sort_keys=True).encode())
    h.update(",".join(USE).encode())
    h.update(("exclude " + ",".join(sorted(exclude))).encode())
    for name in ("voxel_terrace_learn.py", "voxel_terraces.py", "gen_voxel_relief.py"):
        st = os.stat(os.path.join(here, name))
        h.update(("%s %d %d" % (name, st.st_size, st.st_mtime_ns)).encode())
    key = h.hexdigest()
    if key not in _MODEL:
        path = os.path.join(tempfile.gettempdir(), "voxel_terrace_learn_%s.pkl" % key[:16])
        try:
            _MODEL[key] = pickle.load(open(path, "rb"))
        except (OSError, EOFError, pickle.PickleError):
            _MODEL[key] = train(exclude=exclude, fixes=fixes)
            tmp = "%s.%d" % (path, os.getpid())
            pickle.dump(_MODEL[key], open(tmp, "wb"))
            os.replace(tmp, path)
    return _MODEL[key]


def predict(table, a, b, dr):
    """(levels a stands over b, weight) as the table knows two tiles drawn
    side by side, or None."""
    for i, k in keys(a, b, dr, table["pieces"]):
        counts = table["pairs"].get(k)
        if not counts:
            continue
        got = _known(counts, i >= CLOSE)
        if got:
            return got[0], (len(TIERS) - i) * 1e6 + got[1]
        if i < CLOSE and sum(counts.values()) >= MIN_N:
            return None         # the tiles themselves marked both ways: the drawing's reading stands
    return _by_look(table, a, b, dr)


_LOOKED = {}
_STEEP = {}


def _steep(table, a):
    """Whether a tile is drawn like the ones the hand gave a face, a band
    or a corner: rock, though the drawing's reading took it for ground (a
    town's own cliffs)."""
    shapes = table.get("shapes")
    if shapes is None:
        return False
    key = (id(table), a["t"], a["w"], a["wet"])
    if key not in _STEEP:
        import numpy as np
        x, xx, counts = shapes
        d2 = xx - 2 * (x @ a["v"])
        k = min(LOOK_K, len(counts))
        votes = collections.Counter()
        for i in np.argpartition(d2, k - 1)[:k]:
            for piece, n in counts[i].items():
                votes[piece != "F"] += min(n, LOOK_CAP)
        _STEEP[key] = votes[True] >= STEEP * sum(votes.values())
    return _STEEP[key]


def _by_look(table, a, b, dr):
    looks = (table.get("looks") or {}).get(dr)
    if looks is None or a.get("v") is None or b.get("v") is None:
        return None
    # (the mountain's tiles alone: a street beside its pavement looked like
    # a marked quay beside its water, and a city sank a level)
    if LOOK_ROCK and not (a.get("rock") or b.get("rock") or _steep(table, a) or _steep(table, b)):
        return None
    key = (id(table), a["t"], a["w"], a["wet"], b["t"], b["w"], b["wet"], dr)
    if key not in _LOOKED:
        import numpy as np
        x, xx, counts = looks
        q = np.concatenate([a["v"], b["v"]])
        d2 = xx - 2 * (x @ q)
        k = min(LOOK_K, len(counts))
        near = np.argpartition(d2, k - 1)[:k]
        votes = collections.Counter()
        for i in near:
            for d, n in counts[i].items():
                votes[d] += min(n, LOOK_CAP)
        best, n = votes.most_common(1)[0]
        # (under the tiles' own pairs, over the rest)
        _LOOKED[key] = (best, (len(TIERS) - CLOSE) * 1e6 - 5e5 + n) if n >= LOOK_P * sum(votes.values()) else None
    return _LOOKED[key]


# -- a map's levels counted again ---------------------------------------------------

class _Offsets:
    """level[x] = off[x] + level[root of x]"""

    def __init__(self):
        self.parent, self.off = {}, {}

    def get(self, a):
        if a not in self.parent:
            self.parent[a], self.off[a] = a, 0.0
            return a, 0.0
        path, r = [], a
        while self.parent[r] != r:
            path.append(r)
            r = self.parent[r]
        acc = 0.0
        for n in reversed(path):
            acc += self.off[n]
            self.off[n], self.parent[n] = acc, r
        return r, (self.off[a] if a != r else 0.0)

    def join(self, a, b, d):
        """level[a] - level[b] = d: False where what is joined says otherwise."""
        ra, oa = self.get(a)
        rb, ob = self.get(b)
        if ra == rb:
            return abs((oa - ob) - d) < 0.01
        self.parent[rb], self.off[rb] = ra, oa - ob - d
        return True


def levels(table, c, pieces, kept=(), seams=()):
    """{cell: level, in levels} of a solve's pieces, counted again with the
    table, and the number of pairs it knew that the rest contradicted."""
    cells = {cell: features(c, cell) for cell in pieces if cell not in kept and cell not in c.keep}
    auto = {cell: pieces[cell][1] / LEVEL for cell in cells}
    uf = _Offsets()
    # a seam's cells stay where the world has them: no map's border moves
    for cell in sorted(seams):
        if cell in cells:
            uf.join(cell, WORLD, auto[cell])
    known = []
    for cell in cells:
        for dr, (dx, dy) in EDGES:
            n = (cell[0] + dx, cell[1] + dy)
            if n in cells:
                p = predict(table, cells[cell], cells[n], dr)
                if p:
                    known.append((p[1], cell, n, p[0]))
    known.sort(key=lambda e: (-e[0], e[1], e[2]))
    said = {(cell, n) for _, cell, n, _ in known}
    close = [e for e in known if e[0] >= (len(TIERS) - CLOSE + 1) * 1e6]
    held, dropped = set(), 0
    # a door cut in a wall (walked, a warp, rock north of it): the wall's
    # first face, a level over the floor walked up to it, before any other
    # word. The reading has it level with that floor, the tile beside it
    # rock: the hand lifted it every time (Seafloor Cavern's Entrance and
    # Room 8, Shoal Cave's entrance), and walked level with the floor it
    # pulled the rocks either side of it down too
    if DOOR:
        for cell, f in cells.items():
            n, s = (cell[0], cell[1] - 1), (cell[0], cell[1] + 1)
            if (f.get("door") and n in cells and cells[n].get("rock") and not cells[n]["w"]
                    and s in cells and cells[s]["w"] and not cells[s].get("door")):
                if uf.join(cell, s, 1.0):
                    held.add((cell, s))

    def lay(edges):
        nonlocal dropped
        for _, cell, n, d in edges:
            if uf.join(cell, n, d):
                held.add((cell, n))
            else:
                dropped += 1
    # the pairs known by their own tiles first (a ramp walked up, a level
    # a tile: walked ground the drawing's reading has level)...
    if FIRST != "walked":
        lay(close)
    # ...then ground walked from one cell to the next, and water lying
    # level, as the drawing's reading has them where the table says
    # nothing: the collision map's word, which the hand left as it was 998
    # times in 1000...
    if FIRST != "table":
        for cell in sorted(cells):
            for _, (dx, dy) in EDGES:
                n = (cell[0] + dx, cell[1] + dy)
                if n not in cells or abs(auto[cell] - auto[n]) > 0.01 or (FIRST != "walked" and (cell, n) in said):
                    continue
                a, b = cells[cell], cells[n]
                if (a["w"] and b["w"]) or (a["wet"] and b["wet"]):
                    if uf.join(cell, n, 0.0):
                        held.add((cell, n))
    # ...then the pairs known less closely
    lo, hi = (len(TIERS) - CLOSE) * 1e6 - 5e5, (len(TIERS) - CLOSE) * 1e6
    # (not where the reading has a step between two cells both walked: the
    # collision map's word, a door's foot a level under the face it opens
    # in. Seafloor Cavern's doors, level by their look with the floor before
    # them and with the wall beside them, lifted that floor to the wall's
    # top. Where the reading has the two level and the look a step, the look
    # stays: a town's stairs)
    looked = {(cell, n): d for w, cell, n, d in known if lo <= w < hi
              and not (WALK_WORD and cells[cell]["w"] and cells[n]["w"]
                       and abs(auto[cell] - auto[n]) > 0.01 and abs(d - (auto[cell] - auto[n])) > 0.01)}
    lay([e for e in known if (FIRST == "walked" or e not in close) and not lo <= e[0] < hi])
    # the stretches the table tied, each placed against the next by the
    # edges between them: the most that agree, an edge known by its look
    # worth LOOK_VOTE of the drawing's reading. (Tied one by one, as the
    # tiles' own pairs are, five edges read by their look lifted a cave's
    # whole floor two levels against ninety of the reading's that were
    # right - Granite Cave B1F; along a cliff the reading has flat, every
    # edge is known by its look and they carry it.)
    votes = collections.defaultdict(collections.Counter)
    for cell in cells:
        for _, (dx, dy) in EDGES:
            n = (cell[0] + dx, cell[1] + dy)
            if n not in cells or (cell, n) in held:
                continue
            (ra, oa), (rb, ob) = uf.get(cell), uf.get(n)
            if ra == rb:
                continue
            a, b = cells[cell], cells[n]
            w = WALKED if (a["w"] and b["w"]) or (a["wet"] and b["wet"]) else 1
            # a thing drawn on the floor (blocked, read neither as rock nor
            # as ground: a boulder, a sign) stands on the floor walked
            # beside it as the reading has it - Granite Cave B2F's two
            # rocks went up a level with the wall behind them, tied to it
            # by one edge known by its look
            # (not one the hand gave a face, or drawn like its faces: the
            # rounded end of a mound's band, read "?" at the floor's level,
            # pulled Seafloor Cavern Room 1's mounds down to the floor)
            thing = b if a["w"] else a
            if a["w"] != b["w"] and thing["k"][0] == "?" and not (
                    THING_ROCK and table["pieces"].get((thing["t"], thing["w"]), "F") != "F"):
                w = WALKED
            d = auto[cell] - auto[n]
            if (cell, n) in looked:
                w, d = LOOK_VOTE, looked[(cell, n)]
            d += ob - oa
            if ra < rb:
                votes[(ra, rb)][d] += w
            else:
                votes[(rb, ra)][-d] += w
    for _, (ra, rb), d in sorted(((n, pair, d) for pair, got in votes.items() for d, n in got.items()),
                                 key=lambda e: (-e[0], e[1], e[2])):
        uf.join(ra, rb, d)
    comps = collections.defaultdict(list)
    for cell in cells:
        r, o = uf.get(cell)
        comps[r].append((cell, o))
    world = uf.get(WORLD)
    out = {}
    for r, members in comps.items():
        if r == world[0]:
            base = -world[1]
        else:
            # most of its walked ground where the drawing's reading had it
            at = collections.Counter()
            for cell, o in members:
                at[auto[cell] - o] += 5 if cells[cell]["w"] else 1
            base = at.most_common(1)[0][0]
        for cell, o in members:
            out[cell] = o + base
    return out, dropped


def learned_marks(table, c, pieces, kept=(), seams=()):
    """{cell: {"level": px, "piece": kind}}: the cells of a solve the table
    reads at another level, or as another piece, than the drawing's own
    reading - marks as the hand's, to lay over it (vt.apply_marks)."""
    import voxel_terraces as vt
    got, _ = levels(table, c, pieces, kept, seams)
    px = {cell: p[1] for cell, p in pieces.items()}
    px.update({cell: LEVEL * v for cell, v in got.items()})
    out = {}

    def fits(cell, kind):
        if kind == "F":
            return True
        # (a piece marked two levels tall, "E2", or falling part of one,
        # "S:8", falls the way its kind does; one the table has and this
        # does not know is not proposed)
        falls = FALLS.get(kind.split(":")[0].rstrip("0123456789"))
        return falls is not None and all(
            (cell[0] + dx, cell[1] + dy) in px
            and (px[(cell[0] + dx, cell[1] + dy)] < px[cell] - 0.5 or back((cell[0] + dx, cell[1] + dy), cell))
            for dx, dy in falls)

    def back(n, cell):
        """n, at cell's level, drawn as a face falling back onto cell: two
        faces back to back with no ground between them (Victory Road 1F: a
        mountain's last band and the west face of the mound beside it) - each
        falls to the foot they share. Read by their levels alone, both at one
        top, they were one level plate."""
        if BACK == "0" or abs(px[n] - px[cell]) > 0.5 or n in c.bridges or n in c.rails or n in c.falls or n in c.keep:
            return False
        f = features(c, n)
        falls = FALLS.get(table["strict"].get((f["t"], f["w"])))
        return falls is not None and (cell[0] - n[0], cell[1] - n[1]) in falls

    for cell in got:
        if cell in c.bridges or cell in c.rails or cell in c.falls:
            continue
        kind, top = pieces[cell]
        base = vt.split_kind(kind)[0]
        moved = abs(px[cell] - top) > 0.5
        f = features(c, cell)
        tile = (f["t"], f["w"])
        want = (table["pieces"] if moved else table["strict"]).get(tile)
        if want is not None and not fits(cell, want):
            want = None
        if moved:
            if want is None:
                want = vt.auto_piece(px, cell)[0]
            elif want != "F":
                # (its fall as its levels have it: a face of two levels)
                named = vt.auto_piece(px, cell)[0]
                if vt.split_kind(named)[0] == want:
                    want = named
            out[cell] = {"level": px[cell], "piece": want}
        elif want is not None and want != base and not (want == "F" and base == "T"):
            out[cell] = {"level": px[cell], "piece": want}
        elif want is None and SHAPE and f.get("rock") and not f["w"] and base in ("F", "S"):
            # rock left where the reading had it, on tiles the table does
            # not know well (Seafloor Cavern: no marked map draws its
            # tiles): shaped by the levels round it as a moved cell is - a
            # wall two columns wide a face in each, the end of a south face
            # its corner, the top's cell in the angle of two faces theirs.
            # Never against what the hand gave its tile, and a south face
            # only turns a corner: its end, or the angle it makes with the
            # band under it, nothing lower south of it (Seafloor Cavern Room
            # 1's wall down a diagonal: each step's last cell)
            named = vt.auto_piece(px, cell)[0]
            to = vt.split_kind(named)[0]
            if (to not in ("F", base) and (base == "F" or to in ("cSW", "cSE", "vSW", "vSE"))
                    and table["pieces"].get(tile, to) == to):
                out[cell] = {"level": px[cell], "piece": named}
    # a face, a band or a corner beside a cell that moved, the piece the
    # hand always gave its tile: kept as it is (vt.apply_marks makes the
    # piece of a neighbour that no longer meets a mark from its levels
    # alone, and a cave's band, a block at its top's level, came out flat)
    for cell in [q for q, m in out.items() if abs(m["level"] - pieces[q][1]) > 0.5]:
        for n in ((cell[0] + i, cell[1] + j) for j in (-1, 0, 1) for i in (-1, 0, 1) if i or j):
            if n in out or n not in got or n in c.bridges or n in c.rails or n in c.falls:
                continue
            kind = pieces[n][0]
            base = vt.split_kind(kind)[0]
            f = features(c, n)
            if base != "F" and table["pieces"].get((f["t"], f["w"])) == base:
                out[n] = {"level": px[n], "piece": kind}
    return out


def enabled(c, fixes=None):
    """Whether a group's levels are counted again with the table."""
    how = mode()
    if how == "all":
        return True
    import voxel_relief_fixes as vrf
    import voxel_terraces as vt
    fixes = vrf.load_fixes() if fixes is None else fixes
    # a map the hand corrected over the table's reading (the fixes file's
    # "learned": true, set by the mountain page at its first mark there)
    # keeps that reading under its marks, whatever the mode: read again
    # the old way, the few marks would lie over another map than the one
    # they corrected
    if any(fixes.get("layouts", {}).get(lid, {}).get("learned") for lid, _, _ in c.members):
        return True
    if how == "0":
        return False
    marked = set(vt.marked_layouts(fixes))
    return not any(lid in marked for lid, _, _ in c.members)
