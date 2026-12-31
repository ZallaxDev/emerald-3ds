#!/usr/bin/env python3
"""Run the actual ordered geometry collectors with synthetic worker inputs.

No game assets or devkitARM required. The production serial and parallel
paths share their per-model/per-layout functions; these fixtures exercise
fork workers, fallback, interleaved groups, and global cut-variant remapping.
"""
import ast
import collections
import os
import sys
import types
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1] / "scripts"
sys.path.insert(0, str(ROOT))
from voxel_profile import configuration  # noqa: E402


def load(filename, names):
    tree = ast.parse((ROOT / filename).read_text(encoding="utf-8"))
    body = [n for n in tree.body if isinstance(n, ast.FunctionDef) and n.name in names]
    assert {n.name for n in body} == set(names)
    exec(compile(ast.Module(body=body, type_ignores=[]), filename, "exec"), globals())


class FixtureModel:
    pass


class FixtureLayout:
    def __init__(self, lid):
        self.id = lid


vb = types.SimpleNamespace(Model=FixtureModel, LayoutArt=FixtureLayout)


def _build_model_spec(spec, layouts):
    # Simple fake parts, but keep the actual collector and IPC.
    lid = spec["layout"]
    if lid not in layouts:
        layouts[lid] = FixtureLayout(lid)
    model = FixtureModel()
    model.name, model.spec, model.layout = spec["name"], spec, layouts[lid]
    model.prisms = spec["parts"]()
    model.mesh = (model.name, tuple(model.prisms))
    model.pid = os.getpid()
    if spec.get("unpicklable"):
        model.callback = lambda: "serial preserved"
    if not spec.get("bare_at"):
        return [model]
    twin = FixtureModel()
    twin.name = model.name + "_bare"
    twin.spec = dict(spec, name=twin.name, bare=True,
                     reused_at=[(l, x, y, None) for l, x, y in spec["bare_at"]])
    twin.layout = model.layout
    twin.prisms = model.prisms
    twin.mesh = (twin.name, tuple(twin.prisms))
    twin.pid = model.pid
    return [model, twin]


_MODEL_BUILD_STATE = None


def model_fixture():
    load("gen_voxel_buildings.py", ("_parallel_model_spec", "_independent_model_indices",
                                    "_build_model_in_worker", "_restore_worker_models",
                                    "_build_models_parallel"))
    shared = object()
    specs = []
    for i in range(8):
        part = shared if i in (2, 4) else "part%d" % i
        def parts(p=(part,)):
            return p
        specs.append({"name": f"m{i}", "layout": "L", "interior": "room",
                      "art": 1, "parts": parts})
    specs[1]["bare_at"] = [("L", 2, 4)]
    specs[3]["unpicklable"] = True
    specs[5]["relief_bare"] = True
    models = _build_models_parallel(specs, list(range(8)), {}, 2)
    assert [m.name for m in models] == ["m0", "m1", "m1_bare", "m2", "m3", "m4", "m5", "m6", "m7"]
    assert models[0].pid != os.getpid()
    assert models[1].pid != os.getpid()
    assert models[1].layout is models[2].layout
    assert models[2].spec["reused_at"] == [("L", 2, 4, None)]
    assert models[3].pid == os.getpid() and models[5].pid == os.getpid()
    assert models[4].callback() == "serial preserved" and models[4].pid == os.getpid()
    assert models[6].pid == os.getpid()
    assert models[7].pid != os.getpid()


_RELIEF_EXPORT_STATE = None


def drawn_group(lid):
    return {"A": "one", "B": "two", "C": "one", "D": None, "E": "two"}[lid]


def _export_layout(lid, index, world, variants, cuts, tables):
    keys = {"A": ("red", "blue"), "B": ("blue", "cyan"), "C": ("red", "green"),
            "D": ("cyan", "red"), "E": ("green", "blue")}[lid]
    for n, key in enumerate(keys):
        if key not in variants:
            variants[key] = (len(variants), index[lid])
        cuts.append((index[lid], n, 2, variants[key][0], 16, 0, 0, 0, 0))
    # A cut without a variant must retain its sentinel.
    cuts.append((index[lid], 2, 2, 0xFFFF, 0, 0, 0, 0, 0))
    tables.append((index[lid], [world[lid]], 1, 1, 0))


def terrain_fixture():
    load("gen_voxel_relief.py", ("_export_layout_group", "_merge_layout_export",
                                 "_parallel_layout_exports"))
    lids = list("ABCDE")
    index = {lid: n for n, lid in enumerate(lids, 1)}
    world = dict.fromkeys(lids, 4)
    expected = ({}, [], [])
    for lid in lids:
        _export_layout(lid, index, world, *expected)
    actual = ({}, [], [])
    _parallel_layout_exports(lids, index, world, *actual, 2)
    assert actual == expected, (actual, expected)


if __name__ == "__main__":
    if sys.platform.startswith("linux"):
        model_fixture()
        terrain_fixture()
        print("PASS ordered parallel geometry, shared-part exclusion, fallback and global ID remap")
    else:
        print("SKIP Linux fork worker fixtures")
