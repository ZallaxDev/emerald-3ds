"""Maps and layouts no retail ROM has (added content) in the voxel inputs.

- tools/vtree_manifest.py describes an added layout or map with its own
  fields (a ROM one by its offset);
- tools/gen_recipe.py lets literals in only for what no retail ROM has: an
  added layout's block data, the tail appended to a tileset whose original
  comes first unchanged, a palette filling an empty slot; an original layout
  or tileset changed in place stops it;
- the builder (vtree.py) writes an added entry's fields as the generators
  read them, and rejects a malformed one.

Tiny synthetic trees and ROMs only: no game data is needed and none may ever
be committed.
Run: python -m unittest discover -s builder/tests
"""
import json
import random
import sys
import tempfile
import unittest
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "builder"))
sys.path.insert(0, str(ROOT / "tools"))

import gen_recipe  # noqa: E402
import vtree_manifest  # noqa: E402
from emerald3ds_builder import vtree  # noqa: E402
from emerald3ds_builder.recipe import Recipe, RecipeError, build_entry  # noqa: E402

ROM = random.Random(3).randbytes(8192)
ORIG_BLOCKS, ORIG_BORDER = ROM[1000:1064], ROM[2000:2008]
NEW_BLOCKS = bytes(range(200, 256)) * 2   # not in ROM
NEW_BORDER = ROM[3000:3008]


def write(root: Path, rel: str, data) -> None:
    path = root / rel
    path.parent.mkdir(parents=True, exist_ok=True)
    if isinstance(data, bytes):
        path.write_bytes(data)
    else:
        path.write_text(data, encoding="utf-8")


def make_tree(root: Path, orig_blocks: bytes = ORIG_BLOCKS) -> None:
    layouts = [
        {"id": "LAYOUT_ORIG", "name": "Orig_Layout", "width": 8, "height": 4,
         "primary_tileset": "gTileset_General", "secondary_tileset": "gTileset_Cave",
         "border_filepath": "data/layouts/Orig/border.bin", "blockdata_filepath": "data/layouts/Orig/map.bin"},
        {"id": "LAYOUT_NEW", "name": "New_Layout", "width": 7, "height": 4,
         "primary_tileset": "gTileset_General", "secondary_tileset": "gTileset_Cave",
         "border_filepath": "data/layouts/New/border.bin", "blockdata_filepath": "data/layouts/New/map.bin"},
    ]
    write(root, "data/layouts/layouts.json", json.dumps({"layouts_table_label": "gMapLayouts",
                                                          "layouts": layouts}))
    write(root, "data/layouts/Orig/map.bin", orig_blocks)
    write(root, "data/layouts/Orig/border.bin", ORIG_BORDER)
    write(root, "data/layouts/New/map.bin", NEW_BLOCKS)
    write(root, "data/layouts/New/border.bin", NEW_BORDER)
    write(root, "src/data/tilesets/metatiles.h", "")
    write(root, "src/data/tilesets/headers.h",
          "const struct Tileset gTileset_Cave =\n{\n    .metatiles = gMetatiles_Cave,\n};\n")
    (root / "data/tilesets/primary").mkdir(parents=True)
    (root / "data/tilesets/secondary").mkdir(parents=True)
    write(root, "data/maps/map_groups.json", json.dumps({"group_order": ["gMapGroup_Test"],
                                                          "gMapGroup_Test": ["Orig", "New"]}))
    write(root, "data/maps/Orig/map.json", json.dumps({"id": "MAP_ORIG", "name": "Orig", "layout": "LAYOUT_ORIG"}))
    write(root, "data/maps/New/map.json", json.dumps({
        "id": "MAP_NEW", "name": "New", "layout": "LAYOUT_NEW", "map_type": "MAP_TYPE_UNDERGROUND",
        "warp_events": [{"x": 3, "y": 1, "elevation": 3, "dest_map": "MAP_ORIG", "dest_warp_id": "0"}],
        "bg_events": [{"type": "sign", "x": 2, "y": 2, "elevation": 3, "script": "S"},
                      {"type": "hidden_item", "x": 1, "y": 1, "elevation": 3, "item": "ITEM_POTION"}]}))
    write(root, "include/constants/map_types.h", "#define MAP_TYPE_UNDERGROUND 5\n")
    write(root, "include/constants/metatile_behaviors.h", "enum {\n    MB_NORMAL,\n    MB_TALL_GRASS,\n};\n")


