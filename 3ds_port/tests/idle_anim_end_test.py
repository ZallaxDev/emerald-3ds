#!/usr/bin/env python3
"""An idle animation cut by the choice of a target leaves the Pokémon in place.

Meditite's own movement (it bounces and turns), the blinking of a target and a
move's start, all the game's own code, compiled together: the blink begins on
each frame of the movement in turn, and the sprite is always back in its place,
at its size, with its own data and no task left behind.
"""
import argparse
import os
import re
import subprocess
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parents[1]
STUBS = r"""
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef unsigned char u8; typedef signed char s8; typedef unsigned short u16; typedef short s16;
typedef unsigned int u32; typedef int s32; typedef unsigned long long u64; typedef u8 bool8;
#define PLATFORM_3DS 1
#define TRUE 1
#define FALSE 0
#define NUM_TASKS 16
#define MAX_SPRITES 64
#define MAX_BATTLERS_COUNT 4
#define ST_OAM_AFFINE_OFF 0
#define ST_OAM_AFFINE_NORMAL 1
#define ST_OAM_AFFINE_DOUBLE 3
#define ARRAY_COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define OBJ_PLTT_ID(n) (256 + (n) * 16)
#define RGB_BLACK 0
#define ACT_LAST_FRAMES 900u
#define sDontFlip data[1]
#define tState data[0]
#define tAnimId data[3]
#define tBattlerId data[4]
#define tSpeciesId data[5]
#define ANIM_SPRITE(taskId) (&gSprites[0])
#define CHECK(x) do { if (!(x)) { printf("FAIL frame %d line %d: %s\n", sAt, __LINE__, #x); exit(1); } } while (0)
struct Sprite { struct { u8 affineMode, matrixNum, shape, size, paletteNum; } oam; s16 x, y, x2, y2, data[8];
    int centerToCornerVecX; void (*callback)(struct Sprite *); bool8 invisible, animEnded, affineAnimPaused, hFlip; const void *affineAnims; };
struct Task { void (*func)(u8); bool8 isActive; s16 data[16]; };
struct PokemonAnimData { u16 delay; s16 speed, runs, rotation, data; };
struct Healthbox { u8 matrixNum; };
static struct { struct Healthbox healthBoxesData[4]; } sData, *gBattleSpritesDataPtr = &sData;
static struct { u32 personality; } gBattleMons[4];
static struct Sprite gSprites[MAX_SPRITES];
static struct Task gTasks[NUM_TASKS];
static struct PokemonAnimData sAnims[4];
static u8 gBattlerSpriteIds[4] = {0, 1, 2, 3}, gBattlersCount = 1;
static bool8 sIsSummaryAnim;
static const int sMonAffineAnims[1] = {0};
static int sAt;
static u64 sFrame;
static struct { u64 start; u32 personality; bool8 on; } sActing[4];
static u64 CtrPlatform_FrameCount(void) { return sFrame; }
static bool8 IsBattlerSpritePresent(u8 b) { (void)b; return TRUE; }
static void BlendPalette(u16 at, u16 n, u8 k, u16 c) { (void)at; (void)n; (void)k; (void)c; }
static u8 CreateTask(void (*f)(u8), u8 p) { (void)p; memset(gTasks, 0, sizeof(gTasks)); gTasks[0].func = f; gTasks[0].isActive = TRUE; return 0; }
static void DestroyTask(u8 t) { gTasks[t].isActive = FALSE; }
static bool8 CtrMonAnim_IsWaiting(u8 t, struct Sprite *s) { (void)t; (void)s; return FALSE; }
static void CalcCenterToCornerVec(struct Sprite *s, u8 a, u8 b, u8 mode) { (void)a; (void)b; s->centerToCornerVecX = mode == ST_OAM_AFFINE_DOUBLE ? -64 : -32; }
static void InitSpriteAffineAnim(struct Sprite *s) { (void)s; }
static void StartSpriteAffineAnim(struct Sprite *s, u8 n) { (void)s; (void)n; }
static void FreeOamMatrix(u8 m) { (void)m; }
static void SetAffineData(struct Sprite *s, s16 x, s16 y, u16 r) { (void)s; (void)x; (void)y; (void)r; }
static void TryFlipX(struct Sprite *s) { (void)s; }
static void InitAnimData(u8 id) { memset(&sAnims[id], 0, sizeof(sAnims[id])); }
static u8 sAnimIdx;
static s16 Sin(s16 i, s16 a) { return (s16)(sin(i * 3.14159265 / 128) * a); }
static void SpriteCallbackDummy(struct Sprite *s) { (void)s; }
static void SpriteCallbackDummy_2(struct Sprite *s) { (void)s; }
static void SpriteCB_BlinkVisible(struct Sprite *s);
static void BounceRotateToSides(struct Sprite *s);
static void WaitAnimEnd(struct Sprite *s);
static void Anim_BounceRotateToSides(struct Sprite *s);
static void (*const sMonAnimFunctions[])(struct Sprite *) = {Anim_BounceRotateToSides};
"""
MAIN = r"""
int main(void)
{
    struct Sprite *s = &gSprites[0];
    int moved = 0;

    for (sAt = 0; sAt < 100; ++sAt)
    {
        memset(gSprites, 0, sizeof(gSprites));
        s->callback = SpriteCallbackDummy; s->animEnded = TRUE; s->centerToCornerVecX = -32;
        s->oam.affineMode = ST_OAM_AFFINE_NORMAL; s->oam.matrixNum = 5; s->data[0] = 0; s->data[2] = 307;
        gBattleMons[0].personality = 77;
        sActing[0].on = TRUE; sActing[0].start = sFrame; sActing[0].personality = 77;
        LaunchAnimationTaskForFrontSprite(s, 0);
        s->callback = SpriteCallbackDummy_2;
        for (int i = 0; i < sAt; ++i) { s->callback(s); if (gTasks[0].isActive) gTasks[0].func(0); ++sFrame; }
        moved += s->x2 != 0 || s->y2 != 0;
        CtrChosen();                                    /* the move is chosen */
        s->callback = SpriteCB_ShowAsMoveTarget;
        for (int i = 0; i < 12; ++i) { s->callback(s); if (gTasks[0].isActive) gTasks[0].func(0); }
        s->callback = SpriteCB_HideAsMoveTarget;
        s->callback(s);
        SetBattlerSpriteAffineMode(ST_OAM_AFFINE_OFF);  /* a move begins and ends */
        SetBattlerSpriteAffineMode(ST_OAM_AFFINE_NORMAL);
        CHECK(s->x2 == 0 && s->y2 == 0);
        CHECK(s->centerToCornerVecX == -32);
        CHECK(!s->invisible && s->oam.matrixNum == 5);
        CHECK(s->data[0] == 0 && s->data[2] == 307);
        CHECK(!gTasks[0].isActive);
    }
    CHECK(moved > 50);
    /* The game's own entrance is left alone. */
    s->callback = SpriteCallbackDummy;
    LaunchAnimationTaskForFrontSprite(s, 0);
    CtrBattleTaunt_Stop();
    CHECK(gTasks[0].isActive);
    puts("PASS idle animations: the Pokemon is back in place whenever a target or a move takes its sprite");
    return 0;
}
"""


