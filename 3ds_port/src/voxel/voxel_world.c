/*
 * Logical map view for the voxel overworld.
 *
 * Ported from the MIT-licensed src/platform/voxel/voxel_world.c of
 * pokeemerald-multiplatform (see NOTICE.md). The classification rules, the
 * instance layout and the "current map reads gBackupMapLayout, connections
 * read the static layout" split are that file's; what is new here is that
 * every payload goes through the asset layer instead of being dereferenced
 * directly, because the linker only kept stubs where the graphics used to be.
 */

#include "global.h"
#include "main.h"
#include "overworld.h"
#include "event_data.h"
#include "time_events.h"
#include "constants/layouts.h"
#include "fieldmap.h"
#include "decompress.h"
#include "metatile_behavior.h"
#include "event_object_movement.h"
#include "field_player_avatar.h"
#include "field_camera.h"
#include "constants/map_types.h"
#include "constants/event_objects.h"
#include "constants/maps.h"
#include "constants/metatile_behaviors.h"
#include "port_platform.h"
#include "3ds_field_view.h"

#include "voxel_world.h"
#include "voxel_who.h"
#include "voxel_regions.h"
#include "voxel_tree.h"
#include "voxel_atlas.h"
#include "voxel_relief.h"
#include "voxel_mesh_builder.h"
#include "voxel_building.h"
#include "voxel_battle.h"
#ifdef PLATFORM_3DS
#include "3ds_map_events.h"
#include "3ds_video.h"
#include "battle_pyramid.h"
#include "graphics.h"
#include "field_weather.h"
#include "palette.h"
#include "constants/field_weather.h"
#include "constants/weather.h"
#else
/* field_camera.h only declares these on the console, and a host compiler
 * from GCC 14 on takes no call without a declaration. The host tools answer
 * them themselves (bake/voxel_bake_game.c). */
u32 GetMapClosedEdges(void);
void GetScriptCameraPanning(s16 *horizontal, s16 *vertical);
#endif

extern const struct Tileset gTileset_General;
extern const struct Tileset gTileset_Fortree;
extern const struct Tileset gTileset_GenericBuilding;

#include <string.h>

static VoxelMapInstance sInstances[MAX_VOXEL_MAP_INSTANCES];
static unsigned sInstanceCount;

/*
 * Memo for the current batch. Small and linear on purpose: there are at most a
 * handful of distinct tilesets and layouts on screen, so a scan beats anything
 * cleverer, and every entry is dropped at VoxelWorld_BeginBatch.
 */
/* At least one per instance: past a full memo every lookup on the remaining
 * instances falls back to the asset binary search, per tile. */
#define VOXEL_MEMO_SLOTS (MAX_VOXEL_MAP_INSTANCES + 4)

struct VoxelMemo
{
    struct { const void *key, *value; } entry[VOXEL_MEMO_SLOTS];
    unsigned count;
};

/* (a thread its own: voxel_who.h) */
static struct VoxelMemo sAttributeMemoOf[VOXEL_THREADS], sMapMemoOf[VOXEL_THREADS], sBorderMemoOf[VOXEL_THREADS];
#define sAttributeMemo (sAttributeMemoOf[VOXEL_WHO])
#define sMapMemo (sMapMemoOf[VOXEL_WHO])
#define sBorderMemo (sBorderMemoOf[VOXEL_WHO])

#ifdef PLATFORM_3DS
/* The current map's grid as the build's worker reads it (GetRawBlock). */
static uint16_t sLiveCopy[MAX_MAP_DATA_SIZE];
static int sLiveCopyWidth, sLiveCopyHeight;
/* The worker met the camera's maps changed: what it built is not the world's. */
static volatile bool sWorkerMissed;

bool VoxelWorld_WorkerMissed(void)
{
    return sWorkerMissed;
}

void VoxelWorld_SnapshotLive(void)
{
    int width = gBackupMapLayout.width, height = gBackupMapLayout.height;
    u8 index;

    /* The camera's maps placed for the current map, which only this thread
     * may do: the worker reads them as they are (VoxelWorld_BorderMetatile),
     * and after a crossing nothing else may have asked yet. */
    MapGridGetCameraBorderAt(0, 0, &index);
    sWorkerMissed = false;
    sLiveCopyWidth = sLiveCopyHeight = 0;
    if (gBackupMapLayout.map == NULL || width <= 0 || height <= 0
     || (unsigned)width * (unsigned)height > MAX_MAP_DATA_SIZE)
        return;
    memcpy(sLiveCopy, gBackupMapLayout.map, (size_t)width * (size_t)height * sizeof(uint16_t));
    sLiveCopyWidth = width;
    sLiveCopyHeight = height;
}
#endif

void VoxelWorld_BeginBatch(void)
{
    sAttributeMemo.count = 0;
    sMapMemo.count = 0;
    sBorderMemo.count = 0;
}

/* Returns true and fills *out when the key is already known. */
static bool MemoGet(const struct VoxelMemo *memo, const void *key, const void **out)
{
    for (unsigned i = 0; i < memo->count; ++i)
        if (memo->entry[i].key == key)
        {
            *out = memo->entry[i].value;
            return true;
        }
    return false;
}

/* A full memo simply stops caching; correctness never depends on it. */
static void MemoPut(struct VoxelMemo *memo, const void *key, const void *value)
{
    if (memo->count >= VOXEL_MEMO_SLOTS)
        return;
    memo->entry[memo->count].key = key;
    memo->entry[memo->count].value = value;
    ++memo->count;
}

/* ── Payload resolvers ──────────────────────────────────────────────────── */

const uint16_t *Voxel_ResolveMap(const void *layoutPtr)
{
    const struct MapLayout *layout = layoutPtr;
    const void *resolved;

    if (layout == NULL || layout->map == NULL)
        return NULL;
    if (MemoGet(&sMapMemo, layout->map, &resolved))
        return resolved;
    resolved = Port_ResolveAssetPointer(layout->map);
    MemoPut(&sMapMemo, layout->map, resolved);
    return resolved;
}

const uint16_t *Voxel_ResolveMetatiles(const void *tilesetPtr)
{
    const struct Tileset *tileset = tilesetPtr;

    if (tileset == NULL || tileset->metatiles == NULL)
        return NULL;
    return Port_ResolveAssetPointer(tileset->metatiles);
}

/*
 * Memoised: classification asks for this once per tile, and resolving it is a
 * binary search over every asset in the build plus a cache lookup. Without the
 * memo a mesh rebuild spends more time finding the attribute table than
 * reading it.
 */
const uint16_t *Voxel_ResolveAttributes(const void *tilesetPtr)
{
    const struct Tileset *tileset = tilesetPtr;
    const void *resolved;

    if (tileset == NULL || tileset->metatileAttributes == NULL)
        return NULL;
    if (MemoGet(&sAttributeMemo, tileset->metatileAttributes, &resolved))
        return resolved;
    resolved = Port_ResolveAssetPointer(tileset->metatileAttributes);
    MemoPut(&sAttributeMemo, tileset->metatileAttributes, resolved);
    return resolved;
}

const uint16_t *Voxel_ResolvePalettes(const void *tilesetPtr)
{
    const struct Tileset *tileset = tilesetPtr;

    if (tileset == NULL || tileset->palettes == NULL)
        return NULL;
    return (const uint16_t *)Port_ResolveAssetPointer(tileset->palettes);
}

unsigned Voxel_MetatileCount(const void *tilesetPtr, unsigned limit)
{
    const struct Tileset *tileset = tilesetPtr;
    u32 bytes;

    if (tileset == NULL || tileset->metatiles == NULL)
        return 0;
    /* A linked (non-stub) payload reports no size; trust the caller's limit. */
    bytes = Port_GetAssetSizeExact(tileset->metatiles);
    if (bytes == 0)
        return limit;
    bytes /= NUM_TILES_PER_METATILE * sizeof(u16);
    return bytes < limit ? (unsigned)bytes : limit;
}

/* ── Availability ───────────────────────────────────────────────────────── */

/* Return completion separately from success, allowing bounded decoding. */
bool Voxel_LoadTilesStep(const void *tilesetPtr, uint8_t *dest, uint32_t destSize,
                         VoxelTileLoad *load, unsigned bytes)
{
    const struct Tileset *tileset = tilesetPtr;
    const uint8_t *src;
    if (load->done) return true;
    if (!tileset || !tileset->tiles || !dest) goto failed;
    src = Port_ResolveAssetPointer(tileset->tiles);
    if (!src) goto failed;
    if (!load->initialized)
    {
        load->packedSize = Port_GetAssetSizeExact(tileset->tiles);
        if (!load->packedSize) goto failed;
        load->size = load->packedSize;
        if (tileset->isCompressed)
        {
            if (load->packedSize < 4 || src[0] != 0x10) goto failed;
            load->size = (uint32_t)src[1] | ((uint32_t)src[2] << 8) | ((uint32_t)src[3] << 16);
            load->source = 4;
        }
        if (!load->size || load->size > destSize) goto failed;
        load->initialized = true;
    }
    if (load->size > destSize) goto failed;
    if (!tileset->isCompressed)
    {
        unsigned count = load->size - load->written;
        if (count > bytes) count = bytes;
        memcpy(dest + load->written, src + load->written, count);
        load->written += count;
    }
    else while (bytes && load->written < load->size)
    {
        if (!load->remaining)
        {
            if (!load->bits)
            {
                if (load->source >= load->packedSize) goto failed;
                load->flags = src[load->source++];
                load->bits = 8;
            }
            bool match = (load->flags & 0x80) != 0;
            load->flags <<= 1;
            --load->bits;
            if (match)
            {
                if (load->packedSize - load->source < 2) goto failed;
                unsigned a = src[load->source++], b = src[load->source++];
                load->remaining = (a >> 4) + 3;
                load->distance = ((a & 15) << 8) + b + 1;
                if (load->distance > load->written) goto failed;
            }
            else
            {
                if (load->source >= load->packedSize) goto failed;
                dest[load->written++] = src[load->source++];
                --bytes;
                continue;
            }
        }
        dest[load->written] = dest[load->written - load->distance];
        ++load->written;
        --load->remaining;
        --bytes;
    }
    if (load->written == load->size) load->done = load->ok = true;
    return load->done;
failed:
    load->done = true;
    load->ok = false;
    return true;
}

