#!/usr/bin/env python3
"""Two "special" objects on the map at once (Littleroot's moving truck and Route
101's Zigzagoon) each keep their own colours: the slot they share stays with who
has it, the other takes an ext palette, which goes with its last sprite. And an
object a script makes finds room when the next maps' people have taken it all.
The production functions of src/event_object_movement.c and src/sprite.c."""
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
    objects = (args.tree / "src/event_object_movement.c").read_text(encoding="utf-8")
    sprites = (args.tree / "src/sprite.c").read_text(encoding="utf-8")
    source = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef uint8_t u8; typedef uint16_t u16; typedef int16_t s16; typedef uint32_t u32; typedef bool bool8;
#define TRUE 1
#define FALSE 0
#define TAG_NONE 0xFFFF
#define OBJ_EVENT_PAL_TAG_NONE 0x11FF
#define PLTT_ID(n) ((n) * 16)
#define OBJ_PLTT_OFFSET 0x100
#define OBJ_PLTT_ID(n) (OBJ_PLTT_OFFSET + PLTT_ID(n))
#define PLTT_EXT_ID(n) (0x200 + PLTT_ID(n))
enum { MAX_SPRITES = 8, PLTT_EXT_COUNT = 16, PLTT_SIZE_4BPP = 32, OBJECT_EVENTS_COUNT = 4,
       PALSLOT_NPC_SPECIAL = 10, PALSLOT_NPC_SPECIAL_REFLECTION = 11 };
enum { TRUCK = 0x1100, ZIGZAGOON, RIVAL, RIVAL_MIRROR, BRIDGE };
struct SpritePalette { const u16 *data; u16 tag; };
struct PairedPalettes { u16 tag; const u16 *data; };
struct Sprite { struct { u8 paletteNum; } oam; bool inUse; } gSprites[MAX_SPRITES + 1];
struct ObjectEventGraphicsInfo { u16 paletteTag, reflectionPaletteTag; };
struct ObjectEvent { bool active, isPlayer, heldMovementActive; u8 mapNum, mapGroup; struct { s16 x, y; } currentCoords; };
static struct ObjectEvent gObjectEvents[OBJECT_EVENTS_COUNT];
static struct { struct { u8 mapNum, mapGroup; } location; } sSave, *gSaveBlock1Ptr = &sSave;
static struct { void (*callback2)(void); } gMain;
static void CB2_Overworld(void) {}
static u16 sColours[5][16], sPltt[0x300];
static const struct SpritePalette sObjectEventSpritePalettes[] = {{sColours[0], TRUCK}, {sColours[1], ZIGZAGOON},
    {sColours[2], RIVAL}, {sColours[3], RIVAL_MIRROR}, {sColours[4], BRIDGE}, {NULL, OBJ_EVENT_PAL_TAG_NONE}};
static const u16 sTruckMirror[] = {TRUCK}, sRivalMirror[] = {RIVAL_MIRROR};
static const struct PairedPalettes sSpecialObjectReflectionPaletteSets[] = {{TRUCK, sTruckMirror}, {RIVAL, sRivalMirror},
    {OBJ_EVENT_PAL_TAG_NONE, NULL}};
static const u8 gReflectionEffectPaletteMap[16] = {[10] = 11, [11] = 11};
static u8 sCurrentReflectionType, gReservedSpritePaletteCount = 12, sSpriteExtPalettes[MAX_SPRITES + 1];
static u16 sCurrentSpecialObjectPaletteTag = OBJ_EVENT_PAL_TAG_NONE, sSpritePaletteTags[16], sSpritePaletteExtTags[PLTT_EXT_COUNT];
static u16 gPlttExtInUse;
static int sWeather;
static void UpdateSpritePaletteExtWithWeather(u8 ext) { (void)ext; ++sWeather; }
static void DoLoadSpritePalette(const u16 *data, u16 at) { memcpy(sPltt + OBJ_PLTT_OFFSET + at, data, 32); }
static void LoadPalette(const void *data, u16 at, u16 size) { memcpy(sPltt + at, data, size); }
static bool IsLinkPlayerObjectEvent(u8 i) { (void)i; return false; }
static float ObjectEventViewScore(s16 x, s16 y) { return (float)(x * x + y * y); }
static bool FreeObjectEventSlotNearPlayer(void) { return false; }
static void RemoveObjectEvent(struct ObjectEvent *object) { object->active = false; }
''' + "".join(function(sprites, s) for s in (
        "u8 IndexOfSpritePaletteTag(u16 tag)\n{", "u8 IndexOfSpritePaletteExtTag(u16 tag)\n{", "u8 AllocSpritePaletteExt(u16 tag)\n{",
        "u8 LoadSpritePaletteExt(const struct SpritePalette *palette)\n{", "void FreeSpritePaletteByTag(u16 tag)\n{",
        "void SetSpriteExtPalette(struct Sprite *sprite, u8 extPalette)\n{",
        "u8 GetSpriteExtPalette(const struct Sprite *sprite)\n{")).replace("#ifdef PLATFORM_3DS", "#if 1") + "".join(
        function(objects, s) for s in (
        "static u8 FindObjectEventPaletteIndexByTag(u16 tag)\n{", "void PatchObjectPalette(u16 paletteTag, u8 paletteSlot)\n{",
        "void LoadSpecialObjectReflectionPalette(u16 tag, u8 slot)\n{", "static void FreeSpecialObjectPalettesIfUnused(void)\n{",
        "static bool8 IsSpecialPaletteSlotTaken(u16 tag, u8 self)\n{", "static u8 LoadObjectPaletteExt(u16 tag)\n{",
        "static u8 LoadSpecialObjectPalette(u16 tag, u8 self)\n{", "void SetSpecialObjectReflectionExt(struct Sprite *reflectionSprite",
        "static bool8 HasFreeObjectEventSlot(void)\n{", "static void MakeRoomForScriptedObjectEvent(void)\n{")) + r'''
