#!/usr/bin/env python3
"""Exercise the original play-time state accessor against the patched source.

No game assets or account are needed; the save block is a disposable fixture.
"""
import argparse
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--tree", type=Path, required=True)
parser.add_argument("--cc", default="cc")
args = parser.parse_args()
tree = args.tree.resolve()
with tempfile.TemporaryDirectory() as d:
    work = Path(d)
    (work / "global.h").write_text("""
#include <stdint.h>
typedef uint8_t u8;
typedef uint16_t u16;
struct SaveBlock2 { u16 playTimeHours; u8 playTimeMinutes, playTimeSeconds, playTimeVBlanks; };
extern struct SaveBlock2 *gSaveBlock2Ptr;
""")
    (work / "fixture.c").write_text("""
#include <assert.h>
#include "global.h"
#include "play_time.h"
static struct SaveBlock2 save;
struct SaveBlock2 *gSaveBlock2Ptr = &save;
int main(void) {
    PlayTimeCounter_Reset();
    assert(CtrRaPlayTimeCounterState() == 0);
    PlayTimeCounter_Start();
    assert(CtrRaPlayTimeCounterState() == 1);
    for (int frame = 0; frame < 60; ++frame)
        PlayTimeCounter_Update();
    assert(save.playTimeSeconds == 1);
    assert(CtrRaPlayTimeCounterState() == 1);
    PlayTimeCounter_Stop();
    assert(CtrRaPlayTimeCounterState() == 0);
    PlayTimeCounter_Update();
    assert(save.playTimeVBlanks == 0);
    PlayTimeCounter_SetToMax();
    assert(CtrRaPlayTimeCounterState() == 2);
    PlayTimeCounter_Reset();
    assert(CtrRaPlayTimeCounterState() == 0 && save.playTimeHours == 0);
    return 0;
}
""")
    exe = work / "playtime"
    subprocess.run([args.cc, "-std=c11", "-Wall", "-Wextra", "-Werror",
                    "-DPLATFORM_3DS", "-I", str(work), "-I", str(tree / "include"),
                    str(tree / "src/play_time.c"), str(work / "fixture.c"),
                    "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
print("Play-time state: reset, running, stopped and maximum states verified.")