bool VoxelWorld_IsMapAvailable(void)
{
    if (gMapHeader.mapLayout == NULL)
        return false;
    if (gSaveBlock1Ptr == NULL)
        return false;
    if (gBackupMapLayout.map == NULL)
        return false;
    return gMain.callback2 == CB2_Overworld || gMain.callback2 == CB2_OverworldBasic;
}

bool VoxelWorld_IsBattleMapAvailable(void)
{
    /* A battle leaves the map it was started from loaded, live grid and all:
     * the field picks up where it stopped when the battle is over. */
    return gMain.inBattle && gMapHeader.mapLayout != NULL && gSaveBlock1Ptr != NULL
        && gBackupMapLayout.map != NULL;
}

/* ── Instances ──────────────────────────────────────────────────────────── */

/*
 * Maps whose layout a script swaps on entering them (setmaplayoutindex in
 * their ON_TRANSITION), as the swap stands while the player is elsewhere:
 * a neighbour is drawn whole, and its header's layout showed what the game
 * hides - the Mirage Tower over the desert from Mauville, every day, years
 * after it fell - or hid what it shows: Mirage Island, out in the sea of
 * Route 130 the days it is there, rose out of it only once the player
 * crossed into the route. `swapped` says, as the script does, whether the
 * map is entered with `layoutId`; NULL: always.
 */
static bool MirageTowerHidden(void)
{
    return !FlagGet(FLAG_MIRAGE_TOWER_VISIBLE);
}

static bool MirageIslandShown(void)
{
    return IsMirageIslandPresent();
}

static const struct
{
    u8 mapGroup, mapNum;
    bool (*swapped)(void);
    u16 layoutId;
} sLayoutSwaps[] = {
    { MAP_GROUP(MAP_ROUTE111), MAP_NUM(MAP_ROUTE111), MirageTowerHidden, LAYOUT_ROUTE111_NO_MIRAGE_TOWER },
    { MAP_GROUP(MAP_ROUTE130), MAP_NUM(MAP_ROUTE130), MirageIslandShown, LAYOUT_ROUTE130_MIRAGE_ISLAND },
    { MAP_GROUP(MAP_ROUTE131), MAP_NUM(MAP_ROUTE131), NULL, LAYOUT_ROUTE131_SKY_PILLAR },
};

/* The swaps' conditions the build in progress asked, and their answers: kept
 * with what it was built from (sBuiltFrom), and asked again by
 * VoxelWorld_UpdateInstances. A bit a swap. */
_Static_assert(ARRAY_COUNT(sLayoutSwaps) <= 8, "a swap's answer is a bit of a byte");
static uint8_t sSwapsAsked, sSwapsAnswered;

static bool SwapAsked(unsigned i)
{
    bool answer = sLayoutSwaps[i].swapped();

    sSwapsAsked |= (uint8_t)(1u << i);
    if (answer)
        sSwapsAnswered |= (uint8_t)(1u << i);
    return answer;
}

static u16 NeighbourLayoutId(const struct MapHeader *header, int mapGroup, int mapNum)
{
    for (unsigned i = 0; i < ARRAY_COUNT(sLayoutSwaps); ++i)
        if (sLayoutSwaps[i].mapGroup == mapGroup && sLayoutSwaps[i].mapNum == mapNum
         && (sLayoutSwaps[i].swapped == NULL || SwapAsked(i))
         && Port_GetMapLayoutById(sLayoutSwaps[i].layoutId) != NULL)
            return sLayoutSwaps[i].layoutId;
    return header->mapLayoutId;
}

/*
 * The current map's size. It is its layout's, but for a map the game puts
 * together as it loads: a floor of the Battle Pyramid is sixteen squares of
 * 8x8 laid out in the live grid (GenerateBattlePyramidFloorLayout), and its
 * header's layout is one 8x8 square, which left the world ending before the
 * player. The live grid is the map with the margin the game keeps round it.
 */
static void CurrentMapSize(int *width, int *height)
{
    const struct MapLayout *layout = gMapHeader.mapLayout;

    *width = layout->width;
    *height = layout->height;
    if (gBackupMapLayout.map != NULL && gBackupMapLayout.width > MAP_OFFSET_W
     && gBackupMapLayout.height > MAP_OFFSET_H)
    {
        *width = gBackupMapLayout.width - MAP_OFFSET_W;
        *height = gBackupMapLayout.height - MAP_OFFSET_H;
    }
}

#ifdef PLATFORM_3DS
/*
 * The Battle Pyramid's tileset in a floor's colours: the game writes one of
 * its palettes over on each floor (battle_pyramid.c SetPyramidFloorPalette),
 * and the world's textures are made from the tileset's own. A tileset of its
 * own a floor, and the textures, which are kept by tileset, follow. What is
 * written is the same every time, so a job may be reading it. The floor is
 * read as the map is placed: the game counts the next one before it leaves.
 */
#define PYRAMID_FLOORS 7
#define PYRAMID_FLOOR_PALETTE 6

static const struct Tileset *PyramidFloorTileset(const struct Tileset *tileset)
{
    static struct Tileset sTilesets[PYRAMID_FLOORS];
    static u16 sPalettes[PYRAMID_FLOORS][16][16];
    unsigned floor = gSaveBlock2Ptr != NULL ? gSaveBlock2Ptr->frontier.curChallengeBattleNum : PYRAMID_FLOORS;
    const u16 *own;
    const u16 (*floors)[16];

    if (tileset == NULL || floor >= PYRAMID_FLOORS)
        return tileset;
    if (sTilesets[floor].palettes != NULL)
        return &sTilesets[floor];
    own = Voxel_ResolvePalettes(tileset);
    if (own == NULL)
        return tileset;
    memcpy(sPalettes[floor], own, sizeof(sPalettes[floor]));
    floors = Port_ResolveAssetPointerSized(gBattlePyramidFloor_Pal, PYRAMID_FLOORS * PLTT_SIZE_4BPP);
    memcpy(sPalettes[floor][PYRAMID_FLOOR_PALETTE], floors[floor], PLTT_SIZE_4BPP);
    sTilesets[floor] = *tileset;
    sTilesets[floor].palettes = (const u16 (*)[16])sPalettes[floor];
    return &sTilesets[floor];
}
#endif

/* `layoutId`: the layout the map is drawn with - the current map's is the
 * save block's (a script may have swapped it: the header keeps the map's
 * first id), a neighbour's NeighbourLayoutId. The current map's layout is
 * the one the game loaded, gMapHeader's pointer (SetCurrentMapLayout moves
 * it with the save block's id), never looked up again by id. */
static void FillInstance(VoxelMapInstance *inst, const struct MapHeader *header, u16 layoutId,
                         int mapGroup, int mapNum, int originX, int originY)
{
    const struct MapLayout *layout = header == &gMapHeader || layoutId == header->mapLayoutId
                                   ? header->mapLayout : Port_GetMapLayoutById(layoutId);

    if (layout == NULL)
    {
        layout = header->mapLayout;
        layoutId = header->mapLayoutId;
    }
    inst->header = header;
    inst->layout = layout;
    inst->primaryTileset = layout->primaryTileset;
    inst->secondaryTileset = layout->secondaryTileset;
    inst->layoutId = layoutId;
    inst->headerLayoutId = header->mapLayoutId;
    inst->live = false;
    inst->mapGroup = mapGroup;
    inst->mapNum = mapNum;
    inst->originX = originX;
    inst->originY = originY;
    inst->width = layout->width;
    inst->height = layout->height;
    inst->indoor = header->mapType == MAP_TYPE_INDOOR
                || header->mapType == MAP_TYPE_SECRET_BASE;
    inst->lift = 0;
}

/*
 * Where the map across `conn` sits, from the map it leaves (at `from`'s
 * origin, of `from`'s size). False for a connection that is not a side.
 */
static bool ConnectionOrigin(const struct MapConnection *conn, const struct MapHeader *neighbour,
                             const VoxelMapInstance *from, int *originX, int *originY)
{
    switch (conn->direction)
    {
    case CONNECTION_NORTH:
        *originX = from->originX + conn->offset;
        *originY = from->originY - neighbour->mapLayout->height;
        return true;
    case CONNECTION_SOUTH:
        *originX = from->originX + conn->offset;
        *originY = from->originY + from->height;
        return true;
    case CONNECTION_WEST:
        *originX = from->originX - neighbour->mapLayout->width;
        *originY = from->originY + conn->offset;
        return true;
    case CONNECTION_EAST:
        *originX = from->originX + from->width;
        *originY = from->originY + conn->offset;
        return true;
    default:
        return false;
    }
}

/*
 * Every map the walk out along the connections has placed, the instances
 * among them: each is a place the walk goes on from, so that a map within
 * reach is found even where the way to it leads through one that is not.
 */
#define VOXEL_PLACED_MAX 32
#define VOXEL_WALK_REACH (2 * VOXEL_WORLD_REACH)

static VoxelMapInstance sPlaced[VOXEL_PLACED_MAX];
static unsigned sPlacedCount;

/* Tiles between two rectangles, the larger of the two axes; 0 touching. */
static int RectGap(const VoxelMapInstance *a, int x, int y, int width, int height)
{
    int dx = x >= a->originX + a->width ? x - (a->originX + a->width)
           : a->originX >= x + width ? a->originX - (x + width) : 0;
    int dy = y >= a->originY + a->height ? y - (a->originY + a->height)
           : a->originY >= y + height ? a->originY - (y + height) : 0;

    return dx > dy ? dx : dy;
}

/*
 * The map across each side connection of `from`. The current map's own are
 * taken as they are; one further away only where it is not a map already
 * placed and covers none of their ground - the connections of Hoenn's maps
 * do not always agree with one another's. `keep`: an instance however far it
 * lies (a connection of the current map's own neighbours); otherwise only
 * within VOXEL_WORLD_REACH of the current map, and not placed at all past
 * VOXEL_WALK_REACH.
 */