SYMS = {"Orig_Layout": 0x100, "Orig": 0x200, "gTileset_Cave": 0x300}


class ManifestTests(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self._tmp.cleanup)
        self.tree = Path(self._tmp.name)
        make_tree(self.tree)
        self.meta = vtree_manifest.metadata(self.tree, SYMS)

    def test_rom_layout_by_offset_added_layout_by_fields(self):
        orig, new = self.meta["layouts"]
        self.assertEqual(orig["rom"], 0x100)
        self.assertNotIn("width", orig)
        self.assertNotIn("rom", new)
        self.assertEqual((new["width"], new["height"], new["secondary_tileset"]), (7, 4, "gTileset_Cave"))

    def test_added_map_carries_its_events(self):
        orig, new = self.meta["maps"]
        self.assertEqual(orig["rom"], 0x200)
        self.assertNotIn("rom", new)
        self.assertEqual(new["warp_events"], [{"x": 3, "y": 1, "elevation": 3,
                                               "dest_map": "MAP_ORIG", "dest_warp_id": 0}])
        # only signs, as read_map keeps them
        self.assertEqual(new["bg_events"], [{"type": "sign", "x": 2, "y": 2, "elevation": 3}])
        self.assertEqual((new["layout"], new["map_type"], new["connections"]),
                         ("LAYOUT_NEW", "MAP_TYPE_UNDERGROUND", []))

    def test_only_added_layouts_block_data_may_be_literal(self):
        self.assertEqual(vtree_manifest.added_layout_blockdata(self.meta), {"data/layouts/New/map.bin"})


class RecipeInputTests(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self._tmp.cleanup)
        self.tree = Path(self._tmp.name)

    def inputs(self):
        meta = vtree_manifest.metadata(self.tree, SYMS)
        cover = gen_recipe.Cover(ROM)
        return gen_recipe.voxel_inputs(self.tree, ROM, cover, meta), bytes(cover.literals)

    def test_added_block_data_ships_as_literals_and_rebuilds(self):
        make_tree(self.tree)
        inputs, literals = self.inputs()
        self.assertEqual([e["path"] for e in inputs],
                         ["data/layouts/Orig/map.bin", "data/layouts/Orig/border.bin",
                          "data/layouts/New/map.bin", "data/layouts/New/border.bin"])
        self.assertEqual(inputs[0]["ops"], [["C", 1000, 64]])
        self.assertTrue(literals)
        for entry in inputs:
            self.assertEqual(build_entry(entry, ROM, literals, []), (self.tree / entry["path"]).read_bytes())

    def test_changed_original_layout_stops_the_recipe(self):
        make_tree(self.tree, orig_blocks=bytes(range(64)))
        with self.assertRaises(SystemExit) as ctx:
            self.inputs()
        self.assertIn("data/layouts/Orig/map.bin", str(ctx.exception))

    def test_changed_tileset_stops_the_recipe(self):
        make_tree(self.tree)
        write(self.tree, "data/tilesets/secondary/cave/tiles.4bpp", bytes(range(32)) * 4)
        with self.assertRaises(SystemExit) as ctx:
            self.inputs()
        self.assertIn("data/tilesets/secondary/cave/tiles.4bpp", str(ctx.exception))


def lz77(data: bytes) -> bytes:
    """An all-literal LZ77 (type 0x10) stream, as the game's decompressor reads it."""
    out = bytearray([0x10]) + len(data).to_bytes(3, "little")
    for i in range(0, len(data), 8):
        out += b"\x00" + data[i:i + 8]
    return bytes(out)


TAIL = bytes(range(100, 164))          # appended content: not in ROM
ORIG_TILES = ROM[4000:4128]
ORIG_METATILES = ROM[5000:5064]
PAL_EMPTY, PAL_USED = 6144, 6176         # two palette slots of the ROM


