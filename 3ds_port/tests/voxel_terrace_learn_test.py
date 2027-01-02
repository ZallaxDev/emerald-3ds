#!/usr/bin/env python3
"""What the hand marks teach the terraces (voxel_terrace_learn.py): the levels
tied by pairs of tiles, a pair marked both ways left alone, a seam never
moved, and a map read as before while it is off.

--report RELIEF: each marked group read from the marks of all the others,
against its own marks (RELIEF: a relief.bin before the terraces, the
editor's cache/relief_export.bin) - the edges beside a marked cell the
drawing's reading has wrong, and this.

--synthetic: run the six synthetic fixtures without game data or art. The
real-map integration test remains available with the original invocation."""

import collections
import os
import pathlib
import sys
from unittest.mock import patch

PORT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(PORT / "scripts"))

import voxel_terrace_learn as vtl  # noqa: E402

# The real terraces module imports the tileset/graphics pipeline at import
# time. For the synthetic tests, compile its exact pure piece helpers instead
# of requiring a decomp-layout game tree. learned_marks imports the module
# by name, so expose those production helpers under that name in this process.
SYNTHETIC = len(sys.argv) == 2 and sys.argv[1] == "--synthetic"
if SYNTHETIC:
    import ast
    import types

    source = PORT / "scripts" / "voxel_terraces.py"
    tree = ast.parse(source.read_text(encoding="utf-8"), str(source))
    vt = types.ModuleType("voxel_terraces")
    functions = {"split_kind", "auto_piece", "_named"}
    nodes = [node for node in tree.body
             if (isinstance(node, ast.FunctionDef) and node.name in functions)
             or (isinstance(node, ast.Assign)
                 and any(isinstance(target, ast.Name) and target.id == "LEVEL"
                         for target in node.targets))]
    exec(compile(ast.Module(body=nodes, type_ignores=[]), str(source), "exec"), vars(vt))
    sys.modules["voxel_terraces"] = vt
else:
    import voxel_terraces as vt  # noqa: E402



class FakeCells:
    keep = frozenset()
    bridges = rails = falls = frozenset()


def feats(tiles, walked=()):
    """vtl.features over {cell: tile}."""
    def features(c, cell):
        return {"t": ("ts", tiles[cell]), "w": cell in walked, "wet": False, "mt": tiles[cell],
                "k": (None, None, False, None)}
    return features


def table_of(pairs, pieces=None):
    """A table of {(tile a, tile b, direction): {levels between: times}}."""
    out = {}
    for (a, b, dr), got in pairs.items():
        out[("tile", ("ts", a), ("ts", b), dr)] = collections.Counter(got)
    return {"pairs": out, "pieces": dict(pieces or {}), "strict": dict(pieces or {})}


def test_offsets():
    uf = vtl._Offsets()
    assert uf.join("a", "b", 1) and uf.join("b", "c", 2)
    assert uf.join("a", "c", 3) and not uf.join("a", "c", 2)
    (ra, oa), (rc, oc) = uf.get("a"), uf.get("c")
    assert ra == rc and oa - oc == 3


def test_levels_counted_again():
    # a top (1), its face (2) and the ground (3) in a column, read flat by
    # the drawing: the table has the face's foot a level under it
    tiles = {(0, 0): 1, (0, 1): 2, (0, 2): 3, (1, 0): 1, (1, 1): 2, (1, 2): 3}
    pieces = {cell: ("F", 0) for cell in tiles}
    table = table_of({(1, 2, "S"): {0: 9}, (2, 3, "S"): {1: 9}})
    with patch.object(vtl, "features", feats(tiles, walked={(0, 2), (1, 2)})):
        got, dropped = vtl.levels(table, FakeCells(), pieces)
    assert dropped == 0
    # (the walked ground stays where the reading had it: the rock rises)
    assert got == {(0, 0): 1, (0, 1): 1, (0, 2): 0, (1, 0): 1, (1, 1): 1, (1, 2): 0}, got
    with patch.object(vtl, "features", feats(tiles, walked={(0, 2), (1, 2)})):
        marks = vtl.learned_marks(table, FakeCells(), pieces)
    assert marks[(0, 1)] == {"level": 16, "piece": "S"} and marks[(0, 0)] == {"level": 16, "piece": "F"}, marks
    assert (0, 2) not in marks