static void AddConnections(const VoxelMapInstance *from, bool near, bool keep)
{
    const struct MapHeader *header = from->header;
    const struct MapConnection *conn;

    if (header == NULL || header->connections == NULL)
        return;
    conn = header->connections->connections;
    for (s32 i = 0; i < header->connections->count; ++i, ++conn)
    {
        const struct MapHeader *neighbour;
        int originX, originY, width, height, gap;
        bool clash = false;
        VoxelMapInstance *placed;

        if (sPlacedCount >= VOXEL_PLACED_MAX)
            return;
        if (conn->direction == CONNECTION_DIVE || conn->direction == CONNECTION_EMERGE)
            continue;
        neighbour = GetMapHeaderFromConnection(conn);
        if (neighbour == NULL || neighbour->mapLayout == NULL
         || !ConnectionOrigin(conn, neighbour, from, &originX, &originY))
            continue;
        width = neighbour->mapLayout->width;
        height = neighbour->mapLayout->height;
        gap = RectGap(&sPlaced[0], originX, originY, width, height);
        if (!near && !keep && gap > VOXEL_WALK_REACH)
            continue;
        for (unsigned k = 0; !near && k < sPlacedCount && !clash; ++k)
        {
            const VoxelMapInstance *other = &sPlaced[k];

            clash = (other->mapGroup == conn->mapGroup && other->mapNum == conn->mapNum)
                 || (originX < other->originX + other->width
                     && originX + width > other->originX
                     && originY < other->originY + other->height
                     && originY + height > other->originY);
        }
        if (clash)
            continue;
        placed = &sPlaced[sPlacedCount++];
        FillInstance(placed, neighbour, NeighbourLayoutId(neighbour, conn->mapGroup, conn->mapNum),
                     conn->mapGroup, conn->mapNum, originX, originY);
        /* as high as the seam with the map it is reached from asks */
        placed->lift = from->lift + VoxelRelief_SeamStep(from, placed);
        if ((near || keep || gap <= VOXEL_WORLD_REACH) && sInstanceCount < MAX_VOXEL_MAP_INSTANCES)
            sInstances[sInstanceCount++] = *placed;
    }
}

/* (the hosts that only want its hashes link no buildings) */
#if defined(PLATFORM_3DS) || defined(VOXEL_WORLD_BUILDINGS)
#define WORLD_HAS_BUILDINGS 1
#else
#define WORLD_HAS_BUILDINGS 0
#endif

#if WORLD_HAS_BUILDINGS
/* Ground variant (layout, metatile) is drawn from `inst`'s own tileset of
 * that metatile, the one the atlas composes it from (voxel_atlas.c
 * AtlasSourceOf). */
static bool VariantFits(const VoxelMapInstance *inst, unsigned layoutId, unsigned metatile)
{
    const struct MapLayout *layout = Port_GetMapLayoutById((u16)layoutId);

    if (layout == NULL)
        return false;
    return metatile < NUM_METATILES_IN_PRIMARY
         ? layout->primaryTileset == inst->primaryTileset
         : layout->secondaryTileset == inst->secondaryTileset;
}
#endif

/*
 * The current map, its connections, theirs, and any map further along that
 * lies within VOXEL_WORLD_REACH of it. The game loads only the first two,
 * which is all its 15 x 10 tiles of screen can reach; the 3D view sees
 * several times as far, and a map one crossing further away was missing from
 * it - the belt of border trees stood in its place, and on the crossing that
 * made it a neighbour it had to be built from nothing while the view showed
 * black where it lies. Placed from the start, it is built ahead of time like
 * any map in the ring, and the crossing only moves the coordinates.
 *
 * Two crossings were not enough either. The view looks back the way the
 * player came - walking south out of Route 101 into Littleroot it faces
 * north - and the map two crossings behind, still on screen, became three
 * crossings away on the step that crossed: Route 102 went out of the world
 * and the belt stood where it had been, black until built. Counted by
 * distance instead of by crossings, the set of one map holds whatever the
 * view from the map beside it showed across their seam, so a crossing drops
 * nothing in sight and builds nothing that was already there.
 *
 * The set depends on the current map alone, never on the view: a change to
 * it is a new epoch, and every chunk in view verified again.
 */
/*
 * The lift each map last stood at (voxel_relief.c VoxelRelief_SeamStep): the
 * map the player comes to keeps it, so the world is not moved under them -
 * across a seam it is the lift the map already had on screen, through a
 * warp the one it had when last seen, and the chunks built for it stand.
 * Going round one of Hoenn's loops adds what the loop does not close by; a
 * lift past LIFT_FORGET is let go at the next warp, the map back at its base.
 */
#define LIFT_MEMORY 32
#define LIFT_FORGET (8 * 16)

static struct
{
    bool used;
    s16 mapGroup, mapNum;
    s16 lift;
} sLiftMemory[LIFT_MEMORY];
static unsigned sLiftMemoryNext;

static int RememberedLift(int mapGroup, int mapNum, bool *found)
{
    for (unsigned i = 0; i < LIFT_MEMORY; ++i)
        if (sLiftMemory[i].used && sLiftMemory[i].mapGroup == mapGroup
         && sLiftMemory[i].mapNum == mapNum)
        {
            *found = true;
            return sLiftMemory[i].lift;
        }
    *found = false;
    return 0;
}

static void RememberLift(const VoxelMapInstance *inst)
{
    unsigned slot = sLiftMemoryNext;

    for (unsigned i = 0; i < LIFT_MEMORY; ++i)
        if (sLiftMemory[i].used && sLiftMemory[i].mapGroup == inst->mapGroup
         && sLiftMemory[i].mapNum == inst->mapNum)
        {
            sLiftMemory[i].lift = (s16)inst->lift;
            return;
        }
    if (inst->lift == 0)
        return;     /* forgotten is 0 */
    sLiftMemory[slot].used = true;
    sLiftMemory[slot].mapGroup = (s16)inst->mapGroup;
    sLiftMemory[slot].mapNum = (s16)inst->mapNum;
    sLiftMemory[slot].lift = (s16)inst->lift;
    sLiftMemoryNext = (slot + 1u) % LIFT_MEMORY;
}

/* The lift the current map keeps: the one it had among the maps on screen
 * (a crossing), else the one remembered (a warp). */
static int CurrentLift(int mapGroup, int mapNum)
{
    bool found;
    int lift;

    for (unsigned i = 0; i < sInstanceCount; ++i)
        if (sInstances[i].mapGroup == mapGroup && sInstances[i].mapNum == mapNum)
            return sInstances[i].lift;
    lift = RememberedLift(mapGroup, mapNum, &found);
    return lift > LIFT_FORGET || lift < -LIFT_FORGET ? 0 : lift;
}

/*
 * What the last build read that the game can change while it runs, for
 * VoxelWorld_UpdateInstances to build again only once one of them has:
 *  - gMapHeader, whole: the current map's layout, connections, type and
 *    events. The game writes it only as it loads a map or swaps its layout
 *    in (overworld.c: LoadCurrentMapData, LoadSaveblockMapHeader,
 *    SetCurrentMapLayout);
 *  - the save block's location and layout id;
 *  - the answer of each layout swap a neighbour was placed with (Route
 *    111's tower flag, Mirage Island's day and party: NeighbourLayoutId);
 *  - the map version (3ds_map_events.c), which every load, layout swap and
 *    crossing moves as well.
 * Nothing else it reads moves: the other maps' headers, connections and
 * layouts are the ROM's, and a seam's step is read off the relief, loaded
 * once and never changed (voxel_relief.c, VoxelRelief_SeamStep). The lifts
 * are the build's own: the current map keeps the one it had in the last set
 * (CurrentLift) and the others follow from it and the seams, so a build from
 * the same inputs makes the same set, lifts and lift memory included - it
 * was rebuilt every frame on that understanding.
 */
static struct
{
    bool valid;
    struct MapHeader header;
    s8 mapGroup, mapNum;
    u16 layoutId;
    uint8_t swapsAsked, swapsAnswered;
    uint32_t version;
    int width, height; /* CurrentMapSize */
} sBuiltFrom;
/* Builds so far: what anything kept from the instances is checked against. */
static uint32_t sInstanceBuilds;

void VoxelWorld_BuildInstances(void)
{
    unsigned near;
    int lift = CurrentLift(gSaveBlock1Ptr->location.mapGroup, gSaveBlock1Ptr->location.mapNum);

#if WORLD_HAS_BUILDINGS
    VoxelBuildings_SetVariantFits(VariantFits);
    VoxelBuildings_SetDrawings(VoxelWorld_LayoutDrawing);
#endif
    memcpy(&sBuiltFrom.header, &gMapHeader, sizeof(gMapHeader));
    sBuiltFrom.mapGroup = gSaveBlock1Ptr->location.mapGroup;
    sBuiltFrom.mapNum = gSaveBlock1Ptr->location.mapNum;
    sBuiltFrom.layoutId = gSaveBlock1Ptr->mapLayoutId;
#ifdef PLATFORM_3DS
    sBuiltFrom.version = CtrMap_Version();
#endif
    sBuiltFrom.swapsAsked = sBuiltFrom.swapsAnswered = 0;
    sBuiltFrom.valid = true;
    sSwapsAsked = sSwapsAnswered = 0;
    ++sInstanceBuilds;
    sInstanceCount = 0;
    sPlacedCount = 0;
    if (gMapHeader.mapLayout == NULL)
        return;

    /* Instance 0 is always the current map, at the origin. */
    FillInstance(&sPlaced[0], &gMapHeader, gSaveBlock1Ptr->mapLayoutId,
                 gSaveBlock1Ptr->location.mapGroup,
                 gSaveBlock1Ptr->location.mapNum, 0, 0);
    /* Its layout is the save block's: a script that swaps it in
     * (setmaplayoutindex - Route 130's Mirage Island, Route 131's Sky Pillar,
     * the Sky Pillar's clean floors, Route 111 without its tower)
     * sets that and gMapHeader.mapLayout, never gMapHeader.mapLayoutId
     * (overworld.c, SetCurrentMapLayout). Keyed by the header's, the
     * relief, regions and buildings were the default layout's. */
    sPlaced[0].layoutId = gSaveBlock1Ptr->mapLayoutId;
    CurrentMapSize(&sBuiltFrom.width, &sBuiltFrom.height);
    sPlaced[0].width = sBuiltFrom.width;
    sPlaced[0].height = sBuiltFrom.height;
#ifdef PLATFORM_3DS
    if (CurrentBattlePyramidLocation() == PYRAMID_LOCATION_FLOOR)
        sPlaced[0].secondaryTileset = PyramidFloorTileset(sPlaced[0].secondaryTileset);
#endif
    sPlaced[0].lift = sPlaced[0].indoor ? 0 : lift;
    sInstances[0] = sPlaced[0];
    sInstances[0].live = true;
    sPlacedCount = sInstanceCount = 1;
    AddConnections(&sPlaced[0], true, true);
    near = sPlacedCount;
    /* Nearest first: the walk goes outwards a crossing at a time. */
    for (unsigned i = 1; i < sPlacedCount; ++i)
        AddConnections(&sPlaced[i], false, i < near);
    for (unsigned i = 0; i < sInstanceCount; ++i)
        RememberLift(&sInstances[i]);
    sBuiltFrom.swapsAsked = sSwapsAsked;
    sBuiltFrom.swapsAnswered = sSwapsAnswered;
}

