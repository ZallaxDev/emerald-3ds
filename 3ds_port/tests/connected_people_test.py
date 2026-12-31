"""A neighbouring town's person made before the player walks in stands where the
town's script puts them (Oldale's footprints man, whose place blocks the way
west until the Pokédex): the one made early is dropped on crossing, the
others stay. The production DropStaleConnectedObjectEvents."""
import argparse
from pathlib import Path
import subprocess
import tempfile
from voxel_runtime_test import function, ROOT


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--tree", type=Path, default=ROOT.parent)
    parser.add_argument("--cc", default="cc")
    args = parser.parse_args()
    code = (args.tree / "src/event_object_movement.c").read_text(encoding="utf-8")
    source = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef uint8_t u8; typedef uint16_t u16; typedef int16_t s16; typedef bool bool8;
#define MAP_OFFSET 7
#define OBJECT_EVENTS_COUNT 16
#define OBJECT_EVENT_TEMPLATES_COUNT 64
#define OBJ_EVENT_GFX_VARS 240
#define PYRAMID_LOCATION_NONE 0
struct ObjectEventTemplate { u8 localId, graphicsId, movementType; s16 x, y; u16 flagId; };
struct ObjectEvent { bool active, isPlayer, heldMovementActive; u8 mapNum, mapGroup, localId, graphicsId, movementType;
                     struct { s16 x, y; } initialCoords; };
static struct { struct { u8 mapNum, mapGroup; } location; struct ObjectEventTemplate objectEventTemplates[64]; }
    sSave, *gSaveBlock1Ptr = &sSave;
static struct Events { u8 objectEventCount; const struct ObjectEventTemplate *objectEvents; } sEvents;
static struct { const struct Events *events; } gMapHeader = {&sEvents};
static struct ObjectEvent gObjectEvents[OBJECT_EVENTS_COUNT];
static bool sFlags[8];
static int CurrentBattlePyramidLocation(void) { return 0; }
static bool InTrainerHill(void) { return false; }
static bool FlagGet(u16 flag) { return sFlags[flag]; }
static u8 VarGetObjectEventGraphicsId(u8 var) { return 50 + var; }
static void RemoveObjectEvent(struct ObjectEvent *object) { object->active = false; }
''' + function(code, "static void DropStaleConnectedObjectEvents(void)\n{") + r'''
static struct ObjectEvent Made(const struct ObjectEventTemplate *from)
{
    struct ObjectEvent object = {.active = true, .mapNum = 10, .localId = from->localId,
        .graphicsId = from->graphicsId, .movementType = from->movementType};
    object.initialCoords.x = from->x + MAP_OFFSET;
    object.initialCoords.y = from->y + MAP_OFFSET;
    return object;
}
int main(void)
{
    /* A girl, the footprints man as the map has him, one hidden by a flag. */
    static const struct ObjectEventTemplate rom[3] = {{1, 5, 1, 16, 11, 0}, {2, 6, 1, 8, 9, 0}, {3, 7, 1, 4, 4, 1}};

    sEvents.objectEventCount = 3;
    sEvents.objectEvents = rom;
    sSave.location.mapNum = 10;
    memcpy(sSave.objectEventTemplates, rom, sizeof(rom));
    /* The script blocks the way (setobjectxyperm, setobjectmovementtype). */
    sSave.objectEventTemplates[1].x = 1;
    sSave.objectEventTemplates[1].y = 11;
    sSave.objectEventTemplates[1].movementType = 9;
    sFlags[1] = true;
    for (int i = 0; i < 3; ++i) gObjectEvents[i + 1] = Made(&rom[i]);
    gObjectEvents[0] = (struct ObjectEvent){.active = true, .isPlayer = true, .mapNum = 10, .localId = 2};
    gObjectEvents[4] = Made(&rom[1]);
    gObjectEvents[4].mapNum = 11;
    DropStaleConnectedObjectEvents();
    assert(gObjectEvents[0].active && gObjectEvents[1].active && gObjectEvents[4].active);
    assert(!gObjectEvents[2].active && !gObjectEvents[3].active);
    /* Made again where he belongs, he stays. */
    gObjectEvents[2] = Made(&sSave.objectEventTemplates[1]);
    DropStaleConnectedObjectEvents();
    assert(gObjectEvents[2].active);
    puts("PASS connected people: one made before the town's script moved them is made again where they belong");
    return 0;
}
'''
    with tempfile.TemporaryDirectory(prefix="connected-people-") as directory:
        harness = Path(directory) / "test.c"
        harness.write_text(source)
        subprocess.run([args.cc, "-std=gnu99", "-O1", "-Wall", "-Werror", str(harness),
                        "-o", str(Path(directory) / "test")], check=True)
        subprocess.run([str(Path(directory) / "test")], check=True)


if __name__ == "__main__":
    main()
