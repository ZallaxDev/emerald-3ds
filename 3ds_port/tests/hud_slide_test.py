#!/usr/bin/env python3
"""The info boxes' way in at the battle's start: a box's picture is where its
left half is for every step, the ones with the half still outside included
(HudPictureEntry, src/video/hud.inc)."""
from pathlib import Path
import os
import subprocess
import tempfile

HUD = (Path(__file__).resolve().parents[1] / "src/video/hud.inc").read_text(encoding="utf-8")


def function(start):
    begin = HUD.index(start + "(unsigned i")
    return HUD[begin:HUD.index("\n}\n", begin) + 3] + "\n"


SOURCE = r'''
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#define CTR_HUD_W 160
#define CTR_HUD_H 64
#define CTR_BATTLE_ZOOM 1.4f
static struct { uint16_t oam[512]; } sMemory;
static const unsigned char gCtrObjDims[3][4][2] = {{{8, 8}, {16, 16}, {32, 32}, {64, 64}}};
''' + "".join(function(s) for s in ("static bool OamPlace", "static bool HudEntry", "static bool HudPictureEntry")) + r'''
int main(void)
{
    int bad = 0;
    /* From the left (the foe's, -103 to 12; a double's, -115 on), and from
     * the right (the player's, 126 to 241). */
    for (int from = -115; from <= 245; ++from)
    {
        unsigned p;
        int x, y, w, h;

        sMemory.oam[0] = 30;
        sMemory.oam[1] = (uint16_t)((from & 511) | 3 << 14);
        if (!HudPictureEntry(0, &p, &x, &y, &w, &h)) { printf("%d: not drawn\\n", from); bad = 1; }
        /* At -115 the picture is wholly outside, either way. */
        else if (x != from && from > -115) { printf("%d: at %d\\n", from, x); bad = 1; }
    }
    return bad;
}
'''
with tempfile.TemporaryDirectory() as tmp:
    c, exe = Path(tmp) / "t.c", Path(tmp) / "t.exe"
    c.write_text(SOURCE.replace("\\\\n", "\\n"), encoding="utf-8")
    subprocess.run([os.environ.get("CC", "gcc"), "-std=gnu11", "-Wall", "-Wextra", str(c), "-o", str(exe), "-lm"], check=True)
    subprocess.run([str(exe)], check=True)
print("hud slide: ok")