/* Would a build now read anything other than the last one did? */
static bool InstancesCurrent(void)
{
    int width, height;

    if (!sBuiltFrom.valid
     || gSaveBlock1Ptr->location.mapGroup != sBuiltFrom.mapGroup
     || gSaveBlock1Ptr->location.mapNum != sBuiltFrom.mapNum
     || gSaveBlock1Ptr->mapLayoutId != sBuiltFrom.layoutId
     || memcmp(&gMapHeader, &sBuiltFrom.header, sizeof(gMapHeader)) != 0)
        return false;
    if (gMapHeader.mapLayout != NULL)
    {
        CurrentMapSize(&width, &height);
        if (width != sBuiltFrom.width || height != sBuiltFrom.height)
            return false;
    }
#ifdef PLATFORM_3DS
    if (CtrMap_Version() != sBuiltFrom.version)
        return false;
#endif
    /* (only the swaps it asked: the others placed no map it drew) */
    for (unsigned i = 0; i < ARRAY_COUNT(sLayoutSwaps); ++i)
        if ((sBuiltFrom.swapsAsked >> i) & 1u
         && sLayoutSwaps[i].swapped() != (((sBuiltFrom.swapsAnswered >> i) & 1u) != 0))
            return false;
    return true;
}

bool VoxelWorld_InstancesAreCurrent(void)
{
    return InstancesCurrent();
}

bool VoxelWorld_UpdateInstances(void)
{
#if WORLD_HAS_BUILDINGS
    /* as every build sets them, every frame as before */
    VoxelBuildings_SetVariantFits(VariantFits);
    VoxelBuildings_SetDrawings(VoxelWorld_LayoutDrawing);
#endif
    if (InstancesCurrent())
        return false;
    VoxelWorld_BuildInstances();
    return true;
}

unsigned VoxelWorld_InstanceBuilds(void)
{
    return (unsigned)sInstanceBuilds;
}

unsigned VoxelWorld_InstanceCount(void)
{
    return sInstanceCount;
}

const VoxelMapInstance *VoxelWorld_Instance(unsigned index)
{
    return index < sInstanceCount ? &sInstances[index] : NULL;
}

const VoxelMapInstance *VoxelWorld_GetInstanceAt(int worldX, int worldY)
{
    /* The current map covers most lookups, so it is tested on its own. */
    if (sInstanceCount > 0
     && worldX >= 0 && worldX < sInstances[0].width
     && worldY >= 0 && worldY < sInstances[0].height)
        return &sInstances[0];

    for (unsigned i = 1; i < sInstanceCount; ++i)
    {
        const VoxelMapInstance *inst = &sInstances[i];
        int localX = worldX - inst->originX;
        int localY = worldY - inst->originY;

        if (localX >= 0 && localX < inst->width && localY >= 0 && localY < inst->height)
            return inst;
    }
    return NULL;
}

/* ── Block lookups ──────────────────────────────────────────────────────── */

static u16 GetRawBlock(int worldX, int worldY, const VoxelMapInstance **outInst)
{
    const VoxelMapInstance *inst = VoxelWorld_GetInstanceAt(worldX, worldY);
    int localX, localY;

    if (outInst != NULL)
        *outInst = inst;
    if (inst == NULL)
        return 0;

    localX = worldX - inst->originX;
    localY = worldY - inst->originY;

    if (inst == &sInstances[0])
    {
        /* The live layout, so scripted metatile changes are visible. */
        int bx = localX + MAP_OFFSET;
        int by = localY + MAP_OFFSET;

#ifdef PLATFORM_3DS
        /* The build's worker reads the grid as its job began
         * (VoxelWorld_SnapshotLive): the game writes the live one, and at a
         * crossing lays it out again, while the worker runs. */
        if (VOXEL_WHO != 0)
        {
            if (bx >= 0 && bx < sLiveCopyWidth && by >= 0 && by < sLiveCopyHeight)
                return sLiveCopy[bx + sLiveCopyWidth * by];
            return 0;
        }
#endif
        if (bx >= 0 && bx < gBackupMapLayout.width
         && by >= 0 && by < gBackupMapLayout.height)
            return gBackupMapLayout.map[bx + gBackupMapLayout.width * by];
        return 0;
    }
    else
    {
        const uint16_t *map = Voxel_ResolveMap(inst->layout);

        if (map == NULL)
            return 0;
        return map[localY * inst->width + localX];
    }
}

int VoxelWorld_GetMetatileId(int worldX, int worldY)
{
    return GetRawBlock(worldX, worldY, NULL) & MAPGRID_METATILE_ID_MASK;
}

unsigned VoxelWorld_GetCollision(int worldX, int worldY)
{
    return (GetRawBlock(worldX, worldY, NULL) & MAPGRID_COLLISION_MASK) >> MAPGRID_COLLISION_SHIFT;
}

static u16 GetMetatileAttribute(const VoxelMapInstance *inst, int metatileId)
{
    const uint16_t *attributes;
    unsigned index;

    if (inst == NULL)
        return 0;
    if (metatileId < NUM_METATILES_IN_PRIMARY)
    {
        attributes = Voxel_ResolveAttributes(inst->primaryTileset);
        index = (unsigned)metatileId;
    }
    else
    {
        attributes = Voxel_ResolveAttributes(inst->secondaryTileset);
        index = (unsigned)metatileId - NUM_METATILES_IN_PRIMARY;
    }
    return attributes != NULL ? attributes[index] : 0;
}

unsigned VoxelWorld_GetMetatileBehavior(int worldX, int worldY)
{
    const VoxelMapInstance *inst = NULL;
    u16 block = GetRawBlock(worldX, worldY, &inst);

    return UNPACK_BEHAVIOR(GetMetatileAttribute(inst, block & MAPGRID_METATILE_ID_MASK));
}

bool VoxelWorld_IsVisibleReflectiveSurface(int worldX, int worldY)
{
    const VoxelMapInstance *inst = NULL;
    u16 block = GetRawBlock(worldX, worldY, &inst);
    unsigned metatileId, behavior;

    if (inst == NULL)
        return false;
    metatileId = block & MAPGRID_METATILE_ID_MASK;
    behavior = UNPACK_BEHAVIOR(GetMetatileAttribute(inst, metatileId));
    if (!MetatileBehavior_IsReflective(behavior) && !MetatileBehavior_IsIce(behavior))
        return false;
    /* A bridge's deck over a pond (Route 104's pier, the only one there is):
     * the GBA shows a walker's reflection under the bridge, in the water the
     * planks hide; here the deck is no water surface, and a reflection laid
     * on it was drawn over the planks. The water beside it still reflects. */
    if (behavior == MB_REFLECTION_UNDER_BRIDGE)
        return false;

    /* Fortree's 0x288-0x29A puddle family contains grass artwork despite its
     * MB_PUDDLE behavior. The original 2D ground effect treats it as nearby
     * water; a 3D surface reflection would instead be visible on the grass.
     * Blue puddle metatiles 0x274-0x27D retain their reflections. */
    if (behavior == MB_PUDDLE && inst->secondaryTileset == &gTileset_Fortree
     && metatileId >= 0x288 && metatileId <= 0x29A)
        return false;
    return true;
}

/*
 * A sprite of priority 3 lies over BG3 alone. A metatile's lower layer is on
 * BG3 unless it is a NORMAL one (BG2, over the sprite), and its upper layer
 * on BG2 or BG1, both over it: the sprite shows where the cell is COVERED or
 * SPLIT and its upper layer draws nothing (index 0). Read from the tiles the
 * field has loaded (the current map's tilesets), a metatile at a time,
 * cached: the cards are laid in the VBlank handler.
 */
#define UNDER_GROUND_CACHE 64u

bool VoxelWorld_UnderGroundMask(int worldX, int worldY, uint16_t rows[16])
{
#ifdef PLATFORM_3DS
    static struct
    {
        const void *primary, *secondary;
        uint16_t metatileId;
        uint16_t rows[16];
    } sCacheOf[VOXEL_THREADS][UNDER_GROUND_CACHE];
#define sCache (sCacheOf[VOXEL_WHO])
    const VoxelMapInstance *inst = NULL;
    u16 block = GetRawBlock(worldX, worldY, &inst);
    const uint8_t *tiles = CtrVideo_GetBgVram();
    const uint16_t *entries;
    unsigned metatileId, slot;

    if (inst == NULL || tiles == NULL || sInstanceCount == 0
     || inst->primaryTileset != sInstances[0].primaryTileset
     || inst->secondaryTileset != sInstances[0].secondaryTileset)
        return false;
    metatileId = block & MAPGRID_METATILE_ID_MASK;
    slot = metatileId % UNDER_GROUND_CACHE;
    if (sCache[slot].primary == inst->primaryTileset && sCache[slot].secondary == inst->secondaryTileset
     && sCache[slot].metatileId == metatileId)
    {
        memcpy(rows, sCache[slot].rows, sizeof(sCache[slot].rows));
        return true;
    }
    entries = metatileId < NUM_METATILES_IN_PRIMARY
            ? Voxel_ResolveMetatiles(inst->primaryTileset)
            : Voxel_ResolveMetatiles(inst->secondaryTileset);
    if (entries == NULL)
        return false;
    entries += (metatileId % NUM_METATILES_IN_PRIMARY) * NUM_TILES_PER_METATILE;
    memset(rows, 0, 16 * sizeof(rows[0]));
    if (UNPACK_LAYER_TYPE(GetMetatileAttribute(inst, metatileId)) != METATILE_LAYER_TYPE_NORMAL)
        for (unsigned q = 0; q < 4; ++q)
        {
            uint16_t entry = entries[4 + q];
            const uint8_t *tile = tiles + (entry & 0x3FF) * 32u;

            for (unsigned y = 0; y < 8; ++y)
                for (unsigned x = 0; x < 8; ++x)
                {
                    unsigned sx = (entry & 0x400) ? 7 - x : x, sy = (entry & 0x800) ? 7 - y : y;
                    uint8_t packed = tile[sy * 4 + sx / 2];

                    if (((sx & 1) ? packed >> 4 : packed & 0xF) == 0)
                        rows[(q >> 1) * 8 + y] |= (uint16_t)(1u << ((q & 1) * 8 + x));
                }
        }
    sCache[slot].primary = inst->primaryTileset;
    sCache[slot].secondary = inst->secondaryTileset;
    sCache[slot].metatileId = (uint16_t)metatileId;
    memcpy(sCache[slot].rows, rows, sizeof(sCache[slot].rows));
    return true;
#else
    (void)worldX;
    (void)worldY;
    (void)rows;
    return false;
#endif
}

