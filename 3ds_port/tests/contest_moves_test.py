#!/usr/bin/env python3
"""Move animations in a contest: the battle data they read is there.

The game's AllocContestResources, FreeContestResources and SetMoveSpecificAnimData
with the functions of Rollout, Ice Ball and Fury Cutter that count their hits,
compiled together: each reads its first hit, for any move and any time of the
contest, and the sprite data is had and freed with the contest's own.
"""
import argparse
import os
import re
import subprocess
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parents[1]
STUBS = r"""
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32; typedef int s32; typedef short s16;
#define PLATFORM_3DS 1
#define EWRAM_DATA
#define TRUE 1
#define CONTESTANT_COUNT 4
#define ARG_RET_ID 7
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
struct DisableStruct { u8 furyCutterCounter; u8 rolloutTimer:4; u8 rolloutTimerStartValue:4; };
static struct DisableStruct *gAnimDisableStructPtr;
static int sSpriteData, *gBattleSpritesDataPtr;
static s16 gBattleAnimArgs[8];
static void AllocateBattleSpritesData(void) { CHECK(!gBattleSpritesDataPtr); gBattleSpritesDataPtr = &sSpriteData; }
static void FreeBattleSpritesData(void) { gBattleSpritesDataPtr = NULL; }
static void ClearBattleAnimationVars(void) { gAnimDisableStructPtr = NULL; }
static void DestroyAnimVisualTask(u8 taskId) { (void)taskId; }
"""
MAIN = r"""
int main(void)
{
    CtrAlloc();
    for (int turn = 0; turn < 5; ++turn)
    {
        CtrMove();
        CHECK(gBattleSpritesDataPtr && gAnimDisableStructPtr);
        CHECK(GetRolloutCounter() == 1);
        gBattleAnimArgs[0] = 0; AnimTask_GetIceBallCounter(0); CHECK(gBattleAnimArgs[0] == 0);
        AnimTask_GetFuryCutterHitCount(0); CHECK(gBattleAnimArgs[ARG_RET_ID] == 1);
        AnimTask_IsFuryCutterHitRight(0); CHECK(gBattleAnimArgs[ARG_RET_ID] == 1);
    }
    CtrFree();
    CHECK(!gBattleSpritesDataPtr);
    puts("PASS contest moves: Rollout, Ice Ball and Fury Cutter count from one, and the sprite data is the contest's");
    return 0;
}
"""


def function(text, name):
    match = re.search(r"^(?:static )?\w+ %s\([^;{]*\)\n\{.*?^\}\n" % name, text, re.S | re.M)
    assert match, name
    return match.group(0)


def ours(text, name, new):
    """The port's own lines of a game function, as a function of their own."""
    blocks = re.findall(r"#ifdef PLATFORM_3DS\n(.*?)#endif\n", function(text, name), re.S)
    clear = "    ClearBattleAnimationVars();\n" if name == "SetMoveSpecificAnimData" else ""
    return "static void %s(void)\n{\n%s%s}\n" % (new, clear, "".join(blocks))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--tree", default=str(HERE.parent))
    source = Path(parser.parse_args().tree) / "src"
    contest = (source / "contest.c").read_text(encoding="utf-8")
    read = lambda name: (source / name).read_text(encoding="utf-8")
    state = re.search(r"^static EWRAM_DATA struct DisableStruct sContestDisableStruct.*\n", contest, re.M)
    text = STUBS + (state.group(0) if state else "")
    text += ours(contest, "AllocContestResources", "CtrAlloc") + ours(contest, "FreeContestResources", "CtrFree")
    text += ours(contest, "SetMoveSpecificAnimData", "CtrMove")
    text += function(read("battle_anim_rock.c"), "GetRolloutCounter")
    text += function(read("battle_anim_ice.c"), "AnimTask_GetIceBallCounter")
    text += function(read("battle_anim_effects_2.c"), "AnimTask_IsFuryCutterHitRight")
    text += function(read("battle_anim_effects_2.c"), "AnimTask_GetFuryCutterHitCount") + MAIN
    with tempfile.TemporaryDirectory() as folder:
        c, exe = Path(folder) / "t.c", Path(folder) / "t.exe"
        c.write_text(text, encoding="utf-8")
        subprocess.run([os.environ.get("HOSTCC") or "gcc", "-std=gnu99", "-Wall", "-Wextra", "-Werror",
                        str(c), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)


if __name__ == "__main__":
    main()
