/*
 * Player and NPC billboards. See voxel_entities.h and NOTICE.md.
 */

/* Before global.h, which redefines abs() as a macro over stdlib's prototype. */
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "global.h"
#include "fieldmap.h"
#include "main.h"
#include "sprite.h"
#include "event_object_movement.h"
#include "field_player_avatar.h"
#include "constants/event_objects.h"
#include "constants/field_effects.h"
#include "constants/event_object_movement.h"
#include "gba/io_reg.h"
#include "port_platform.h"
#include "3ds_log.h"
#include "3ds_platform.h"
#include "3ds_map_events.h"
#include "port_prof.h"

#include "3ds_video.h"
#include "voxel_building.h"
#include "voxel_entities.h"
#include "voxel_grade.h"
#include "voxel_relief.h"
#include "voxel_sprite_slots.h"
#include "voxel_tree.h"
#include "voxel_world.h"
#include "voxel_lighting.h"

/* 16 pixels of sprite is one world tile, as in the reference renderer. */
#define VOXEL_PIXELS_PER_TILE 16.0f

/* Largest sprite this atlas can hold, 8bpp: 64*64 bytes of source tiles. */
#define VOXEL_SPRITE_MAX_BYTES (VOXEL_SPRITE_SLOT_DIM * VOXEL_SPRITE_SLOT_DIM)

/* Step durations, matching sStepTimes[] in event_object_movement.c. */
static const int sStepFrames[] = { 16, 8, 6, 4, 2 };

/*
 * What a slot was last decoded from. The animation of a walking object event
 * rewrites the tiles *behind* a fixed tileNum, so the descriptor alone cannot
 * detect a frame change: the source bytes and the palette are kept and
 * compared. That is ~2 KiB of memcmp per object per frame, which is far
 * cheaper than re-decoding one - and is itself skipped while the renderer
 * says none of the slot's OBJ VRAM changed since it was gathered (the slot's
 * token, RefreshSlot).
 */
typedef struct
{
    bool valid;
    u16 tileNum, paletteNum;
    /* The ext palette it was drawn with (sprite.c), 0xFF for paletteNum. */
    u8 extPalette;
    u8 shape, size;
    bool flipX, flipY, color256;
    /* DISPCNT's OBJ character mapping it was gathered with (GatherSource). */
    bool mapping1d;
    /* The OBJ VRAM its tiles came from, [rangeFirst, rangeFirst + rangeBytes),
     * and the renderer's token at which every block of it was compared
     * (CtrVideo_ObjVramSyncChanged); without one, it is gathered again. */
    bool tokenHeld;
    uint32_t token;
    unsigned rangeFirst, rangeBytes;
    int width, height;
    /* Texels across the atlas cell: `width`, or half of it for a picture
     * wider than the cell (every second column, VoxelSlots_AtlasWidth). The
     * card keeps `width` in the world; only its u range is this. */
    int atlasWidth;
    u32 sourceBytes;
    u8 source[VOXEL_SPRITE_MAX_BYTES];
    u16 palette[256];
    u32 paletteBytes;
    /* Extent last written into the atlas cell (atlas texels), so a shrinking
     * sprite clears exactly what it used to cover instead of the whole 64x64
     * slot. */
    int drawnWidth, drawnHeight;
    /* Decoded for the smooth filter (SPRITE FILTER, DecodeSlotSmooth): the
     * picture then starts this many texels into its cell (0 or 1 each way),
     * with a ring of bled colour round it. Both 0 and false without it. */
    bool smooth;
    u8 gutterX, gutterY;
    u8 texelScale;  /* 2 in sharp mode where the picture fits, otherwise 1 */
    /* Empty rows under the feet of the standing pose (the visible frame for
     * berry trees). The card leaves them out to put the feet on the ground. */
    int footPad;
    const struct SpriteFrameImage *footPadImages;
    /* Measured on the requested picture itself; until it is in memory,
     * use the slot's own copy (PictureFootPad). */
    bool footPadExact;
    /* Which frame and size footPad was measured for; only a berry tree's
     * changes it (BerryTreeFrame). */
    u32 footPadKey;
} VoxelSpriteSlot;

static VoxelSpriteSlot sSlots[VOXEL_SPRITE_SLOTS];
/* The field effect sprite a slot of an unused object event shows, plus one;
 * 0 for none (VoxelEntities_Emit). */
static u8 sSlotEffect[VOXEL_SPRITE_SLOTS];
static int sPlayerVertexFirst = -1;
/* The door frame the atlas's door slot holds is not known (FindDoors). */
static bool sDoorStale = true;

/*
 * What the atlas is still to be given (VoxelEntities_Decode): the pictures of
 * the slots in sOwed, a bit each, out of what each slot keeps of its own; and
 * before them the atlas cleared. Apart from the cards, which may be made while
 * the GPU still draws the last picture from it.
 */
static uint32_t sOwed;
static bool sOwedClear;
typedef char VoxelOwedFits[VOXEL_SPRITE_SLOTS <= 32u ? 1 : -1];
/*
 * SPRITE FILTER (settings.txt voxel_sprite_filter, ctr_voxel.c): the atlas
 * sampled bilinearly, its slots decoded for it (DecodeSlotSmooth). Wanted is
 * what the renderer asked for (VoxelEntities_SetFilter); the atlas follows
 * at the next VoxelEntities_Emit, every slot decoded again. The door's frame
 * starts sDoorGutter texels into its cell (1 decoded for the filter, else 0).
 */
static VoxelSpriteFilter sSmooth, sSmoothWanted;
static unsigned sDoorGutter;

int VoxelEntities_PlayerVertexFirst(void) { return sPlayerVertexFirst; }

void VoxelEntities_SetFilter(VoxelSpriteFilter mode)
{
    sSmoothWanted = mode;
}

/*
 * What a card's place in the world costs to find - the ground's height and
 * depth under it, the push off a slope or a model's front, the light it
 * stands in, a bridge's deck - is a pure function of where it stands and of
 * the world, and the world rarely changes: an object that stands still asked
 * the same questions of it every frame. Each slot keeps its last answers with
 * the exact inputs they were found for (floats by their bits) and the world's
 * epoch; the same inputs in the same epoch give the same answers, which are
 * handed back without a lookup. A walking object's inputs change and it finds
 * them as before.
 *
 * The epoch moves whenever an answer could: the map instances (a crossing, a
 * lift), the map's version (3ds_map_events.c: a script's setmetatile, which is
 * what switches a building's placement), the sun and the shadow quality, all
 * seen here, and whatever ctr_voxel.c announces with VoxelEntities_WorldChanged
 * at the points it resets the lighting and the building front cache.
 * settings "voxel_card_memo=0" turns the memo off, and a build with
 * CTR_VOXEL_CARD_AUDIT finds every answer again on each hit and logs one that
 * differs.
 */
static uint32_t sMemoEpoch = 1, sWorldHook;
static bool sMemoOn = true;
/* The memo on or off whatever the setting (ctr_voxel.c's A/B round); -1 by
 * the setting. */
static int sMemoForced = -1;

void VoxelEntities_SetMemo(int on)
{
    sMemoForced = on;
}

typedef struct
{
    uint32_t hook, mapVersion;
    int32_t quality;
    uint32_t sun[4];
    unsigned count;
    uint32_t instance[MAX_VOXEL_MAP_INSTANCES][11];
} WorldPrint;

/* Static, not automatic: the print is a kilobyte of stack otherwise. */
static WorldPrint sPrintNow, sPrintThen;

void VoxelEntities_WorldChanged(void)
{
    ++sWorldHook;
}

/*
 * A crossing moves the epoch - the instances are others, the lighting starts
 * afresh - and every card on screen found all its answers again in the one
 * frame: 10 ms on an Old 3DS, the frame dropped at each crossing. But the
 * world a crossing leaves is the one it enters, only counted from another
 * corner, and every answer kept is a height, a shade or a length - none a
 * place. So for a few frames after it (VOXEL_MEMO_GRACE_FRAMES) the cards
 * find again only what fits in VOXEL_MEMO_GRACE_TENTHS of the update, in the
 * order they are emitted, and the rest keep the answers they had at the
 * crossing: a walker's may be a few frames old. A slot never asked before
 * the crossing has none and is always found. settings "voxel_memo_grace=N":
 * that time in tenths of a millisecond; 0, all at once, as before. Not for a cut: its slots are other sprites'.
 */
#define VOXEL_MEMO_GRACE_FRAMES 12u
#define VOXEL_MEMO_GRACE_TENTHS 25      /* of a millisecond */
extern unsigned long long svcGetSystemTick(void);
static uint32_t sGraceEpoch, sGraceFrames, sGraceKept;
static unsigned long long sGraceDeadline;
static bool sGraceNow;

void VoxelEntities_Crossed(void)
{
    if (sGraceFrames == 0)
        sGraceEpoch = sMemoEpoch;
    sGraceFrames = VOXEL_MEMO_GRACE_FRAMES;
}

/* The update's start (VoxelEntities_Emit). */
static void MemoGraceBegin(void)
{
    int tenths;

    sGraceNow = false;
    if (sGraceFrames == 0)
        return;
    --sGraceFrames;
    tenths = CtrSettings_GetInt("voxel_memo_grace", VOXEL_MEMO_GRACE_TENTHS);
    if (!sMemoOn || tenths <= 0)
        return;
    sGraceNow = true;
    sGraceDeadline = svcGetSystemTick() + (unsigned long long)tenths * 26811u;
    if (sGraceFrames == 0 && sGraceKept != 0)
    {
        CtrLog_Write(CTR_LOG_VIDEO, "VOXEL cards: %lu answers kept past a crossing", (unsigned long)sGraceKept);
        sGraceKept = 0;
    }
}

/* A memo that missed, of that epoch: is its answer kept for this frame? */
static bool MemoKeptLate(uint32_t epoch)
{
    if (!sGraceNow || epoch == 0 || epoch < sGraceEpoch)
        return false;
    if (svcGetSystemTick() < sGraceDeadline)
        return false;
    ++sGraceKept;
    return true;
}