/*
 * The General tileset's trees and long grass are outdoor art: a map that
 * draws them has them stood up, whatever its type. Faraway Island and Birth
 * Island are outdoors the game calls indoor (MAP_TYPE_INDOOR); no room with
 * the General tileset draws a tree.
 */
bool VoxelWorld_UsesTreeSprites(const VoxelMapInstance *inst)
{
    return inst != NULL && inst->primaryTileset == &gTileset_General;
}

/* ── Classification ─────────────────────────────────────────────────────── */

/*
 * What a cell is drawn as, when no model or relief covers it.
 *
 * Nothing here raises terrain. A cell stands up only when something was built
 * for it from its own drawing - a building (voxel_building.c), a tree
 * (voxel_tree.c), a sign (voxel_sign.c) or the relief of a map read off its
 * art (voxel_relief.c) - and those passes answer for their cells before this
 * is asked. What is left is ground, whatever its collision bit says: guessing
 * walls, roofs and cliffs from it is what put blocks where nothing stands.
 *
 * The exceptions are small things that are not terrain: water, which lies
 * flush with the ground, and indoor furniture.
 */
/*
 * The few behaviours that say what a cell looks like, asked through the
 * game's own predicates: water lies flush with the ground, counters and machines
 * stand up. Everything else says nothing (VOXEL_SHAPE_COUNT).
 */
static VoxelVisualShape BehaviorShape(u8 behavior)
{
    if (MetatileBehavior_IsSurfableWaterOrUnderwater(behavior)
     || MetatileBehavior_IsPuddle(behavior)
     || MetatileBehavior_IsShallowFlowingWater(behavior)
     || behavior == MB_HOT_SPRINGS
     || behavior == MB_REFLECTION_UNDER_BRIDGE)
        return VOXEL_SHAPE_WATER;
    if (MetatileBehavior_IsCounter(behavior))
        return VOXEL_SHAPE_COUNTER;
    if (MetatileBehavior_IsPC(behavior)
     || MetatileBehavior_IsSecretBasePC(behavior)
     || MetatileBehavior_IsPlayerRoomPCOn(behavior)
     || behavior == MB_SECRET_BASE_REGISTER_PC
     || behavior == MB_TELEVISION
     || behavior == MB_CABLE_BOX_RESULTS_1)
        return VOXEL_SHAPE_FURNITURE;
    return VOXEL_SHAPE_COUNT;
}

VoxelVisualShape VoxelWorld_ClassifyTile(int worldX, int worldY)
{
    const VoxelMapInstance *inst = NULL;
    u16 block = GetRawBlock(worldX, worldY, &inst);   /* one instance search for all three reads */
    int metatileId;
    VoxelVisualShape announced;

    if (inst == NULL)
        return VOXEL_SHAPE_VOID;

    metatileId = block & MAPGRID_METATILE_ID_MASK;
    if (VoxelWorld_UsesTreeSprites(inst)
     && (VoxelTree_Part(inst->secondaryTileset, metatileId) >= 0
         || VoxelTree_GroundMetatile(inst->secondaryTileset, metatileId) != metatileId))
    {
        int ground = VoxelTree_GroundMetatile(inst->secondaryTileset, metatileId);

        /* a crown's row over water, or a trunk standing in it, is that
         * water where the ground pass lays it */
        if ((VoxelTree_Part(inst->secondaryTileset, metatileId) < 0
             || !VoxelTree_LaysGround(inst->secondaryTileset, metatileId))
         && BehaviorShape(UNPACK_BEHAVIOR(GetMetatileAttribute(inst, ground))) == VOXEL_SHAPE_WATER)
            return VOXEL_SHAPE_WATER;
        return VOXEL_SHAPE_FLAT;
    }
    if (VoxelRegions_RoleAt((unsigned)inst->layoutId,
                            worldX - inst->originX, worldY - inst->originY)
        == VOXEL_ROLE_SIGNPOST)
        return VOXEL_SHAPE_SIGN;

    /* The cells whose behaviour says what they are: water and furniture. */
    announced = BehaviorShape(UNPACK_BEHAVIOR(GetMetatileAttribute(inst, metatileId)));
    if (announced != VOXEL_SHAPE_COUNT)
        return announced;

    if (inst->indoor)
    {
        /* The black filler outside the rooms: read off the drawing, since
         * its id is the tileset's (622 is the Pokemon Center's floor). */
        if (VoxelAtlas_IsVoid(inst, metatileId))
            return VOXEL_SHAPE_VOID;

        /*
         * Beds, tables and rugs announce nothing at all: Emerald gives them no
         * behaviour of their own, and they are not guessed from their ids.
         * The reference's list for the general indoor tileset names other
         * things in it: a rug's border stood up as a row of black television
         * sets and a bed (House1), the back wall's top row as mats, and a
         * table as two of its four cells. A room's furniture stands up when
         * the room is modelled from its drawing (voxel_building.h).
         */
    }

    return VOXEL_SHAPE_FLAT;
}

/* ── Queries used by the camera and the renderer ────────────────────────── */

void VoxelWorld_GetMapDimensions(int *width, int *height)
{
    if (gMapHeader.mapLayout != NULL)
    {
        int w, h;

        CurrentMapSize(&w, &h);
        if (width != NULL) *width = w;
        if (height != NULL) *height = h;
    }
    else
    {
        if (width != NULL) *width = 0;
        if (height != NULL) *height = 0;
    }
}

unsigned VoxelWorld_PlayerObject(void)
{
    if (gLocalLinkPlayerId < ARRAY_COUNT(gLinkPlayerObjectEvents) && gLinkPlayerObjectEvents[gLocalLinkPlayerId].active)
        return gLinkPlayerObjectEvents[gLocalLinkPlayerId].objEventId;
    return gPlayerAvatar.objectEventId;
}

void VoxelWorld_GetPlayerWorldCoords(float *worldX, float *worldZ)
{
    const struct ObjectEvent *player = &gObjectEvents[VoxelWorld_PlayerObject()];
    float x = (float)(player->currentCoords.x - MAP_OFFSET);
    float z = (float)(player->currentCoords.y - MAP_OFFSET);

    if (sInstanceCount > 0)
    {
        x += (float)sInstances[0].originX;
        z += (float)sInstances[0].originY;
    }
    if (worldX != NULL) *worldX = x;
    if (worldZ != NULL) *worldZ = z;
}

VoxelWeatherClass VoxelWorld_Weather(void)
{
#ifdef PLATFORM_3DS
    switch (GetCurrentWeather())
    {
    case WEATHER_SUNNY:
    case WEATHER_DROUGHT:
        return VOXEL_WEATHER_SUN;
    case WEATHER_RAIN:
    case WEATHER_RAIN_THUNDERSTORM:
    case WEATHER_DOWNPOUR:
        return VOXEL_WEATHER_RAIN;
    case WEATHER_FOG_HORIZONTAL:
    case WEATHER_FOG_DIAGONAL:
    case WEATHER_UNDERWATER:
    case WEATHER_UNDERWATER_BUBBLES:
        return VOXEL_WEATHER_FOG;
    case WEATHER_SNOW:
        return VOXEL_WEATHER_PARTICLES;
    case WEATHER_VOLCANIC_ASH:
        return VOXEL_WEATHER_ASH;
    case WEATHER_SANDSTORM:
        return VOXEL_WEATHER_SAND;
    case WEATHER_SHADE:
    case WEATHER_SUNNY_CLOUDS:
        return VOXEL_WEATHER_SHADE;
    }
#endif
    return VOXEL_WEATHER_CLEAR;
}

float VoxelWorld_WeatherAmount(void)
{
#ifdef PLATFORM_3DS
    float amount;

    switch (GetCurrentWeather())
    {
    case WEATHER_RAIN:
    case WEATHER_RAIN_THUNDERSTORM:
    case WEATHER_DOWNPOUR:
        /* The drops turned on, one by one, up to 10, 16 or 24. */
        return (float)gWeatherPtr->curRainSpriteIndex / MAX_RAIN_SPRITES;
    case WEATHER_VOLCANIC_ASH:
        if (!gWeatherPtr->ashSpritesCreated)
            return 0.0f;
        break;
    case WEATHER_SANDSTORM:
        if (!gWeatherPtr->sandstormSpritesCreated)
            return 0.0f;
        break;
    default:
        return 0.0f;
    }
    /* Both come in to EVA 16 and leave to 0. */
    amount = (float)gWeatherPtr->currBlendEVA / 16.0f;
    return amount > 1.0f ? 1.0f : amount;
#else
    return 0.0f;
#endif
}

/* The bolt's colour map is 19, the storm's own 3 (Thunderstorm_Main). */
float VoxelWorld_Lightning(void)
{
#ifdef PLATFORM_3DS
    if (GetCurrentWeather() != WEATHER_RAIN_THUNDERSTORM || gWeatherPtr->colorMapIndex <= 3)
        return 0.0f;
    return gWeatherPtr->colorMapIndex >= 19 ? 1.0f : (float)(gWeatherPtr->colorMapIndex - 3) / 16.0f;
#else
    return 0.0f;
#endif
}

/*
 * The fog's own blend: the sprites come in at EVA 12 (4 under water) over a
 * few frames and leave the same way, so the world's fog follows them.
 */
float VoxelWorld_FogDensity(void)
{
#ifdef PLATFORM_3DS
    float density;

    if (!gWeatherPtr->fogHSpritesCreated && !gWeatherPtr->fogDSpritesCreated)
        return 0.0f;
    density = (float)gWeatherPtr->currBlendEVA / 12.0f;
    return density > 1.0f ? 1.0f : density;
#else
    return 0.0f;
#endif
}

