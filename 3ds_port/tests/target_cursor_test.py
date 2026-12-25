#!/usr/bin/env python3
"""A tap on a target in a double battle: the sprite aimed at is still shown after it.

The port's SetTargetCursor and the game's own blinking callbacks, compiled
together: a tap on the foe the cursor is not on moves it and answers in one
frame, whatever an animation left in the sprite's data.
"""
import argparse
import re
import subprocess
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parents[1]
STUBS = r"""
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef unsigned char u8; typedef short s16; typedef u8 bool8;
#define TRUE 1
#define FALSE 0
#define SE_SELECT 5
#define BOUNCE_HEALTHBOX 0
struct Sprite { s16 data[8]; void (*callback)(struct Sprite *); unsigned invisible:1; };
static struct Sprite gSprites[4];
static u8 gBattlerSpriteIds[4] = {0, 1, 2, 3}, gMultiUsePlayerCursor;
static void PlaySE(int se) { (void)se; }
static void EndBounceEffect(u8 battler, u8 which) { (void)battler; (void)which; }
static void SpriteCallbackDummy_2(struct Sprite *sprite) { (void)sprite; }
static void SpriteCB_BlinkVisible(struct Sprite *sprite);
"""
MAIN = r"""
static void Animate(void) { for (int i = 0; i < 4; ++i) gSprites[i].callback(&gSprites[i]); }
static void Answer(void) { gSprites[gBattlerSpriteIds[gMultiUsePlayerCursor]].callback = SpriteCB_HideAsMoveTarget; }

int main(void)
{
    for (int stale = 0; stale < 4; ++stale)
        for (int wait = 1; wait < 40; ++wait)
            for (int back = 0; back < 2; ++back)
            {
                memset(gSprites, 0, sizeof(gSprites));
                for (int i = 0; i < 4; ++i) { gSprites[i].callback = SpriteCallbackDummy_2; gSprites[i].data[4] = stale; }
                gMultiUsePlayerCursor = 1;
                gSprites[1].callback = SpriteCB_ShowAsMoveTarget;   /* the move chosen (HandleInputChooseMove) */
                for (int i = 0; i < wait; ++i) Animate();
                SetTargetCursor(3);
                if (back) SetTargetCursor(1);                       /* the D-pad and a tap in one frame */
                Answer();
                for (int i = 0; i < 20; ++i) Animate();
                assert(!gSprites[1].invisible && !gSprites[3].invisible);
            }
    puts("PASS target cursor: a tap on either foe leaves both shown, at any moment of the blinking");
    return 0;
}
"""


def function(text, name):
    match = re.search(r"^(?:static )?void %s\([^;{]*\)\n\{.*?^\}\n" % name, text, re.S | re.M)
    assert match, name
    return match.group(0)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--tree", default=str(HERE.parent))
    tree = Path(parser.parse_args().tree)
    game = (tree / "src/battle_main.c").read_text(encoding="utf-8")
    port = (HERE / "src/3ds_bottom_battlemenu.inc").read_text(encoding="utf-8")
    source = STUBS + "".join(function(game, n) for n in (
        "SpriteCB_ShowAsMoveTarget", "SpriteCB_BlinkVisible", "SpriteCB_HideAsMoveTarget"))
    source += function(port, "SetTargetCursor") + MAIN
    with tempfile.TemporaryDirectory() as folder:
        c, exe = Path(folder) / "t.c", Path(folder) / "t.exe"
        c.write_text(source, encoding="utf-8")
        subprocess.run(["gcc", "-std=gnu99", "-Wall", "-Wextra", "-Werror", str(c), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)


if __name__ == "__main__":
    main()
