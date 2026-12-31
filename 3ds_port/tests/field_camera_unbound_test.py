#!/usr/bin/env python3
"""The field's camera with the field's tilemaps gone: nothing is drawn.

Entering a link room frees the tilemaps and moves the player in the middle of
a frame, and the camera still runs in it: field_camera.c's own functions, with
that very state, must not write through the freed buffers, and must leave the
terrain to be drawn whole by the load that follows.
"""
import argparse
import os
import re
import subprocess
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parents[1]
STUBS = r"""
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
typedef unsigned char u8; typedef short s16; typedef unsigned short u16; typedef u8 bool8;
#define TRUE 1
#define FALSE 0
#define PORT_BRIDGE
#define PLATFORM_3DS
#define FIELD_CAMERA_VIEW_LEFT 0
#define FIELD_CAMERA_VIEW_RIGHT 32
#define METATILE_LAYER_TYPE_COVERED 1
struct MapLayout { int unused; };
static struct { const struct MapLayout *mapLayout; } gMapHeader;
static struct { bool8 copyBGToVRAM; } sFieldCameraOffset;
static struct { unsigned viewsSkipped, slicesSkipped, cellsSkipped; } sTerrainStats;
static u16 *gOverworldTilemapBuffer_Bg1, *gOverworldTilemapBuffer_Bg2, *gOverworldTilemapBuffer_Bg3;
static s16 sMapWindowX, sMapWindowY;
static bool8 sTerrainStale;
static u8 sDoorCellCount;
static int sPictureX, sPictureY, sDrawn;
static bool CtrFieldTerrain_Wanted(void) { return true; }
static void PortDoor_Forget(void) {}
static void GetMapWindow(s16 *x, s16 *y) { *x = sPictureX; *y = sPictureY; }
static void Draw(void)
{
    gOverworldTilemapBuffer_Bg1[0] = gOverworldTilemapBuffer_Bg2[0] = gOverworldTilemapBuffer_Bg3[0] = 1;
    ++sDrawn;
}
static void DrawWholeMapViewInternal(int x, int y, const struct MapLayout *layout) { (void)x; (void)y; (void)layout; Draw(); }
static void DrawMapWindowColumn(int x, bool8 drawn) { (void)x; if (drawn) Draw(); }
static void DrawMapWindowRow(int y, bool8 drawn) { (void)y; if (drawn) Draw(); }
static int MapPosToBgTilemapOffset(void *camera, int x, int y) { (void)camera; (void)x; (void)y; return 0; }
static void ForgetDoorCells(int left, int right, int top, int bottom) { (void)left; (void)right; (void)top; (void)bottom; }
static void RememberDoorCell(int x, int y, const u16 *tiles) { (void)x; (void)y; (void)tiles; }
static void DrawMetatileAt(const struct MapLayout *layout, u16 offset, int x, int y) { (void)layout; (void)offset; (void)x; (void)y; Draw(); }
static void DrawMetatile(int layer, const u16 *tiles, u16 offset) { (void)layer; (void)tiles; (void)offset; Draw(); }
"""
MAIN = r"""
int main(void)
{
    static u16 bg[3][4], tiles[8];

    /* The room's place while the counter's tilemaps are already gone; a step
     * of one and a tile drawn there too. */
    sPictureX = 5, sPictureY = 8, sMapWindowX = 10, sMapWindowY = 4;
    UpdateMapWindow();
    assert(sMapWindowX == 5 && sMapWindowY == 8);
    ++sPictureX, ++sPictureY;
    UpdateMapWindow();
    CurrentMapDrawMetatileAt(1, 1);
    DrawDoorMetatileAt(1, 1, tiles);
    assert(sDrawn == 0 && sTerrainStale);

    /* The room loaded: drawn whole, then as ever. */
    gOverworldTilemapBuffer_Bg1 = bg[0], gOverworldTilemapBuffer_Bg2 = bg[1], gOverworldTilemapBuffer_Bg3 = bg[2];
    DrawWholeMapView();
    assert(sDrawn == 1 && !sTerrainStale);
    ++sPictureX;
    UpdateMapWindow();
    CurrentMapDrawMetatileAt(1, 1);
    assert(sDrawn == 3 && !sTerrainStale);
    puts("PASS field camera: nothing drawn with the field's tilemaps gone, all of it once they are back");
    return 0;
}
"""


def function(text, name):
    match = re.search(r"^(?:static )?\w+ %s\([^;{]*\)\n\{.*?^\}\n" % name, text, re.S | re.M)
    assert match, name
    return match.group(0)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--tree", default=str(HERE.parent))
    game = (Path(parser.parse_args().tree) / "src/field_camera.c").read_text(encoding="utf-8")
    source = STUBS + "".join(function(game, n) for n in (
        "TerrainDrawn", "DrawWholeMapView", "UpdateMapWindow", "CurrentMapDrawMetatileAt", "DrawDoorMetatileAt")) + MAIN
    with tempfile.TemporaryDirectory() as folder:
        c, exe = Path(folder) / "t.c", Path(folder) / "t.exe"
        c.write_text(source, encoding="utf-8")
        subprocess.run([os.environ.get("HOSTCC") or "gcc", "-std=gnu99", "-Wall", "-Wextra", "-Werror", str(c),
                        "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)


if __name__ == "__main__":
    main()
