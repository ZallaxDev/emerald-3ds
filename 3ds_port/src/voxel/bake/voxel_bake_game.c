/*
 * The game round the voxel world's code, for the baker (voxel_bake.c): the
 * maps, layouts and tilesets of the ROM's own data, read from the file
 * scripts/gen_voxel_baked.py writes, behind the names voxel_world.c and
 * src/fieldmap.c ask for them by. Host only.
 */
#include <stdio.h>
#include <stdlib.h>
#include "global.h"
#include "event_object_movement.h"
#include "fieldmap.h"
#include "main.h"
#include "overworld.h"
#include "constants/layouts.h"
#include "voxel_bake_game.h"

const struct MapLayout *Port_GetMapLayoutById(u16 id);

struct SaveBlock1 gBakeSave, *gSaveBlock1Ptr = &gBakeSave;
struct Main gMain;
struct ObjectEvent gObjectEvents[OBJECT_EVENTS_COUNT];
struct PlayerAvatar gPlayerAvatar;
struct LinkPlayerObjectEvent gLinkPlayerObjectEvents[4];
u8 gLocalLinkPlayerId;

/* The tilesets the voxel code knows by name: their attributes filled in
 * place (VoxelBakeGame_Load). */
#define BAKE_ATTRIBUTES 512
#define NAMED(X) X(General) X(GenericBuilding) X(Dewford) X(Fortree) X(Mauville) X(Lavaridge) X(Rustboro) \
    X(Lilycove) X(EverGrande) X(BattleFrontierOutsideWest) X(Mossdeep) X(Fallarbor)
#define DEFINE(name) static u16 s##name[BAKE_ATTRIBUTES]; \
    const struct Tileset gTileset_##name = {.metatileAttributes = s##name};
NAMED(DEFINE)
#define ROW(name) {"gTileset_" #name, &gTileset_##name, s##name},
static const struct { const char *name; const struct Tileset *tileset; u16 *attributes; } sNamed[] = { NAMED(ROW) };

static const struct Tileset **sTilesets;
static struct MapLayout *sLayouts;
static struct MapHeader *sHeaders;
static u16 *sMapIds; /* group << 8 | num */
static unsigned sLayoutCount, sMapCount;

static struct { u16 map, layoutId; } *sSwaps;
static unsigned sSwapCount;

static void Need(void *dst, size_t size, size_t count, FILE *file)
{
    if (fread(dst, size, count, file) != count)
    {
        fprintf(stderr, "voxel_bake: the maps' file is short\n");
        exit(2);
    }
}

void VoxelBakeGame_Load(const char *path)
{
    FILE *file = fopen(path, "rb");
    char magic[4];
    u16 counts[3];

    if (file == NULL)
    {
        fprintf(stderr, "voxel_bake: no %s\n", path);
        exit(2);
    }
    Need(magic, 1, 4, file);
    if (memcmp(magic, "VBW1", 4) != 0)
        exit(2);
    Need(counts, 2, 3, file);
    sTilesets = calloc(counts[0], sizeof(*sTilesets));
    for (unsigned i = 0; i < counts[0]; ++i)
    {
        char name[48];
        u16 count, *attributes = NULL;

        Need(name, 1, sizeof(name), file);
        Need(&count, 2, 1, file);
        for (unsigned k = 0; k < ARRAY_COUNT(sNamed); ++k)
            if (strcmp(sNamed[k].name, name) == 0)
            {
                sTilesets[i] = sNamed[k].tileset;
                attributes = sNamed[k].attributes;
            }
        if (attributes == NULL)
        {
            struct Tileset *tileset = calloc(1, sizeof(*tileset));

            attributes = calloc(BAKE_ATTRIBUTES, sizeof(*attributes));
            tileset->metatileAttributes = attributes;
            sTilesets[i] = tileset;
        }
        if (count > BAKE_ATTRIBUTES)
            exit(2);
        Need(attributes, 2, count, file);
    }
    sLayoutCount = counts[1];
    sLayouts = calloc(sLayoutCount, sizeof(*sLayouts));
    for (unsigned i = 0; i < sLayoutCount; ++i)
    {
        u16 head[4], *border = calloc(4, sizeof(u16)), *blocks;

        Need(head, 2, 4, file);
        Need(border, 2, 4, file);
        blocks = calloc((size_t)head[0] * head[1] + 1u, sizeof(u16));
        Need(blocks, 2, (size_t)head[0] * head[1], file);
        sLayouts[i] = (struct MapLayout){.width = head[0], .height = head[1], .border = border, .map = blocks,
            .primaryTileset = head[2] < counts[0] ? sTilesets[head[2]] : NULL,
            .secondaryTileset = head[3] < counts[0] ? sTilesets[head[3]] : NULL};
    }
    sMapCount = counts[2];
    sHeaders = calloc(sMapCount, sizeof(*sHeaders));
    sMapIds = calloc(sMapCount, sizeof(*sMapIds));
    for (unsigned i = 0; i < sMapCount; ++i)
    {
        u16 head[4];
        struct MapConnections *connections = calloc(1, sizeof(*connections));
        struct MapConnection *each;

        Need(head, 2, 4, file); /* group << 8 | num, layout, type, connections */
        each = calloc(head[3] + 1u, sizeof(*each));
        for (unsigned k = 0; k < head[3]; ++k)
        {
            s32 c[4];

            Need(c, 4, 4, file);
            each[k] = (struct MapConnection){.direction = (u8)c[0], .offset = (u32)c[1],
                                             .mapGroup = (u8)c[2], .mapNum = (u8)c[3]};
        }
        connections->count = head[3];
        connections->connections = each;
        sMapIds[i] = head[0];
        sHeaders[i] = (struct MapHeader){.mapLayoutId = head[1], .mapType = (u8)head[2],
            .mapLayout = Port_GetMapLayoutById(head[1]), .connections = head[3] != 0 ? connections : NULL};
    }
    /* the layouts a script puts in a map's place */
    Need(counts, 2, 1, file);
    sSwapCount = counts[0];
    sSwaps = calloc(sSwapCount + 1u, sizeof(*sSwaps));
    Need(sSwaps, sizeof(*sSwaps), sSwapCount, file);
    for (unsigned i = 0; i < sSwapCount; ++i)
        if (sSwaps[i].map >= sMapCount)
            exit(2);
    fclose(file);
}

