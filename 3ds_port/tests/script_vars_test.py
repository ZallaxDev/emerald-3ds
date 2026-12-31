"""No variable past the last special one: what a warp command given only a warp
id asks for (0xFFFF, asm/macros/event.inc, formatwarp). The production
GetVarPointer and VarGet; the array's end is a guard that must not be read.
And no flag past the last special one: the secret base's script sets "flag"
VAR_0x8005 (secret_base.inc, PutAwayDecorationLoop)."""
import argparse
from pathlib import Path
import re
import subprocess
import tempfile
from voxel_runtime_test import function, ROOT


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--tree", type=Path, default=ROOT.parent)
    parser.add_argument("--cc", default="cc")
    args = parser.parse_args()
    code = (args.tree / "src/event_data.c").read_text(encoding="utf-8")
    scripts = (args.tree / "data/event_scripts.s").read_text(encoding="utf-8")
    table = re.search(r"gSpecialVars::\s*\n((?:\s*\.(?:int|4byte)\s+\w+[^\n]*\n)+)", scripts)[1]
    count = len(table.strip().splitlines())
    header = (args.tree / "include/constants/vars.h").read_text(encoding="utf-8")
    last = int(re.search(r"SPECIAL_VARS_END\s+(0x\w+)", header)[1], 16)
    assert last - 0x8000 + 1 == count, "SPECIAL_VARS_END is not the table's last entry"
    flags = (args.tree / "include/constants/flags.h").read_text(encoding="utf-8")
    start = int(re.search(r"SPECIAL_FLAGS_START\s+(0x\w+)", flags)[1], 16)
    size = int(re.search(r"SPECIAL_FLAGS_END\s+\(SPECIAL_FLAGS_START \+ (0x\w+)\)", flags)[1], 16) + 1
    source = f'''
#define PLATFORM_3DS 1
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
typedef uint16_t u16;
typedef uint8_t u8;
#define VARS_START 0x4000
#define SPECIAL_VARS_START 0x8000
#define SPECIAL_VARS_END {last}
#define COUNT {count}
#define SPECIAL_FLAGS_START {start}
#define SPECIAL_FLAGS_END (SPECIAL_FLAGS_START + {size - 1})
static u8 sSpecialFlags[{size} / 8];
static struct {{ u16 vars[256]; u8 flags[SPECIAL_FLAGS_START / 8]; }} sSave, *gSaveBlock1Ptr = &sSave;
static u16 sSpecial[COUNT];
static u16 *gSpecialVars[COUNT];
''' + function(code, "u16 *GetVarPointer(u16 id)") + function(code, "u16 VarGet(u16 id)") \
        + function(code, "u8 *GetFlagPointer(u16 id)") + r'''
int main(void)
{
    for (int i = 0; i < COUNT; ++i) { sSpecial[i] = 100 + i; gSpecialVars[i] = &sSpecial[i]; }
    sSave.vars[5] = 77;
    assert(VarGet(12) == 12 && VarGet(VARS_START + 5) == 77);
    for (int i = 0; i < COUNT; ++i) assert(VarGet(SPECIAL_VARS_START + i) == 100 + i);
    for (unsigned id = SPECIAL_VARS_END + 1; id <= 0xFFFF; ++id)
        assert(GetVarPointer(id) == NULL && VarGet(id) == id);
    assert(GetFlagPointer(0) == NULL && GetFlagPointer(9) == &sSave.flags[1]);
    assert(GetFlagPointer(SPECIAL_FLAGS_START) == sSpecialFlags);
    assert(GetFlagPointer(SPECIAL_FLAGS_END) == &sSpecialFlags[sizeof(sSpecialFlags) - 1]);
    for (unsigned id = SPECIAL_FLAGS_END + 1; id <= 0xFFFF; ++id) assert(GetFlagPointer(id) == NULL);
    puts("PASS script variables: none past the last, a warp's unused coordinates stay -1; no flag past the last");
    return 0;
}
'''
    with tempfile.TemporaryDirectory(prefix="script-vars-") as directory:
        harness = Path(directory) / "test.c"
        harness.write_text(source)
        subprocess.run([args.cc, "-std=gnu99", "-O1", "-Wall", "-Werror", str(harness),
                        "-o", str(Path(directory) / "test")], check=True)
        subprocess.run([str(Path(directory) / "test")], check=True)


if __name__ == "__main__":
    main()
