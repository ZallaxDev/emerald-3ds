#!/usr/bin/env python3
"""The contest's last frame: its task frees the resources, then the sprites are still built.

The port's CtrContest_BuildOamBuffer compiled as it is and run twice: with the
contest's resources, when the boxes' sprites are left out of the OAM and put
back as they were, and without them, when it must not read them.
"""
import os
import re
import subprocess
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parents[1]
STUBS = r"""
#include <stdio.h>
#include <stdlib.h>
typedef unsigned char u8; typedef unsigned int u32; typedef u8 bool8;
#define TRUE 1
#define CONTESTANT_COUNT 4
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
struct Sprite { unsigned invisible:1; };
struct ContestGraphicsState { u8 sliderHeartSpriteId, nextTurnSpriteId; };
struct ContestResources { struct ContestGraphicsState *gfxState; };
#define eContestGfxState (gContestResources->gfxState)
static struct ContestResources *gContestResources;
static struct Sprite gSprites[16];
static u8 sCtrBlink[CONTESTANT_COUNT][2];
static u32 sBuilt, sShown;
static void BuildOamBuffer(void)
{
    ++sBuilt;
    sShown = 0;
    for (u32 i = 0; i < 16; ++i) sShown |= (u32)!gSprites[i].invisible << i;
}
"""
MAIN = r"""
int main(void)
{
    struct ContestGraphicsState state[CONTESTANT_COUNT];
    struct ContestResources resources = {state};

    for (u32 i = 0; i < CONTESTANT_COUNT; ++i) { state[i].sliderHeartSpriteId = i; state[i].nextTurnSpriteId = 4 + i; }
    sCtrBlink[2][0] = 8 + 1;
    sCtrBlink[2][1] = 9 + 1;
    gSprites[5].invisible = gSprites[12].invisible = TRUE;
    gContestResources = &resources;
    CtrContest_BuildOamBuffer();
    CHECK(sBuilt == 1 && sShown == (0xFC00u & ~(1u << 12)));
    for (u32 i = 0; i < 16; ++i) CHECK(gSprites[i].invisible == (i == 5 || i == 12));
    gContestResources = NULL;
    CtrContest_BuildOamBuffer();
    CHECK(sBuilt == 2);
    puts("PASS contest end: the sprites are built with the contest's resources and once they are freed");
    return 0;
}
"""


def main():
    text = (HERE / "include/3ds_contest_view.inc").read_text(encoding="utf-8")
    match = re.search(r"^static void CtrContest_BuildOamBuffer\(void\)\n\{.*?^\}\n", text, re.S | re.M)
    assert match, "CtrContest_BuildOamBuffer"
    with tempfile.TemporaryDirectory() as folder:
        c, exe = Path(folder) / "t.c", Path(folder) / "t.exe"
        c.write_text(STUBS + match.group(0) + MAIN, encoding="utf-8")
        subprocess.run([os.environ.get("HOSTCC") or "gcc", "-std=gnu99", "-Wall", "-Wextra", "-Werror",
                        str(c), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)


if __name__ == "__main__":
    main()