const struct MapLayout *Port_GetMapLayoutById(u16 id)
{
    return id >= 1 && id <= sLayoutCount && sLayouts[id - 1].width != 0 ? &sLayouts[id - 1] : NULL;
}

struct MapHeader const *const Overworld_GetMapHeaderByGroupAndId(u16 group, u16 num)
{
    for (unsigned i = 0; i < sMapCount; ++i)
        if (sMapIds[i] == (group << 8 | num))
            return &sHeaders[i];
    return NULL;
}

bool VoxelBakeGame_Enter(int group, int num, int layoutId)
{
    const struct MapHeader *header = Overworld_GetMapHeaderByGroupAndId((u16)group, (u16)num);
    const struct MapLayout *layout = Port_GetMapLayoutById((u16)layoutId);

    if (header == NULL || layout == NULL)
        return false;
    gMapHeader = *header;
    gMapHeader.mapLayout = layout;
    gSaveBlock1Ptr->location.mapGroup = (s8)group;
    gSaveBlock1Ptr->location.mapNum = (s8)num;
    gSaveBlock1Ptr->mapLayoutId = (u16)layoutId;
    free(gBackupMapLayout.map);
    gBackupMapLayout.width = layout->width + MAP_OFFSET_W;
    gBackupMapLayout.height = layout->height + MAP_OFFSET_H;
    gBackupMapLayout.map = calloc((size_t)gBackupMapLayout.width * gBackupMapLayout.height, sizeof(u16));
    for (int y = 0; y < layout->height; ++y)
        memcpy(gBackupMapLayout.map + (y + MAP_OFFSET) * gBackupMapLayout.width + MAP_OFFSET,
               layout->map + y * layout->width, (size_t)layout->width * sizeof(u16));
    return true;
}

void VoxelBakeGame_SetBlock(int x, int y, unsigned block)
{
    gBackupMapLayout.map[(y + MAP_OFFSET) * gBackupMapLayout.width + x + MAP_OFFSET] = (u16)block;
}

unsigned VoxelBakeGame_Block(int x, int y)
{
    return gBackupMapLayout.map[(y + MAP_OFFSET) * gBackupMapLayout.width + x + MAP_OFFSET];
}

unsigned VoxelBakeGame_Maps(void)
{
    return sMapCount + sSwapCount;
}

void VoxelBakeGame_Map(unsigned i, int *group, int *num, int *layoutId)
{
    const unsigned map = i < sMapCount ? i : sSwaps[i - sMapCount].map;

    *group = sMapIds[map] >> 8;
    *num = sMapIds[map] & 0xFF;
    *layoutId = i < sMapCount ? sHeaders[map].mapLayoutId : sSwaps[i - sMapCount].layoutId;
}

const void *Port_ResolveAssetPointer(const void *p) { return p; }
u32 Port_GetAssetSizeExact(const void *p) { (void)p; return 0; }
void LZDecompressWram(const u32 *src, void *dst) { (void)src; (void)dst; }
void CB2_Overworld(void) {}
void CB2_OverworldBasic(void) {}
const struct ObjectEventGraphicsInfo *GetObjectEventGraphicsInfo(u8 id) { (void)id; return NULL; }
u32 GetMapClosedEdges(void);
u32 GetMapClosedEdges(void) { return 0; }
void GetScriptCameraPanning(s16 *horizontal, s16 *vertical);
void GetScriptCameraPanning(s16 *horizontal, s16 *vertical) { *horizontal = *vertical = 0; }
/* As a new game finds Hoenn: no tower over the desert, no Mirage Island. */
bool8 FlagGet(u16 id) { (void)id; return FALSE; }
bool8 IsMirageIslandPresent(void) { return FALSE; }