bool VoxelWorld_Underground(void)
{
    /* a map the game types as a cave but that stands under the open sky
     * (relief_fixes.json "open_air") is lit as any map outdoors */
    return gMapHeader.mapType == MAP_TYPE_UNDERGROUND
        && !VoxelRelief_OpenAir(gMapHeader.mapLayoutId);
}

bool VoxelWorld_FlashDark(void)
{
    return gSaveBlock1Ptr != NULL && gSaveBlock1Ptr->flashLevel > 0;
}

bool VoxelWorld_MapIsConnected(void)
{
    return gMapHeader.connections != NULL && gMapHeader.connections->count > 0;
}

unsigned VoxelWorld_ClosedEdges(void)
{
    return GetMapClosedEdges();
}

void VoxelWorld_GetScriptPan(int *x, int *y)
{
    s16 horizontal, vertical;

    GetScriptCameraPanning(&horizontal, &vertical);
    *x = horizontal;
    *y = vertical;
}

/*
 * The maps that fade at their sides (VoxelEdgeFade): those with nothing past
 * them worth showing, where the world would otherwise end in a cut. Mt
 * Chimney's summit: its own rock's colour, darkened towards black, as though
 * the mountain fell away too far below to see.
 */
static const struct
{
    u16 map;
    VoxelEdgeFade fade;
} sEdgeFadeMaps[] = {
    { MAP_MT_CHIMNEY, { CTR_FIELD_EDGE_WEST | CTR_FIELD_EDGE_EAST | CTR_FIELD_EDGE_NORTH | CTR_FIELD_EDGE_SOUTH,
                        5.0f, 1.0f, 0x000000, 0.45f } },
};

bool VoxelWorld_EdgeFade(VoxelEdgeFade *fade)
{
    u16 map;

    if (gSaveBlock1Ptr == NULL || gMapHeader.mapLayout == NULL)
        return false;
    map = (gSaveBlock1Ptr->location.mapGroup << 8) | gSaveBlock1Ptr->location.mapNum;
    for (unsigned i = 0; i < ARRAY_COUNT(sEdgeFadeMaps); ++i)
        if (sEdgeFadeMaps[i].map == map)
        {
            *fade = sEdgeFadeMaps[i].fade;
            return true;
        }
    return false;
}

/*
 * The fade the game has put on the background palettes, as one blend towards
 * a colour. The world's textures are baked from the tilesets' own palettes,
 * so a fade - which rewrites the shown palette every frame - never reaches
 * them; the renderer applies this instead. Sprites need nothing: they are
 * decoded from the shown palette, fade and all.
 *
 * The shown tileset colours are fitted against the unfaded ones as
 * shown = (1 - amount) * unfaded + amount * colour, least squares over the
 * three channels: exact for a fade towards black, white or the grey of the
 * battle intro, and close for anything else a script does. Only while a fade
 * is under way or has left the screen faded: at rest, a weather colour map
 * (rain darkening the palette) stays the lighting grade's job, as before.
 */
static float FadeChannel(unsigned color, unsigned shift)
{
    return (float)((color >> shift) & 31);
}

static void FadeFit(const u16 *shown, const u16 *unfaded, unsigned count,
                    float *amount, float rgb[3])
{
    float n = (float)count, cov = 0.0f, var = 0.0f;
    float su[3] = {0}, sf[3] = {0}, suu[3] = {0}, suf[3] = {0};

    for (unsigned i = 0; i < count; ++i)
        for (unsigned c = 0; c < 3; ++c)
        {
            float u = FadeChannel(unfaded[i], c * 5), f = FadeChannel(shown[i], c * 5);

            su[c] += u;
            sf[c] += f;
            suu[c] += u * u;
            suf[c] += u * f;
        }
    for (unsigned c = 0; c < 3; ++c)
    {
        cov += n * suf[c] - su[c] * sf[c];
        var += n * suu[c] - su[c] * su[c];
    }
    /* Colours all alike tell nothing of the slope: take them as the target. */
    float keep = var > 1.0f ? cov / var : 0.0f;

    if (keep < 0.0f) keep = 0.0f;
    if (keep > 1.0f) keep = 1.0f;
    *amount = 1.0f - keep;
    for (unsigned c = 0; c < 3; ++c)
    {
        float offset = (sf[c] - keep * su[c]) / n;
        float value = *amount > 0.01f ? offset / *amount : 0.0f;

        if (value < 0.0f) value = 0.0f;
        if (value > 31.0f) value = 31.0f;
        rgb[c] = value / 31.0f;
    }
}

bool VoxelWorld_ScreenFade(float *amount, float rgb[3])
{
    *amount = 0.0f;
    rgb[0] = rgb[1] = rgb[2] = 0.0f;
#ifdef PLATFORM_3DS
    {
        bool fading = gPaletteFade.active || gPaletteFade.y != 0
                   || (gWeatherPtr != NULL && gWeatherPtr->palProcessingState == WEATHER_PAL_STATE_SCREEN_FADING_IN)
                   || (gWeatherPtr != NULL && gWeatherPtr->palProcessingState == WEATHER_PAL_STATE_SCREEN_FADING_OUT);
        const u16 *shown = (const u16 *)PLTT, *unfaded = gPlttBufferUnfaded;
        unsigned count = NUM_PALS_TOTAL * 16;

        /*
         * In a battle the world stands in for the scenery, and fades as its
         * three palettes do (BG 2-4, LoadBattleTerrainGfx), whatever does it:
         * a palette fade, or a move blending the background towards a colour
         * without one. The battlers' palettes fade on their own.
         */
        if (gMain.inBattle)
        {
            shown += BG_PLTT_ID(2);
            unfaded += BG_PLTT_ID(2);
            count = 3 * 16;
            fading = true;
        }
        if (!fading || memcmp(shown, unfaded, count * sizeof(u16)) == 0)
            return false;
        FadeFit(shown, unfaded, count, amount, rgb);
        /* Below one step of the game's own 16 it is rounding, not a fade. */
        if (*amount < 1.0f / 32.0f)
            *amount = 0.0f;
    }
#endif
    return *amount > 0.0f;
}

void VoxelWorld_GetLocation(int *mapGroup, int *mapNum)
{
    if (mapGroup != NULL) *mapGroup = gSaveBlock1Ptr != NULL ? gSaveBlock1Ptr->location.mapGroup : -1;
    if (mapNum != NULL) *mapNum = gSaveBlock1Ptr != NULL ? gSaveBlock1Ptr->location.mapNum : -1;
}

static int sMaterialView[4], sMaterialMargin;
static bool sMaterialViewSet;

void VoxelWorld_SetMaterialView(const int rect[4], int margin)
{
    sMaterialViewSet = rect != NULL;
    if (rect != NULL) memcpy(sMaterialView, rect, sizeof(sMaterialView));
    sMaterialMargin = margin;
}

/*
 * What lies past a map's edge, in voxel.
 *
 * The voxel camera sees past a map's edges, further than the 2D field does,
 * and what it sees there is the map's border block tiled outwards: a wood on
 * Rustboro's west, beyond its sea. Map by map, an edge (or a stretch of one)
 * can be filled with another metatile instead, one that goes on from what the
 * map shows there: the sea going on as sea. Voxel only; the 2D field keeps
 * the game's border. The stretches are the map's fixes (relief_fixes.json
 * "edges", set in the editor's mountain page), read with the relief
 * (VoxelRelief_EdgeFill): the metatile, and the height its top stands at if
 * given - else water is laid level with the map's own sea there
 * (BorderWaterLevel, voxel_mesh_builder.c), anything else as the border is.
 */

/* The metatile an edge fill puts at (worldX, worldY), or -1. */
static int EdgeFillAt(int worldX, int worldY)
{
    VoxelEdgeFill fill;

    /* its owner's, a neighbour's as well as the current map's
     * (VoxelMesh_BeltFill) */
    if (sInstanceCount == 0 || !VoxelMesh_BeltFill(worldX, worldY, &fill))
        return -1;
    return fill.metatile;
}

/* The edge fills' metatiles for this map under `limit`, kept in the atlas. */
static void MarkEdgeFills(const VoxelMapInstance *inst, uint8_t *used, int limit)
{
    int metatile;

    for (unsigned i = 0; VoxelRelief_EdgeFills((unsigned)inst->layoutId, i, &metatile); ++i)
        if (metatile >= 0 && metatile < limit)
            used[metatile] = 2;
}

/*
 * What the belt draws that is no cell's and no border's: the fills past the
 * edges and the cliffs' face, the current map's and those of every map the
 * belt can go on from (VoxelMesh_BeltFill, BeltFaceUV). The belt is drawn
 * with the current map's atlas alone, so only for that atlas, and of another
 * map only what these tilesets hold: the same primary's metatiles, and the
 * secondary's when it is the same - exactly what those two accept.
 */
static void MarkBelt(const void *primaryTileset, const void *secondaryTileset, uint8_t *used)
{
    if (sInstanceCount == 0 || sInstances[0].indoor
     || sInstances[0].primaryTileset != primaryTileset
     || sInstances[0].secondaryTileset != secondaryTileset)
        return;
    for (unsigned i = 0; i < sInstanceCount; ++i)
    {
        const VoxelMapInstance *inst = &sInstances[i];
        int limit, face;

        if (inst->indoor || inst->primaryTileset != primaryTileset)
            continue;
        limit = inst->secondaryTileset == secondaryTileset ? NUM_METATILES_TOTAL : NUM_METATILES_IN_PRIMARY;
        MarkEdgeFills(inst, used, limit);
        face = VoxelRelief_FaceTile(inst);
        if (face >= 0 && face < limit && used[face] < 1)
            used[face] = 1;
    }
}

/* The cut records' grounds and walls, in the window MarkUsedMetatiles reads
 * the cells in, as important as the cells there. */
typedef struct
{
    const VoxelMapInstance *inst;
    int x0, y0, x1, y1;
    uint8_t *used;
} CutMark;

static void MarkCut(int x, int y, int ground, int wall, void *ctx)
{
    const CutMark *mark = ctx;
    const VoxelMapInstance *inst = mark->inst;
    unsigned priority;

    if (x < mark->x0 || y < mark->y0 || x >= mark->x1 || y >= mark->y1)
        return;
    priority = !sMaterialViewSet ||
        (x + inst->originX >= sMaterialView[0] && x + inst->originX < sMaterialView[2]
      && y + inst->originY >= sMaterialView[1] && y + inst->originY < sMaterialView[3]) ? 2u : 1u;
    if (ground >= 0 && ground < (int)VOXEL_METATILE_IDS && mark->used[ground] < priority)
        mark->used[ground] = (uint8_t)priority;
    if (wall >= 0 && wall < (int)VOXEL_METATILE_IDS && mark->used[wall] < priority)
        mark->used[wall] = (uint8_t)priority;
}

