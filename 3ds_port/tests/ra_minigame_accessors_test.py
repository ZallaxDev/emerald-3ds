#!/usr/bin/env python3
"""Exercise the exact patched scene accessors without game data."""
import argparse
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--tree", type=Path, required=True)
parser.add_argument("--cc", default="cc")
args = parser.parse_args()
tree = args.tree.resolve()


def accessor(path, name):
    source = path.read_text()
    start = source.index("bool8 " + name + "(")
    end = source.index("\n}\n", start) + 3
    return source[start:end]


slot = accessor(tree / "src/slot_machine.c", "CtrRaSlotMachineState")
blender = accessor(tree / "src/berry_blender.c", "CtrRaBerryBlenderState")
fixture = r"""
#include <stdint.h>
#include <stddef.h>
#include <assert.h>
typedef uint8_t u8;
typedef uint16_t u16;
typedef uint8_t bool8;
struct SlotMachine { u8 state; u8 pad[13]; int16_t payout; };
struct BerryBlender { u8 pad[0x63], gameEndState, rest[24], numPlayers, unused2[16]; };
static struct SlotMachine *sSlotMachine;
static struct BerryBlender *sBerryBlender;
static struct { void (*callback2)(void); } gMain;
static void Other(void) {}
static void CB2_SlotMachineSetup(void) {}
static void CB2_SlotMachine(void) {}
static void CB2_LoadBerryBlender(void) {}
static void CB2_StartBlenderLink(void) {}
static void CB2_StartBlenderLocal(void) {}
static void CB2_PlayBlender(void) {}
static void CB2_EndBlenderGame(void) {}
static void CB2_CheckPlayAgainLocal(void) {}
static void CB2_CheckPlayAgainLink(void) {}
"""
test = r"""
int main(void)
{
    struct SlotMachine slot = {.state=15, .payout=300};
    struct BerryBlender blender = {.gameEndState=5, .numPlayers=2, .unused2={0x12}};
    u8 state; u16 count;
    sSlotMachine = &slot; sBerryBlender = &blender;
    gMain.callback2 = Other;
    assert(!CtrRaSlotMachineState(&state,&count) && state==0 && count==0);
    assert(!CtrRaBerryBlenderState(&state,&count) && state==0 && count==0);
    /* A non-scene pointer must not be dereferenced. */
    sSlotMachine = (struct SlotMachine *)(uintptr_t)1;
    sBerryBlender = (struct BerryBlender *)(uintptr_t)1;
    assert(!CtrRaSlotMachineState(&state,&count) && state==0 && count==0);
    assert(!CtrRaBerryBlenderState(&state,&count) && state==0 && count==0);
    sSlotMachine = &slot; sBerryBlender = &blender;
    void (*slotScenes[])(void) = {CB2_SlotMachineSetup, CB2_SlotMachine};
    for (size_t i=0;i<sizeof(slotScenes)/sizeof(*slotScenes);++i) {
        gMain.callback2=slotScenes[i];
        assert(CtrRaSlotMachineState(&state,&count) && state==15 && count==300);
        assert(CtrRaSlotMachineState(NULL,NULL));
        assert(!CtrRaBerryBlenderState(&state,&count));
    }
    sSlotMachine=NULL;
    assert(!CtrRaSlotMachineState(&state,&count) && state==0 && count==0);
    void (*blenderScenes[])(void) = {CB2_LoadBerryBlender,CB2_StartBlenderLink,
        CB2_StartBlenderLocal,CB2_PlayBlender,CB2_EndBlenderGame,
        CB2_CheckPlayAgainLocal,CB2_CheckPlayAgainLink};
    for (size_t i=0;i<sizeof(blenderScenes)/sizeof(*blenderScenes);++i) {
        gMain.callback2=blenderScenes[i];
        assert(CtrRaBerryBlenderState(&state,&count) && state==5 && count==0x1202);
        assert(CtrRaBerryBlenderState(NULL,NULL));
        assert(!CtrRaSlotMachineState(&state,&count));
    }
    sBerryBlender=NULL;
    assert(!CtrRaBerryBlenderState(&state,&count) && state==0 && count==0);
    return 0;
}
"""
with tempfile.TemporaryDirectory() as d:
    root = Path(d)
    source, exe = root / "test.c", root / "test"
    source.write_text(fixture + slot + blender + test)
    subprocess.run([args.cc, "-std=c11", "-Wall", "-Wextra", "-Werror",
                    str(source), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
print("Minigame accessors: 9 callback states, inactive/null/stale-pointer guards and full player-read width passed.")