static void Make(int id, u16 tag)       /* as TrySetupObjectEventSprite does */
{
    u8 ext = LoadSpecialObjectPalette(tag, MAX_SPRITES);
    gSprites[id].inUse = true;
    gSprites[id].oam.paletteNum = PALSLOT_NPC_SPECIAL;
    SetSpriteExtPalette(&gSprites[id], ext);
}
static void Remove(int id)              /* as DestroySprite and RemoveObjectEventInternal do */
{
    gSprites[id].inUse = false;
    SetSpriteExtPalette(&gSprites[id], 0xFF);
    FreeSpecialObjectPalettesIfUnused();
}
static u16 Colour(int id)
{
    u8 ext = GetSpriteExtPalette(&gSprites[id]);
    return sPltt[ext != 0xFF ? PLTT_EXT_ID(ext) : OBJ_PLTT_ID(gSprites[id].oam.paletteNum)];
}
int main(void)
{
    static const struct ObjectEventGraphicsInfo rival = {RIVAL, BRIDGE}, zigzagoon = {ZIGZAGOON, OBJ_EVENT_PAL_TAG_NONE};

    for (int i = 0; i < 5; ++i) sColours[i][0] = (u16)(i + 1);
    for (int i = 0; i < 16; ++i) sSpritePaletteTags[i] = TAG_NONE;
    /* One of them, and two of the same: the slot, as in the original. */
    Make(0, TRUCK); Make(1, TRUCK);
    assert(Colour(0) == 1 && Colour(1) == 1 && gPlttExtInUse == 0);
    /* Another beside them: nobody's colours change. */
    Make(2, ZIGZAGOON);
    assert(Colour(0) == 1 && Colour(1) == 1 && Colour(2) == 2 && gPlttExtInUse == 1 && sWeather == 0);
    /* A third, on the field: the weather of the moment, its reflection's own colours. */
    gMain.callback2 = CB2_Overworld;
    Make(3, RIVAL);
    assert(Colour(3) == 3 && Colour(0) == 1 && sWeather == 1);
    gSprites[4].inUse = gSprites[5].inUse = true;
    gSprites[4].oam.paletteNum = gSprites[5].oam.paletteNum = PALSLOT_NPC_SPECIAL_REFLECTION;
    SetSpecialObjectReflectionExt(&gSprites[4], &rival, FALSE);
    assert(Colour(4) == 4 && sPltt[OBJ_PLTT_ID(11)] == 1);
    SetSpecialObjectReflectionExt(&gSprites[4], &rival, TRUE);
    assert(Colour(4) == 5);
    SetSpecialObjectReflectionExt(&gSprites[5], &zigzagoon, FALSE);
    assert(Colour(5) == 2);
    /* They go: their palettes are free once their reflections are gone too. */
    Remove(3); Remove(2);
    assert(IndexOfSpritePaletteExtTag(RIVAL) == 0xFF && Colour(5) == 2);
    Remove(4); Remove(5);
    assert(gPlttExtInUse == 0 && Colour(0) == 1);
    /* The slot's last one gone, the next has it, and one that changes looks
     * alone (the rival getting on the bicycle) keeps it. */
    Remove(0); Remove(1); Make(6, ZIGZAGOON);
    assert(Colour(6) == 2 && gPlttExtInUse == 0 && LoadSpecialObjectPalette(RIVAL, 6) == 0xFF && Colour(6) == 3);

    /* Every room taken: the furthest of another map goes, never this map's. */
    for (int i = 0; i < OBJECT_EVENTS_COUNT; ++i)
        gObjectEvents[i] = (struct ObjectEvent){.active = true, .mapNum = i == 1 || i == 2, .currentCoords = {(s16)i, 0}};
    gObjectEvents[0].isPlayer = true;
    MakeRoomForScriptedObjectEvent();
    assert(gObjectEvents[0].active && gObjectEvents[1].active && !gObjectEvents[2].active && gObjectEvents[3].active);
    MakeRoomForScriptedObjectEvent();
    assert(gObjectEvents[1].active);
    puts("PASS special object palettes: each keeps its own colours with another on the map");
    return 0;
}
'''
    with tempfile.TemporaryDirectory(prefix="special-palettes-") as directory:
        harness = Path(directory) / "test.c"
        harness.write_text(source)
        subprocess.run([args.cc, "-std=gnu99", "-O1", "-Wall", "-Werror", str(harness),
                        "-o", str(Path(directory) / "test")], check=True)
        subprocess.run([str(Path(directory) / "test")], check=True)


if __name__ == "__main__":
    main()