void VoxelWorld_MarkUsedMetatiles(const void *primaryTileset, const void *secondaryTileset,
                                  uint8_t *used)
{
    MarkBelt(primaryTileset, secondaryTileset, used);
    /* A battle's room is made of cells that may be a hundred rows from the
     * player (Petalburg's gym): its wall was black from its entrance. */
    if (sInstanceCount != 0 && sInstances[0].primaryTileset == primaryTileset
     && sInstances[0].secondaryTileset == secondaryTileset)
        VoxelBattle_MarkRoom(sInstances[0].layoutId, used);
    for (unsigned i = 0; i < sInstanceCount; ++i)
    {
        const VoxelMapInstance *inst = &sInstances[i];
        const struct MapLayout *layout = inst->layout;

        if (inst->primaryTileset != primaryTileset
         || inst->secondaryTileset != secondaryTileset)
            continue;

        int x0 = 0, y0 = 0, x1 = inst->width, y1 = inst->height;
        if (sMaterialViewSet)
        {
            if (x0 < sMaterialView[0] - sMaterialMargin - inst->originX)
                x0 = sMaterialView[0] - sMaterialMargin - inst->originX;
            if (y0 < sMaterialView[1] - sMaterialMargin - inst->originY)
                y0 = sMaterialView[1] - sMaterialMargin - inst->originY;
            if (x1 > sMaterialView[2] + sMaterialMargin - inst->originX)
                x1 = sMaterialView[2] + sMaterialMargin - inst->originX;
            if (y1 > sMaterialView[3] + sMaterialMargin - inst->originY)
                y1 = sMaterialView[3] + sMaterialMargin - inst->originY;
        }
        const uint16_t *map = i == 0 ? gBackupMapLayout.map : Voxel_ResolveMap(layout);
        if (map != NULL)
            for (int y = y0; y < y1; ++y)
                for (int x = x0; x < x1; ++x)
                {
                    int bx = i == 0 ? x + MAP_OFFSET : x;
                    int by = i == 0 ? y + MAP_OFFSET : y;
                    int stride = i == 0 ? gBackupMapLayout.width : inst->width;
                    if (i == 0 && (bx < 0 || by < 0 || bx >= stride || by >= gBackupMapLayout.height))
                        continue;
                    unsigned m = map[by * stride + bx] & MAPGRID_METATILE_ID_MASK;
                    unsigned priority = !sMaterialViewSet ||
                        (x + inst->originX >= sMaterialView[0] && x + inst->originX < sMaterialView[2]
                      && y + inst->originY >= sMaterialView[1] && y + inst->originY < sMaterialView[3]) ? 2u : 1u;
                    if (used[m] < priority) used[m] = priority;
                }
        /* What the mesh draws from the relief's records besides the cells'
         * own metatiles: the ground a cut tile runs on, its cliff's face.
         * Read off the layout, they are not always in the live grid - a
         * script's setmetatile (Route 120's bridge once its Kecleon is
         * gone) took the only cell drawing that ground, and the bridge's
         * water under its deck was a hole showing the black behind. */
        {
            CutMark mark = {inst, x0, y0, x1, y1, used};

            VoxelRelief_ForEachCut(inst, MarkCut, &mark);
            /* and the ground its models stand on, for the same reason: a
             * piece found in another room brings its first room's floor,
             * which this one may draw nowhere (the Weather Institute's
             * 2F, its 1F's) */
            VoxelBuildings_ForEachGround(inst, MarkCut, &mark);
        }
    }
    /* The belt is drawn with the current map's atlas, and from a neighbour's
     * border as well as its own (VoxelWorld_BorderMetatile): any border whose
     * metatiles these tilesets hold. */
    for (unsigned i = 0; i < sInstanceCount; ++i)
    {
        const VoxelMapInstance *inst = &sInstances[i];
        const struct MapLayout *layout = inst->layout;
        const uint16_t *border;
        bool secondary = false;

        if (inst->primaryTileset != primaryTileset || layout == NULL || layout->border == NULL)
            continue;
        border = Port_ResolveAssetPointer(layout->border);
        if (border == NULL)
            continue;
        for (unsigned t = 0; t < 4; ++t)
            secondary |= (border[t] & MAPGRID_METATILE_ID_MASK) >= NUM_METATILES_IN_PRIMARY;
        if (secondary && inst->secondaryTileset != secondaryTileset)
            continue;
        for (unsigned t = 0; t < 4; ++t)
            used[border[t] & MAPGRID_METATILE_ID_MASK] = 2;
    }
    /* The replacement removes canopy fringes even on maps that never used
     * their bare ground tile. Keep that material available in the atlas. */
    if (primaryTileset == &gTileset_General)
        for (int m = 0; m < NUM_METATILES_TOTAL; ++m)
        {
            int ground = VoxelTree_GroundMetatile(secondaryTileset, m);
            if (used[m] > used[ground])
                used[ground] = used[m];
        }
}

/* A layout's own drawing, not the live grid (voxel_world.h). */
const uint16_t *VoxelWorld_LayoutDrawing(int layoutId, int *width, int *height)
{
    const struct MapLayout *layout;

    if (layoutId <= 0 || layoutId > 0xFFFF)
        return NULL;
    layout = Port_GetMapLayoutById((u16)layoutId);
    if (layout == NULL || layout->width <= 0 || layout->height <= 0)
        return NULL;
    *width = layout->width;
    *height = layout->height;
    return Voxel_ResolveMap(layout);
}

/*
 * A digest of the whole live grid, which is the only map data that changes
 * while it is on screen: connections are read from their static layouts. When
 * it is unchanged no chunk can have gone stale, so the per-chunk signatures
 * below need computing only on the frames where it moves - instead of every
 * visible chunk, every frame.
 *
 * Two words at a time and a multiply per word: a few thousand cycles for the
 * largest layout, far less than one chunk's signature.
 */
uint32_t VoxelWorld_LiveDigest(void)
{
    const u16 *map = gBackupMapLayout.map;
    uint32_t hash = 2166136261u;
    unsigned area, i;

    if (map == NULL || gBackupMapLayout.width <= 0 || gBackupMapLayout.height <= 0)
        return 0;
    area = (unsigned)gBackupMapLayout.width * (unsigned)gBackupMapLayout.height;
    hash = (hash ^ area) * 16777619u;
    hash = (hash ^ (uint32_t)(uintptr_t)map) * 16777619u;
    for (i = 0; i + 1 < area; i += 2)
        hash = (hash ^ ((uint32_t)map[i] | ((uint32_t)map[i + 1] << 16))) * 16777619u;
    if (i < area)
        hash = (hash ^ map[i]) * 16777619u;
    return hash;
}

uint32_t VoxelWorld_BlockHash(int x0, int y0, int x1, int y1)
{
    uint32_t hash = 2166136261u;
    uint16_t row[80];

    /* Resolve/copy a span per map and row instead of finding an instance and
     * resolving its payload for every tile of every overlapping light halo.
     * Reverse instance order preserves GetInstanceAt's first-match precedence. */
    if (x1 > x0 && x1 - x0 <= (int)(sizeof(row) / sizeof(row[0])))
    {
        for (int y = y0; y < y1; ++y)
        {
            memset(row, 0, (size_t)(x1 - x0) * sizeof(row[0]));
            for (unsigned i = sInstanceCount; i-- > 0;)
            {
                const VoxelMapInstance *inst = &sInstances[i];
                const uint16_t *map;
                int left = x0 > inst->originX ? x0 : inst->originX;
                int right = x1 < inst->originX + inst->width ? x1 : inst->originX + inst->width;
                if (left >= right || y < inst->originY || y >= inst->originY + inst->height)
                    continue;
                memset(row + left - x0, 0, (size_t)(right - left) * sizeof(row[0]));
                if (i == 0)
                {
                    int by = y - inst->originY + MAP_OFFSET;
                    if (by < 0 || by >= gBackupMapLayout.height)
                        continue;
                    if (left < inst->originX - MAP_OFFSET) left = inst->originX - MAP_OFFSET;
                    if (right > inst->originX + gBackupMapLayout.width - MAP_OFFSET)
                        right = inst->originX + gBackupMapLayout.width - MAP_OFFSET;
                    if (left >= right) continue;
                    map = gBackupMapLayout.map + by * gBackupMapLayout.width
                        + left - inst->originX + MAP_OFFSET;
                }
                else
                {
                    map = Voxel_ResolveMap(inst->layout);
                    if (map == NULL) continue;
                    map += (y - inst->originY) * inst->width + left - inst->originX;
                }
                memcpy(row + left - x0, map, (size_t)(right - left) * sizeof(row[0]));
            }
            for (int x = 0; x < x1 - x0; ++x)
                hash = (hash ^ row[x]) * 16777619u;
        }
        return hash;
    }

    /* FNV-1a over the raw blocks, not the metatile ids: collision and
     * elevation are part of what the classifier reads, so a change to them is
     * a change to the geometry even when the drawing is the same. */
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x)
        {
            hash ^= GetRawBlock(x, y, NULL);
            hash *= 16777619u;
        }
    return hash;
}

/*
 * The metatile Emerald tiles outside the map.
 *
 * A window reaches past the edge of the world on purpose - that is where the
 * connected maps are - but where no map reaches either, the renderer drew
 * nothing and the view ended in the clear colour. The 2D game does not: it
 * tiles the layout's 2x2 border block outwards for ever, which is why a town
 * looks like it sits in a wood rather than on a plate over a black sky.
 *
 * Whose border: the map's the belt stands by there (VoxelMesh_BeltOwner),
 * the one that gives the cell its level - the nearest, but in the corner two
 * maps make, the one whose edge is lower. The nearest alone drew another
 * map's border on that one's level: north of Route 121, beside Lilycove's
 * west edge, a wedge of Lilycove's sea among Route 121's wood, at the
 * wood's height. In which phase is fieldmap.c's to say, and so is the
 * whole answer where that map's border is not one the current tilesets
 * draw: the nearest drawable, the 2D camera's. The same from either side of
 * a crossing. Past an edge filled for the current map
 * (VoxelRelief_EdgeFill), its fill.
 */