class TilesetExtensionTests(unittest.TestCase):
    """A patch may append to an original tileset; the original part must come
    out of the ROM unchanged, at its own symbol."""

    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self._tmp.cleanup)
        self.tree = Path(self._tmp.name)
        make_tree(self.tree)
        rom = bytearray(ROM)
        stream = lz77(ORIG_TILES)
        self.lz_at = 7000
        rom[self.lz_at:self.lz_at + len(stream)] = stream
        rom[PAL_EMPTY:PAL_EMPTY + 32] = bytes(32)
        self.rom = bytes(rom)
        self.originals = {"data/tilesets/secondary/cave/tiles.4bpp": ["Z", self.lz_at],
                          "data/tilesets/secondary/cave/metatiles.bin": ["C", 5000, 64],
                          "data/tilesets/secondary/cave/palettes/07.gbapal": ["P", PAL_EMPTY],
                          "data/tilesets/secondary/cave/palettes/08.gbapal": ["P", PAL_USED]}
        write(self.tree, "src/data/tilesets/metatiles.h",
              'const u16 gMetatiles_Cave[] = INCBIN_U16("data/tilesets/secondary/cave/metatiles.bin");\n')
        write(self.tree, "data/tilesets/secondary/cave/metatiles.bin", ORIG_METATILES)

    def inputs(self):
        meta = vtree_manifest.metadata(self.tree, SYMS)
        cover = gen_recipe.Cover(self.rom)
        out = gen_recipe.voxel_inputs(self.tree, self.rom, cover, meta, self.originals)
        for entry in out:
            self.assertEqual(build_entry(entry, self.rom, bytes(cover.literals), []),
                             (self.tree / entry["path"]).read_bytes())
        return {e["path"]: e for e in out}

    def test_appended_tiles_and_metatiles_rebuild_the_original_from_the_rom(self):
        write(self.tree, "data/tilesets/secondary/cave/tiles.4bpp", ORIG_TILES + TAIL)
        write(self.tree, "data/tilesets/secondary/cave/metatiles.bin", ORIG_METATILES + TAIL)
        got = self.inputs()
        self.assertEqual(got["data/tilesets/secondary/cave/tiles.4bpp"]["ops"][0], ["Z", self.lz_at])
        self.assertEqual(got["data/tilesets/secondary/cave/metatiles.bin"]["ops"][0], ["C", 5000, 64])

    def test_change_inside_the_original_stops_the_recipe(self):
        for name, original in (("tiles.4bpp", ORIG_TILES), ("metatiles.bin", ORIG_METATILES)):
            with self.subTest(name=name):
                changed = bytearray(original + TAIL)
                changed[5] ^= 0xFF
                write(self.tree, "data/tilesets/secondary/cave/" + name, bytes(changed))
                with self.assertRaises(SystemExit) as ctx:
                    self.inputs()
                self.assertIn(name, str(ctx.exception))
                write(self.tree, "data/tilesets/secondary/cave/" + name, original)

    def test_palette_may_fill_only_an_empty_slot(self):
        write(self.tree, "data/tilesets/secondary/cave/palettes/07.gbapal", TAIL[:32])
        self.inputs()
        write(self.tree, "data/tilesets/secondary/cave/palettes/08.gbapal", TAIL[32:64])
        with self.assertRaises(SystemExit) as ctx:
            self.inputs()
        self.assertIn("palettes/08.gbapal", str(ctx.exception))

    def test_originals_are_found_by_symbol(self):
        write(self.tree, "src/data/tilesets/graphics.h",
              'const u32 gTilesetTiles_Cave[] = INCBIN_U32("data/tilesets/secondary/cave/tiles.4bpp.lz");\n'
              "const u16 gTilesetPalettes_Cave[][16] =\n{\n"
              '    INCBIN_U16("data/tilesets/secondary/cave/palettes/00.gbapal"),\n'
              '    INCBIN_U16("data/tilesets/secondary/cave/palettes/01.gbapal"),\n};\n')
        found = vtree_manifest.tileset_originals(
            self.tree, {"gTilesetTiles_Cave": 0x10, "gTilesetPalettes_Cave": 0x40, "gMetatiles_Cave": 0x80},
            {"gMetatiles_Cave": 64})
        self.assertEqual(found, {"data/tilesets/secondary/cave/tiles.4bpp": ["Z", 0x10],
                                 "data/tilesets/secondary/cave/palettes/00.gbapal": ["P", 0x40],
                                 "data/tilesets/secondary/cave/palettes/01.gbapal": ["P", 0x60],
                                 "data/tilesets/secondary/cave/metatiles.bin": ["C", 0x80, 64]})


