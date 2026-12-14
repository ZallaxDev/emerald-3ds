/*
 * The 3D battle's stage and the battlers' shadows. See voxel_battle.h.
 *
 * The stage search itself - the shot, the scoring and the sweep over the
 * spots - is voxel_stage.inc, which knows nothing of the game and is tested
 * on the host (tests/voxel_stage_test.c). What is left here is the game's
 * side of it: reading the world into the search's grid of cells, what each
 * battler should be standing on, and the battlers' own shadows.
 */

/* Before global.h, which redefines abs() as a macro over stdlib's prototype. */
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "global.h"
#include "main.h"
#include "battle.h"
#include "battle_anim.h"
#include "data.h"
#include "event_object_movement.h"
#include "field_player_avatar.h"
#include "metatile_behavior.h"
#include "sprite.h"

#include "3ds_platform.h"
#include "3ds_video.h"
#include "ctr_battle_layout.h"
#include "voxel_battle.h"
#include "voxel_building.h"
#include "voxel_relief.h"
#include "voxel_tree.h"
#include "voxel_world.h"

#include "voxel_stage.inc"

bool VoxelBattle_GameInBattle(void)
{
    return gMain.inBattle;
}

bool VoxelBattle_IsLink(void)
{
    return (gBattleTypeFlags & BATTLE_TYPE_LINK) != 0;
}

/* ── Reading the world into the search's grid ───────────────────────────── */

static uint8_t KindOf(unsigned behavior)
{
    if (MetatileBehavior_IsTallGrass(behavior) || MetatileBehavior_IsLongGrass(behavior))
        return GROUND_GRASS;
    if (MetatileBehavior_IsSandOrDeepSand(behavior))
        return GROUND_SAND;
    if (MetatileBehavior_IsSurfableWaterOrUnderwater(behavior)
     || MetatileBehavior_IsDeepOrOceanWater(behavior))
        return GROUND_WATER;
    return GROUND_PLAIN;
}

static void ReadCell(StageCell *cell, int x, int z, bool indoor)
{
    const VoxelMapInstance *inst = VoxelWorld_GetInstanceAt(x, z);
    VoxelVisualShape shape;
    int metatile;
    float top = 0.0f;
    const int16_t *relief;

    memset(cell, 0, sizeof(*cell));
    cell->lift = VoxelRelief_LiftAt(x + 0.5f, z + 0.5f);
    if (inst == NULL)
    {
        /* Indoors the room ends in black; outdoors in the map's border,
         * which is mostly trees. */
        cell->kind = indoor ? GROUND_VOID : GROUND_PLAIN;
        cell->top = indoor ? 0.0f : 2.0f;
        cell->blocked = true;
        return;
    }
    shape = VoxelWorld_ClassifyTile(x, z);
    if (shape == VOXEL_SHAPE_VOID)
    {
        cell->kind = GROUND_VOID;
        cell->blocked = true;
        return;
    }
    cell->kind = KindOf(VoxelWorld_GetMetatileBehavior(x, z));
    cell->blocked = VoxelWorld_GetCollision(x, z) != 0;
    metatile = VoxelWorld_GetMetatileId(x, z);
    if (VoxelBuildings_CellAt(inst, x, z, NULL, &top) && top > cell->top)
        cell->top = top;
    if (VoxelWorld_UsesTreeSprites(inst))
    {
        int part = VoxelTree_Part(inst->secondaryTileset, metatile);

        /* A tree's trunk, or the cell its crown leans over. Long grass is
         * the ground a battle stands on. */
        if (part >= 0 && part != VOXEL_TREE_GRASS)
            top = part == VOXEL_TREE_SMALL ? 1.8f : 2.4f;
        else if (VoxelTree_GroundMetatile(inst->secondaryTileset, metatile) != metatile)
            top = 2.4f;
        if (top > cell->top)
            cell->top = top;
    }
    switch (shape)
    {
    case VOXEL_SHAPE_SIGN:
        top = 1.0f;
        break;
    case VOXEL_SHAPE_FURNITURE:
    case VOXEL_SHAPE_TABLE:
    case VOXEL_SHAPE_COUNTER:
    case VOXEL_SHAPE_BED:
        top = 0.8f;
        break;
    default:
        top = 0.0f;
        break;
    }
    if (top > cell->top)
        cell->top = top;
    relief = VoxelRelief_Cell(inst, x, z);
    cell->slope = relief != NULL && VoxelRelief_IsSlope(relief);
}

/* The kind of ground a cell of the world is, as the battle sees it. */
static uint8_t KindAt(int x, int z)
{
    return KindOf(VoxelWorld_GetMetatileBehavior(x, z));
}

/* ── The search, a slice per frame ──────────────────────────────────────── */

/*
 * A battle's first frames are its loading, behind a closed curtain, and the
 * camera stays where the field left it until the stage is known: the cells
 * are read first, then the spots are scored.
 */
static struct
{
    StageHunt hunt;
    unsigned cells;
    bool indoor, done;
} sStage;