int VoxelWorld_BorderMetatile(int worldX, int worldY)
{
    const uint16_t *border;
    const VoxelMapInstance *owner;
    const void *source = NULL, *resolved;
    u8 index;
    int fill, ex, ey;

    if (sInstanceCount == 0 || sInstances[0].layout == NULL)
        return -1;
    fill = EdgeFillAt(worldX, worldY);
    if (fill >= 0)
        return fill;
    owner = VoxelMesh_BeltOwner(worldX, worldY, &ex, &ey);
#ifdef PLATFORM_3DS
    /* The build's worker only reads the camera's maps, and only while they
     * are the current map's: placing them again is the game's thread's
     * (fieldmap.c), and a job that met them changed is dropped anyway. */
    if (VOXEL_WHO != 0)
    {
        if (!MapGridCameraMapsCurrent())
        {
            sWorkerMissed = true;
            return -1;
        }
        if (owner != NULL)
            source = MapGridPeekCameraBorderOf((u16)(owner->mapGroup << 8 | owner->mapNum),
                                               worldX - sInstances[0].originX,
                                               worldY - sInstances[0].originY, &index);
        if (source == NULL)
            source = MapGridPeekCameraBorderAt(worldX - sInstances[0].originX,
                                               worldY - sInstances[0].originY, &index);
    }
    else
#endif
    {
    if (owner != NULL)
        source = MapGridGetCameraBorderOf((u16)(owner->mapGroup << 8 | owner->mapNum),
                                          worldX - sInstances[0].originX,
                                          worldY - sInstances[0].originY, &index);
    if (source == NULL)
        source = MapGridGetCameraBorderAt(worldX - sInstances[0].originX,
                                          worldY - sInstances[0].originY, &index);
    }
    if (source == NULL)
        return -1;
    if (!MemoGet(&sBorderMemo, source, &resolved))
    {
        resolved = Port_ResolveAssetPointer(source);
        MemoPut(&sBorderMemo, source, resolved);
    }
    border = resolved;
    if (border == NULL)
        return -1;
    return (int)(border[index] & MAPGRID_METATILE_ID_MASK);
}

bool VoxelWorld_BorderIsWater(int worldX, int worldY)
{
    int metatileId = VoxelWorld_BorderMetatile(worldX, worldY);

    return metatileId >= 0 && !sInstances[0].indoor
        && BehaviorShape(UNPACK_BEHAVIOR(GetMetatileAttribute(&sInstances[0], metatileId)))
           == VOXEL_SHAPE_WATER;
}

static unsigned AddPayload(const void **payloads, unsigned count, unsigned max, const void *ptr)
{
    if (ptr == NULL || count >= max)
        return count;
    for (unsigned i = 0; i < count; ++i)
        if (payloads[i] == ptr)
            return count;
    payloads[count] = ptr;
    return count + 1;
}

static unsigned AddMapPayloads(const void **payloads, unsigned count, unsigned max,
                               const struct MapLayout *layout)
{
    const struct Tileset *tilesets[2];

    if (layout == NULL)
        return count;
    tilesets[0] = layout->primaryTileset;
    tilesets[1] = layout->secondaryTileset;
    count = AddPayload(payloads, count, max, layout->border);
    for (unsigned t = 0; t < 2; ++t)
    {
        if (tilesets[t] == NULL)
            continue;
        count = AddPayload(payloads, count, max, tilesets[t]->metatileAttributes);
        count = AddPayload(payloads, count, max, tilesets[t]->metatiles);
        count = AddPayload(payloads, count, max, tilesets[t]->palettes);
        count = AddPayload(payloads, count, max, tilesets[t]->tiles);
    }
    return count;
}

/*
 * The pictures of a map's people. The game spawns an object event as the
 * camera comes within reach of it and reads its picture then: in a town full
 * of them, walking was one read off the card after another, each a frame the
 * CPU came back to too late. The first frame's picture holds them all.
 */
static unsigned AddObjectPayloads(const void **payloads, unsigned count, unsigned max,
                                  const struct MapHeader *header)
{
    const struct MapEvents *events = header != NULL ? header->events : NULL;

    if (events == NULL || events->objectEvents == NULL)
        return count;
    for (unsigned i = 0; i < events->objectEventCount && count < max; ++i)
    {
        const struct ObjectEventGraphicsInfo *info =
            GetObjectEventGraphicsInfo(events->objectEvents[i].graphicsId);

        if (info != NULL && info->images != NULL)
            count = AddPayload(payloads, count, max, info->images[0].data);
    }
    return count;
}

unsigned VoxelWorld_NearbyPayloads(const void **payloads, unsigned max)
{
    unsigned count = 0;

    /* The current map's, then its people, the maps around it, and theirs. */
    if (sInstanceCount > 0)
    {
        count = AddMapPayloads(payloads, count, max, sInstances[0].layout);
        count = AddObjectPayloads(payloads, count, max, sInstances[0].header);
    }
    for (unsigned i = 1; i < sInstanceCount; ++i)
        count = AddMapPayloads(payloads, count, max, sInstances[i].layout);
    for (unsigned i = 1; i < sInstanceCount; ++i)
        count = AddObjectPayloads(payloads, count, max, sInstances[i].header);
    for (unsigned i = 1; i < sInstanceCount; ++i)
    {
        const struct MapHeader *header = sInstances[i].header;
        const struct MapConnection *conn;

        if (header == NULL || header->connections == NULL)
            continue;
        conn = header->connections->connections;
        for (s32 c = 0; c < header->connections->count; ++c, ++conn)
        {
            const struct MapHeader *next;

            if (conn->direction == CONNECTION_DIVE || conn->direction == CONNECTION_EMERGE)
                continue;
            next = GetMapHeaderFromConnection(conn);
            if (next != NULL)
                count = AddMapPayloads(payloads, count, max, next->mapLayout);
        }
    }
    return count;
}

static const void *ObjectPayload(u8 graphicsId)
{
    const struct ObjectEventGraphicsInfo *info = GetObjectEventGraphicsInfo(graphicsId);

    return info != NULL && info->images != NULL ? info->images[0].data : NULL;
}

/*
 * Whether an object's picture can change while its map stays: what
 * GetObjectEventGraphicsInfo (event_object_movement.c) reads besides the id.
 * An id from a variable (OBJ_EVENT_GFX_VARS and on), the follower's
 * (NUM_OBJ_EVENT_GFX, follower_mon.h) and the Mauville old man's (the bard,
 * who is whichever old man the save has) are looked up each time; any other
 * id is an entry of the ROM's table of pictures, and so is its picture.
 */
static bool ObjectPayloadMoves(u8 graphicsId)
{
    return graphicsId >= NUM_OBJ_EVENT_GFX || graphicsId == OBJ_EVENT_GFX_BARD;
}

/*
 * The signature's share no frame changes between two builds of the
 * instances - their layouts and headers, which are the ROM's, and every
 * picture that is a fixed entry of its table - worked out once a build, and
 * the objects whose picture can change, asked again each call. It was all
 * asked every frame: every object of every map in the set, some hundreds.
 */
#define VOXEL_PAYLOAD_MOVING_MAX 32u

static struct
{
    bool known;
    uint32_t builds;       /* the build of the instances it is for */
    uint32_t hash;
    unsigned moving;       /* past VOXEL_PAYLOAD_MOVING_MAX: all asked each call */
    struct
    {
        uint8_t instance, event;
    } moves[VOXEL_PAYLOAD_MOVING_MAX];
} sPayloadFixed;

static void PayloadFixedShare(void)
{
    uint32_t hash = 2166136261u;

    sPayloadFixed.moving = 0;
    for (unsigned i = 0; i < sInstanceCount; ++i)
    {
        const struct MapHeader *header = sInstances[i].header;
        const struct MapEvents *events = header != NULL ? header->events : NULL;

        hash = (hash ^ (uint32_t)(uintptr_t)sInstances[i].layout) * 16777619u;
        hash = (hash ^ (uint32_t)(uintptr_t)header) * 16777619u;
        if (events == NULL || events->objectEvents == NULL)
            continue;
        /* (objectEventCount is a u8: an event's index fits a byte) */
        for (unsigned j = 0; j < events->objectEventCount; ++j)
        {
            u8 graphicsId = events->objectEvents[j].graphicsId;

            if (!ObjectPayloadMoves(graphicsId))
                hash = (hash ^ (uint32_t)(uintptr_t)ObjectPayload(graphicsId)) * 16777619u;
            else
            {
                if (sPayloadFixed.moving < VOXEL_PAYLOAD_MOVING_MAX)
                {
                    sPayloadFixed.moves[sPayloadFixed.moving].instance = (uint8_t)i;
                    sPayloadFixed.moves[sPayloadFixed.moving].event = (uint8_t)j;
                }
                ++sPayloadFixed.moving;
            }
        }
    }
    sPayloadFixed.hash = hash;
    sPayloadFixed.builds = sInstanceBuilds;
    sPayloadFixed.known = true;
}

uint32_t VoxelWorld_PayloadSignature(void)
{
    uint32_t hash;

    if (!sPayloadFixed.known || sPayloadFixed.builds != sInstanceBuilds)
        PayloadFixedShare();
    hash = sPayloadFixed.hash;
    if (sPayloadFixed.moving > VOXEL_PAYLOAD_MOVING_MAX)
    {
        /* Too many to list: every object of every map, as it always was. */
        for (unsigned i = 0; i < sInstanceCount; ++i)
        {
            const struct MapHeader *header = sInstances[i].header;
            const struct MapEvents *events = header != NULL ? header->events : NULL;

            if (events == NULL || events->objectEvents == NULL)
                continue;
            for (unsigned j = 0; j < events->objectEventCount; ++j)
                hash = (hash ^ (uint32_t)(uintptr_t)ObjectPayload(events->objectEvents[j].graphicsId))
                     * 16777619u;
        }
        return hash;
    }
    for (unsigned k = 0; k < sPayloadFixed.moving; ++k)
    {
        const struct MapHeader *header = sInstances[sPayloadFixed.moves[k].instance].header;

        hash = (hash ^ (uint32_t)(uintptr_t)ObjectPayload(
                   header->events->objectEvents[sPayloadFixed.moves[k].event].graphicsId)) * 16777619u;
    }
    return hash;
}