class BuilderTreeTests(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self._tmp.cleanup)
        self.root = Path(self._tmp.name)

    def recipe(self, layout=None, map_=None):
        layout = layout or {"id": "LAYOUT_NEW", "name": "New_Layout", "width": 7, "height": 4,
                            "primary_tileset": "gTileset_General", "secondary_tileset": "gTileset_Cave",
                            "border_filepath": "data/layouts/New/border.bin",
                            "blockdata_filepath": "data/layouts/New/map.bin"}
        map_ = map_ or {"folder": "New", "id": "MAP_NEW", "name": "New", "group": 0, "num": 0,
                        "layout": "LAYOUT_NEW", "map_type": "MAP_TYPE_UNDERGROUND",
                        "warp_events": [{"x": 3, "y": 1, "elevation": 3, "dest_map": "MAP_ORIG",
                                         "dest_warp_id": 0}],
                        "bg_events": [], "connections": []}
        vt = {"tilesets": {}, "layouts_table_label": "gMapLayouts", "layouts": [layout], "maps": [map_],
              "metatiles_h": [], "headers_h": [], "map_types": {}, "connection_directions": {},
              "metatile_behaviors": [["MB_NORMAL", 0]]}
        return Recipe(engine_abi=0, rom_sha1="ab" * 20, release="t",
                      inputs=[{"path": "data/layouts/New/map.bin", "size": 4, "crc": zlib.crc32(b"\x01\x02\x03\x04"),
                               "ops": [["L", 0, 4]]}],
                      vtree=vt, literals=b"\x01\x02\x03\x04")

    def test_added_layout_and_map_written_as_read_from_a_rom(self):
        vtree._build_tree(ROM, self.recipe(), self.root, None)
        layouts = json.loads((self.root / "data/layouts/layouts.json").read_text())["layouts"]
        self.assertEqual(layouts[0]["width"], 7)
        self.assertEqual(layouts[0]["secondary_tileset"], "gTileset_Cave")
        record = json.loads((self.root / "data/maps/New/map.json").read_text())
        self.assertEqual(record["layout"], "LAYOUT_NEW")
        self.assertEqual(record["warp_events"][0]["dest_map"], "MAP_ORIG")
        self.assertEqual((self.root / "data/layouts/New/map.bin").read_bytes(), b"\x01\x02\x03\x04")

    def test_malformed_added_layout_is_a_recipe_error(self):
        for bad in ({"width": "7"}, {"height": 0}, {"secondary_tileset": None}, {"width": None}):
            layout = {"id": "LAYOUT_NEW", "name": "New_Layout", "width": 7, "height": 4,
                      "primary_tileset": "gTileset_General", "secondary_tileset": "gTileset_Cave",
                      "border_filepath": "data/layouts/New/border.bin",
                      "blockdata_filepath": "data/layouts/New/map.bin"}
            layout.update(bad)
            with self.subTest(bad=bad), self.assertRaises(RecipeError):
                vtree._build_tree(ROM, self.recipe(layout=layout), self.root, None)

    def test_malformed_added_map_is_a_recipe_error(self):
        for bad in ({"layout": None}, {"warp_events": "x"}, {"bg_events": [1]}, {"connections": None}):
            map_ = {"folder": "New", "id": "MAP_NEW", "name": "New", "group": 0, "num": 0,
                    "layout": "LAYOUT_NEW", "map_type": "MAP_TYPE_UNDERGROUND",
                    "warp_events": [], "bg_events": [], "connections": []}
            map_.update(bad)
            with self.subTest(bad=bad), self.assertRaises(RecipeError):
                vtree._build_tree(ROM, self.recipe(map_=map_), self.root, None)


if __name__ == "__main__":
    unittest.main()