static uint32_t FloatBits(float value)
{
    uint32_t bits;

    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

/* Moves the epoch if anything the memo's answers read has changed since the
 * last update. */
static void MemoWorldCheck(void)
{
    WorldPrint *now = &sPrintNow;
    unsigned count = VoxelWorld_InstanceCount();
    size_t used;

    if (count > MAX_VOXEL_MAP_INSTANCES)
        count = MAX_VOXEL_MAP_INSTANCES;
    now->hook = sWorldHook;
    now->mapVersion = CtrMap_Version();
#if CTR_VOXEL_LIGHTING
    now->quality = VoxelLighting_Quality();
    now->sun[0] = FloatBits(gVoxelSun.dx);
    now->sun[1] = FloatBits(gVoxelSun.dz);
    now->sun[2] = FloatBits(gVoxelSun.strength);
    now->sun[3] = gVoxelSun.key;
#else
    now->quality = 0;
    memset(now->sun, 0, sizeof(now->sun));
#endif
    now->count = count;
    for (unsigned i = 0; i < count; ++i)
    {
        const VoxelMapInstance *inst = VoxelWorld_Instance(i);
        uint32_t *row = now->instance[i];

        row[0] = (uint32_t)inst->mapGroup;
        row[1] = (uint32_t)inst->mapNum;
        row[2] = (uint32_t)inst->originX;
        row[3] = (uint32_t)inst->originY;
        row[4] = (uint32_t)inst->width;
        row[5] = (uint32_t)inst->height;
        row[6] = (uint32_t)(uintptr_t)inst->layout;
        row[7] = (uint32_t)(uintptr_t)inst->primaryTileset;
        row[8] = (uint32_t)(uintptr_t)inst->secondaryTileset;
        row[9] = (uint32_t)inst->layoutId | (inst->indoor ? 0x80000000u : 0u);
        row[10] = (uint32_t)inst->lift;
    }
    used = offsetof(WorldPrint, instance) + count * sizeof(now->instance[0]);
    if (memcmp(now, &sPrintThen, used) != 0)
    {
        ++sMemoEpoch;
        if (sMemoEpoch == 0)
            sMemoEpoch = 1;
        memcpy(&sPrintThen, now, used);
    }
}

#ifdef CTR_VOXEL_CARD_AUDIT
static unsigned sAuditHits, sAuditStale;

/* A memo hit whose answers differ from the ones found again: a dependency
 * the key or the epoch does not have. */
static void AuditCompare(const char *what, unsigned slot, const float *kept, const float *fresh,
                         unsigned count)
{
    ++sAuditHits;
    if (memcmp(kept, fresh, count * sizeof(float)) == 0)
        return;
    if (sAuditStale++ < 8)
        CtrLog_Write(CTR_LOG_VIDEO, "VOXEL card memo stale: %s slot %u first %08x/%08x (%u of %u hits)",
                     what, slot, (unsigned)FloatBits(kept[0]), (unsigned)FloatBits(fresh[0]),
                     sAuditStale, sAuditHits);
}
#endif

void VoxelEntities_Reset(void)
{
    ++sWorldHook;
    sOwed = 0;
    sOwedClear = false;
    sDoorStale = true;
    for (unsigned i = 0; i < VOXEL_SPRITE_SLOTS; ++i)
    {
        sSlots[i].valid = false;
        sSlotEffect[i] = 0;
    }
}

/* ── OAM geometry ───────────────────────────────────────────────────────── */

static void GetSpriteDimensions(u8 shape, u8 size, int *w, int *h)
{
    static const u8 square[4][2] = {{8,8},{16,16},{32,32},{64,64}};
    static const u8 wide[4][2]   = {{16,8},{32,8},{32,16},{64,32}};
    static const u8 tall[4][2]   = {{8,16},{8,32},{16,32},{32,64}};
    const u8 (*table)[2];

    if (shape == ST_OAM_SQUARE) table = square;
    else if (shape == ST_OAM_H_RECTANGLE) table = wide;
    else if (shape == ST_OAM_V_RECTANGLE) table = tall;
    else { *w = 16; *h = 32; return; }
    *w = table[size & 3][0];
    *h = table[size & 3][1];
}

/* ── Movement interpolation ─────────────────────────────────────────────── */

/*
 * Sub-tile progress in [0,1]: 0 at previousCoords, 1 at currentCoords.
 *
 * sprite->x/y are screen-space and already carry the camera offset, so they
 * cannot be used for a world position. The step timer can.
 */
/*
 * A jump keeps other things in the sprite data a step keeps its speed and
 * timer in (event_object_movement.c: sDistance, sJumpType, and the timer in
 * data[6]). Read as a step, a ledge's jump stood still at 0 and the jumper
 * went from tile to tile as the coordinates did: at the start, half way and
 * on landing.
 */
static bool IsJumpAction(u8 action)
{
    return (action >= MOVEMENT_ACTION_JUMP_2_DOWN && action <= MOVEMENT_ACTION_JUMP_2_RIGHT)
        || (action >= MOVEMENT_ACTION_JUMP_SPECIAL_DOWN && action <= MOVEMENT_ACTION_JUMP_SPECIAL_RIGHT)
        || (action >= MOVEMENT_ACTION_JUMP_DOWN && action <= MOVEMENT_ACTION_JUMP_IN_PLACE_RIGHT_LEFT)
        || (action >= MOVEMENT_ACTION_ACRO_WHEELIE_HOP_FACE_DOWN
         && action <= MOVEMENT_ACTION_ACRO_WHEELIE_JUMP_RIGHT);
}

/* In the air: the action has set the jump up (sActionFuncId) and not landed. */
static bool IsJumping(const struct ObjectEvent *obj, const struct Sprite *sprite)
{
    return (obj->singleMovementActive || obj->heldMovementActive)
        && IsJumpAction(obj->movementActionId) && sprite->data[2] == 1;
}

/*
 * A jump moves a pixel a frame, a special one a pixel every other frame, and
 * one of two tiles moves its coordinates on by the second tile half way
 * (UpdateJumpAnim): past 16 pixels it is that far into the second tile.
 */
static float GetJumpProgress(const struct ObjectEvent *obj, const struct Sprite *sprite)
{
    float pixels = (float)(u16)sprite->data[6];

    if (obj->movementActionId >= MOVEMENT_ACTION_JUMP_SPECIAL_DOWN
     && obj->movementActionId <= MOVEMENT_ACTION_JUMP_SPECIAL_RIGHT)
        pixels *= 0.5f;
    if (pixels >= VOXEL_PIXELS_PER_TILE)
        pixels -= VOXEL_PIXELS_PER_TILE;
    return pixels < VOXEL_PIXELS_PER_TILE ? pixels / VOXEL_PIXELS_PER_TILE : 1.0f;
}

static float GetMovementProgress(const struct ObjectEvent *obj, const struct Sprite *sprite)
{
    int speed, timer, stepLen;
    float t;

    /* Idle: ShiftStillObjectEventCoords has made previous == current. */
    if (!obj->singleMovementActive && !obj->heldMovementActive)
        return 1.0f;
    if (IsJumpAction(obj->movementActionId))
        return IsJumping(obj, sprite) ? GetJumpProgress(obj, sprite) : 1.0f;

    speed = (int)(u16)sprite->data[4];
    timer = (int)(u16)sprite->data[5];
    if (speed < 0 || speed >= (int)ARRAY_COUNT(sStepFrames))
        return 1.0f;
    stepLen = sStepFrames[speed];
    if (stepLen <= 0)
        return 1.0f;

    t = (float)timer / (float)stepLen;
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    return t;
}

static void GetObjectWorldPos(const struct ObjectEvent *obj, const struct Sprite *sprite,
                              float *outX, float *outZ)
{
    float prevX = (float)(obj->previousCoords.x - MAP_OFFSET);
    float prevZ = (float)(obj->previousCoords.y - MAP_OFFSET);
    float curX = (float)(obj->currentCoords.x - MAP_OFFSET);
    float curZ = (float)(obj->currentCoords.y - MAP_OFFSET);
    float t = GetMovementProgress(obj, sprite);

    *outX = prevX + (curX - prevX) * t;
    *outZ = prevZ + (curZ - prevZ) * t;
}

/*
 * How far under the relief of its cell an object stands, tiles: one passing
 * under a deck of the relief (VOXEL_RELIEF_THIN_DECK: a bridge's planks, the
 * river or the path run on under them) is on that ground, not on the deck -
 * the relief of the cell is the deck's, and carried whoever went under it up
 * onto the planks. The map lets both pass there (elevation 15) and each
 * keeps the elevation it came with: the nearest cell of that elevation past
 * the deck, along its row or its column, says which of the two it is on.
 */
#define UNDER_DECK_REACH 12
static float UnderDeck(unsigned elevation, const VoxelMapInstance *inst, int x, int z,
                       float worldX, float worldZ)
{
    static const int8_t kStep[4][2] = { { 0, -1 }, { 0, 1 }, { -1, 0 }, { 1, 0 } };
    const VoxelMapInstance *home = VoxelWorld_InstanceCount() > 0 ? VoxelWorld_Instance(0) : NULL;
    float foot, deck;
    int ground, wall, mx, my, best = UNDER_DECK_REACH + 1;
    unsigned sides;
    bool under = false;

    if (inst == NULL || home == NULL
     || VoxelRelief_Cut(inst, x, z, &foot, &ground, &wall, &sides) == -1
     || !(sides & VOXEL_RELIEF_THIN_DECK) || ground < 0)
        return 0.0f;
    deck = VoxelRelief_CellLift(inst, x, z);
    if (deck - foot < 0.5f)
        return 0.0f;
    mx = x - home->originX + MAP_OFFSET;
    my = z - home->originY + MAP_OFFSET;
    if (MapGridGetElevationAt(mx, my) != 15)
        return 0.0f;
    for (int d = 0; d < 4; ++d)
        for (int k = 1; k <= UNDER_DECK_REACH && k < best; ++k)
        {
            const int nx = x + kStep[d][0] * k, nz = z + kStep[d][1] * k;
            const int e = MapGridGetElevationAt(nx - home->originX + MAP_OFFSET, nz - home->originY + MAP_OFFSET);
            const VoxelMapInstance *at;

            if (e == 15)
                continue;
            if ((unsigned)e == elevation && (at = VoxelWorld_GetInstanceAt(nx, nz)) != NULL)
            {
                best = k;
                under = VoxelRelief_Base(at) + VoxelRelief_CellLift(at, nx, nz)
                      < VoxelRelief_Base(inst) + deck - 0.5f;
            }
            break;
        }
    /* (on the ground laid under the deck by hand, where it has one: the
     * terraces of the mountain it crosses, each at its own height) */
    if (under && VoxelRelief_Under(inst, x, z, NULL, NULL) != NULL)
        return deck - VoxelRelief_UnderAt(inst, worldX, worldZ);
    return under ? deck - foot : 0.0f;
}

/*
 * How high a bridge's deck lifts an object standing at world (x, z) of its
 * tile: the Seaside Cycling Road (voxel_bridge.py) carries whoever is up at
 * the deck's elevation, and lets the ones on the path or the sea pass under.
 * Tiles; 0 off any deck.
 */
static float DeckAt(unsigned elevation, float worldX, float worldZ)
{
    float cx = worldX + 0.5f, cz = worldZ + 0.5f, lift;
    const VoxelMapInstance *inst = VoxelWorld_GetInstanceAt((int)floorf(cx), (int)floorf(cz));

    if (VoxelBuildings_DeckAt(inst, cx, cz, elevation, &lift))
        return lift;
    return -UnderDeck(elevation, inst, (int)floorf(cx), (int)floorf(cz), cx, cz);
}

static float ObjectDeck(const struct ObjectEvent *obj, float worldX, float worldZ)
{
    return DeckAt(obj->currentElevation, worldX, worldZ);
}

/*
 * The deck under a visible wild Pokemon at world (x, z), its tile's corner:
 * at the elevation the game gives it (wild_encounter.c VisibleElevation) -
 * its tile's, or the player's last on a tile of either level (0 or 15).
 */
static float CreatureDeck(float worldX, float worldZ)
{
    const VoxelMapInstance *home = VoxelWorld_InstanceCount() > 0 ? VoxelWorld_Instance(0) : NULL;
    unsigned elevation;

    if (home == NULL)
        return 0.0f;
    elevation = MapGridGetElevationAt((int)floorf(worldX + 0.5f) - home->originX + MAP_OFFSET,
                                      (int)floorf(worldZ + 0.5f) - home->originY + MAP_OFFSET);
    if ((elevation == 0 || elevation == 15) && VoxelWorld_PlayerObject() < OBJECT_EVENTS_COUNT)
        elevation = gObjectEvents[VoxelWorld_PlayerObject()].previousElevation;
    return DeckAt(elevation, worldX, worldZ);
}

/*
 * How far south a deck moves what it carries where it is drawn, tiles. Up on
 * a model's deck (positive: the Cycling Road) as far as it is high, the
 * 45-degree rule: models stand upright. Under a deck of the relief (negative,
 * UnderDeck) the ground left is the relief's, which leans
 * (VoxelRelief_Lean): a point of it h lower is drawn only (1 - lean) h
 * further north. With the whole depth the walker and the camera jumped
 * lean x the deck's height north as they went under a cave's bridge.
 * Heights and world places (the light) take the deck itself.
 */
static float DeckShift(float deck)
{
    return deck < 0.0f ? deck * (1.0f - VoxelRelief_Lean()) : deck;
}

float VoxelEntities_PlayerDeck(void)
{
    const struct ObjectEvent *obj = &gObjectEvents[VoxelWorld_PlayerObject()];
    float x = 0.0f, z = 0.0f;

    if (!obj->active || obj->spriteId >= MAX_SPRITES)
        return 0.0f;
    GetObjectWorldPos(obj, &gSprites[obj->spriteId], &x, &z);
    if (VoxelWorld_InstanceCount() > 0)
    {
        x += (float)VoxelWorld_Instance(0)->originX;
        z += (float)VoxelWorld_Instance(0)->originY;
    }
    return ObjectDeck(obj, x, z);
}

float VoxelEntities_PlayerGround(void)
{
    const struct ObjectEvent *obj = &gObjectEvents[VoxelWorld_PlayerObject()];
    float x = 0.0f, z = 0.0f;

    if (!obj->active || obj->spriteId >= MAX_SPRITES)
        VoxelWorld_GetPlayerWorldCoords(&x, &z);
    else
    {
        GetObjectWorldPos(obj, &gSprites[obj->spriteId], &x, &z);
        if (VoxelWorld_InstanceCount() > 0)
        {
            x += (float)VoxelWorld_Instance(0)->originX;
            z += (float)VoxelWorld_Instance(0)->originY;
        }
    }
    /* Where the player's card stands (EmitBillboard): on the cell it is in,
     * not on the one its drawing is shifted south over. */
    return VoxelRelief_LiftAt(x + 0.5f, z + 0.5f) + VoxelEntities_PlayerDeck();
}

void VoxelEntities_GetPlayerWorldPos(float *worldX, float *worldZ)
{
    const struct ObjectEvent *obj = &gObjectEvents[VoxelWorld_PlayerObject()];
    float x = 0.0f, z = 0.0f;

    if (!obj->active || obj->spriteId >= MAX_SPRITES)
    {
        /* That helper already resolves to world space on its own. */
        VoxelWorld_GetPlayerWorldCoords(worldX, worldZ);
        return;
    }
    GetObjectWorldPos(obj, &gSprites[obj->spriteId], &x, &z);

    if (VoxelWorld_InstanceCount() > 0)
    {
        const VoxelMapInstance *inst = VoxelWorld_Instance(0);

        x += (float)inst->originX;
        z += (float)inst->originY;
    }
    /* The camera follows the player where the relief puts it, and up on
     * a bridge's deck as far south as it is high (the 45-degree rule). */
    z += VoxelRelief_ShiftAt(x + 0.5f, z + 0.5f) + DeckShift(ObjectDeck(obj, x, z));
    if (worldX != NULL) *worldX = x;
    if (worldZ != NULL) *worldZ = z;
}

/* ── Slot decoding ──────────────────────────────────────────────────────── */

/*
 * Gathers the source tiles of a sprite into `dest`, in reading order, using
 * the same address arithmetic the 2D compositor uses for OBJ: 1D or 2D
 * character mapping per DISPCNT bit 6, two VRAM units per tile at 8bpp. The
 * OBJ VRAM read spans [*first, *first + *bytes): a range around every tile,
 * so it may hold bytes between them that are not read.
 */
static u32 GatherSource(const struct Sprite *sprite, int w, int h, bool color256, bool mapping1d,
                        u8 *dest, unsigned *first, unsigned *bytes)
{
    const u8 *vram = VRAM_ + 0x10000;
    unsigned bytesPerTile = color256 ? 64u : 32u;
    unsigned low = 0x8000, high = 0;
    u32 written = 0;

    for (int ty = 0; ty < h / 8; ++ty)
    {
        for (int tx = 0; tx < w / 8; ++tx)
        {
            unsigned tile = CtrVideo_ObjTile(sprite->oam.tileNum, (unsigned)tx, (unsigned)ty,
                                             (unsigned)w, color256, mapping1d);
            unsigned offset = tile * 32;

            /* OBJ character data is the last 32 KiB of the 96 KiB VRAM bank. */
            if (offset + bytesPerTile > 0x8000)
                offset = 0;
            memcpy(dest + written, vram + offset, bytesPerTile);
            written += bytesPerTile;
            if (offset < low) low = offset;
            if (offset + bytesPerTile > high) high = offset + bytesPerTile;
        }
    }
    *first = low < high ? low : 0;
    *bytes = low < high ? high - low : 0;
    return written;
}

/* The atlas texel of the 8x8 block (bx, by), a block of 64 in Morton order. */
static uint16_t *AtlasBlock(uint16_t *atlas, unsigned bx, unsigned by)
{
    return atlas + (by * (VOXEL_SPRITE_ATLAS_W / 8) + bx) * 64u;
}

/*
 * SPRITE FILTER: the atlas sampled bilinearly (ctr_voxel.c), which asks of a
 * cell what nearest sampling did not:
 *  - a gutter: a picture with room for it starts one texel into its cell,
 *    so what a sample at its edge mixes in is its own cell's, never the
 *    slot beside it (the slots touch). One the cell's full 64 across or
 *    down has no room; its cards keep that edge half a texel in (SlotEdges);
 *  - the ring round the outline bled (VoxelSlots_Bleed): the edge mixes with
 *    its own colours, not with the black of a clear texel;
 *  - and, in the renderer, the alpha test at a half, so the outline is the
 *    middle of the mixed alpha, not grown by it.
 * A picture is decoded into a scratch cell, row by row, bled there, and the
 * cell written to the atlas a block at a time, what is cleared with it.
 */
static uint16_t sSmoothCell[VOXEL_SPRITE_SLOT_DIM * VOXEL_SPRITE_SLOT_DIM];

/* The gutter before a picture `extent` texels across: one if it and a
 * texel either side of it fit the cell. */
static unsigned SmoothGutter(int extent)
{
    return extent + 2 <= (int)VOXEL_SPRITE_SLOT_DIM ? 1u : 0u;
}

/* The scratch cell's first `rows` rows cleared. */
static void SmoothCellClear(unsigned rows)
{
    memset(sSmoothCell, 0, rows * VOXEL_SPRITE_SLOT_DIM * sizeof(uint16_t));
}

/* The scratch cell's [0, w) x [0, h) (whole blocks, at most the cell) to
 * the atlas cell whose corner is (baseX, baseY). */
static void SmoothCellToAtlas(uint16_t *atlas, unsigned baseX, unsigned baseY, unsigned w, unsigned h)
{
    static uint8_t morton[64];
    static bool mortonReady;

    if (!mortonReady)
    {
        for (unsigned i = 0; i < 64; ++i)
            morton[i] = (uint8_t)CtrVideo_Texel(i & 7, i / 8, 8);
        mortonReady = true;
    }
    for (unsigned by = 0; by < h / 8u; ++by)
        for (unsigned bx = 0; bx < w / 8u; ++bx)
        {
            uint16_t *block = AtlasBlock(atlas, baseX / 8u + bx, baseY / 8u + by);
            const uint16_t *src = sSmoothCell + by * 8u * VOXEL_SPRITE_SLOT_DIM + bx * 8u;

            for (unsigned py = 0; py < 8u; ++py, src += VOXEL_SPRITE_SLOT_DIM)
            {
                const uint8_t *row = morton + py * 8u;

                for (unsigned px = 0; px < 8u; ++px)
                    block[row[px]] = src[px];
            }
        }
}

/* Up to a whole number of blocks, at most the cell. */
static unsigned SmoothBlocks(unsigned texels)
{
    texels = (texels + 7u) & ~7u;
    return texels < VOXEL_SPRITE_SLOT_DIM ? texels : VOXEL_SPRITE_SLOT_DIM;
}

/* A single layout is used by the decoder and every card that samples it. */
static unsigned SlotTexelScale(const VoxelSpriteSlot *slot)
{
    return slot->texelScale == 2u ? 2u : 1u;
}

static void SlotFilterLayout(VoxelSpriteSlot *slot)
{
    slot->smooth = sSmooth != VOXEL_SPRITE_FILTER_NEAREST;
    slot->texelScale = (u8)VoxelSlots_FilterScale(sSmooth, (unsigned)slot->width,
        (unsigned)slot->atlasWidth, (unsigned)slot->height, VOXEL_SPRITE_SLOT_DIM);
    slot->gutterX = slot->smooth ? (u8)SmoothGutter(slot->atlasWidth * slot->texelScale) : 0;
    slot->gutterY = slot->smooth ? (u8)SmoothGutter(slot->height * slot->texelScale) : 0;
}

/* DecodeSlot for the smooth filter: the same picture, one texel in where
 * it fits, with its outline bled. Clears what the slot drew before as
 * DecodeSlot does, from the cell's corner to the farther extent. */
static void DecodeSlotSmooth(VoxelSpriteSlot *slot, unsigned index, uint16_t *atlas)
{
    const unsigned dim = VOXEL_SPRITE_SLOT_DIM;
    unsigned baseX = (index % VOXEL_SPRITE_COLUMNS) * dim;
    unsigned baseY = (index / VOXEL_SPRITE_COLUMNS) * dim;
    unsigned scale = SlotTexelScale(slot);
    unsigned gx = slot->gutterX, gy = slot->gutterY;
    unsigned bytesPerTile = slot->color256 ? 64u : 32u, colours = slot->color256 ? 256u : 16u;
    int tilesX = slot->width / 8, tilesY = slot->height / 8;
    /* The picture and the ring round it, as far as the cell goes. */
    unsigned x0 = gx > 0 ? gx - 1u : 0u, y0 = gy > 0 ? gy - 1u : 0u;
    unsigned x1 = gx + (unsigned)slot->atlasWidth * scale + 1u;
    unsigned y1 = gy + (unsigned)slot->height * scale + 1u;
    unsigned w, h;
    uint16_t graded[256];

    if (x1 > dim) x1 = dim;
    if (y1 > dim) y1 = dim;
    /* Written: from the corner to what this or the last picture reached. */
    w = SmoothBlocks(x1 > (unsigned)slot->drawnWidth ? x1 : (unsigned)slot->drawnWidth);
    h = SmoothBlocks(y1 > (unsigned)slot->drawnHeight ? y1 : (unsigned)slot->drawnHeight);
    SmoothCellClear(h);
    for (unsigned c = 1; c < colours; ++c)
        graded[c] = VoxelGrade_RGBA5551(slot->palette[c]);

    if (scale == 2u)
    {
        VoxelSlots_DecodeSharp(sSmoothCell + gy * dim + gx, dim, slot->source, graded,
                              (unsigned)slot->width, (unsigned)slot->height,
                              slot->color256, slot->flipX, slot->flipY);
    }
    else if (slot->atlasWidth != slot->width)
    {
        /* Wider than the cell: every second column, as DecodeSlot. */
        for (int y = 0; y < slot->height; ++y)
        {
            unsigned sy = (unsigned)(slot->flipY ? slot->height - 1 - y : y);
            uint16_t *row = sSmoothCell + (gy + (unsigned)y) * dim + gx;

            for (int x = 0; x < slot->atlasWidth; ++x)
            {
                unsigned sx = VoxelSlots_SourceColumn((unsigned)x, (unsigned)slot->atlasWidth,
                                                      (unsigned)slot->width, slot->flipX);
                unsigned colorIdx = VoxelSlots_TilePixel(slot->source, (unsigned)slot->width,
                                                         sx, sy, slot->color256);

                if (colorIdx != 0)
                    row[x] = graded[colorIdx];
            }
        }
    }
    else
    {
        for (int ty = 0; ty < tilesY; ++ty)
        {
            for (int tx = 0; tx < tilesX; ++tx)
            {
                const u8 *tile = slot->source + (unsigned)(ty * tilesX + tx) * bytesPerTile;
                unsigned ox = (unsigned)(slot->flipX ? tilesX - 1 - tx : tx);
                unsigned oy = (unsigned)(slot->flipY ? tilesY - 1 - ty : ty);
                unsigned flipX = slot->flipX ? 7u : 0u, flipY = slot->flipY ? 7u : 0u;

                for (unsigned py = 0; py < 8; ++py)
                {
                    uint16_t *row = sSmoothCell + (gy + oy * 8u + (py ^ flipY)) * dim + gx + ox * 8u;

                    for (unsigned px = 0; px < 8; ++px)
                    {
                        unsigned index8 = py * 8 + px;
                        unsigned colorIdx = slot->color256
                            ? tile[index8]
                            : ((tile[index8 / 2] >> ((px & 1) * 4)) & 0xF);

                        if (colorIdx != 0)
                            row[px ^ flipX] = graded[colorIdx];
                    }
                }
            }
        }
    }
    VoxelSlots_Bleed(sSmoothCell + y0 * dim + x0, dim, x1 - x0, y1 - y0);
    SmoothCellToAtlas(atlas, baseX, baseY, w, h);
    slot->drawnWidth = (int)x1;
    slot->drawnHeight = (int)y1;
    slot->smooth = true;
    slot->gutterX = (u8)gx;
    slot->gutterY = (u8)gy;
}

/* A slot's picture owed: where in its cell it will be, for the cards. */
static void SlotOwed(VoxelSpriteSlot *slot, unsigned index)
{
    sOwed |= 1u << index;
    SlotFilterLayout(slot);
}

/*
 * Writes the gathered tiles into the slot's 64x64 cell of the atlas. A
 * sprite's tiles are whole 8x8 blocks of the atlas, flipped or not, so each
 * goes to one block; the colours are graded once each into a table, not per
 * pixel out of the 64 KiB grading table (a cache miss a pixel on an ARM11).
 * The same texels as a pixel at a time through CtrVideo_Texel.
 */
static void DecodeSlot(VoxelSpriteSlot *slot, unsigned index, uint16_t *atlas)
{
    static uint8_t morton[64];
    static bool mortonReady;
    unsigned baseX = (index % VOXEL_SPRITE_COLUMNS) * VOXEL_SPRITE_SLOT_DIM;
    unsigned baseY = (index / VOXEL_SPRITE_COLUMNS) * VOXEL_SPRITE_SLOT_DIM;
    unsigned bytesPerTile = slot->color256 ? 64u : 32u, colours = slot->color256 ? 256u : 16u;
    int tilesX = slot->width / 8, tilesY = slot->height / 8;
    /* Clearing only what was drawn before, union the new extent, keeps a
     * walking sprite's per-frame cost at its own size rather than 64x64. */
    int clearW = slot->drawnWidth > slot->atlasWidth ? slot->drawnWidth : slot->atlasWidth;
    int clearH = slot->drawnHeight > slot->height ? slot->drawnHeight : slot->height;
    uint16_t graded[256];

    if (!mortonReady)
    {
        for (unsigned i = 0; i < 64; ++i)
            morton[i] = (uint8_t)CtrVideo_Texel(i & 7, i / 8, 8);
        mortonReady = true;
    }
    if (sSmooth)
    {
        DecodeSlotSmooth(slot, index, atlas);
        return;
    }
    slot->smooth = false;
    slot->gutterX = slot->gutterY = 0;
    for (int by = 0; by < (clearH + 7) / 8; ++by)
        for (int bx = 0; bx < (clearW + 7) / 8; ++bx)
            memset(AtlasBlock(atlas, baseX / 8 + (unsigned)bx, baseY / 8 + (unsigned)by), 0,
                   64 * sizeof(uint16_t));
    slot->drawnWidth = slot->atlasWidth;
    slot->drawnHeight = slot->height;
    for (unsigned c = 1; c < colours; ++c)
        graded[c] = VoxelGrade_RGBA5551(slot->palette[c]);

    /* Wider than the cell (the S.S. Tidal): every second column, a texel at
     * a time. Rare, and re-decoded only when its picture changes. */
    if (slot->atlasWidth != slot->width)
    {
        for (int y = 0; y < slot->height; ++y)
        {
            unsigned sy = (unsigned)(slot->flipY ? slot->height - 1 - y : y);

            for (int x = 0; x < slot->atlasWidth; ++x)
            {
                unsigned sx = VoxelSlots_SourceColumn((unsigned)x, (unsigned)slot->atlasWidth,
                                                      (unsigned)slot->width, slot->flipX);
                unsigned colorIdx = VoxelSlots_TilePixel(slot->source, (unsigned)slot->width,
                                                         sx, sy, slot->color256);

                if (colorIdx != 0)
                    atlas[CtrVideo_Texel(baseX + (unsigned)x, baseY + (unsigned)y,
                                         VOXEL_SPRITE_ATLAS_W)] = graded[colorIdx];
            }
        }
        return;
    }

    for (int ty = 0; ty < tilesY; ++ty)
    {
        for (int tx = 0; tx < tilesX; ++tx)
        {
            const u8 *tile = slot->source + (unsigned)(ty * tilesX + tx) * bytesPerTile;
            unsigned ox = (unsigned)(slot->flipX ? tilesX - 1 - tx : tx);
            unsigned oy = (unsigned)(slot->flipY ? tilesY - 1 - ty : ty);
            uint16_t *block = AtlasBlock(atlas, baseX / 8 + ox, baseY / 8 + oy);
            unsigned flipX = slot->flipX ? 7u : 0u, flipY = slot->flipY ? 7u : 0u;

            for (unsigned py = 0; py < 8; ++py)
            {
                const uint8_t *row = morton + ((py ^ flipY) * 8);

                for (unsigned px = 0; px < 8; ++px)
                {
                    unsigned index8 = py * 8 + px;
                    unsigned colorIdx = slot->color256
                        ? tile[index8]
                        : ((tile[index8 / 2] >> ((px & 1) * 4)) & 0xF);

                    /* Colour index 0 is transparent; the alpha bit carries it. */
                    if (colorIdx != 0)
                        block[row[px ^ flipX]] = graded[colorIdx];
                }
            }
        }
    }
}

/*
 * Empty rows under the feet of an object's standing pose: frame 0 of its
 * picture table, facing south. Not of the frame showing: the art moves the
 * whole body between frames, a walk's steps a row lower than the standing
 * pose and a run's standing pose a row higher than its strides, and that
 * row is the bob of the walk. Standing on the ground, the pose seen most
 * meets its shadow; every other frame keeps its offset from it, as on the
 * GBA (VisibleRows).
 */
/* Object event pictures are 4bpp, tiles in rows (1D mapping). Bottom up,
 * the first row with an opaque pixel is the feet. */
static int FootPadOf(const u8 *tiles, int width, int height)
{
    int tilesX = width / 8;

    for (int y = height - 1; y >= 0; --y)
    {
        for (int tx = 0; tx < tilesX; ++tx)
        {
            const u8 *row = tiles + (u32)((y / 8) * tilesX + tx) * TILE_SIZE_4BPP + (y % 8) * 4;

            if (row[0] | row[1] | row[2] | row[3])
                return height - 1 - y;
        }
    }
    return 0;
}

/*
 * The standing pose is read only if it is in memory already. Its picture is
 * an asset of its own, and resolving one that is not loaded reads it off the
 * card - on the render thread, in the middle of the frame: every object that
 * came into view with a picture the game had not shown yet cost 10-20 ms on
 * hardware. Until it is, the pad is measured once on the frame the object
 * first showed (in VRAM already, the slot's own copy): the standing pose,
 * nearly always, and at worst a row off for as long as it takes the game to
 * load the picture - it is looked for again every frame.
 */
static int PictureFootPad(const struct SpriteFrameImage *frame, int width, int height,
                          const VoxelSpriteSlot *slot, bool *exact)
{
    int tilesX = width / 8, tilesY = height / 8;
    u32 size = Port_GetSpriteFrameSize(frame->data, frame->size);
    const u8 *tiles = Port_PeekSpriteFramePointer(frame->data, size, frame->offset);

    *exact = tiles != NULL;
    if (tilesX <= 0 || tilesY <= 0)
        return 0;
    if (tiles == NULL)
    {
        if (slot->color256 || slot->width != width || slot->height != height
         || slot->sourceBytes < (u32)(tilesX * tilesY) * TILE_SIZE_4BPP)
            return 0;
        return FootPadOf(slot->source, width, height);
    }
    if (size < (u32)(tilesX * tilesY) * TILE_SIZE_4BPP)
        return 0;
    return FootPadOf(tiles, width, height);
}

/*
 * Berry animations contain only FRAME and END, and AnimCmd_end leaves
 * animCmdIndex on the last FRAME. Its imageValue is the picture index, not
 * the command index: for example, the ripe animation starts on picture 7.
 */
static int BerryTreeFrame(const struct Sprite *sprite)
{
    const union AnimCmd *anim;

    if (sprite->anims == NULL || sprite->usingSheet || sprite->images == NULL)
        return -1;
    anim = sprite->anims[sprite->animNum];
    if (anim == NULL || anim[sprite->animCmdIndex].type < 0)
        return -1;
    return anim[sprite->animCmdIndex].frame.imageValue;
}

/*
 * The size of a sprite's picture: its OAM's, or an object's own where a table
 * of subsprites draws it bigger than that - the moving truck is a 32x32 OAM
 * shown as 48x48 (sOamTable_48x48, its tiles row-major six wide), and its OAM
 * alone gave the card the truck's top-left corner (#36). The S.S. Tidal
 * (96x40) and the submarine's shadow (88x32) are wider than a slot: up to
 * twice as wide, a picture is kept at every second column (DecodeSlot) and
 * its card at its full width. Their OAM alone was an 8x8 corner (#72).
 */
static void PictureSize(const struct Sprite *sprite, const struct ObjectEvent *obj, int *w, int *h)
{
    const struct ObjectEventGraphicsInfo *info;

    GetSpriteDimensions(sprite->oam.shape, sprite->oam.size, w, h);
    if (obj == NULL || sprite->subspriteTables == NULL)
        return;
    info = GetObjectEventGraphicsInfo(obj->graphicsId);
    if ((info->width > *w || info->height > *h)
     && VoxelSlots_Fits((unsigned)info->width, (unsigned)info->height, sprite->oam.bpp != 0,
                        VOXEL_SPRITE_SLOT_DIM, VOXEL_SPRITE_MAX_BYTES))
    {
        *w = info->width;
        *h = info->height;
    }
}

/*
 * What the slots did, for the log (VoxelEntities_TakeCounts), and the ticks
 * the gathering took (VoxelEntities_TakeGatherTicks): read only with the
 * profiler on (Port_ProfTick), and only on that path.
 */
static VoxelBillboardCounts sCounts;
static uint32_t sGatherTicks, sStaleLogged;
/* The slot gathered this frame even if it could be kept (RefreshSlot), one a
 * frame in turn: a write to OBJ VRAM the renderer was not told of and did
 * not compare is then shown at most VOXEL_SPRITE_SLOTS frames late, and is
 * counted (auditStale). */
static unsigned sAuditSlot;

void VoxelEntities_TakeCounts(VoxelBillboardCounts *counts)
{
    *counts = sCounts;
    memset(&sCounts, 0, sizeof(sCounts));
}

uint32_t VoxelEntities_TakeGatherTicks(void)
{
    uint32_t ticks = sGatherTicks;

    sGatherTicks = 0;
    return ticks;
}

/* Whether a slot whose OBJ VRAM did not change keeps its picture without
 * gathering it (VoxelEntities_SetKeep). */
static bool sKeep = true;

void VoxelEntities_SetKeep(bool keep)
{
    sKeep = keep;
}

/*
 * Brings a slot up to date with its sprite (an object's, or NULL for a field
 * effect). Returns true if it was re-decoded, which only happens when
 * something the picture depends on actually changed.
 *
 * The picture depends on the descriptor (size, bpp, flips, tileNum, palette
 * bank and ext palette), DISPCNT's OBJ mapping, the bytes of the tiles and
 * the palette's colours; the grading table is fixed. With the same
 * descriptor and mapping the tiles are read from the same addresses, so
 * while the renderer finds none of those blocks changed after the slot's
 * token (compared now if they may have: CtrVideo_ObjVramSyncChanged) the
 * bytes are the ones the slot holds and are not gathered. The palette, 32
 * bytes (512 at 8bpp), is compared every time, against PLTT or the ext
 * palette's own colours: an ext palette not in use has no version that
 * follows its colours. Anything else, or no token the renderer can answer
 * for, and the tiles are gathered and compared as before.
 */
static void RefreshSlot(unsigned index, const struct Sprite *sprite, const struct ObjectEvent *obj)
{
    VoxelSpriteSlot *slot = &sSlots[index];
    /* Static, not automatic: 4.5 KiB of stack frame is not worth the
     * convenience. */
    static u8 source[VOXEL_SPRITE_MAX_BYTES];
    int w, h;
    bool color256 = sprite->oam.bpp != 0;
    bool flipX = sprite->oam.affineMode == ST_OAM_AFFINE_OFF
              && (sprite->oam.matrixNum & 0x08) != 0;
    bool flipY = sprite->oam.affineMode == ST_OAM_AFFINE_OFF
              && (sprite->oam.matrixNum & 0x10) != 0;
    bool mapping1d = (REG_DISPCNT & DISPCNT_OBJ_1D_MAP) != 0;
    u32 sourceBytes, paletteBytes;
    u8 extPalette = color256 ? 0xFF : GetSpriteExtPalette(sprite);
    const u16 *palette;
    bool described, changed, audit, synced, moved;
    unsigned first, bytes;
    uint32_t token, start;

    PictureSize(sprite, obj, &w, &h);
    if (!VoxelSlots_Fits((unsigned)w, (unsigned)h, color256, VOXEL_SPRITE_SLOT_DIM,
                         VOXEL_SPRITE_MAX_BYTES))
        return;
    ++sCounts.refreshes;

    paletteBytes = color256 ? 256 * 2 : 16 * 2;
    /* OBJ palettes are the second half of PLTT; 8bpp uses it as one bank.
     * One given an ext palette shows that, as the 2D compositor does. */
    palette = extPalette != 0xFF ? CtrVideo_ExtPalette(extPalette)
            : (const u16 *)(PLTT + 0x200 + (color256 ? 0 : sprite->oam.paletteNum * 32));

    described = slot->valid
             && slot->width == w && slot->height == h
             && slot->color256 == color256
             && slot->flipX == flipX && slot->flipY == flipY
             && slot->tileNum == sprite->oam.tileNum
             && slot->paletteNum == sprite->oam.paletteNum
             && slot->extPalette == extPalette;
    audit = index == sAuditSlot;
    if (described && slot->mapping1d == mapping1d && slot->tokenHeld && sKeep
     && CtrVideo_ObjVramSyncChanged(slot->rangeFirst, slot->rangeBytes, slot->token, &moved) && !moved)
    {
        if (!audit)
        {
            ++sCounts.kept;
            if (memcmp(slot->palette, palette, paletteBytes) == 0)
                return;
            /* The colours alone: the tiles are the slot's. Its token stays
             * good - compared now, unchanged - and becomes this one. */
            ++sCounts.keptPalette;
            slot->token = CtrVideo_VramToken();
            memcpy(slot->palette, palette, paletteBytes);
            SlotOwed(slot, index);
            return;
        }
        ++sCounts.audits;
    }
    else
        audit = false;

    /* As before: gathered and compared. */
    start = Port_ProfTick();
    ++sCounts.raw;
    token = CtrVideo_VramToken();
    sourceBytes = GatherSource(sprite, w, h, color256, mapping1d, source, &first, &bytes);
    /* Every block of the range compared at this token, so that it holds. */
    synced = CtrVideo_ObjVramSyncChanged(first, bytes, token, &moved);

    changed = !described
           || slot->sourceBytes != sourceBytes
           || memcmp(slot->source, source, sourceBytes) != 0
           || memcmp(slot->palette, palette, paletteBytes) != 0;
    slot->tokenHeld = synced;
    slot->token = token;
    slot->rangeFirst = first;
    slot->rangeBytes = bytes;
    slot->mapping1d = mapping1d;
    if (!changed)
    {
        sGatherTicks += Port_ProfTick() - start;
        return;
    }
    /* Kept, the slot would have shown its old tiles: a write to OBJ VRAM
     * neither announced nor compared (CONTRACT in the renderer's terms). */
    if (audit && memcmp(slot->source, source, sourceBytes) != 0)
    {
        ++sCounts.auditStale;
        if (sStaleLogged++ < 20)
            CtrLog_Write(CTR_LOG_ERROR, "CONTRACT voxel billboard slot %u: OBJ VRAM %04x+%u changed unseen "
                         "(%lu so far)", index, first, bytes, (unsigned long)sStaleLogged);
    }
    ++sCounts.regathered;

    slot->valid = true;
    slot->width = w;
    slot->height = h;
    slot->atlasWidth = (int)VoxelSlots_AtlasWidth((unsigned)w, VOXEL_SPRITE_SLOT_DIM);
    slot->color256 = color256;
    slot->flipX = flipX;
    slot->flipY = flipY;
    slot->tileNum = sprite->oam.tileNum;
    slot->paletteNum = sprite->oam.paletteNum;
    slot->extPalette = extPalette;
    slot->shape = sprite->oam.shape;
    slot->size = sprite->oam.size;
    slot->sourceBytes = sourceBytes;
    slot->paletteBytes = paletteBytes;
    memcpy(slot->source, source, sourceBytes);
    memcpy(slot->palette, palette, paletteBytes);
    SlotOwed(slot, index);
    sGatherTicks += Port_ProfTick() - start;
}

/* ── Billboards ─────────────────────────────────────────────────────────── */

/*
 * Rows of the sprite the card shows: all but the standing pose's empty rows
 * under the feet, so the card ends at the feet and they are on the ground.
 * Cut off rather than sunk under the ground: a step's feet, a row lower, would
 * be hidden by the terrain there, and the player's x-ray pass (ctr_voxel.c)
 * draws exactly what terrain hides.
 */
static int VisibleRows(const VoxelSpriteSlot *slot)
{
    int pad = slot->footPad < slot->height ? slot->footPad : slot->height - 1;

    return slot->height - pad;
}

/* The corner of a slot's picture in the atlas, texels: its cell's, and the
 * gutter it was decoded with (DecodeSlotSmooth; none without the filter). */
static unsigned SlotX(const VoxelSpriteSlot *slot, unsigned index)
{
    return (index % VOXEL_SPRITE_COLUMNS) * VOXEL_SPRITE_SLOT_DIM + slot->gutterX;
}

static unsigned SlotY(const VoxelSpriteSlot *slot, unsigned index)
{
    return (index / VOXEL_SPRITE_COLUMNS) * VOXEL_SPRITE_SLOT_DIM + slot->gutterY;
}

/*
 * How far in, texels, a card keeps each edge of the picture it shows
 * (`rows` of it down): with the smooth filter, half a texel where that edge
 * is the cell's own (no gutter: a picture 64 across or down), so a sample
 * there is the edge texel's centre and nothing of the slot beside it is
 * mixed in. That squeezes the picture by half a texel over 64 (under 1%).
 * All 0 without the filter: the cards' coordinates are what they were.
 */
typedef struct
{
    float left, right, top, bottom;
} SlotEdges;

static SlotEdges SlotEdgesOf(const VoxelSpriteSlot *slot, int rows)
{
    SlotEdges e = {0.0f, 0.0f, 0.0f, 0.0f};

    if (!slot->smooth)
        return e;
    if (slot->gutterX == 0)
        e.left = 0.5f;
    if (slot->gutterX + (unsigned)slot->atlasWidth * SlotTexelScale(slot) >= VOXEL_SPRITE_SLOT_DIM)
        e.right = 0.5f;
    if (slot->gutterY == 0)
        e.top = 0.5f;
    if (slot->gutterY + (unsigned)rows * SlotTexelScale(slot) >= VOXEL_SPRITE_SLOT_DIM)
        e.bottom = 0.5f;
    return e;
}

/*
 * How far a card standing on (cx, cz) must come towards the camera so the
 * relief behind it stays behind it. A point of the drawing north of the feet,
 * dv tiles up the card, lands at depth v + h: on a flight of stairs (h rising
 * one pixel per pixel) that is exactly the card's own plane, and anything
 * steeper stands in front of it, so the ground drew over the walker. The card
 * is then moved along the line of sight (as far up as forward), which leaves
 * it where it was on screen and only changes what hides what. Flat ground and
 * walls (a south face lands behind the feet) give nothing. With the relief's
 * lean (VoxelRelief_Lean) the point lands at v + (1 - lean) h: the stairs'
 * own plane is then a slope of 1 / (1 - lean) in height, and a flight of
 * stairs, at 1, no longer reaches it.
 */
#define VOXEL_CARD_CLEAR (1.0f / VOXEL_PIXELS_PER_TILE)

static float CardPush(float cx, float cz, float halfW, float height)
{
    const VoxelMapInstance *inst = VoxelWorld_GetInstanceAt((int)floorf(cx), (int)floorf(cz));
    float feet, lean, worst = -1.0f;
    int x0 = (int)floorf(cx - halfW), x1 = (int)floorf(cx + halfW);
    int y0 = (int)floorf(cz - height), y1 = (int)floorf(cz);
    bool relief = false;

    for (int y = y0; y <= y1 && !relief; ++y)
        for (int x = x0; x <= x1 && !relief; ++x)
            relief = VoxelRelief_IsSlope(VoxelRelief_Cell(VoxelWorld_GetInstanceAt(x, y), x, y));
    if (inst == NULL || !relief)
        return 0.0f;
    feet = VoxelRelief_LiftAt(cx, cz);
    lean = VoxelRelief_Lean();
    for (int i = -1; i <= 1; ++i)
    {
        float x = cx + i * halfW * 0.75f;

        for (float dv = VOXEL_CARD_CLEAR; dv <= height; dv += 2.0f * VOXEL_CARD_CLEAR)
        {
            /* The relief leans (VoxelRelief_Lean): a point of it h higher
             * than the feet is drawn only (1 - lean) h further south. */
            float over = (1.0f - lean) * (VoxelRelief_LiftAt(x, cz - dv) - feet) - dv;

            if (over > worst)
                worst = over;
        }
    }
    return worst > -VOXEL_CARD_CLEAR ? worst + VOXEL_CARD_CLEAR : 0.0f;
}

/*
 * Furniture against a room's back wall is modelled from its drawing, and the
 * drawing comes forward of the wall: half a cell, to the middle of the cell
 * before it, where a walker's card stands - or further, a Pokemon Center's
 * PC two pixels past it. Card and model front then share a depth, or the
 * card is behind, and the model, drawn first, hid the walker in front of it.
 * The card comes along the line of sight to a pixel in front of the model's
 * face there, as on the GBA. Under either edge of the card, not only its
 * middle: walking along the furniture, half the card is over a model's cell
 * before its middle is, and beside a machine a sliver of it is.
 *
 * The bound is on the face, not on the push: a face up to half a tile past
 * the feet - at most the walker's own cell's south edge - is the furniture's,
 * and the card goes a pixel past it. Bounding the push instead left out a
 * face right on the edge, a chair's front with someone seated in it (a face
 * at 6.0 before feet at 5.5 needs 0.5625), and the seated walker sat inside
 * the chair, a pixel's push from the fallback (#81).
 */
#define VOXEL_MODEL_PUSH_MAX 0.5f      /* a face further than that is not furniture's front */
#define VOXEL_MODEL_PUSH_HEIGHT 0.25f  /* where on the card the face is looked for */

static float ModelPush(float cx, float cz, float halfW)
{
    int y = (int)floorf(cz);
    float left = cx - halfW + VOXEL_CARD_CLEAR, right = cx + halfW - VOXEL_CARD_CLEAR;
    int x0 = (int)floorf(left), x1 = (int)floorf(right);
    float push = 0.0f;

    for (int x = x0; x <= x1; ++x)
    {
        const VoxelMapInstance *inst = VoxelWorld_GetInstanceAt(x, y);
        float front, need = 0.0f;

        if (inst == NULL)
            continue;
        /* A model's face in the cell, whether or not the cell is the
         * model's: the PC's foot is drawn on the floor the walker uses it
         * from, in a cell that is the counter's. */
        bool faced = VoxelBuildings_FrontAt(inst, x, y, left, right, VOXEL_MODEL_PUSH_HEIGHT, &front)
                  && VoxelSlots_ModelFacePush(front, cz, VOXEL_CARD_CLEAR, VOXEL_MODEL_PUSH_MAX, &need);

        if (!faced && VoxelBuildings_CellAt(inst, x, y, NULL, NULL))
            need = VOXEL_CARD_CLEAR;
        if (need > push)
            push = need;
    }
    return push;
}

/*
 * A card standing on the ground at (cx, cz), moved (offX, offZ) from there
 * and raised by `rise`: an object stands on the centre of its tile, feet on
 * the ground; a field effect that belongs to an object is drawn in that
 * object's place, moved from it as it is on the GBA screen.
 */
/* A sprite drawn on an OAM matrix (a visible wild Pokemon growing in,
 * wild_encounter.c) is that much smaller or larger; the matrix maps the
 * screen onto the picture, so its size is one over the matrix's. */
static float SpriteScale(const struct Sprite *sprite)
{
    s16 a;

    if (!(sprite->oam.affineMode & ST_OAM_AFFINE_ON_MASK))
        return 1.0f;
    a = (s16)gOamMatrices[sprite->oam.matrixNum & (OAM_MATRIX_COUNT - 1)].a;
    return a > 0 ? 256.0f / a : 1.0f;
}

/* How far the cards lie down this update (VoxelCamera.lay), 0 upright. */
static float sLay;
/* What a card's tilt makes of its height, once for each value of sLay
 * (VoxelEntities_Emit): cos and sin of the angle it lies back by, and the
 * squat that keeps it the sprite's size to the swoop's camera. */
static float sTiltCos, sTiltSin, sTiltSquat;

/*
 * The keystone of a card. The camera looks down at a card that stands upright,
 * so its top is nearer the eye than its feet: it is drawn wider (about 9 % for
 * a card two tiles tall) and its sides splay out the further the card is from
 * the middle of the picture, 17 px over a 43 px sprite at the edge. A sprite
 * on the GBA is an upright rectangle wherever it is, so each vertex is moved
 * along the camera's right, about the eye, by the ratio of its depth to the
 * depth of the card's feet: it then projects exactly where the feet's own x
 * does, the sides come out vertical and the top as wide as the feet.
 *
 * Only x (along the camera's right) moves, and a row of a card is at one
 * depth, so its picture is mapped as exactly as before; no vertex's depth
 * changes, so what hides what is unchanged and the card stays upright in the
 * world. The middle camera's eye is used: the two eyes of the stereo pair are
 * off it by a few hundredths of a tile and share these vertices.
 *
 * The swoop's tilt (sLay) brings the card to face its camera, which is nearly
 * orthographic at its end, so the compensation fades out with it (1 - lay);
 * the swoop blends the projection as it blends the tilt.
 */
static float sEyeX, sEyeY, sEyeZ;      /* the eye */
static float sViewX, sViewY, sViewZ;   /* where it looks, unit length */
static float sSideX, sSideZ;           /* its right, along the ground, unit length */
static float sKeystone;                /* how much of the compensation: 0 off, 1 all */
/* The near plane of the projection (VOXEL_NEAR, ctr_voxel.c): nothing nearer
 * is drawn, and a depth this small is no base to take a ratio against. */
#define VOXEL_KEYSTONE_NEAR 1.0f

static float KeystoneDepth(float x, float y, float z)
{
    return sViewX * (x - sEyeX) + sViewY * (y - sEyeY) + sViewZ * (z - sEyeZ);
}

/* How far the keystone moves a vertex along the camera's right, tiles, and
 * 0 for one it leaves alone; `k` is the card's share of it (KeystoneFit). */
static float KeystoneSide(float anchor, float y, float x, float z, float k)
{
    float depth, ratio;

    if (sKeystone <= 0.0f || anchor < VOXEL_KEYSTONE_NEAR)
        return 0.0f;
    depth = KeystoneDepth(x, y, z);
    if (depth < VOXEL_KEYSTONE_NEAR)
        return 0.0f;
    ratio = depth / anchor;
    /* Cards are a few tiles tall at a dozen tiles from the eye: a ratio far
     * from 1 is a card that is not one, and is left as it is. */
    if (ratio < 0.5f || ratio > 2.0f)
        return 0.0f;
    return ((x - sEyeX) * sSideX + (z - sEyeZ) * sSideZ) * (ratio - 1.0f) * sKeystone * k;
}

/* A vertex of a card moved to where the card's feet, at depth `anchor`, would
 * have it at its own depth: (x, y, z) in, x and z out. */
static void Keystone(float anchor, float y, float k, float *x, float *z)
{
    float side = KeystoneSide(anchor, y, *x, *z, k);

    *x += sSideX * side;
    *z += sSideZ * side;
}

/*
 * The keystone moves the top of a card sideways in the world, towards the
 * middle of the picture (0.35 tile at 100 px off it, 0.7 at the edge). Terrain
 * is not moved with it, so a card beside something tall on that side - a rock
 * wall, a building, a counter - would have its head inside the solid, and the
 * depth test would hide it behind the solid's face. Leant together, as they
 * were, they never met. The card's share of the keystone (k, 0..1) is cut
 * down so that nothing of it gets further in than the gap to the solid, plus
 * a sprite pixel.
 *
 * What stands in a cell is read as the lighting reads its casters
 * (voxel_lighting.c): a modelled building or piece of furniture
 * (VoxelBuildings_CellAt, over the cell's ground and its map's base) and the
 * relief (VoxelRelief_LiftAt, at the edge of the cell the card is next to:
 * that is the height of the wall it faces, where the lattice meets the
 * grid). A railing's line (a footprint) is not a box and is left out.
 * A tree's cell is not counted: its crown is a card in an upright plane, as
 * the sprite's is, so they are sorted by depth and never overlap sideways,
 * and its trunk is a thin column far under a head (1 tile of a 2-tile card).
 *
 * Only the side the card moves towards is looked at, so an obstacle on the
 * other side never takes anything from it.
 *
 * Rows. The card's own row: the card's plane is inside the solid's, and the
 * head goes into it. The row south of it and the ones after, nearer the
 * camera: the sight line to a card off the middle runs over the cells south
 * of it on its inner side, so a tall block there hides the card's inner edge
 * as a wall beside it does (the block, not the card, being in front). Its
 * face is taken to where the line from the eye puts it at the card's depth (a
 * tile nearer is 4 % nearer: 0.2 tile over a 5-tile offset), and it hides the
 * card up to its top less the climb of the sight line over the rows between
 * (their distance times the pitch's tangent), which is why only a tall
 * building does at three rows. The row north of the card: the solid's south
 * face is drawn that far south again (a wall's height less the lean), so the
 * card is inside it until it is clear of it, over half a tile.
 * Each row is counted by how much of it is the card's to meet, and the
 * weights run to 0 and 1 in step with the card's own z, so the share does not
 * jump as the card crosses a row.
 *
 * The tops of the cells (absolute, not against the card's feet) are kept by the
 * slot with the cells they were found for; the card's own height and the
 * camera change every frame and are only arithmetic.
 */
#define VOXEL_KEYSTONE_TOLERANCE (1.0f / 16.0f)   /* a sprite pixel */
#define VOXEL_KEYSTONE_CELLS 3                    /* the edge's own cell and two more */
#define VOXEL_KEYSTONE_ROWS 5                     /* one north of the card's, its own, three south */
#define VOXEL_KEYSTONE_NORTH 0.5f                 /* how far south of its row a card is clear of the one before */
#define VOXEL_SOLID_NONE (-1000.0f)

typedef struct
{
    uint32_t epoch;
    int first, row, dir;
    float top[VOXEL_KEYSTONE_ROWS][VOXEL_KEYSTONE_CELLS];
} SolidMemo;
static SolidMemo sSolidMemo[VOXEL_SPRITE_SLOTS];

/* The height, in the world, of what stands in cell (x, z) on the side of it
 * that a card coming from `dir` faces. */
static float SolidTopOf(int x, int z, int dir)
{
    const VoxelMapInstance *inst = VoxelWorld_GetInstanceAt(x, z);
    float top = VOXEL_SOLID_NONE, model;

    if (inst == NULL)
        return top;
    top = VoxelRelief_LiftAt((float)x + (dir > 0 ? 0.02f : 0.98f), (float)z + 0.5f);
    if (VoxelBuildings_CellAt(inst, x, z, NULL, &model) && VoxelBuildings_Footprint(inst, x, z) == NULL)
    {
        float over = VoxelRelief_Base(inst) + VoxelRelief_CellLift(inst, x, z) + model;

        if (over > top)
            top = over;
    }
    return top;
}

static void SolidTopsAt(unsigned slot, int first, int row, int dir,
                        float tops[VOXEL_KEYSTONE_ROWS][VOXEL_KEYSTONE_CELLS])
{
    SolidMemo *memo = &sSolidMemo[slot];

    if (!(sMemoOn && memo->epoch == sMemoEpoch && memo->first == first && memo->row == row
       && memo->dir == dir) && !MemoKeptLate(memo->epoch))
    {
        for (int j = 0; j < VOXEL_KEYSTONE_ROWS; ++j)
            for (int i = 0; i < VOXEL_KEYSTONE_CELLS; ++i)
                memo->top[j][i] = SolidTopOf(first + dir * i, row + j - 1, dir);
        memo->epoch = sMemoEpoch;
        memo->first = first;
        memo->row = row;
        memo->dir = dir;
        if (!sMemoOn)
            memo->epoch = 0;
    }
    memcpy(tops, memo->top, sizeof(memo->top));
}

/*
 * The card's share of the keystone, 0..1. (ax, bx): its feet's x; the top
 * vertices are given as they stand before it; `feet` is the height its feet
 * are on and `topY` the height of the card; `cz` the tile row it stands on.
 * A card at the middle of the picture has nothing to move and gets 1. The
 * share is continuous in the card's place: the gap to a solid is, a cell the
 * card's edge is in has none (gap 0, not behind it), and the allowance grows
 * the lower the solid or the less the card moves.
 */
static float KeystoneFit(unsigned slot, float anchor, float cz, float feet, float topY,
                         float ax, float bx, float tax, float taz, float tbx, float tbz)
{
    float shiftA = sSideX * KeystoneSide(anchor, feet + topY, tax, taz, 1.0f);
    float shiftB = sSideX * KeystoneSide(anchor, feet + topY, tbx, tbz, 1.0f);
    int dir = shiftA + shiftB >= 0.0f ? 1 : -1;
    /* the vertex on the side it moves to: its feet's edge and its shift */
    bool aInner = dir > 0 ? ax > bx : ax < bx;
    float edge = aInner ? ax : bx, shift = dir * (aInner ? shiftA : shiftB);
    float tops[VOXEL_KEYSTONE_ROWS][VOXEL_KEYSTONE_CELLS];
    float k = 1.0f, climb;
    int first = (int)floorf(edge), row = (int)floorf(cz);

    if (shift <= VOXEL_KEYSTONE_TOLERANCE * 0.25f || topY < 0.01f)
        return 1.0f;
    SolidTopsAt(slot, first, row, dir, tops);
    /* how much higher the sight line is a row (a tile of z) nearer the eye */
    climb = sViewZ < -0.01f ? fabsf(sViewY / sViewZ) : 0.0f;
    for (int j = 0; j < VOXEL_KEYSTONE_ROWS; ++j)
    {
        /* j = 0 is the row north of the card's, 1 its own: how far the
         * card is from the near face of the row, south (dz) */
        float dz = j >= 2 ? (float)(row + j - 1) - cz : 0.0f;
        float scale = 1.0f, weight = 1.0f, depth = anchor + sViewZ * dz;

        if (j == 0)
        {
            weight = 1.0f - (cz - (float)row) / VOXEL_KEYSTONE_NORTH;
            if (weight <= 0.0f)
                continue;
        }
        else if (j >= 2)
        {
            if (depth < VOXEL_KEYSTONE_NEAR)
                break;
            scale = anchor / depth;
            /* The last row comes in as the card nears it (and is the one
             * before the last, in full, a row on). */
            if (j == VOXEL_KEYSTONE_ROWS - 1)
                weight = (float)(VOXEL_KEYSTONE_ROWS - 2) - dz;
        }
        for (int i = 0; i < VOXEL_KEYSTONE_CELLS; ++i)
        {
            float rel = tops[j][i] - feet - dz * climb, reach, gap, allowed;
            float boundary = (float)(first + dir * i + (dir > 0 ? 0 : 1));

            if (rel <= 0.0f)
                continue;
            boundary = sEyeX + (boundary - sEyeX) * scale;
            gap = dir > 0 ? boundary - edge : edge - boundary;
            if (gap < 0.0f)
                gap = 0.0f;
            /* how far in the card goes at the height the solid reaches: the
             * shift is linear in height */
            reach = shift * (rel < topY ? rel : topY) / topY;
            allowed = (gap + VOXEL_KEYSTONE_TOLERANCE) / reach;
            if (allowed < 1.0f)
                allowed = 1.0f - weight * (1.0f - allowed);
            if (allowed < k)
                k = allowed;
        }
    }
    return k > 0.0f ? k : 0.0f;
}

/* The ground under a point: its height and, as far south as it is drawn, its
 * depth. The answers of the lookups, which the slot keeps (see the memo's
 * comment above VoxelEntities_Reset). */
typedef struct
{
    uint32_t epoch, cx, cz;
    float lift, shift;
} PointMemo;
static PointMemo sPointMemo[VOXEL_SPRITE_SLOTS];

static void PointCompute(float cx, float cz, float *lift, float *shift)
{
    *lift = VoxelRelief_LiftAt(cx, cz);
    *shift = VoxelRelief_ShiftAt(cx, cz);
}

static void PointAt(unsigned slot, float cx, float cz, float *lift, float *shift)
{
    PointMemo *memo = &sPointMemo[slot];
    uint32_t bx = FloatBits(cx), bz = FloatBits(cz);

    if (sMemoOn && memo->epoch == sMemoEpoch && memo->cx == bx && memo->cz == bz)
    {
        *lift = memo->lift;
        *shift = memo->shift;
#ifdef CTR_VOXEL_CARD_AUDIT
        {
            float kept[2] = { memo->lift, memo->shift }, fresh[2];

            PointCompute(cx, cz, &fresh[0], &fresh[1]);
            AuditCompare("point", slot, kept, fresh, 2);
        }
#endif
        return;
    }
    if (MemoKeptLate(memo->epoch))
    {
        *lift = memo->lift;
        *shift = memo->shift;
        return;
    }
    PointCompute(cx, cz, lift, shift);
    if (sMemoOn)
    {
        memo->epoch = sMemoEpoch;
        memo->cx = bx;
        memo->cz = bz;
        memo->lift = *lift;
        memo->shift = *shift;
    }
}

/* How far the card is moved towards the camera, off a slope and off a
 * model's front: the larger of the two. */
typedef struct
{
    uint32_t epoch, cx, cz, halfW, height;
    float push;
} PushMemo;
static PushMemo sPushMemo[VOXEL_SPRITE_SLOTS];

static float PushCompute(float cx, float cz, float halfW, float height)
{
    float push = CardPush(cx, cz, halfW, height);
    float model = ModelPush(cx, cz, halfW);

    return model > push ? model : push;
}

static float PushAt(unsigned slot, float cx, float cz, float halfW, float height)
{
    PushMemo *memo = &sPushMemo[slot];
    uint32_t bx = FloatBits(cx), bz = FloatBits(cz), bw = FloatBits(halfW), bh = FloatBits(height);
    float push;

    if (sMemoOn && memo->epoch == sMemoEpoch && memo->cx == bx && memo->cz == bz
     && memo->halfW == bw && memo->height == bh)
    {
#ifdef CTR_VOXEL_CARD_AUDIT
        {
            float fresh = PushCompute(cx, cz, halfW, height);

            AuditCompare("push", slot, &memo->push, &fresh, 1);
        }
#endif
        return memo->push;
    }
    if (MemoKeptLate(memo->epoch))
        return memo->push;
    push = PushCompute(cx, cz, halfW, height);
    if (sMemoOn)
    {
        memo->epoch = sMemoEpoch;
        memo->cx = bx;
        memo->cz = bz;
        memo->halfW = bw;
        memo->height = bh;
        memo->push = push;
    }
    return push;
}

/* What an object event's place gives its card: the bridge's deck under it
 * and, in the light, the shade of where it stands. */
typedef struct
{
    uint32_t epoch, worldX, worldZ;
    uint8_t elevation;
    bool outdoor;
    float deck, shade;
} PlaceMemo;
static PlaceMemo sPlaceMemo[OBJECT_EVENTS_COUNT];

static void PlaceCompute(unsigned slot, const struct ObjectEvent *obj, float worldX, float worldZ,
                         float *deck, bool *outdoor, float *shade)
{
    *deck = ObjectDeck(obj, worldX, worldZ);
    *outdoor = false;
    *shade = 1.0f;
#if CTR_VOXEL_LIGHTING
    {
        const VoxelMapInstance *inst = VoxelWorld_GetInstanceAt((int)floorf(worldX + 0.5f),
                                                               (int)floorf(worldZ + 0.5f));
        *outdoor = inst != NULL && !inst->indoor;
        /* Where the card stands (EmitBillboard): on its cell's relief and
         * its map's base, and up on a bridge's deck, the light over the
         * deck, not under it. At 0.75 over the world's zero, a sprite on
         * a raised map or a mountain was sampled inside the rock and
         * drawn in its shadow. One sample, as ever: this runs every
         * frame. */
        if (*outdoor)
        {
            float cx = worldX + 0.5f, cz = worldZ + 0.5f, lift, shift;

            PointAt(slot, cx, cz, &lift, &shift);
            /* (where the sun finds it, VoxelBuilder_SunZ: the shift without
             * the lean of the ground it stands on) */
            *shade = VoxelLighting_SampleAlone(cx, lift + 0.75f + *deck,
                                               cz + shift + VoxelRelief_Lean() * lift + *deck);
        }
    }
#else
    (void)slot;
#endif
}

static void PlaceAt(unsigned slot, const struct ObjectEvent *obj, float worldX, float worldZ,
                    float *deck, bool *outdoor, float *shade)
{
    PlaceMemo *memo = &sPlaceMemo[slot];
    uint32_t bx = FloatBits(worldX), bz = FloatBits(worldZ);
    uint8_t elevation = (uint8_t)obj->currentElevation;

    if (sMemoOn && memo->epoch == sMemoEpoch && memo->worldX == bx && memo->worldZ == bz
     && memo->elevation == elevation)
    {
        *deck = memo->deck;
        *outdoor = memo->outdoor;
        *shade = memo->shade;
#ifdef CTR_VOXEL_CARD_AUDIT
        {
            float kept[3] = { memo->deck, memo->outdoor ? 1.0f : 0.0f, memo->shade }, fresh[3];
            bool o;

            PlaceCompute(slot, obj, worldX, worldZ, &fresh[0], &o, &fresh[2]);
            fresh[1] = o ? 1.0f : 0.0f;
            AuditCompare("place", slot, kept, fresh, 3);
        }
#endif
        return;
    }
    if (MemoKeptLate(memo->epoch))
    {
        *deck = memo->deck;
        *outdoor = memo->outdoor;
        *shade = memo->shade;
        return;
    }
    PlaceCompute(slot, obj, worldX, worldZ, deck, outdoor, shade);
    if (sMemoOn)
    {
        memo->epoch = sMemoEpoch;
        memo->worldX = bx;
        memo->worldZ = bz;
        memo->elevation = elevation;
        memo->deck = *deck;
        memo->outdoor = *outdoor;
        memo->shade = *shade;
    }
}

/*
 * The light where a field effect stands that is no object event's: a visible
 * wild Pokemon, up to eleven tiles from the player and as likely to be under
 * a tree's shadow as in the sun while the player is in the other. The same
 * one sample as PlaceCompute's, on the ground at its feet, kept by the slot
 * with the place it was found for (the world's epoch as ever): a Pokemon
 * standing still costs nothing, one on the move a sample a frame, as a walking
 * object does.
 */
typedef struct
{
    uint32_t epoch, cx, cz, deck;
    bool outdoor;
    float shade;
} SpotMemo;
static SpotMemo sSpotMemo[VOXEL_SPRITE_SLOTS];

static void SpotCompute(unsigned slot, float cx, float cz, float deck, bool *outdoor, float *shade)
{
    *outdoor = false;
    *shade = 1.0f;
#if CTR_VOXEL_LIGHTING
    {
        const VoxelMapInstance *inst = VoxelWorld_GetInstanceAt((int)floorf(cx), (int)floorf(cz));

        *outdoor = inst != NULL && !inst->indoor;
        if (*outdoor)
        {
            float lift, shift;

            PointAt(slot, cx, cz, &lift, &shift);
            /* (as PlaceCompute: over a bridge's deck, the light over it) */
            *shade = VoxelLighting_SampleAlone(cx, lift + 0.75f + deck,
                                               cz + shift + VoxelRelief_Lean() * lift + deck);
        }
    }
#else
    (void)slot;
    (void)cx;
    (void)cz;
    (void)deck;
#endif
}

static void SpotAt(unsigned slot, float cx, float cz, float deck, bool *outdoor, float *shade)
{
    SpotMemo *memo = &sSpotMemo[slot];
    uint32_t bx = FloatBits(cx), bz = FloatBits(cz), bd = FloatBits(deck);

    if (sMemoOn && memo->epoch == sMemoEpoch && memo->cx == bx && memo->cz == bz && memo->deck == bd)
    {
        *outdoor = memo->outdoor;
        *shade = memo->shade;
#ifdef CTR_VOXEL_CARD_AUDIT
        {
            float kept[2] = { memo->outdoor ? 1.0f : 0.0f, memo->shade }, fresh[2];
            bool o;

            SpotCompute(slot, cx, cz, deck, &o, &fresh[1]);
            fresh[0] = o ? 1.0f : 0.0f;
            AuditCompare("spot", slot, kept, fresh, 2);
        }
#endif
        return;
    }
    if (MemoKeptLate(memo->epoch))
    {
        *outdoor = memo->outdoor;
        *shade = memo->shade;
        return;
    }
    SpotCompute(slot, cx, cz, deck, outdoor, shade);
    if (sMemoOn)
    {
        memo->epoch = sMemoEpoch;
        memo->cx = bx;
        memo->cz = bz;
        memo->deck = bd;
        memo->outdoor = *outdoor;
        memo->shade = *shade;
    }
}

static void EmitBillboard(VoxelBuilder *builder, const VoxelSpriteSlot *slot, unsigned index,
                          float cx, float cz, float offX, float offZ, float rise, float deck,
                          float rightX, float rightZ, float stretch, float shade, float scale,
                          float *share)
{
    unsigned baseX = SlotX(slot, index), baseY = SlotY(slot, index);
    int rows = VisibleRows(slot);
    SlotEdges edge = SlotEdgesOf(slot, rows);
    float u0 = (baseX + edge.left) / (float)VOXEL_SPRITE_ATLAS_W;
    float u1 = (baseX + slot->atlasWidth * SlotTexelScale(slot) - edge.right) / (float)VOXEL_SPRITE_ATLAS_W;
    /* Row 0 in memory is v=1, the convention the whole port uses. */
    float v0 = 1.0f - (baseY + edge.top) / (float)VOXEL_SPRITE_ATLAS_H;
    float v1 = 1.0f - (baseY + rows * SlotTexelScale(slot) - edge.bottom) / (float)VOXEL_SPRITE_ATLAS_H;
    float halfW = slot->width / VOXEL_PIXELS_PER_TILE * 0.5f * scale;
    float height = rows / VOXEL_PIXELS_PER_TILE * stretch * scale;
    /* On relief the sprite stands where its cell was lifted to, and rides
     * the lattice between cells, so a flight of stairs is climbed. */
    float ground, groundShift;

    PointAt(index, cx, cz, &ground, &groundShift);
    float lift = ground + rise + deck;
    float shift = groundShift + DeckShift(deck);
    /* Up on a deck nothing of the ground or of a model's front is before
     * it: the deck is under its feet. */
    float push = deck > 0.0f ? 0.0f : PushAt(index, cx, cz, halfW, height);

    /* Towards the camera: the right vector turned a quarter, unit length. */
    float along = push > 0.0f ? push / sqrtf(rightX * rightX + rightZ * rightZ) : 0.0f;
    float px = cx + offX - rightZ * along, pz = cz + offZ + shift + rightX * along;

    lift += push;
    float ax = px - rightX * halfW, az = pz - rightZ * halfW;
    float bx = px + rightX * halfW, bz = pz + rightZ * halfW;
    /* Tilting back (sLay), the top of the card swings north by the camera's
     * pitch off vertical (sTiltCos, sTiltSin; VoxelEntities_Emit). The swoop's
     * camera stretches its picture by 1/sin(pitch) to square the ground and
     * squashes the world's height to VOXEL_SWOOP_HEIGHT (ctr_voxel.c): a card
     * facing it comes out cos(pitch) x (height + 1) of its size, so it is made
     * the inverse of that (sTiltSquat), the 2D sprite, 1:1. */
    float topY = height * sTiltSquat * sTiltCos, topZ = -height * sTiltSquat * sTiltSin;
    /* The keystone (sKeystone) is taken against the depth of the ground the
     * card stands on, not of its own feet: a card that is lifted (riding, a
     * hop) or that belongs to another (an emote over a walker's head, drawn
     * through here with the walker's place) keeps the very x the walker's
     * body has at that height, so the two never slide against each other. */
    float anchor = KeystoneDepth(px, lift - rise, pz);
    float tax = ax, taz = az + topZ, tbx = bx, tbz = bz + topZ;
    float k = 1.0f;

    /* How much of it a solid beside the card leaves (KeystoneFit). What
     * belongs to an object takes the object's, found with its card (the
     * emote over a walker's head would otherwise move on its own); the
     * objects are drawn before every effect. */
    if (sKeystone > 0.0f)
    {
        if (share != NULL && *share >= 0.0f)
            k = *share;
        else
        {
            k = KeystoneFit(index, anchor, cz + offZ, lift - rise, topY, ax, bx, tax, taz, tbx, tbz);
            if (share != NULL)
                *share = k;
        }
    }
    Keystone(anchor, lift, k, &ax, &az);
    Keystone(anchor, lift, k, &bx, &bz);
    Keystone(anchor, lift + topY, k, &tax, &taz);
    Keystone(anchor, lift + topY, k, &tbx, &tbz);

    VoxelBuilder_Quad(builder,
        &(VoxelVertex){ax,  lift,        az,  u0, v1, shade},
        &(VoxelVertex){bx,  lift,        bz,  u1, v1, shade},
        &(VoxelVertex){tbx, lift + topY, tbz, u1, v0, shade},
        &(VoxelVertex){tax, lift + topY, taz, u0, v0, shade});
}

/*
 * A moving box is a solid, not a card: its picture is its lid and its front
 * seen from 45 degrees, as the boxes of the furniture it is stacked on
 * (voxel_building_specs.py inside_of_truck). On a cell of theirs it stands on
 * two of them, elsewhere on the floor. Where the
 * GBA draws it lower than its tile it stays on its tile: that low it hung
 * over the front of its stack. What its offset changes by from one frame to
 * the next is a hop, and up.
 */
#define VOXEL_BOX_LID 11          /* rows of its picture that are its lid, */
#define VOXEL_BOX_TALL 5          /* and its front: how tall it is, pixels */
#define VOXEL_BOX_STACK 10        /* the top of two */
#define VOXEL_BOX_OVER 0.01f      /* over a lid it is level with, tiles */
#define VOXEL_BOX_SIDE 0.72f      /* the light on its sides */

static void EmitMovingBox(VoxelBuilder *builder, const VoxelSpriteSlot *slot, unsigned index,
                          const struct Sprite *sprite, float worldX, float worldZ, float shade)
{
    static s8 sRest[OBJECT_EVENTS_COUNT], sLast[OBJECT_EVENTS_COUNT];
    const float px = 1.0f / VOXEL_PIXELS_PER_TILE;
    SlotEdges edge = SlotEdgesOf(slot, slot->height);
    unsigned scale = SlotTexelScale(slot);
    float u0 = (SlotX(slot, index) + edge.left) / (float)VOXEL_SPRITE_ATLAS_W;
    float u1 = (SlotX(slot, index) + slot->atlasWidth * scale - edge.right) / (float)VOXEL_SPRITE_ATLAS_W;
    float vTop = 1.0f - (SlotY(slot, index) + edge.top) / (float)VOXEL_SPRITE_ATLAS_H;
    float vEdge = 1.0f - (SlotY(slot, index) + VOXEL_BOX_LID * scale) / (float)VOXEL_SPRITE_ATLAS_H;
    float vFoot = 1.0f - (SlotY(slot, index) + slot->height * scale - edge.bottom) / (float)VOXEL_SPRITE_ATLAS_H;
    const VoxelMapInstance *inst = VoxelWorld_GetInstanceAt((int)floorf(worldX + 0.5f), (int)floorf(worldZ + 0.5f));
    int stack = inst != NULL && VoxelBuildings_CellAt(inst, (int)floorf(worldX + 0.5f), (int)floorf(worldZ + 0.5f),
                                                      NULL, NULL) ? VOXEL_BOX_STACK : 0;
    int y2 = sprite->y2, hop, rest;
    float ground, shift, x0, x1, z0, z1, y0, y1, side = shade * VOXEL_BOX_SIDE;

    if (y2 == sLast[index])
        sRest[index] = (s8)y2;
    sLast[index] = (s8)y2;
    rest = sRest[index];
    hop = rest > y2 ? rest - y2 : 0;
    PointAt(index, worldX + 0.5f, worldZ + 0.5f, &ground, &shift);
    x0 = worldX + sprite->x2 * px;
    x1 = x0 + slot->width * px;
    z1 = worldZ + 1.0f + shift + (stack + (rest < 0 ? rest : 0)) * px;
    z0 = z1 - VOXEL_BOX_LID * px;
    y0 = ground + (stack + hop) * px;
    y1 = y0 + VOXEL_BOX_TALL * px + VOXEL_BOX_OVER;

    VoxelBuilder_Quad(builder,                                       /* lid */
        &(VoxelVertex){x0, y1, z1, u0, vEdge, shade}, &(VoxelVertex){x1, y1, z1, u1, vEdge, shade},
        &(VoxelVertex){x1, y1, z0, u1, vTop, shade},  &(VoxelVertex){x0, y1, z0, u0, vTop, shade});
    VoxelBuilder_Quad(builder,                                       /* front */
        &(VoxelVertex){x0, y0, z1, u0, vFoot, shade}, &(VoxelVertex){x1, y0, z1, u1, vFoot, shade},
        &(VoxelVertex){x1, y1, z1, u1, vEdge, shade}, &(VoxelVertex){x0, y1, z1, u0, vEdge, shade});
    VoxelBuilder_Quad(builder,                                       /* east, the front's drawing */
        &(VoxelVertex){x1, y0, z1, u0, vFoot, side}, &(VoxelVertex){x1, y0, z0, u1, vFoot, side},
        &(VoxelVertex){x1, y1, z0, u1, vEdge, side}, &(VoxelVertex){x1, y1, z1, u0, vEdge, side});
    VoxelBuilder_Quad(builder,                                       /* west */
        &(VoxelVertex){x0, y0, z0, u0, vFoot, side}, &(VoxelVertex){x0, y0, z1, u1, vFoot, side},
        &(VoxelVertex){x0, y1, z1, u1, vEdge, side}, &(VoxelVertex){x0, y1, z0, u0, vEdge, side});
    VoxelBuilder_Quad(builder,                                       /* back */
        &(VoxelVertex){x1, y0, z0, u0, vFoot, side}, &(VoxelVertex){x0, y0, z0, u1, vFoot, side},
        &(VoxelVertex){x0, y1, z0, u1, vEdge, side}, &(VoxelVertex){x1, y1, z0, u0, vEdge, side});
}

/*
 * A mark on the ground (a ripple, footprints, tyre tracks) lies on it: a
 * card standing up would be a wall of footprints. The top of the picture is
 * north, as on the GBA screen. `deck`: the bridge's deck at the point, or how
 * far under one the ground of whoever leaves the mark is (DeckAt).
 */
#define VOXEL_DECAL_LIFT 0.025f   /* over the ground, under cast shadows (0.03) */

static void EmitDecal(VoxelBuilder *builder, const VoxelSpriteSlot *slot, unsigned index,
                      float cx, float cz, float lift, float deck, float shade)
{
    unsigned baseX = SlotX(slot, index), baseY = SlotY(slot, index);
    SlotEdges edge = SlotEdgesOf(slot, slot->height);
    float u0 = (baseX + edge.left) / (float)VOXEL_SPRITE_ATLAS_W;
    float u1 = (baseX + slot->atlasWidth * SlotTexelScale(slot) - edge.right) / (float)VOXEL_SPRITE_ATLAS_W;
    float v0 = 1.0f - (baseY + edge.top) / (float)VOXEL_SPRITE_ATLAS_H;
    float v1 = 1.0f - (baseY + slot->height * SlotTexelScale(slot) - edge.bottom) / (float)VOXEL_SPRITE_ATLAS_H;
    float halfW = slot->width / VOXEL_PIXELS_PER_TILE * 0.5f;
    float halfH = slot->height / VOXEL_PIXELS_PER_TILE * 0.5f;
    float y = VoxelRelief_LiftAt(cx, cz) + VOXEL_DECAL_LIFT + lift + deck;
    float z = cz + VoxelRelief_ShiftAt(cx, cz) + DeckShift(deck);

    VoxelBuilder_Quad(builder,
        &(VoxelVertex){cx - halfW, y, z + halfH, u0, v1, shade},
        &(VoxelVertex){cx + halfW, y, z + halfH, u1, v1, shade},
        &(VoxelVertex){cx + halfW, y, z - halfH, u1, v0, shade},
        &(VoxelVertex){cx - halfW, y, z - halfH, u0, v0, shade});
}

/*
 * The grass rustling on a tall grass cell whose tufts stand on a card
 * (VoxelMesh_TuftAt): on that card, as the mesh builder's EmitTufts stands it
 * - its foot on the cell's south edge, its north edge VOXEL_TUFT_HEIGHT up
 * and as far south as the drawing puts a point that high, less the lean.
 * Laid on the ground it was under the card, hidden.
 */
static void EmitTuftDecal(VoxelBuilder *builder, const VoxelSpriteSlot *slot, unsigned index,
                          float cx, float cz, float shade)
{
    unsigned baseX = SlotX(slot, index), baseY = SlotY(slot, index);
    SlotEdges edge = SlotEdgesOf(slot, slot->height);
    float u0 = (baseX + edge.left) / (float)VOXEL_SPRITE_ATLAS_W;
    float u1 = (baseX + slot->atlasWidth * SlotTexelScale(slot) - edge.right) / (float)VOXEL_SPRITE_ATLAS_W;
    float v0 = 1.0f - (baseY + edge.top) / (float)VOXEL_SPRITE_ATLAS_H;
    float v1 = 1.0f - (baseY + slot->height * SlotTexelScale(slot) - edge.bottom) / (float)VOXEL_SPRITE_ATLAS_H;
    float halfW = slot->width / VOXEL_PIXELS_PER_TILE * 0.5f;
    float halfH = slot->height / VOXEL_PIXELS_PER_TILE * 0.5f;
    float y = VoxelRelief_LiftAt(cx, cz) + VOXEL_DECAL_LIFT;
    float z = cz + VoxelRelief_ShiftAt(cx, cz);
    /* the card's rise over the picture's rows (a tile's, as the card's are) */
    float rise = VOXEL_TUFT_HEIGHT * 2.0f * halfH;
    float back = rise * (1.0f - VoxelRelief_Lean());

    VoxelBuilder_Quad(builder,
        &(VoxelVertex){cx - halfW, y,        z + halfH,        u0, v1, shade},
        &(VoxelVertex){cx + halfW, y,        z + halfH,        u1, v1, shade},
        &(VoxelVertex){cx + halfW, y + rise, z - halfH + back, u1, v0, shade},
        &(VoxelVertex){cx - halfW, y + rise, z - halfH + back, u0, v0, shade});
}

/*
 * A rotating gate (rotating_gate.c) turns about its middle on an OAM matrix, and
 * only a picture lying on the ground can show that: its arms are what says which
 * way it can be pushed, and they have to lie over the cells they block. The
 * matrix maps the screen onto the picture, so the corners go through its inverse.
 * The tile tags are ROTATING_GATE_TILE_TAG plus one of its eight shapes.
 */
#define VOXEL_GATE_TAG_FIRST 0x1300u
#define VOXEL_GATE_TAG_LAST (VOXEL_GATE_TAG_FIRST + 7u)

static bool IsRotatingGate(const struct Sprite *sprite)
{
    unsigned tag;

    if (!(sprite->oam.affineMode & ST_OAM_AFFINE_ON_MASK))
        return false;
    tag = GetSpriteTileTagByTileStart(sprite->sheetTileStart);
    return tag >= VOXEL_GATE_TAG_FIRST && tag <= VOXEL_GATE_TAG_LAST;
}

static void EmitTurnedDecal(VoxelBuilder *builder, const VoxelSpriteSlot *slot, unsigned index,
                            const struct Sprite *sprite, float cx, float cz, float shade)
{
    const struct OamMatrix *matrix = &gOamMatrices[sprite->oam.matrixNum & (OAM_MATRIX_COUNT - 1)];
    int a = (s16)matrix->a, b = (s16)matrix->b, c = (s16)matrix->c, d = (s16)matrix->d;
    int det = a * d - b * c;

    if (det == 0)
    {
        EmitDecal(builder, slot, index, cx, cz, 0.0f, 0.0f, shade);
        return;
    }

    unsigned baseX = SlotX(slot, index), baseY = SlotY(slot, index);
    SlotEdges edge = SlotEdgesOf(slot, slot->height);
    float u0 = (baseX + edge.left) / (float)VOXEL_SPRITE_ATLAS_W;
    float u1 = (baseX + slot->atlasWidth * SlotTexelScale(slot) - edge.right) / (float)VOXEL_SPRITE_ATLAS_W;
    float v0 = 1.0f - (baseY + edge.top) / (float)VOXEL_SPRITE_ATLAS_H;
    float v1 = 1.0f - (baseY + slot->height * SlotTexelScale(slot) - edge.bottom) / (float)VOXEL_SPRITE_ATLAS_H;
    float halfW = slot->width / VOXEL_PIXELS_PER_TILE * 0.5f;
    float halfH = slot->height / VOXEL_PIXELS_PER_TILE * 0.5f;
    float y = VoxelRelief_LiftAt(cx, cz) + VOXEL_DECAL_LIFT;
    float z = cz + VoxelRelief_ShiftAt(cx, cz);
    /* The inverse's four terms; matrices are 8.8, so det is 16.16. */
    float ia = d * 256.0f / det, ib = -b * 256.0f / det;
    float ic = -c * 256.0f / det, id = a * 256.0f / det;

    VoxelBuilder_Quad(builder,
        &(VoxelVertex){cx - ia * halfW + ib * halfH, y, z - ic * halfW + id * halfH, u0, v1, shade},
        &(VoxelVertex){cx + ia * halfW + ib * halfH, y, z + ic * halfW + id * halfH, u1, v1, shade},
        &(VoxelVertex){cx + ia * halfW - ib * halfH, y, z + ic * halfW - id * halfH, u1, v0, shade},
        &(VoxelVertex){cx - ia * halfW - ib * halfH, y, z - ic * halfW - id * halfH, u0, v0, shade});
}

/*
 * A door opening or closing. The game draws its frames on the tilemap, which
 * this view does not show: the walker went through a door that stayed shut,
 * card and all. Here the frame the game draws (field_door.c, the same tiles
 * it puts on the tilemap) is drawn where the door's drawing is in the world:
 * up the wall the door is drawn on, by the 45-degree rule that put the model
 * where its drawing was, or lying on the door's cells where the building is
 * not modelled and its drawing lies flat. Whoever steps through it is gone
 * into the dark, as on the GBA they are behind the wall.
 */
bool8 PortDoor_Get(s16 *x, s16 *y, u8 *width, const u8 **tiles, const u8 **palettes);
bool8 PortDoor_GetTwin(s16 *x, s16 *y);      /* field_door.c */

#define VOXEL_DOOR_DEPTH 0.03f    /* the frame, in front of its wall */
#define VOXEL_DOOR_DUSK 0.5f      /* tiles before it over which a walker darkens */
#define VOXEL_DOOR_DARK 0.35f
#define VOXEL_DOOR_ROWS 32        /* the frame's pixels down: two metatiles */
/* A multi corridor's (Battle Frontier) second door shows the same frame. */
#define VOXEL_DOORS 2

typedef struct
{
    bool on, upright;
    int x, y, width;        /* world cells: the door's own, the lower of its two */
    float z;                /* the wall, or the cell's south edge */
} VoxelDoor;

/* The wall of a door at (x, y), found once: looking for it reads the whole
 * model. One remembered for each door. */
static void FindDoorWall(VoxelDoor *door, const VoxelMapInstance *inst, unsigned which)
{
    static int lastLayout[VOXEL_DOORS] = { -1, -1 }, lastX[VOXEL_DOORS], lastY[VOXEL_DOORS];
    static bool lastUpright[VOXEL_DOORS];
    static float lastZ[VOXEL_DOORS];

    if (lastLayout[which] != inst->layoutId || lastX[which] != door->x || lastY[which] != door->y)
    {
        lastLayout[which] = inst->layoutId;
        lastX[which] = door->x;
        lastY[which] = door->y;
        lastZ[which] = (float)door->y + 1.0f;
        lastUpright[which] = VoxelBuildings_CellAt(inst, door->x, door->y, NULL, NULL);
        if (lastUpright[which])
            VoxelBuildings_DoorWall(inst, door->x, door->y, &lastZ[which]);
    }
    door->upright = lastUpright[which];
    door->z = lastZ[which];
}

/*
 * The doors showing a frame, and the frame in the atlas's door slot, decoded
 * again only when it is another: the frame's tiles, the door's palettes or
 * the map's. Its colours are the tilesets' own, as the atlas the walls were
 * drawn from has them (voxel_atlas.c): index 0 is the backdrop, opaque, as
 * the GBA shows it under the door's tiles.
 */
static void FindDoors(VoxelDoor doors[VOXEL_DOORS])
{
    static const u8 *lastTiles, *lastPalettes;
    static const uint16_t *lastPrimary, *lastSecondary;
    static int lastWidth;
    const VoxelMapInstance *inst;
    const uint16_t *primary, *secondary;
    const u8 *tiles, *palettes;
    s16 x, y;
    u8 width;

    for (unsigned d = 0; d < VOXEL_DOORS; ++d)
        doors[d].on = false;
    if (VoxelWorld_InstanceCount() == 0 || !PortDoor_Get(&x, &y, &width, &tiles, &palettes))
        return;
    inst = VoxelWorld_Instance(0);
    primary = Voxel_ResolvePalettes(inst->primaryTileset);
    secondary = Voxel_ResolvePalettes(inst->secondaryTileset);
    if (primary == NULL || secondary == NULL)
        return;
    for (unsigned d = 0; d < VOXEL_DOORS; ++d)
    {
        if (d > 0 && !PortDoor_GetTwin(&x, &y))
            break;
        doors[d].on = true;
        doors[d].x = x - MAP_OFFSET + inst->originX;
        doors[d].y = y - MAP_OFFSET + inst->originY;
        doors[d].width = width;
        FindDoorWall(&doors[d], inst, d);
    }
    if (!sDoorStale && tiles == lastTiles && palettes == lastPalettes && primary == lastPrimary
     && secondary == lastSecondary && width == lastWidth)
        return;
    sDoorStale = false;
    lastTiles = tiles;
    lastPalettes = palettes;
    lastPrimary = primary;
    lastSecondary = secondary;
    lastWidth = width;
    /* SPRITE FILTER: one texel into the cell, bled, as a slot's picture
     * (DecodeSlotSmooth); the ring round it is all the cell's own. */
    sDoorGutter = sSmooth ? 1u : 0u;
    sOwed |= 1u << VOXEL_DOOR_SLOT;
}

/* The door's frame into the atlas: asked for again, as what it is read from
 * may have moved since FindDoors. */
static void DecodeDoor(uint16_t *atlas)
{
    const VoxelMapInstance *inst;
    const uint16_t *primary, *secondary;
    const u8 *tiles, *palettes;
    unsigned baseX = (VOXEL_DOOR_SLOT % VOXEL_SPRITE_COLUMNS) * VOXEL_SPRITE_SLOT_DIM;
    unsigned baseY = (VOXEL_DOOR_SLOT / VOXEL_SPRITE_COLUMNS) * VOXEL_SPRITE_SLOT_DIM;
    s16 x, y;
    u8 width;

    sDoorStale = true;
    if (VoxelWorld_InstanceCount() == 0 || !PortDoor_Get(&x, &y, &width, &tiles, &palettes))
        return;
    inst = VoxelWorld_Instance(0);
    primary = Voxel_ResolvePalettes(inst->primaryTileset);
    secondary = Voxel_ResolvePalettes(inst->secondaryTileset);
    if (primary == NULL || secondary == NULL)
        return;
    sDoorStale = false;
    if (sSmooth)
        SmoothCellClear(VOXEL_DOOR_ROWS + 8u);
    for (unsigned py = 0; py < VOXEL_DOOR_ROWS; ++py)
        for (unsigned px = 0; px < 32u; ++px)
        {
            uint16_t texel = 0;

            if (px < width * 16u)
            {
                unsigned palette, index = VoxelSlots_DoorPixel(tiles, palettes, px, py, &palette);
                uint16_t bgr15 = index == 0 ? primary[0]
                               : palette < NUM_PALS_IN_PRIMARY ? primary[palette * 16u + index]
                               : secondary[palette * 16u + index];

                texel = VoxelGrade_RGBA5551(bgr15);
            }
            if (sSmooth)
                sSmoothCell[(py + 1u) * VOXEL_SPRITE_SLOT_DIM + px + 1u] = texel;
            else
                atlas[CtrVideo_Texel(baseX + px, baseY + py, VOXEL_SPRITE_ATLAS_W)] = texel;
        }
    if (sSmooth)
    {
        VoxelSlots_Bleed(sSmoothCell, VOXEL_SPRITE_SLOT_DIM, (width * 16u < 32u ? width * 16u : 32u) + 2u,
                         VOXEL_DOOR_ROWS + 2u);
        SmoothCellToAtlas(atlas, baseX, baseY, 32u + 8u, VOXEL_DOOR_ROWS + 8u);
    }
}

/* In a doorway's column: 0 through it, up to 1 a little way before it. */
static float DoorLight(const VoxelDoor doors[VOXEL_DOORS], float cx, float cz)
{
    float light = 1.0f;

    for (unsigned d = 0; d < VOXEL_DOORS; ++d)
    {
        const VoxelDoor *door = &doors[d];
        float t;

        if (!door->on || cx < (float)door->x || cx >= (float)(door->x + door->width)
         || cz < (float)door->y || cz >= door->z + VOXEL_DOOR_DEPTH + VOXEL_DOOR_DUSK)
            continue;
        if (cz <= door->z + VOXEL_DOOR_DEPTH)
            return 0.0f;
        t = (cz - door->z - VOXEL_DOOR_DEPTH) / VOXEL_DOOR_DUSK;
        t = VOXEL_DOOR_DARK + (1.0f - VOXEL_DOOR_DARK) * t;
        if (t < light)
            light = t;
    }
    return light;
}

/* The light a face of the door's turned (nx, ny, nz) gets: the sun's facing
 * outdoors, as the model's own faces (VoxelLighting_ModelShade). */
static float DoorShade(float nx, float ny, float nz)
{
#if CTR_VOXEL_LIGHTING
    if (!VoxelWorld_Instance(0)->indoor)
        return VoxelLighting_Face(nx, ny, nz);
#endif
    (void)nx;
    (void)ny;
    (void)nz;
    return 1.0f;
}

/* The rows of the door's drawing from `from` to `to` (world tiles), where
 * the 45-degree rule puts them against a wall at `wall`. */
static void EmitDoorRows(VoxelBuilder *builder, const VoxelDoor *door, float wall,
                         float from, float to, float shade)
{
    unsigned baseX = (VOXEL_DOOR_SLOT % VOXEL_SPRITE_COLUMNS) * VOXEL_SPRITE_SLOT_DIM + sDoorGutter;
    unsigned baseY = (VOXEL_DOOR_SLOT / VOXEL_SPRITE_COLUMNS) * VOXEL_SPRITE_SLOT_DIM + sDoorGutter;
    float u0 = baseX / (float)VOXEL_SPRITE_ATLAS_W;
    float u1 = (baseX + (unsigned)door->width * 16u) / (float)VOXEL_SPRITE_ATLAS_W;
    float top = (float)door->y - 1.0f;
    float v0 = 1.0f - (baseY + (from - top) * 16.0f) / (float)VOXEL_SPRITE_ATLAS_H;
    float v1 = 1.0f - (baseY + (to - top) * 16.0f) / (float)VOXEL_SPRITE_ATLAS_H;
    float x0 = (float)door->x, x1 = (float)(door->x + door->width);
    float cx = (float)door->x + door->width * 0.5f;
    float lift = VoxelRelief_LiftAt(cx, (float)door->y + 0.5f);
    float shift = VoxelRelief_ShiftAt(cx, (float)door->y + 0.5f);
    float h0, h1, z0, z1;

    VoxelSlots_DoorRow(from, wall, &h0, &z0);
    VoxelSlots_DoorRow(to, wall, &h1, &z1);
    /* Up the wall, just in front of it; on the ground, just over it. */
    if (h0 > 0.0f)
    {
        z0 += VOXEL_DOOR_DEPTH;
        z1 += VOXEL_DOOR_DEPTH;
    }
    else
        lift += VOXEL_DECAL_LIFT + 0.01f;
    VoxelBuilder_Quad(builder,
        &(VoxelVertex){x0, lift + h1, z1 + shift, u0, v1, shade},
        &(VoxelVertex){x1, lift + h1, z1 + shift, u1, v1, shade},
        &(VoxelVertex){x1, lift + h0, z0 + shift, u1, v0, shade},
        &(VoxelVertex){x0, lift + h0, z0 + shift, u0, v0, shade});
}

static void EmitDoor(VoxelBuilder *builder, const VoxelDoor *door)
{
    /* The drawing's rows: the metatile over the door's, then the door's. */
    float top = (float)door->y - 1.0f, bottom = (float)door->y + 1.0f;
    /* A door drawn flat has no wall: all of it lies on the ground. */
    float wall = door->upright ? door->z : top;
    float split = wall < top ? top : wall > bottom ? bottom : wall;

    if (!door->on)
        return;
    if (split > top)
        EmitDoorRows(builder, door, wall, top, split, DoorShade(0.0f, 0.0f, 1.0f));
    if (split < bottom)
        EmitDoorRows(builder, door, wall, split, bottom, DoorShade(0.0f, 1.0f, 0.0f));
}

#if CTR_VOXEL_LIGHTING
/*
 * The billboard's own picture laid on the ground along the sun: the feet stay
 * where they are and every row of the sprite slides away from the sun by its
 * height, which is exactly where the fixed sun would put the shadow of a flat
 * card standing there. Same texture and texels as the sprite, so it walks,
 * turns and animates with it; one quad per object and no clipping work.
 *
 * The strength goes out in `shade`, which the shadow pass reads as alpha
 * (ctr_voxel.c). An object already in the scenery's shadow has no sun to
 * cast with, so its shadow fades out with the light it receives.
 */
#define VOXEL_CAST_SHADOW_ALPHA 0.36f
#define VOXEL_CAST_SHADOW_LIFT 0.03f    /* over decals (0.02) */
#define VOXEL_CAST_SHADOW_LIT 0.70f     /* sample at or below: no sun */

/*
 * How much of its shadow an object casts for the light it gets (`light`, the
 * scenery's sample at its feet): none at or below the light of what the sun
 * does not reach, all of it in full light. That light is VOXEL_CAST_SHADOW_LIT
 * under the full sun (LOW's ambient), and higher under a weaker one
 * (VoxelLighting_Ambient): under the moon a sprite standing in a house's
 * shadow casts none on top of it.
 */
static float CastShadowStrength(float light)
{
    float lit = VoxelLighting_Ambient();

    if (lit < VOXEL_CAST_SHADOW_LIT)
        lit = VOXEL_CAST_SHADOW_LIT;
    if (lit > 0.999f)
        return 0.0f;
    return (light - lit) / (1.0f - lit);
}

/*
 * How much of the shadow each end of it casts - the feet and the tip - for
 * the ground it falls on. On LOW from the scenery's shadow there, as the
 * bake has it (VoxelLighting_LitAlone: the same rays as the ground's, crowns
 * and all, at the ground and not at a point over it, so a sprite at the
 * foot of a wall and one at the far edge of its shadow read alike): an end
 * in the scenery's shadow casts nothing, one in the light all of it, and the
 * quad fades between them where its two ends differ. Two rays a moving
 * sprite a frame (the sample cache and the slot keep them: none standing
 * still). On HIGH the shadow map decides, pixel by pixel (the cast shadows
 * go into its term by MIN, ctr_voxel.c): both ends are the sprite's own
 * light's, as they always were.
 */
#define VOXEL_CAST_GROUND_OVER 0.02f   /* the ground's sample, this far over it */

typedef struct
{
    uint32_t epoch, key[5];
    float feet, tip;
} CastMemo;
static CastMemo sCastMemo[VOXEL_SPRITE_SLOTS];

static float CastGroundLit(float x, float z, float deck)
{
    float lift = VoxelRelief_LiftAt(x, z), shift = VoxelRelief_ShiftAt(x, z);

    /* (where the sun finds it, as PlaceCompute's point: VoxelBuilder_SunZ) */
    return VoxelLighting_LitAlone(x, lift + deck + VOXEL_CAST_GROUND_OVER,
                                  z + shift + VoxelRelief_Lean() * lift + deck);
}

static void CastShadowEnds(unsigned slot, float fx, float fz, float tx, float tz, float deck,
                           float light, float *feet, float *tip)
{
    CastMemo *memo;
    uint32_t key[5] = { FloatBits(fx), FloatBits(fz), FloatBits(tx), FloatBits(tz), FloatBits(deck) };

    if (VoxelLighting_Quality() == VOXEL_SHADOWS_HIGH || slot >= VOXEL_SPRITE_SLOTS)
    {
        *feet = *tip = CastShadowStrength(light);
        return;
    }
    memo = &sCastMemo[slot];
    if ((!sMemoOn || memo->epoch != sMemoEpoch || memcmp(memo->key, key, sizeof(key)) != 0)
     && !MemoKeptLate(memo->epoch))
    {
        memo->feet = CastShadowStrength(CastGroundLit(fx, fz, deck));
        memo->tip = tx == fx && tz == fz ? memo->feet : CastShadowStrength(CastGroundLit(tx, tz, deck));
        memo->epoch = sMemoEpoch;
        memcpy(memo->key, key, sizeof(key));
    }
    *feet = memo->feet;
    *tip = memo->tip;
}

/* The ground under the four corners of a cast shadow: heights, then depths
 * (the slot keeps them with the corners and the deck they were found for). */
typedef struct
{
    uint32_t epoch, key[7];
    float ground[8];
} ShadowMemo;
/* By slot, like the point and push memos: a visible wild Pokemon casts one
 * from an effect slot, past the object events'. */
static ShadowMemo sShadowMemo[VOXEL_SPRITE_SLOTS];

static void ShadowGroundCompute(float ax, float az, float bx, float bz, float sx, float sz,
                                float deck, float ground[8])
{
    /* Each corner on the ground under it: at a face's foot the ground under
     * the shadow's far end is not the ground under the feet. */
    /* On a deck, on the deck: as high, and as far south (the 45-degree
     * rule, as the walker). */
    ground[0] = VoxelRelief_LiftAt(ax, az) + VOXEL_CAST_SHADOW_LIFT + deck;
    ground[1] = VoxelRelief_LiftAt(bx, bz) + VOXEL_CAST_SHADOW_LIFT + deck;
    ground[2] = VoxelRelief_LiftAt(bx + sx, bz + sz) + VOXEL_CAST_SHADOW_LIFT + deck;
    ground[3] = VoxelRelief_LiftAt(ax + sx, az + sz) + VOXEL_CAST_SHADOW_LIFT + deck;
    ground[4] = VoxelRelief_ShiftAt(ax, az) + DeckShift(deck);
    ground[5] = VoxelRelief_ShiftAt(bx, bz) + DeckShift(deck);
    ground[6] = VoxelRelief_ShiftAt(bx + sx, bz + sz) + DeckShift(deck);
    ground[7] = VoxelRelief_ShiftAt(ax + sx, az + sz) + DeckShift(deck);
}

static void ShadowGroundAt(unsigned slot, float ax, float az, float bx, float bz, float sx, float sz,
                           float deck, float ground[8])
{
    ShadowMemo *memo = &sShadowMemo[slot];
    uint32_t key[7] = { FloatBits(ax), FloatBits(az), FloatBits(bx), FloatBits(bz),
                        FloatBits(sx), FloatBits(sz), FloatBits(deck) };

    if (sMemoOn && memo->epoch == sMemoEpoch && memcmp(memo->key, key, sizeof(key)) == 0)
    {
        memcpy(ground, memo->ground, sizeof(memo->ground));
#ifdef CTR_VOXEL_CARD_AUDIT
        {
            float fresh[8];

            ShadowGroundCompute(ax, az, bx, bz, sx, sz, deck, fresh);
            AuditCompare("shadow", slot, ground, fresh, 8);
        }
#endif
        return;
    }
    if (MemoKeptLate(memo->epoch))
    {
        memcpy(ground, memo->ground, sizeof(memo->ground));
        return;
    }
    ShadowGroundCompute(ax, az, bx, bz, sx, sz, deck, ground);
    if (sMemoOn)
    {
        memo->epoch = sMemoEpoch;
        memcpy(memo->key, key, sizeof(key));
        memcpy(memo->ground, ground, sizeof(memo->ground));
    }
}

static void EmitCastShadow(VoxelBuilder *shadows, const VoxelSpriteSlot *slot, unsigned index,
                           float worldX, float worldZ, float rightX, float rightZ, float stretch,
                           float light, float lift, float deck, float scale)
{
    if (gVoxelSun.strength == 0.0f)
        return;
    unsigned baseX = SlotX(slot, index), baseY = SlotY(slot, index);
    /* The rows the card shows (VisibleRows), from the feet: they meet their
     * own shadow. */
    int rows = VisibleRows(slot);
    SlotEdges edge = SlotEdgesOf(slot, rows);
    float u0 = (baseX + edge.left) / (float)VOXEL_SPRITE_ATLAS_W;
    float u1 = (baseX + slot->atlasWidth * SlotTexelScale(slot) - edge.right) / (float)VOXEL_SPRITE_ATLAS_W;
    float v0 = 1.0f - (baseY + edge.top) / (float)VOXEL_SPRITE_ATLAS_H;
    float v1 = 1.0f - (baseY + rows * SlotTexelScale(slot) - edge.bottom) / (float)VOXEL_SPRITE_ATLAS_H;
    /* The card's size, scale and all (EmitBillboard): a Pokemon growing in
     * casts the shadow of the size it is. */
    float halfW = slot->width / VOXEL_PIXELS_PER_TILE * 0.5f * scale;
    float height = rows / VOXEL_PIXELS_PER_TILE * stretch * scale;
    /* Off the ground by `lift` (riding), the feet's shadow falls that much
     * further along the sun. */
    float cx = worldX + 0.5f + VOXEL_SUN_DX * lift, cz = worldZ + 0.5f + VOXEL_SUN_DZ * lift;
    float ax = cx - rightX * halfW, az = cz - rightZ * halfW;
    float bx = cx + rightX * halfW, bz = cz + rightZ * halfW;
    float sx = VOXEL_SUN_DX * height, sz = VOXEL_SUN_DZ * height;
    float strength, tip;
    float ground[8];

    CastShadowEnds(index, cx, cz, cx + sx, cz + sz, deck, light, &strength, &tip);
    /* Too much in shade for a sun to cast with: nothing to look the ground
     * up for. */
    if (strength <= 0.0f && tip <= 0.0f)
        return;
    strength = strength < 0.0f ? 0.0f : strength > 1.0f ? 1.0f : strength;
    tip = tip < 0.0f ? 0.0f : tip > 1.0f ? 1.0f : tip;
    strength *= VOXEL_CAST_SHADOW_ALPHA * gVoxelSun.strength;
    tip *= VOXEL_CAST_SHADOW_ALPHA * gVoxelSun.strength;
    ShadowGroundAt(index, ax, az, bx, bz, sx, sz, deck, ground);
    float ya = ground[0], yb = ground[1], yc = ground[2], yd = ground[3];
    float za = ground[4], zb = ground[5], zc = ground[6], zd = ground[7];

    VoxelBuilder_Quad(shadows,
        &(VoxelVertex){ax,      ya, az + za,      u0, v1, strength},
        &(VoxelVertex){bx,      yb, bz + zb,      u1, v1, strength},
        &(VoxelVertex){bx + sx, yc, bz + sz + zc, u1, v0, tip},
        &(VoxelVertex){ax + sx, yd, az + sz + zd, u0, v0, tip});
}

/*
 * The shadow of something lying flat a little over the ground - the surf mon
 * on the water: its own picture again on the ground, moved along the sun by
 * how high it is. Mostly under it, it shows as a dark rim on the far side,
 * which is what sets it on the water.
 */
static void EmitDecalShadow(VoxelBuilder *shadows, const VoxelSpriteSlot *slot, unsigned index,
                            float cx, float cz, float height, float deck, float light)
{
    if (gVoxelSun.strength == 0.0f)
        return;
    unsigned baseX = SlotX(slot, index), baseY = SlotY(slot, index);
    SlotEdges edge = SlotEdgesOf(slot, slot->height);
    float u0 = (baseX + edge.left) / (float)VOXEL_SPRITE_ATLAS_W;
    float u1 = (baseX + slot->atlasWidth * SlotTexelScale(slot) - edge.right) / (float)VOXEL_SPRITE_ATLAS_W;
    float v0 = 1.0f - (baseY + edge.top) / (float)VOXEL_SPRITE_ATLAS_H;
    float v1 = 1.0f - (baseY + slot->height * SlotTexelScale(slot) - edge.bottom) / (float)VOXEL_SPRITE_ATLAS_H;
    float halfW = slot->width / VOXEL_PIXELS_PER_TILE * 0.5f;
    float halfH = slot->height / VOXEL_PIXELS_PER_TILE * 0.5f;
    float x = cx + VOXEL_SUN_DX * height, z0 = cz + VOXEL_SUN_DZ * height;
    float y = VoxelRelief_LiftAt(x, z0) + VOXEL_CAST_SHADOW_LIFT + deck;
    float z = z0 + VoxelRelief_ShiftAt(x, z0) + DeckShift(deck);
    float strength, tip;

    /* (one end: where it falls, the quad round it) */
    CastShadowEnds(index, x, z0, x, z0, deck, light, &strength, &tip);
    (void)tip;

    if (strength <= 0.0f)
        return;
    if (strength > 1.0f)
        strength = 1.0f;
    strength *= VOXEL_CAST_SHADOW_ALPHA * gVoxelSun.strength;
    VoxelBuilder_Quad(shadows,
        &(VoxelVertex){x - halfW, y, z + halfH, u0, v1, strength},
        &(VoxelVertex){x + halfW, y, z + halfH, u1, v1, strength},
        &(VoxelVertex){x + halfW, y, z - halfH, u1, v0, strength},
        &(VoxelVertex){x - halfW, y, z - halfH, u0, v0, strength});
}
#endif

/* Require every map cell under the actual, relief-shifted quad to be
 * reflective. Checking only the first south cell let a long reflection spill
 * across shorelines into grass. The small AABB is conservative when yawed. */
static bool IsReflectiveFootprint(float ax, float az, float bx, float bz, float length)
{
    float minX = fminf(ax, bx), maxX = fmaxf(ax, bx);
    float minZ = fminf(az, bz), maxZ = fmaxf(az, bz) + length;
    int firstX = (int)floorf(minX + 0.0001f);
    int lastX = (int)floorf(maxX - 0.0001f);
    int firstZ = (int)floorf(minZ + 0.0001f);
    int lastZ = (int)floorf(maxZ - 0.0001f);

    for (int z = firstZ; z <= lastZ; ++z)
    {
        for (int x = firstX; x <= lastX; ++x)
        {
            if (!VoxelWorld_IsVisibleReflectiveSurface(x, z))
                return false;
        }
    }
    return true;
}

/* What a reflection finds under its card: the ground's depth and height at
 * its near edge and how far the water runs under each strip, kept with the
 * inputs they were found for. */
typedef struct
{
    uint32_t epoch, key[6];
    float shift, y, lengths[VOXEL_REFLECTION_STRIPS];
} ReflectionMemo;
static ReflectionMemo sReflectionMemo[OBJECT_EVENTS_COUNT];

static void ReflectionGroundCompute(float cx, float nearZ, float rightX, float rightZ, float halfW,
                                    float fullLength, float *shift, float *y, float *lengths)
{
    const unsigned strips = VOXEL_REFLECTION_STRIPS;

    *shift = VoxelRelief_ShiftAt(cx, nearZ + 0.5f);
    *y = VoxelRelief_LiftAt(cx, nearZ + 0.5f) + 0.035f;
    for (unsigned s = 0; s < strips; ++s)
    {
        /* across the card: t = 0 at its left edge (u0), 1 at its right (u1) */
        float a = halfW * (2.0f * s / strips - 1.0f), b = halfW * (2.0f * (s + 1) / strips - 1.0f);
        /* (the water under it by its cells, not where they are drawn) */
        float ax = cx + rightX * a, az = nearZ + rightZ * a;
        float bx = cx + rightX * b, bz = nearZ + rightZ * b;

        lengths[s] = 0.0f;
        for (float next = 0.25f; next <= fullLength + 0.0001f; next += 0.25f)
        {
            if (!IsReflectiveFootprint(ax, az, bx, bz, next))
                break;
            lengths[s] = next;
        }
    }
}

static void ReflectionGroundAt(unsigned slot, float cx, float nearZ, float rightX, float rightZ,
                               float halfW, float fullLength, float *shift, float *y, float *lengths)
{
    ReflectionMemo *memo = &sReflectionMemo[slot];
    uint32_t key[6] = { FloatBits(cx), FloatBits(nearZ), FloatBits(rightX), FloatBits(rightZ),
                        FloatBits(halfW), FloatBits(fullLength) };

    if (sMemoOn && memo->epoch == sMemoEpoch && memcmp(memo->key, key, sizeof(key)) == 0)
    {
        *shift = memo->shift;
        *y = memo->y;
        memcpy(lengths, memo->lengths, sizeof(memo->lengths));
#ifdef CTR_VOXEL_CARD_AUDIT
        {
            float kept[2 + VOXEL_REFLECTION_STRIPS], fresh[2 + VOXEL_REFLECTION_STRIPS];

            kept[0] = memo->shift;
            kept[1] = memo->y;
            memcpy(&kept[2], memo->lengths, sizeof(memo->lengths));
            ReflectionGroundCompute(cx, nearZ, rightX, rightZ, halfW, fullLength,
                                    &fresh[0], &fresh[1], &fresh[2]);
            AuditCompare("reflection", slot, kept, fresh, 2 + VOXEL_REFLECTION_STRIPS);
        }
#endif
        return;
    }
    if (MemoKeptLate(memo->epoch))
    {
        *shift = memo->shift;
        *y = memo->y;
        memcpy(lengths, memo->lengths, sizeof(memo->lengths));
        return;
    }
    ReflectionGroundCompute(cx, nearZ, rightX, rightZ, halfW, fullLength, shift, y, lengths);
    if (sMemoOn)
    {
        memo->epoch = sMemoEpoch;
        memcpy(memo->key, key, sizeof(key));
        memo->shift = *shift;
        memo->y = *y;
        memcpy(memo->lengths, lengths, sizeof(memo->lengths));
    }
}

/* A reflected object's quad. Grow only through cells that the world marks as
 * water or ice; the original ground effect merely says water is nearby. It is
 * cut across the card in VOXEL_REFLECTION_STRIPS strips, each grown over the
 * water under it alone: a step onto a one-tile puddle has the reflection come
 * in with the walker, as the GBA's shows through the water's own pixels,
 * instead of none until the card is wholly over the puddle and then all of it
 * at once. Neighbouring strips of one length are one quad. */
static void EmitReflection(VoxelBuilder *reflections, const VoxelSpriteSlot *slot,
                           unsigned index, float worldX, float worldZ,
                           float rightX, float rightZ, float stretch)
{
    unsigned baseX = SlotX(slot, index), baseY = SlotY(slot, index);
    SlotEdges edge = SlotEdgesOf(slot, slot->height);
    float u0 = (baseX + edge.left) / (float)VOXEL_SPRITE_ATLAS_W;
    float u1 = (baseX + slot->atlasWidth * SlotTexelScale(slot) - edge.right) / (float)VOXEL_SPRITE_ATLAS_W;
    float v0 = 1.0f - (baseY + edge.top) / (float)VOXEL_SPRITE_ATLAS_H;
    float v1 = 1.0f - (baseY + slot->height * SlotTexelScale(slot) - edge.bottom) / (float)VOXEL_SPRITE_ATLAS_H;
    float halfW = slot->width / VOXEL_PIXELS_PER_TILE * 0.5f;
    float cardLength = slot->height / VOXEL_PIXELS_PER_TILE * stretch;
    float fullLength = cardLength;
    float lengths[VOXEL_REFLECTION_STRIPS];
    float cx = worldX + 0.5f, nearZ = worldZ + 1.0f;
    float shift, y;
    const unsigned strips = VOXEL_REFLECTION_STRIPS;

    if (fullLength > 1.75f) fullLength = 1.75f;
    ReflectionGroundAt(index, cx, nearZ, rightX, rightZ, halfW, fullLength, &shift, &y, lengths);
    for (unsigned s = 0, e; s < strips; s = e)
    {
        float length = lengths[s];

        for (e = s + 1; e < strips && lengths[e] == length; ++e)
            ;
        if (length < 0.25f)
            continue;
        float t0 = (float)s / strips, t1 = (float)e / strips;
        float a = halfW * (2.0f * t0 - 1.0f), b = halfW * (2.0f * t1 - 1.0f);
        float ax = cx + rightX * a, az = nearZ + rightZ * a + shift;
        float bx = cx + rightX * b, bz = nearZ + rightZ * b + shift;
        float ua = u0 + (u1 - u0) * t0, ub = u0 + (u1 - u0) * t1;
        float vFar = v1 + (v0 - v1) * (length / cardLength);

        VoxelBuilder_Quad(reflections,
            &(VoxelVertex){ax, y, az, ua, v1, 1.0f},
            &(VoxelVertex){bx, y, bz, ub, v1, 1.0f},
            &(VoxelVertex){bx, y, bz + length, ub, vFar, 1.0f},
            &(VoxelVertex){ax, y, az + length, ua, vFar, 1.0f});
    }
}

/* The part of a cloud whose corner is (left, top) over the world's rectangle
 * (x0, z0)-(x1, z1), on the water at height y. */
static void EmitCloudPiece(VoxelBuilder *reflections, const VoxelSpriteSlot *slot, unsigned index,
                           float left, float top, float x0, float z0, float x1, float z1,
                           float y, float shift)
{
    unsigned baseX = SlotX(slot, index), baseY = SlotY(slot, index);
    SlotEdges edge = SlotEdgesOf(slot, slot->height);
    float width = slot->width / VOXEL_PIXELS_PER_TILE, height = slot->height / VOXEL_PIXELS_PER_TILE;
    float u0, u1, v0, v1;

    x0 = fmaxf(x0, left);
    x1 = fminf(x1, left + width);
    z0 = fmaxf(z0, top);
    z1 = fminf(z1, top + height);
    if (x1 <= x0 || z1 <= z0)
        return;
    u0 = (baseX + edge.left + (slot->atlasWidth * SlotTexelScale(slot) - edge.left - edge.right) * (x0 - left) / width)
       / (float)VOXEL_SPRITE_ATLAS_W;
    u1 = (baseX + edge.left + (slot->atlasWidth * SlotTexelScale(slot) - edge.left - edge.right) * (x1 - left) / width)
       / (float)VOXEL_SPRITE_ATLAS_W;
    v0 = 1.0f - (baseY + edge.top + (slot->height * SlotTexelScale(slot) - edge.top - edge.bottom) * (z0 - top) / height)
              / (float)VOXEL_SPRITE_ATLAS_H;
    v1 = 1.0f - (baseY + edge.top + (slot->height * SlotTexelScale(slot) - edge.top - edge.bottom) * (z1 - top) / height)
              / (float)VOXEL_SPRITE_ATLAS_H;
    VoxelBuilder_Quad(reflections,
        &(VoxelVertex){x0, y, z0 + shift, u0, v0, 1.0f},
        &(VoxelVertex){x1, y, z0 + shift, u1, v0, 1.0f},
        &(VoxelVertex){x1, y, z1 + shift, u1, v1, 1.0f},
        &(VoxelVertex){x0, y, z1 + shift, u0, v1, 1.0f});
}

/*
 * A cloud of WEATHER_SUNNY_CLOUDS. The GBA draws it under the ground's
 * layer, so it shows only through the water, drifting over it: here it lies
 * on the water's cells alone, with the reflections, and in each only where
 * the GBA shows it (VoxelWorld_UnderGroundMask): not over a pond's grassy
 * rim or a puddle's corners. Rows alike are one band, each run of pixels in
 * it a quad. (left, top): its north-west corner in the world.
 */
static void EmitCloud(VoxelBuilder *reflections, const VoxelSpriteSlot *slot, unsigned index,
                      float left, float top)
{
    float right = left + slot->width / VOXEL_PIXELS_PER_TILE;
    float bottom = top + slot->height / VOXEL_PIXELS_PER_TILE;

    for (int z = (int)floorf(top); z < (int)ceilf(bottom); ++z)
        for (int x = (int)floorf(left); x < (int)ceilf(right); ++x)
        {
            uint16_t rows[16];
            float y, shift;

            if (!VoxelWorld_IsVisibleReflectiveSurface(x, z))
                continue;
            y = VoxelRelief_LiftAt((float)x + 0.5f, (float)z + 0.5f) + 0.035f;
            shift = VoxelRelief_ShiftAt((float)x + 0.5f, (float)z + 0.5f);
            if (!VoxelWorld_UnderGroundMask(x, z, rows))
            {
                EmitCloudPiece(reflections, slot, index, left, top,
                               (float)x, (float)z, (float)x + 1.0f, (float)z + 1.0f, y, shift);
                continue;
            }
            for (unsigned r0 = 0, r1; r0 < 16; r0 = r1)
            {
                uint16_t mask = rows[r0];

                for (r1 = r0 + 1; r1 < 16 && rows[r1] == mask; ++r1)
                    ;
                for (unsigned a = 0, b; a < 16; a = b)
                {
                    if (!(mask & (1u << a)))
                    {
                        b = a + 1;
                        continue;
                    }
                    for (b = a + 1; b < 16 && (mask & (1u << b)); ++b)
                        ;
                    EmitCloudPiece(reflections, slot, index, left, top,
                                   x + a / 16.0f, z + r0 / 16.0f, x + b / 16.0f, z + r1 / 16.0f, y, shift);
                }
            }
        }
}

/*
 * The clouds drift west for ever (UpdateCloudSprite), far off the map: the
 * GBA shows them because a sprite's place on the screen wraps, every 512
 * pixels across and 256 down. So a cloud is a lattice on the map, 32 cells
 * across by 16 down, laid wherever it meets the camera's view (wider and
 * deeper to the north than the GBA's screen).
 */
#define VOXEL_CLOUD_PERIOD_X 32.0f
#define VOXEL_CLOUD_PERIOD_Z 16.0f

static void EmitClouds(VoxelBuilder *reflections, const VoxelSpriteSlot *slot, unsigned index,
                       const VoxelCamera *camera, float left, float top)
{
    float width = slot->width / VOXEL_PIXELS_PER_TILE, height = slot->height / VOXEL_PIXELS_PER_TILE;
    float minX = camera->targetX - 16.0f, maxX = camera->targetX + 16.0f;
    float minZ = camera->targetZ - 20.0f, maxZ = camera->targetZ + 10.0f;

    left -= VOXEL_CLOUD_PERIOD_X * floorf((left + width - minX) / VOXEL_CLOUD_PERIOD_X);
    top -= VOXEL_CLOUD_PERIOD_Z * floorf((top + height - minZ) / VOXEL_CLOUD_PERIOD_Z);
    for (float z = top; z < maxZ; z += VOXEL_CLOUD_PERIOD_Z)
        for (float x = left; x < maxX; x += VOXEL_CLOUD_PERIOD_X)
            EmitCloud(reflections, slot, index, x, z);
}

/* ── Field effects ──────────────────────────────────────────────────────── */

/*
 * Every other sprite on the map: the Pokémon the player surfs on, grass
 * shaking under a step, a trainer's "!", splashes, sand piles. The GBA draws
 * them over the map at a screen position; here each one is a card like the
 * objects' own, in an atlas slot no object event is using.
 *
 * One drawn over an object belongs to it (the surf mon, the grass, the icon
 * over a head) and stands in that object's place, moved from it by as much as
 * on the GBA screen, just in front of it or just behind it as the GBA orders
 * the two. One drawn behind the object and below its feet is what the object
 * rides - the surf mon - and lifts it: the rider sits on it as on the GBA, and
 * the mon floats on the water instead of sinking under it. A sprite on its own
 * stands where its feet are drawn, placed from the player; a mark on the
 * ground lies on it (EmitDecal).
 *
 * Not here: object shadows and reflections, which this renderer draws its own
 * way; the weather, drawn over the view (ComposeVoxelOverlay); and sprites
 * placed on the screen rather than on the map (the mon shown for a field
 * move, the bird of Fly and its rider), drawn over the view too.
 */
bool8 CtrSprite_IsVoxelWeather(const struct Sprite *sprite);   /* sprite.c */
bool8 CtrSprite_IsVoxelCloud(const struct Sprite *sprite);     /* sprite.c */

#define VOXEL_EFFECTS_MAX VOXEL_SPRITE_SLOTS
/* How far an effect card sits in front of or behind the object it belongs to. */
#define VOXEL_EFFECT_DEPTH 0.04f
/* The surf mon lies on the water (the GBA draws it from above, an oval) and
 * its rider sits on its back this much over it, tiles. */
#define VOXEL_SURF_SEAT 0.04f
/* How high the mon's back stands over the water, for its shadow, tiles. */
#define VOXEL_SURF_BODY 0.12f

typedef struct
{
    bool drawn;
    float worldX, worldZ;    /* the tile, world */
    int screenX;             /* GBA screen: centre, */
    int top, base, feet;     /* top edge, bottom edge, feet (no y2) */
    const struct Sprite *sprite;
    float rise;              /* onto what it rides */
    float deck;              /* up on a bridge's deck, tiles */
    float shade;
    bool outdoor;            /* casts a shadow */
    float keystone;          /* its share of the keystone, once found this frame (EmitBillboard), else -1 */
} VoxelObjectCard;

typedef struct
{
    const struct Sprite *sprite;
    unsigned slot;
    int owner;               /* object index, or -1 */
    bool front, decal, tile;
    bool surf;               /* the surf mon: lying on the water, ridden */
    bool cloud;              /* a cloud, laid on the water (EmitCloud) */
    bool gate;               /* a rotating gate, turned on the ground (EmitTurnedDecal) */
    bool flyShadow;          /* Fly's Pokemon's shadow: its picture cast on its tile's ground */
    bool casts;              /* a creature standing on the ground (a visible wild Pokemon): casts a shadow */
    bool swims;              /* one of those half sunk in the water (VisibleWild_IsSwimmer) */
} VoxelEffectCard;

/* What footPadImages points at for a slot whose effect has had its feet
 * measured (VoxelEntities_Emit): an effect has no picture table of its own. */
static const struct SpriteFrameImage sFootMeasured = { 0 };

static bool IsTemplate(const struct SpriteTemplate *template, unsigned first, unsigned last)
{
    for (unsigned i = first; i <= last; ++i)
        if (template == gFieldEffectObjectTemplatePointers[i])
            return true;
    return false;
}

/* Grass that rustles where it was stepped on keeps that tile in its data
 * (field_effect_helpers.c: sX, sY) and stays there while its object walks on:
 * placed from the object, it floated in the object's plane, off its tile. */
static bool IsTileEffect(const struct SpriteTemplate *template)
{
    return template == gFieldEffectObjectTemplatePointers[FLDEFFOBJ_TALL_GRASS]
        || template == gFieldEffectObjectTemplatePointers[FLDEFFOBJ_LONG_GRASS];
}

static bool IsDecal(const struct SpriteTemplate *template)
{
    return template == gFieldEffectObjectTemplatePointers[FLDEFFOBJ_RIPPLE]
        || template == gFieldEffectObjectTemplatePointers[FLDEFFOBJ_SAND_FOOTPRINTS]
        || template == gFieldEffectObjectTemplatePointers[FLDEFFOBJ_DEEP_SAND_FOOTPRINTS]
        || template == gFieldEffectObjectTemplatePointers[FLDEFFOBJ_BIKE_TIRE_TRACKS];
}

/* wild_encounter.c, from the optional visible wild Pokemon (patch 0056);
 * without it no sprite is one. */
bool8 VisibleWild_IsSprite(u8 spriteId);

bool8 __attribute__((weak)) VisibleWild_IsSprite(u8 spriteId)
{
    (void)spriteId;
    return FALSE;
}

/* The same, of one floating half sunk: its picture is cut at the water and
 * moved down (y2) so the water's edge stays where its feet would be. */
bool8 VisibleWild_IsSwimmer(u8 spriteId);

bool8 __attribute__((weak)) VisibleWild_IsSwimmer(u8 spriteId)
{
    (void)spriteId;
    return FALSE;
}

/* field_effect.c (patch 0087): the shadow of the Pokemon doing the Fly, a
 * map sprite with its tile in data[1], data[2] (as the grass has it): the
 * voxel world lays its picture on that tile's ground as a cast shadow,
 * where the GBA's own shadows are left out (the cards cast their own). */
bool8 FieldEffect_IsFlyShadow(const struct Sprite *sprite);

bool8 __attribute__((weak)) FieldEffect_IsFlyShadow(const struct Sprite *sprite)
{
    (void)sprite;
    return FALSE;
}

/*
 * Which effects get the slots the objects leave (VoxelSlots_Assign): only
 * those the camera can see, a visible wild Pokemon first and grass rustling
 * on its tile last, each kept in the slot it had. Taken in sprite order, a
 * route's grass and the effects of trainers far off the view filled the slots
 * first, which can starve wild Pokemon of slots as sprites come and go
 * (a possible contributor to #93). Wide of the 24 tiles the cards are cut at by as much as an effect's
 * placement can differ from this estimate.
 */
#define VOXEL_EFFECT_RANGE (24.0f + 2.0f)

static u8 EffectPriority(const struct Sprite *sprite, unsigned id)
{
    if (VisibleWild_IsSprite((u8)id))
        return VOXEL_SLOT_PRIORITY_WILD;
    if (IsTileEffect(sprite->template))
        return VOXEL_SLOT_PRIORITY_DECOR;
    return VOXEL_SLOT_PRIORITY_EFFECT;
}

/* Drawn over `object` on the GBA screen: sprites come first in OAM, and so
 * on top, by priority and then subpriority. */
static bool DrawnOver(const struct Sprite *sprite, const struct Sprite *object)
{
    if (sprite->oam.priority != object->oam.priority)
        return sprite->oam.priority < object->oam.priority;
    return sprite->subpriority <= object->subpriority;
}

static int SpriteHeight(const struct Sprite *sprite)
{
    int w, h;

    GetSpriteDimensions(sprite->oam.shape, sprite->oam.size, &w, &h);
    return h;
}

/* The object an effect is drawn over, or -1: its centre inside the object's
 * picture, the nearest to the object's middle. */
static int EffectOwner(const struct Sprite *sprite, const VoxelObjectCard *objects)
{
    int x = sprite->x + sprite->x2;
    int y = sprite->y + sprite->y2 + sprite->centerToCornerVecY + SpriteHeight(sprite) / 2;
    int best = -1, bestDistance = 0x7fff;

    for (unsigned i = 0; i < OBJECT_EVENTS_COUNT; ++i)
    {
        const VoxelObjectCard *object = &objects[i];
        int y2, distance;

        if (!object->drawn || abs(x - object->screenX) > 8)
            continue;
        y2 = object->sprite->y2;
        if (y < object->top + y2 || y > object->base + y2)
            continue;
        distance = abs(y - (object->top + object->base) / 2 - y2);
        if (distance < bestDistance)
        {
            best = (int)i;
            bestDistance = distance;
        }
    }
    return best;
}

static unsigned sSpritesLeftOut;

unsigned VoxelEntities_SpritesLeftOut(void)
{
    return sSpritesLeftOut;
}

bool VoxelEntities_Decode(uint16_t *atlas)
{
    uint32_t start;

    if (sOwed == 0 && !sOwedClear)
        return false;
    start = Port_ProfTick();
    if (sOwedClear)
        memset(atlas, 0, VOXEL_SPRITE_PIXELS * sizeof(uint16_t));
    for (unsigned i = 0; i < VOXEL_SPRITE_SLOTS; ++i)
        if (sOwed & (1u << i))
        {
            if (i == VOXEL_DOOR_SLOT)
                DecodeDoor(atlas);
            else
                DecodeSlot(&sSlots[i], i, atlas);
        }
    sOwed = 0;
    sOwedClear = false;
    sGatherTicks += Port_ProfTick() - start;
    return true;
}

static void ApplySpriteFilter(void)
{
    /* SPRITE FILTER mode changed: every picture decoded again the other
     * way (DecodeSlot, FindDoors) before any card is made, the atlas cleared
     * first so nothing of the other layout stays in a gutter. */
    if (sSmoothWanted != sSmooth)
    {
        sSmooth = sSmoothWanted;
        sOwed = 0;
        sOwedClear = true;
        for (unsigned i = 0; i < VOXEL_SPRITE_SLOTS; ++i)
        {
            sSlots[i].valid = false;
            sSlots[i].drawnWidth = sSlots[i].drawnHeight = 0;
            sSlots[i].smooth = false;
            sSlots[i].texelScale = 1u;
            sSlots[i].gutterX = sSlots[i].gutterY = 0;
        }
        sDoorStale = true;
        sDoorGutter = 0;
    }
}

void VoxelEntities_Emit(VoxelBuilder *builder, const VoxelCamera *camera,
                        VoxelBuilder *shadows, VoxelBuilder *reflections)
{
    /* The billboards turn about the vertical axis to face the camera. With the
     * default yaw of 0 this is (1,0,0), the same plane the reference uses.
     * The card stands upright and the camera looks down on it, so on screen
     * its height comes out cos(pitch) short. That is made up half on each
     * side: the width comes down by sqrt(cos(pitch)) and the height goes up
     * by as much, so on screen both are sqrt(cos(pitch)) of the sprite's
     * (0.875 at 40 degrees). The proportions are the sprite's, and so is the
     * area on screen of the plain card. All of it off the width left the
     * characters small, all of it on the height big. Still upright, so it
     * sorts against walls as before. Shadow and reflection are the card's
     * own, so they take the same size. */
    /* The camera's yaw, pitch and lay rarely change: the trigonometry of
     * them is found again only when one does (compared by bits). */
    static struct
    {
        bool valid;
        uint32_t yaw, pitch, lay;
        float rightX, rightZ, towardX, towardZ, stretch, pixel;
        float tiltCos, tiltSin, tiltSquat;
    } view;
    float stretch, rightX, rightZ, towardX, towardZ, pixel;

    sMemoOn = sMemoForced >= 0 ? sMemoForced != 0 : CtrSettings_GetInt("voxel_card_memo", 1) != 0;
    MemoWorldCheck();
    MemoGraceBegin();
    ApplySpriteFilter();
    /* A card tilted to face the swoop's camera is seen square on: nothing
     * to make up (upright at a top-down pose it was a hair wide, seven tall). */
    sLay = camera->lay;
    if (!view.valid || view.yaw != FloatBits(camera->yaw) || view.pitch != FloatBits(camera->pitch)
     || view.lay != FloatBits(camera->lay))
    {
        float yawRad = camera->yaw * (3.14159265358979323846f / 180.0f);
        float narrow = sqrtf(cosf(camera->pitch * (3.14159265358979323846f / 180.0f)));
        /* Tilting back to face the swoop's end camera, square on: the top of
         * the card swings north by the camera's pitch off vertical. */
        float angle = sLay * (90.0f - VOXEL_SWOOP_PITCH) * (3.14159265358979323846f / 180.0f);
        float pitchRad = VOXEL_SWOOP_PITCH * (3.14159265358979323846f / 180.0f);

        narrow = 1.0f + (narrow - 1.0f) * (1.0f - sLay);
        view.stretch = 1.0f / narrow;
        view.rightX = cosf(yawRad) * narrow;
        view.rightZ = -sinf(yawRad) * narrow;
        /* Towards the camera, along the ground. */
        view.towardX = sinf(yawRad);
        view.towardZ = cosf(yawRad);
        view.pixel = view.stretch / VOXEL_PIXELS_PER_TILE;
        view.tiltCos = cosf(angle);
        view.tiltSin = sinf(angle);
        view.tiltSquat = 1.0f + sLay * (1.0f / (cosf(pitchRad) * (VOXEL_SWOOP_HEIGHT + 1.0f)) - 1.0f);
        view.yaw = FloatBits(camera->yaw);
        view.pitch = FloatBits(camera->pitch);
        view.lay = FloatBits(camera->lay);
        view.valid = true;
    }
    stretch = view.stretch;
    rightX = view.rightX;
    rightZ = view.rightZ;
    towardX = view.towardX;
    towardZ = view.towardZ;
    pixel = view.pixel;
    sTiltCos = view.tiltCos;
    sTiltSin = view.tiltSin;
    sTiltSquat = view.tiltSquat;
    /* The eye and where it looks, for the keystone (sKeystone): the camera
     * moves a little every frame, so it is found each frame - one square root
     * and a handful of products. Looking straight down has no right to
     * speak of, and the swoop's tilt takes it back (1 - lay). */
    {
        float fx = camera->targetX - camera->x, fy = camera->targetY - camera->y;
        float fz = camera->targetZ - camera->z;
        float flat = sqrtf(fx * fx + fz * fz), length = sqrtf(fx * fx + fy * fy + fz * fz);

        sKeystone = 0.0f;
        if (flat > 0.01f && length > VOXEL_KEYSTONE_NEAR && camera->lay < 1.0f)
        {
            sEyeX = camera->x;
            sEyeY = camera->y;
            sEyeZ = camera->z;
            sViewX = fx / length;
            sViewY = fy / length;
            sViewZ = fz / length;
            /* forward x up, as the view matrix's right */
            sSideX = -fz / flat;
            sSideZ = fx / flat;
            sKeystone = camera->lay > 0.0f ? 1.0f - camera->lay : 1.0f;
        }
    }
    /* Static, not automatic: this runs in the VBlank handler. */
    static VoxelObjectCard objects[OBJECT_EVENTS_COUNT];
    static VoxelEffectCard effects[VOXEL_EFFECTS_MAX];
    /* Every sprite that could be an effect card this frame, before the
     * slots are handed out. */
    static VoxelEffectCard candidates[MAX_SPRITES];
    static VoxelSlotRequest requests[MAX_SPRITES];
    static bool objectSprite[MAX_SPRITES];
    static u16 objectTiles[OBJECT_EVENTS_COUNT];
    bool claimed[VOXEL_SPRITE_SLOTS] = {false};
    bool reset[VOXEL_SPRITE_SLOTS] = {false};
    unsigned objectTileCount = 0, effectCount = 0, candidateCount = 0, dropped;
    VoxelDoor doors[VOXEL_DOORS];
    sPlayerVertexFirst = -1;
    /* The next slot audited (RefreshSlot): one a frame, in turn. */
    sAuditSlot = (sAuditSlot + 1) % VOXEL_SPRITE_SLOTS;

    /* The lighting caches are the chunks' own, valid until the world
     * changes (ctr_voxel.c resets them then), so they are not reset here. */
#if !CTR_VOXEL_LIGHTING
    (void)shadows;
#endif
    memset(objectSprite, 0, sizeof(objectSprite));
    for (unsigned i = 0; i < OBJECT_EVENTS_COUNT; ++i)
    {
        const struct ObjectEvent *obj = &gObjectEvents[i];
        const struct Sprite *sprite;
        VoxelObjectCard *card = &objects[i];
        float worldX = 0.0f, worldZ = 0.0f;
        float shade = 1.0f;
        bool outdoor = false;

        card->drawn = false;
        if (!obj->active)
            continue;
        /* An object in use takes its slot back from any field effect. */
        claimed[i] = true;
        if (sSlotEffect[i] != 0)
        {
            sSlotEffect[i] = 0;
            sSlots[i].valid = false;
            sSlots[i].footPadImages = NULL;
        }
        if (obj->spriteId >= MAX_SPRITES)
            continue;
        sprite = &gSprites[obj->spriteId];
        objectSprite[obj->spriteId] = true;
        objectTiles[objectTileCount++] = sprite->oam.tileNum;
        /*
         * Not sprite->invisible: the game also sets that for an object that
         * has left the 2D field of view (offScreen), and the 3D camera sees
         * twice as far north. Only the object's own flag hides it here.
         */
        if (obj->invisible)
            continue;
        /* A trainer buried in the ash or sand: on the GBA its priority puts it
         * under the map's top layer until it jumps out (trainer_see.c gives it
         * priority 2 at that moment). This renderer has no such layer. */
        if (obj->movementType == MOVEMENT_TYPE_BURIED && sprite->oam.priority == 3)
            continue;
        /* Carried on the screen instead of the map - the rider of Fly's
         * bird - it is drawn with the screen's sprites, over the view. */
        if (!sprite->coordOffsetEnabled)
            continue;

        GetObjectWorldPos(obj, sprite, &worldX, &worldZ);
        /* Object coordinates are map-local; the mesh is in world space. */
        if (VoxelWorld_InstanceCount() > 0)
        {
            const VoxelMapInstance *inst = VoxelWorld_Instance(0);

            worldX += (float)inst->originX;
            worldZ += (float)inst->originY;
        }
        /* Active events may be dozens of tiles beyond the camera, including
         * across map connections. They cannot appear in this view, and packing
         * them relative to the camera's tile overflows the 16-bit format. */
        if (fabsf(worldX - camera->targetX) > 24.0f
         || fabsf(worldZ - camera->targetZ) > 24.0f)
            continue;
        RefreshSlot(i, sprite, obj);
        if (!sSlots[i].valid)
            continue;
        {
            const struct ObjectEventGraphicsInfo *info = GetObjectEventGraphicsInfo(obj->graphicsId);

            /* A berry tree's feet follow its growth stage, and its pictures are
             * the sprite's own table: every berry's info names Pecha's. The
             * key holds the frame and the size the pad was measured for (0:
             * the standing pose, as every other object). */
            int image = obj->movementType == MOVEMENT_TYPE_BERRY_TREE_GROWTH
                      ? BerryTreeFrame(sprite) : -1;
            const struct SpriteFrameImage *images = image < 0 ? info->images : sprite->images;
            u32 key = image < 0 ? 0 : ((u32)(image + 1) << 16) | ((u32)sSlots[i].width << 8)
                                    | (u32)sSlots[i].height;
            bool changed = sSlots[i].footPadImages != images || sSlots[i].footPadKey != key;
            if (changed || !sSlots[i].footPadExact)
            {
                bool exact = true;
                int pad = images != NULL
                        ? PictureFootPad(&images[image < 0 ? 0 : image],
                                         image < 0 ? info->width : sSlots[i].width,
                                         image < 0 ? info->height : sSlots[i].height,
                                         &sSlots[i], &exact) : 0;

                sSlots[i].footPadImages = images;
                sSlots[i].footPadKey = key;
                /* A provisional pad is taken once, never from each frame of a
                 * walk: that would undo its bob. */
                if (changed || exact)
                    sSlots[i].footPad = pad;
                sSlots[i].footPadExact = exact;
            }
        }
        /* The deck under it and, outdoors, the light where it stands (the
         * place memo's comment, PlaceCompute). */
        PlaceAt(i, obj, worldX, worldZ, &card->deck, &outdoor, &shade);
        card->drawn = true;
        card->worldX = worldX;
        card->worldZ = worldZ;
        card->screenX = sprite->x + sprite->x2;
        /* A picture bigger than its OAM (PictureSize) is centred on the
         * sprite as its subsprites are: half the difference higher. */
        card->top = sprite->y + sprite->centerToCornerVecY
                  - (sSlots[i].height - SpriteHeight(sprite)) / 2;
        card->base = card->top + sSlots[i].height;
        card->feet = card->base - (sSlots[i].height - VisibleRows(&sSlots[i]));
        card->sprite = sprite;
        card->rise = 0.0f;
        card->shade = shade;
        card->outdoor = outdoor;
        card->keystone = -1.0f;
    }

    for (unsigned id = 0; id < MAX_SPRITES; ++id)
    {
        const struct Sprite *sprite = &gSprites[id];
        VoxelEffectCard *effect = &candidates[candidateCount];
        VoxelSlotRequest *request = &requests[candidateCount];
        const VoxelObjectCard *reference;
        unsigned t;
        int w, h;
        bool inRange = false, cloud;

        /* sprite->invisible is honoured: an effect hidden on purpose (a
         * blinking one's off frames) is hidden here too. */
        if (!sprite->inUse || sprite->invisible || !sprite->coordOffsetEnabled || objectSprite[id])
            continue;
        cloud = CtrSprite_IsVoxelCloud(sprite);
        if (IsTemplate(sprite->template, FLDEFFOBJ_SHADOW_S, FLDEFFOBJ_SHADOW_XL)
         || (CtrSprite_IsVoxelWeather(sprite) && !cloud))
            continue;
        /* A reflection is a copy of its object's picture. */
        for (t = 0; t < objectTileCount && objectTiles[t] != sprite->oam.tileNum; ++t)
            ;
        if (t < objectTileCount)
            continue;
        GetSpriteDimensions(sprite->oam.shape, sprite->oam.size, &w, &h);
        if (w > (int)VOXEL_SPRITE_SLOT_DIM || h > (int)VOXEL_SPRITE_SLOT_DIM)
            continue;
        effect->sprite = sprite;
        effect->slot = 0;
        effect->surf = sprite->template == gFieldEffectObjectTemplatePointers[FLDEFFOBJ_SURF_BLOB];
        effect->cloud = cloud;
        effect->gate = IsRotatingGate(sprite);
        effect->decal = effect->gate || IsDecal(sprite->template) || cloud;
        effect->flyShadow = FieldEffect_IsFlyShadow(sprite);
        effect->tile = IsTileEffect(sprite->template) || effect->flyShadow;
        /* A visible wild Pokemon stands on its own tile, never on an object:
         * a tile south of the player, owned by it, it sank under the ground. */
        /* Only a creature stands in the sun and casts: a sparkle, a puff of
         * dust or an emote is a picture in the air, not a body. */
        effect->casts = VisibleWild_IsSprite((u8)id);
        effect->swims = effect->casts && VisibleWild_IsSwimmer((u8)id);
        effect->owner = effect->decal || effect->tile || effect->casts
                      ? -1 : EffectOwner(sprite, objects);
        effect->front = effect->owner < 0 || DrawnOver(sprite, objects[effect->owner].sprite);

        /* Where it will be drawn, near enough to tell whether the camera
         * can see it (the placement below). */
        reference = VoxelWorld_PlayerObject() < OBJECT_EVENTS_COUNT
                  ? &objects[VoxelWorld_PlayerObject()] : NULL;
        if (effect->tile)
        {
            float cx = (float)(sprite->data[1] - MAP_OFFSET) + 0.5f;
            float cz = (float)(sprite->data[2] - MAP_OFFSET) + 0.5f;

            if (VoxelWorld_InstanceCount() > 0)
            {
                cx += (float)VoxelWorld_Instance(0)->originX;
                cz += (float)VoxelWorld_Instance(0)->originY;
            }
            /* Long grass stands in 3D there (voxel_tree.c): its tuft hides
             * the walker, and the GBA's picture of it laid on the new floor
             * was a patch of the old drawing. */
            if (sprite->template == gFieldEffectObjectTemplatePointers[FLDEFFOBJ_LONG_GRASS]
             && VoxelTree_PartAt((int)floorf(cx), (int)floorf(cz)) == VOXEL_TREE_GRASS)
                continue;
            inRange = fabsf(cx - camera->targetX) <= VOXEL_EFFECT_RANGE
                   && fabsf(cz - camera->targetZ) <= VOXEL_EFFECT_RANGE;
        }
        else if (effect->owner >= 0 && !effect->surf)
        {
            /* On a drawn object: that one is in sight. */
            inRange = true;
        }
        else if (reference != NULL && reference->drawn)
        {
            int base = sprite->y + sprite->centerToCornerVecY + h;
            float cx = reference->worldX + 0.5f
                     + (sprite->x + sprite->x2 - reference->screenX) / VOXEL_PIXELS_PER_TILE;
            float cz = reference->worldZ + 0.5f + (base - reference->base) / VOXEL_PIXELS_PER_TILE;

            inRange = fabsf(cx - camera->targetX) <= VOXEL_EFFECT_RANGE
                   && fabsf(cz - camera->targetZ) <= VOXEL_EFFECT_RANGE;
        }
        /* A cloud is everywhere its lattice repeats it (EmitClouds). */
        if (cloud)
            inRange = true;
        request->id = (uint8_t)id;
        request->priority = EffectPriority(sprite, id);
        request->inRange = inRange;
        request->slot = -1;
        ++candidateCount;
    }

    /* All but the door's slot. */
    dropped = VoxelSlots_Assign(requests, candidateCount, sSlotEffect, claimed, reset,
                                VOXEL_DOOR_SLOT, OBJECT_EVENTS_COUNT);
    sSpritesLeftOut += dropped;
    if (dropped > 0)
    {
        /* Not drawn this frame: logged, at most every ten seconds. */
        static uint32_t sLastFull;

        if (sLastFull == 0 || gMain.vblankCounter1 - sLastFull >= 600)
        {
            sLastFull = gMain.vblankCounter1 ? gMain.vblankCounter1 : 1;
            CtrLog_Write(CTR_LOG_VIDEO, "VOXEL sprite slots full: %u in sight left out, lowest priority first",
                         dropped);
        }
    }
    for (unsigned s = 0; s < VOXEL_SPRITE_SLOTS; ++s)
    {
        if (!reset[s])
            continue;
        sSlots[s].valid = false;
        sSlots[s].footPad = 0;
        sSlots[s].footPadImages = NULL;
        sSlots[s].footPadKey = 0;
    }
    /* In sprite order, as they were drawn before. */
    for (unsigned c = 0; c < candidateCount && effectCount < VOXEL_EFFECTS_MAX; ++c)
    {
        VoxelEffectCard *effect = &effects[effectCount];

        if (requests[c].slot < 0)
            continue;
        *effect = candidates[c];
        effect->slot = (unsigned)requests[c].slot;
        /* Behind its object and below its feet: what the object rides. Only
         * the surf mon is ridden; grass behind a walker's feet, as it steps
         * onto or off a tile of it, lifted the walker a moment. The mon is
         * seen from above, an oval on the water: stood up as a card it was a
         * wall with the rider perched on top of it, in the air. It lies on
         * the water instead (a decal placed from the player, bobbing as the
         * GBA bobs it) and the rider sits just over its back. */
        if (effect->surf)
        {
            if (effect->owner >= 0 && !effect->front && VOXEL_SURF_SEAT > objects[effect->owner].rise)
                objects[effect->owner].rise = VOXEL_SURF_SEAT;
            effect->decal = true;
            effect->owner = -1;
            effect->front = true;
        }
        ++effectCount;
    }
    /* Slots neither an object nor an effect wants this frame. */
    for (unsigned s = 0; s < VOXEL_SPRITE_SLOTS; ++s)
    {
        if (claimed[s]) continue;
        sSlotEffect[s] = 0;
        sSlots[s].valid = false;
    }

    FindDoors(doors);
    for (unsigned d = 0; d < VOXEL_DOORS; ++d)
        EmitDoor(builder, &doors[d]);
    for (unsigned i = 0; i < OBJECT_EVENTS_COUNT; ++i)
    {
        VoxelObjectCard *card = &objects[i];
        float rise, dusk;
        bool underBridge;

        if (!card->drawn)
            continue;
        /* Route 120's unseen Kecleon: the object at the bridge's lower level
         * that the GBA draws under the deck, only its reflection showing in
         * the water. The Kecleon itself is another object, invisible. */
        underBridge = gObjectEvents[i].graphicsId == OBJ_EVENT_GFX_KECLEON_BRIDGE_SHADOW;
        /* Through an open door: gone, shadow and all. */
        dusk = DoorLight(doors, card->worldX + 0.5f, card->worldZ + 0.5f);
        if (dusk <= 0.0f)
            continue;
        /* Riding: up and down with what it rides, as the GBA bobs both. */
        rise = card->rise > 0.0f ? card->rise - card->sprite->y2 * pixel : 0.0f;
        /* Jumping: the arc the GBA draws, over a shadow left on the ground. */
        if (IsJumping(&gObjectEvents[i], card->sprite))
            rise -= card->sprite->y2 * pixel;
#if CTR_VOXEL_LIGHTING
        /* Riding, it is off the ground: its shadow falls from its feet,
         * moved along the sun by how high they are, onto the water past
         * the mon's back. */
        if (shadows != NULL && card->outdoor && !underBridge)
            EmitCastShadow(shadows, &sSlots[i], i, card->worldX, card->worldZ, rightX, rightZ,
                           stretch, card->shade, card->rise > 0.0f ? rise : 0.0f, card->deck, 1.0f);
#endif
        if (reflections != NULL && gObjectEvents[i].hasReflection)
            EmitReflection(reflections, &sSlots[i], i, card->worldX, card->worldZ,
                           rightX, rightZ, stretch);
        if (underBridge)
            continue;
        if (gObjectEvents[i].graphicsId == OBJ_EVENT_GFX_MOVING_BOX)
        {
            EmitMovingBox(builder, &sSlots[i], i, card->sprite, card->worldX, card->worldZ,
                          card->shade * dusk);
            continue;
        }
        unsigned first = builder->count;
        EmitBillboard(builder, &sSlots[i], i, card->worldX + 0.5f, card->worldZ + 0.5f,
                      0.0f, 0.0f, rise, card->deck, rightX, rightZ, stretch, card->shade * dusk, 1.0f,
                      &card->keystone);
        if (i == VoxelWorld_PlayerObject() && builder->count == first + 6)
            sPlayerVertexFirst = (int)first;
    }

    for (unsigned e = 0; e < effectCount; ++e)
    {
        const VoxelEffectCard *effect = &effects[e];
        const struct Sprite *sprite = effect->sprite;
        const VoxelObjectCard *reference;
        int h, x, base;
        float swimRise;

        RefreshSlot(effect->slot, sprite, NULL);
        if (!sSlots[effect->slot].valid)
            continue;
        /* A creature's feet are on the ground, not at the bottom of its
         * picture: the rows under them are cut off as an object's are
         * (VisibleRows), so it and its shadow (the same texture, started
         * at the feet) meet. Measured on the frame it first shows, once for
         * as long as the slot is its (a reset forgets it): the idle frames
         * after it keep their offset from that, as an object's walk does. */
        if (effect->casts && sSlots[effect->slot].footPadImages != &sFootMeasured)
        {
            VoxelSpriteSlot *slot = &sSlots[effect->slot];

            slot->footPad = !effect->swims && !slot->color256 && !slot->flipY
                         && slot->atlasWidth == slot->width
                         && slot->sourceBytes >= (u32)(slot->width / 8 * (slot->height / 8)) * TILE_SIZE_4BPP
                          ? FootPadOf(slot->source, slot->width, slot->height) : 0;
            slot->footPadImages = &sFootMeasured;
        }
        else if (!effect->casts && sSlots[effect->slot].footPadImages == &sFootMeasured)
        {
            /* The sprite id of a Pokemon taken over by another effect in the
             * very frame it went: the slot is kept (the owner is the id), and
             * its pad must not trim the newcomer. */
            sSlots[effect->slot].footPad = 0;
            sSlots[effect->slot].footPadImages = NULL;
        }
        /* A swimmer: the rows under its water's edge, which the GBA sinks
         * by y2, are cut off instead, so that edge (or the bubbles) stands
         * on its tile's water and its shadow starts there. Sunk, the leaning
         * card took the edge up and north of the tile by as many rows, apart
         * from where its bubbles had been. Every frame: the edge moves as it
         * rises, and its first pictures, only bubbles, are no measure. */
        swimRise = 0.0f;
        if (effect->swims)
        {
            int under = sprite->y2 + 1;

            sSlots[effect->slot].footPad = under > 0 ? under : 0;
            /* Not measured: a creature given the slot next is. */
            sSlots[effect->slot].footPadImages = NULL;
            if (under < 0)
                swimRise = -under * pixel;   /* a hop out of the water */
        }
        h = sSlots[effect->slot].height;
        x = sprite->x + sprite->x2;
        base = sprite->y + sprite->centerToCornerVecY + h;
        if (effect->cloud)
        {
            /* Placed from the player as a decal is: its picture's bottom
             * edge 8 px under the middle of the player's tile. */
            reference = VoxelWorld_PlayerObject() < OBJECT_EVENTS_COUNT
                      ? &objects[VoxelWorld_PlayerObject()] : NULL;
            if (reflections != NULL && reference != NULL && reference->drawn)
                EmitClouds(reflections, &sSlots[effect->slot], effect->slot, camera,
                           reference->worldX + 0.5f
                               + (x - reference->screenX) / VOXEL_PIXELS_PER_TILE
                               - sSlots[effect->slot].width / VOXEL_PIXELS_PER_TILE * 0.5f,
                           reference->worldZ + 0.5f
                               + (base - h - (reference->base - 8)) / VOXEL_PIXELS_PER_TILE);
            continue;
        }
        if (effect->tile)
        {
            /* Lying on its own tile over the ground's drawing of it, which it
             * animates: stood up as a card it read as a flat picture on top
             * of the tile instead of the tile itself. */
            float cx = (float)(sprite->data[1] - MAP_OFFSET) + 0.5f;
            float cz = (float)(sprite->data[2] - MAP_OFFSET) + 0.5f;
            float shade = 1.0f;

            if (VoxelWorld_PlayerObject() < OBJECT_EVENTS_COUNT
             && objects[VoxelWorld_PlayerObject()].drawn)
                shade = objects[VoxelWorld_PlayerObject()].shade;

            if (VoxelWorld_InstanceCount() > 0)
            {
                cx += (float)VoxelWorld_Instance(0)->originX;
                cz += (float)VoxelWorld_Instance(0)->originY;
            }
            if (fabsf(cx - camera->targetX) > 24.0f || fabsf(cz - camera->targetZ) > 24.0f)
                continue;
            if (effect->flyShadow)
            {
#if CTR_VOXEL_LIGHTING
                if (shadows != NULL)
                    EmitDecalShadow(shadows, &sSlots[effect->slot], effect->slot, cx, cz, 0.0f, 0.0f, shade);
#else
                EmitDecal(builder, &sSlots[effect->slot], effect->slot, cx, cz, 0.0f, 0.0f, shade);
#endif
                continue;
            }
            if (sprite->template == gFieldEffectObjectTemplatePointers[FLDEFFOBJ_TALL_GRASS]
             && VoxelMesh_TuftAt((int)floorf(cx), (int)floorf(cz)))
                EmitTuftDecal(builder, &sSlots[effect->slot], effect->slot, cx, cz, shade);
            else
                EmitDecal(builder, &sSlots[effect->slot], effect->slot, cx, cz, 0.0f, 0.0f, shade);
            continue;
        }
        if (effect->owner >= 0)
        {
            const VoxelObjectCard *object = &objects[effect->owner];
            float depth = effect->front ? VOXEL_EFFECT_DEPTH : -VOXEL_EFFECT_DEPTH;
            float along = (x - object->screenX) / VOXEL_PIXELS_PER_TILE;
            /* The owner's feet on the ground, lifted by what it rides. */
            float rise = object->rise + (object->feet - base - sprite->y2) * pixel;

            EmitBillboard(builder, &sSlots[effect->slot], effect->slot,
                          object->worldX + 0.5f, object->worldZ + 0.5f,
                          rightX * along + towardX * depth, rightZ * along + towardZ * depth,
                          rise, object->deck, rightX, rightZ, stretch, object->shade, SpriteScale(sprite),
                          &objects[effect->owner].keystone);
            continue;
        }
        /* On its own: placed from the player, whose feet are on the centre of
         * its tile and whose picture ends at the tile's bottom edge. */
        reference = VoxelWorld_PlayerObject() < OBJECT_EVENTS_COUNT
                  ? &objects[VoxelWorld_PlayerObject()] : NULL;
        if (reference == NULL || !reference->drawn)
            continue;
        {
            float cx = reference->worldX + 0.5f + (x - reference->screenX) / VOXEL_PIXELS_PER_TILE;
            float cz;

            if (effect->decal)
            {
                /* Its middle on the ground: a tile's middle is 8 px above
                 * its bottom edge. */
                cz = reference->worldZ + 0.5f
                   + (base - h / 2 - (reference->base - 8)) / VOXEL_PIXELS_PER_TILE;
                if (fabsf(cx - camera->targetX) > 24.0f || fabsf(cz - camera->targetZ) > 24.0f)
                    continue;
                if (effect->gate)
                {
                    EmitTurnedDecal(builder, &sSlots[effect->slot], effect->slot, sprite, cx, cz,
                                    reference->shade);
                    continue;
                }
                /* What the player leaves or rides is on the ground they are on,
                 * under a bridge or up on it: the surf mon was laid on the
                 * deck its rider was passing under. */
                float deck = 0.0f;

                if (effect->surf)
                {
                    /* Up and down with the GBA's bob, its rider with it. */
                    float lift = sprite->y2 < 0 ? -sprite->y2 * pixel : 0.0f;

                    /* Under its rider as the GBA draws the two: the rider's
                     * feet a little in front of the oval's middle. Placed as
                     * ground, it lay 8 px south of that - the rider's card
                     * stands on its tile's middle, where the GBA draws feet
                     * at the tile's bottom edge - and the rider sat on its
                     * back rim instead. */
                    cz -= 8.0f / VOXEL_PIXELS_PER_TILE;
                    deck = DeckAt(gObjectEvents[gPlayerAvatar.objectEventId].currentElevation, cx - 0.5f, cz - 0.5f);

                    EmitDecal(builder, &sSlots[effect->slot], effect->slot, cx, cz, lift, deck,
                              reference->shade);
#if CTR_VOXEL_LIGHTING
                    if (shadows != NULL && reference->outdoor)
                        EmitDecalShadow(shadows, &sSlots[effect->slot], effect->slot, cx, cz,
                                        lift + VOXEL_SURF_BODY, deck, reference->shade);
#endif
                    continue;
                }
                /* A ring is made 2 px over the feet of what set it off (its
                 * picture's bottom edge, field_effect_helpers.c), which a card
                 * has on its tile's middle: 8 px north of where the GBA draws
                 * them, as the surf mon is moved. */
                if (sprite->template == gFieldEffectObjectTemplatePointers[FLDEFFOBJ_RIPPLE])
                    cz -= 8.0f / VOXEL_PIXELS_PER_TILE;
                if (!effect->cloud)
                    deck = DeckAt(gObjectEvents[gPlayerAvatar.objectEventId].currentElevation, cx - 0.5f, cz - 0.5f);
                EmitDecal(builder, &sSlots[effect->slot], effect->slot, cx, cz, 0.0f, deck, reference->shade);
                continue;
            }
            cz = reference->worldZ + 0.5f + (base - reference->base) / VOXEL_PIXELS_PER_TILE;
            /* Drawn lower (y2 > 0): on the GBA's slanted ground that is as
             * far south, not under it - sunk, a card standing up went under
             * the ground or the water and lost its bottom (the mark over a
             * swimmer, whose picture is drawn that much lower). A creature
             * keeps its own: a swimmer cuts its rows, a hop is up. */
            if (!effect->casts && sprite->y2 > 0)
                cz += sprite->y2 / VOXEL_PIXELS_PER_TILE;
            if (fabsf(cx - camera->targetX) > 24.0f || fabsf(cz - camera->targetZ) > 24.0f)
                continue;
            float shade = reference->shade;
            float scale = SpriteScale(sprite);
            /* A creature on its own tile stands on that tile's deck, not
             * the player's: with the player's, one under a cave's bridge
             * took every creature in sight under the ground with it. */
            float deck = effect->casts ? CreatureDeck(cx - 0.5f, cz - 0.5f) : reference->deck;

#if CTR_VOXEL_LIGHTING
            /* A creature stands in the light of its own ground, not the
             * player's, and casts like an object: its shadow on the ground
             * under its feet (the card stands on the centre of its tile, the
             * shadow is given the tile) at the size it has, growing in or
             * out. A hop (y2) leaves the shadow where it was. */
            if (effect->casts)
            {
                bool outdoor;

                SpotAt(effect->slot, cx, cz, deck, &outdoor, &shade);
                if (shadows != NULL && outdoor)
                    EmitCastShadow(shadows, &sSlots[effect->slot], effect->slot, cx - 0.5f, cz - 0.5f,
                                   rightX, rightZ, stretch, shade, 0.0f, deck, scale);
            }
#endif
            EmitBillboard(builder, &sSlots[effect->slot], effect->slot, cx, cz, 0.0f, 0.0f,
                          effect->swims ? swimRise : sprite->y2 > 0 && !effect->casts ? 0.0f : -sprite->y2 * pixel,
                          deck, rightX, rightZ, stretch,
                          shade, scale, NULL);
        }
    }
}