def test_marked_both_ways():
    # a pair the hand marked level as often as a step says nothing; one
    # seen twice is not known yet
    table = table_of({(1, 2, "S"): {0: 5, 1: 5}, (2, 3, "S"): {1: 2}})
    a, b, c = ({"t": ("ts", t), "w": False, "mt": t, "k": None} for t in (1, 2, 3))
    assert vtl.predict(table, a, b, "S") is None and vtl.predict(table, b, c, "S") is None
    table = table_of({(1, 2, "S"): {0: 1, 1: 19}})
    assert vtl.predict(table, a, b, "S")[0] == 1


def test_door_keeps_its_step():
    # a door (walked, drawn in the wall, a level over the floor before it)
    # read by its look as level with that floor and with the wall beside
    # it: the reading's step between the two walked cells stands
    wall, door, floor = (0, 0), (1, 0), (1, 1)
    tiles = {wall: 1, door: 2, (0, 1): 3, floor: 3}
    pieces = {wall: ("S", 16), door: ("S", 16), (0, 1): ("F", 0), floor: ("F", 0)}
    look = (len(vtl.TIERS) - vtl.CLOSE) * 1e6 - 5e5 + 5
    said = {(1, 2, "E"): (0.0, look), (2, 3, "S"): (0.0, look)}
    with patch.object(vtl, "features", feats(tiles, walked={door, (0, 1), floor})), \
            patch.object(vtl, "predict", lambda t, a, b, dr: said.get((a["t"][1], b["t"][1], dr))):
        got, _ = vtl.levels({}, FakeCells(), pieces)
    assert got == {wall: 1, door: 1, (0, 1): 0, floor: 0}, got


def test_door_in_a_wall_is_its_first_face():
    # a warp walked into a wall (rock north of it), read level with the
    # floor walked up to it: a level over that floor, the rock beside it
    # with it, whatever the floor's walking says
    hole, door, side, floor, front = (1, 0), (1, 1), (0, 1), (0, 2), (1, 2)
    tiles = {hole: 1, door: 2, side: 3, floor: 4, front: 4}
    pieces = {hole: ("S", 32), door: ("F", 0), side: ("F", 0), floor: ("F", 0), front: ("F", 0)}
    base = feats(tiles, walked={door, floor, front})

    def features(c, cell):
        f = base(c, cell)
        return dict(f, rock=cell in (hole, side), door=cell == door)
    said = {(3, 2, "E"): (0.0, (len(vtl.TIERS) - vtl.CLOSE + 1) * 1e6 + 5)}
    with patch.object(vtl, "features", features), \
            patch.object(vtl, "predict", lambda t, a, b, dr: said.get((a["t"][1], b["t"][1], dr))):
        got, _ = vtl.levels({}, FakeCells(), pieces)
    assert got[door] - got[front] == 1 and got[side] == got[door], got
    with patch.object(vtl, "DOOR", False), patch.object(vtl, "features", features), \
            patch.object(vtl, "predict", lambda t, a, b, dr: said.get((a["t"][1], b["t"][1], dr))):
        got, _ = vtl.levels({}, FakeCells(), pieces)
    assert got[door] == got[front], got


def test_seam_stays():
    # the same column with its ground on a seam, at 2: all of it counts from there
    tiles = {(0, 0): 1, (0, 1): 2, (0, 2): 3}
    pieces = {cell: ("F", 32) for cell in tiles}
    table = table_of({(1, 2, "S"): {0: 9}, (2, 3, "S"): {1: 9}})
    with patch.object(vtl, "features", feats(tiles)):
        got, _ = vtl.levels(table, FakeCells(), pieces, seams={(0, 0)})
    assert got == {(0, 0): 2, (0, 1): 2, (0, 2): 1}, got