def function(text, name, optional=False):
    match = re.search(r"^(?:static )?\w+ %s\([^;{]*\)\n\{.*?^\}\n" % name, text, re.S | re.M)
    assert match or optional, name
    return match.group(0) if match else "static void %s(struct Sprite *s) { (void)s; }\n" % name


parser = argparse.ArgumentParser()
parser.add_argument("--tree", type=Path, required=True, help="the bootstrapped tree")
source = parser.parse_args().tree / "src"
anim, util, battle = [(source / name).read_text(encoding="utf-8") for name in
                      ("pokemon_animation.c", "battle_gfx_sfx_util.c", "battle_main.c")]
taunt = (HERE / "src/3ds_battle_taunt.c").read_text(encoding="utf-8")
menu = (HERE / "src/3ds_bottom_battlemenu.inc").read_text(encoding="utf-8")
names = ("HandleStartAffineAnim", "HandleSetAffineData", "ResetSpriteAfterAnim", "WaitAnimEnd", "AddNewAnim",
         "BounceRotateToSides", "Anim_BounceRotateToSides", "Task_HandleMonAnimation",
         "LaunchAnimationTaskForFrontSprite")
table = re.search(r"^static const s8 sBounceRotateToSidesData.*?^\};\n", anim, re.S | re.M).group(0)
code = (STUBS + table + "".join(function(anim, name) for name in names) + function(anim, "CtrMonAnim_Stop", True)
        + function(taunt, "CtrBattleTaunt_Stop") + function(util, "SetBattlerSpriteAffineMode")
        + "".join(function(battle, name) for name in ("SpriteCB_ShowAsMoveTarget", "SpriteCB_BlinkVisible",
                                                      "SpriteCB_HideAsMoveTarget"))
        + "static void CtrChosen(void) { %s }\n" % (
            "CtrBattleTaunt_Stop();" if "CtrBattleTaunt_Stop" in function(menu, "CtrBattleMenu_MoveInput") else "")
        + MAIN)
code = re.sub(r"^.*tPtr(?:Hi|Lo) = .*\n", "    (void)sprite;\n", code, flags=re.M)
with tempfile.TemporaryDirectory() as folder:
    path = Path(folder)
    (path / "t.c").write_text(code, encoding="utf-8")
    subprocess.run([os.environ.get("HOSTCC") or "gcc", "-std=gnu99", "-Wall", "-Wextra", "-Werror",
                    "-Wno-missing-field-initializers", "t.c", "-o", "t.exe", "-lm"], cwd=path, check=True)
    subprocess.run([str(path / "t.exe")], check=True)