void VoxelBattle_BeginStage(void)
{
    const struct ObjectEvent *player = &gObjectEvents[gPlayerAvatar.objectEventId];
    const VoxelMapInstance *current = VoxelWorld_Instance(0);
    bool surfing = TestPlayerAvatarFlags(PLAYER_AVATAR_FLAG_SURFING) != 0;
    bool wild = !(gBattleTypeFlags & (BATTLE_TYPE_TRAINER | BATTLE_TYPE_LINK | BATTLE_TYPE_RECORDED_LINK
                                      | BATTLE_TYPE_FRONTIER | BATTLE_TYPE_EREADER_TRAINER));
    int frontX = 0, frontZ = 0;
    float px, pz;
    uint8_t here, front, want[2];

    memset(&sStage, 0, sizeof(sStage));
    sStage.indoor = current != NULL && current->indoor;

    VoxelWorld_GetPlayerWorldCoords(&px, &pz);
    switch (player->facingDirection)
    {
    case DIR_NORTH: frontZ = -1; break;
    case DIR_SOUTH: frontZ = 1; break;
    case DIR_WEST: frontX = -1; break;
    case DIR_EAST: frontX = 1; break;
    }
    here = KindAt((int)px, (int)pz);
    front = KindAt((int)px + frontX, (int)pz + frontZ);
    /*
     * What each side stands on. The player's Pokemon, on what the player
     * stands on (water when surfing). The other: a wild one where it came
     * from - the grass the player walked into, or the water the player is
     * fishing in, which is in front of them on land with no grass to come
     * out of - and a trainer's on the ground in front of the player, where
     * the trainer came to stand.
     */
    want[0] = surfing ? GROUND_WATER : here;
    if (surfing)
        want[1] = GROUND_WATER;
    else if (wild)
        want[1] = here != GROUND_GRASS && front == GROUND_WATER ? GROUND_WATER : here;
    else
        want[1] = front;
    for (int side = 0; side < 2; ++side)
        if (want[side] == GROUND_VOID)
            want[side] = GROUND_PLAIN;

    StageHunt_Begin(&sStage.hunt, px + 0.5f, pz + 0.5f, want);
}

bool VoxelBattle_StepStage(unsigned cells, unsigned candidates, float *targetX, float *targetZ,
                           float *ground, float *pitch, float *distance)
{
    const StageHunt *hunt = &sStage.hunt;

    if (!sStage.done)
    {
        for (; cells != 0 && sStage.cells < GRID_W * GRID_H; --cells, ++sStage.cells)
        {
            unsigned gx = sStage.cells % GRID_W, gz = sStage.cells / GRID_W;

            ReadCell(&sGrid[gz][gx], sGridX + GRID_X0 + (int)gx, sGridZ + GRID_Z0 + (int)gz,
                     sStage.indoor);
        }
        if (sStage.cells < GRID_W * GRID_H)
            return false;
        if (!StageHunt_Step(&sStage.hunt, candidates))
            return false;
        sStage.done = true;
        CtrLog_Write(CTR_LOG_VIDEO, "VOXEL battle stage: wants %u/%u, target %.1f,%.1f (%+.0f,%+.0f "
                     "from the player's spot) score %.1f lacks %.1f, shot %u (pitch %.0f, %.1f "
                     "tiles)%s",
                     hunt->want[0], hunt->want[1], hunt->bestX, hunt->bestZ,
                     hunt->bestX - hunt->baseX, hunt->bestZ - hunt->baseZ, hunt->bestScore,
                     hunt->bestLack, hunt->bestView, sStageViews[hunt->bestView].pitch,
                     sStageViews[hunt->bestView].distance, sStage.indoor ? " indoor" : "");
    }
    *targetX = hunt->bestX;
    /* where its ground is drawn, as the player is (VoxelRelief_ShiftAt) */
    *targetZ = hunt->bestZ + VoxelRelief_ShiftAt(hunt->bestX, hunt->bestZ);
    *ground = VoxelRelief_LiftAt(hunt->bestX, hunt->bestZ);
    *pitch = sStageViews[hunt->bestView].pitch;
    *distance = sStageViews[hunt->bestView].distance;
    return true;
}

/* ── Shadows ────────────────────────────────────────────────────────────── */

unsigned VoxelBattle_Shadows(VoxelBattleShadow *out, unsigned max)
{
    unsigned count = 0;

    if (!gMain.inBattle || gBattleSpritesDataPtr == NULL || gBattleSpritesDataPtr->healthBoxesData == NULL)
        return 0;
    for (unsigned b = 0; b < gBattlersCount && b < MAX_BATTLERS_COUNT && count < max; ++b)
    {
        unsigned id = gBattlerSpriteIds[b], shadow;
        const struct Sprite *sprite;
        bool enemy;

        if ((gAbsentBattlerFlags & (1u << b)) || id >= MAX_SPRITES)
            continue;
        sprite = &gSprites[id];
        if (!sprite->inUse || sprite->invisible)
            continue;
        enemy = GetBattlerSide(b) != B_SIDE_PLAYER;
        /* The player's trainer, before the Pokemon is sent out: no shadow -
         * the player side's Pokemon are drawn with gAnims_MonPic, the trainer
         * with its back picture's own. */
        if (!enemy && sprite->anims != gAnims_MonPic)
            continue;
        /* A floating Pokemon's shadow is the game's own sprite. */
        shadow = gBattleSpritesDataPtr->healthBoxesData[b].shadowSpriteId;
        if (enemy && shadow < MAX_SPRITES && gSprites[shadow].inUse && !gSprites[shadow].invisible)
            continue;
        out[count].x = sprite->x + sprite->x2;
        out[count].y = GetBattlerSpriteCoord(b, BATTLER_COORD_Y) + 30.0f;
        out[count].rx = enemy ? 24.0f : 30.0f;
        out[count].ry = enemy ? 5.0f : 6.0f;
        ++count;
    }
    return count;
}