def test_off_reads_as_before():
    # off (the default), a map's reading carries no learned mark and its
    # pieces are the drawing's own
    with patch.dict(os.environ, {"VOXEL_TERRACE_LEARN": "0"}):
        auto = vt.solve_auto("LAYOUT_GRANITE_CAVE_STEVENS_ROOM")
    assert auto["learned"] == {} and auto["drawn"] is auto["pieces"]
    # on, the marks' zero is still the drawing's
    table = vtl.model()
    new = vt.solve_auto("LAYOUT_GRANITE_CAVE_STEVENS_ROOM", learn=table)
    assert vt.zero_of(new) == vt.zero_of(auto)
    assert all(cell in new["pieces"] for cell in new["learned"])


def _report_group(args):
    lid, path = args
    import voxel_relief_fixes as vrf
    ref = vrf.parse(open(path, "rb").read())
    table = vtl.train(exclude=[m[0] for m in vt.group_of(lid)])
    old = vt.solve_auto(lid, ref, learn=False)
    new = vt.solve_auto(lid, ref, learn=table)
    c = old["cells"]
    marks = vt.load_marks(c, zero=vt.zero_of(old))
    want = vt.finish(old, marks)["pieces"]
    n = collections.Counter(marked=len(marks), learned=len(new["learned"]))
    for cell in want:
        if cell in c.keep or cell not in old["pieces"]:
            continue
        # (the pieces the hand named: the piece's kind alone, its level is the edges')
        if marks.get(cell, {}).get("piece") not in (None, "auto"):
            kind = vt.split_kind(want[cell][0])[0]
            n["pieces"] += 1
            n["pold"] += vt.split_kind(old["pieces"][cell][0])[0] != kind
            n["pnew"] += vt.split_kind(new["pieces"][cell][0])[0] != kind
        for dx, dy in ((1, 0), (0, 1)):
            q = (cell[0] + dx, cell[1] + dy)
            if q not in want or q in c.keep or q not in old["pieces"] or not (cell in marks or q in marks):
                continue
            d = want[cell][1] - want[q][1]
            n["edges"] += 1
            n["old"] += abs(old["pieces"][cell][1] - old["pieces"][q][1] - d) > 0.5
            n["new"] += abs(new["pieces"][cell][1] - new["pieces"][q][1] - d) > 0.5
    return lid, n


def report(path):
    from concurrent.futures import ProcessPoolExecutor
    lids, done = [], set()
    for lid in vt.marked_layouts():
        if lid not in done and lid not in vt.TWINS:      # (a twin: its layout's marks again)
            done.update(m[0] for m in vt.group_of(lid))
            lids.append(lid)
    total = collections.Counter()
    print("%-34s %6s %6s | %6s %6s %6s | %6s %6s %6s" % ("group, read without its marks", "marked", "learnt",
                                                         "edges", "old", "new", "pieces", "old", "new"))
    with ProcessPoolExecutor(os.cpu_count() or 1) as pool:
        for lid, n in pool.map(_report_group, [(lid, path) for lid in lids]):
            total.update(n)
            print("%-34s %6d %6d | %6d %6d %6d | %6d %6d %6d" % (
                lid[7:], n["marked"], n["learned"], n["edges"], n["old"], n["new"], n["pieces"], n["pold"], n["pnew"]))
    print("%-34s %6d %6d | %6d %6d %6d | %6d %6d %6d" % (
        "TOTAL", total["marked"], total["learned"], total["edges"], total["old"], total["new"],
        total["pieces"], total["pold"], total["pnew"]))


if __name__ == "__main__":
    if len(sys.argv) > 2 and sys.argv[1] == "--report":
        report(sys.argv[2])
    else:
        for name, fn in list(globals().items()):
            if name.startswith("test_"):
                if SYNTHETIC and name == "test_off_reads_as_before":
                    continue  # needs actual game map and tile assets
                fn()
                print("ok", name)
