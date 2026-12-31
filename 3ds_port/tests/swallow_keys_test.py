"""The buttons kept from the game on leaving the bottom screen's focus: each
until it is let go, never all of them while one stays down."""
import argparse
from pathlib import Path
import subprocess
import tempfile
from voxel_runtime_test import function, ROOT


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cc", default="cc")
    args = parser.parse_args()
    ui = (ROOT / "src/3ds_bottom_ui.c").read_text(encoding="utf-8")
    focus = (ROOT / "src/3ds_bottom_focus.inc").read_text(encoding="utf-8")
    source = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
typedef uint16_t u16; typedef uint8_t u8; typedef bool bool8;
#define TRUE 1
#define CTR_SOFT_RESET_KEYS 0xF
#define FOCUS_NONE 0xFF
enum { INSIDE_NONE };
static u8 sFocus = FOCUS_NONE, sInside;
static bool8 sSwallow, sMapFly, sFmCancel, gSoftResetDisabled;
static u16 sSwallowKeys;
''' + function(ui, "static void SwallowKeys(void)") + function(focus, "uint16_t CtrBottom_FilterKeys(") + r'''
int main(void)
{
    enum { A = 1, B = 2, RIGHT = 16 };

    assert(CtrBottom_FilterKeys(A | RIGHT) == (A | RIGHT));
    /* Left with B while the pad drifts right: neither reaches the game... */
    SwallowKeys();
    assert(CtrBottom_FilterKeys(B | RIGHT) == 0);
    assert(CtrBottom_FilterKeys(RIGHT) == 0);
    /* ...but the next A does, with the drift still there, and so does a new B. */
    assert(CtrBottom_FilterKeys(A | RIGHT) == A);
    assert(CtrBottom_FilterKeys(B | RIGHT) == B);
    /* The direction itself once it was let go. */
    assert(CtrBottom_FilterKeys(0) == 0);
    assert(CtrBottom_FilterKeys(RIGHT) == RIGHT);
    /* The focus keeps everything; the reset's chord passes it. */
    sFocus = 0;
    assert(CtrBottom_FilterKeys(A) == 0 && CtrBottom_FilterKeys(0xF) == 0xF);
    puts("PASS swallowed keys: each until let go, the others reach the game");
    return 0;
}
'''
    with tempfile.TemporaryDirectory(prefix="swallow-keys-") as directory:
        harness = Path(directory) / "test.c"
        harness.write_text(source)
        subprocess.run([args.cc, "-std=gnu99", "-O1", "-Wall", "-Werror", str(harness),
                        "-o", str(Path(directory) / "test")], check=True)
        subprocess.run([str(Path(directory) / "test")], check=True)


if __name__ == "__main__":
    main()
