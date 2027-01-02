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
#include "constants/layouts.h"
#include "constants/metatile_behaviors.h"
#include "event_object_movement.h"
#include "gpu_regs.h"
#include "field_player_avatar.h"
#include "metatile_behavior.h"
#include "sprite.h"

#include "3ds_platform.h"
#include "3ds_video.h"
#include "ctr_battle_layout.h"
#include "voxel_battle.h"
#include "voxel_atlas.h"
#include "voxel_building.h"
#include "voxel_relief.h"
#include "voxel_tree.h"
#include "voxel_world.h"

#include "voxel_lighting.h"
#include "voxel_stage.inc"
#include "voxel_room.h"

/* By layout (scripts/gen_voxel_battle_rooms.py). */
static const BattleRoom sRooms[] =
{
#include "voxel_battle_rooms.inc"
};

bool VoxelBattle_GameInBattle(void)
{
    return gMain.inBattle;
}

bool VoxelBattle_IsLink(void)
{
    return (gBattleTypeFlags & BATTLE_TYPE_LINK) != 0;
}

/*
 * A battle's first frames are its loading, behind a closed curtain, and the
 * camera stays where the field left it until the stage is known: the cells
 * are read first, then the spots are scored.
 */
static struct
{
    StageHunt hunt;
    bool indoor, done;
    /* The player's: which of a bridge and the water under it is theirs. */
    uint8_t elevation;
    /* This map's (sRooms), if it has one, and whether the battlers stand in
     * it and not in the world. */
    const BattleRoom *room;
    bool roomy;
    /* Where each side's feet are in the world, the player's first. */
    float feetX[2], feetZ[2];
} sStage;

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

#define BATTLE_RAILING 0.8f

/* How high whoever fights here stands at a point: on the ground, or on the
 * deck of a bridge that is walked over at the player's elevation. */
static float StandsAt(float x, float z, bool *deck)
{
    float lift = VoxelRelief_LiftAt(x, z), up = 0.0f;
    bool on = VoxelBuildings_DeckAt(VoxelWorld_GetInstanceAt((int)floorf(x), (int)floorf(z)), x, z,
                                    sStage.elevation, &up);

    if (deck != NULL)
        *deck = on;
    return on ? lift + up : lift;
}

static void StageRead(StageCell *cell, int x, int z)
{
    bool indoor = sStage.indoor;
    const VoxelMapInstance *inst = VoxelWorld_GetInstanceAt(x, z);
    VoxelVisualShape shape;
    int metatile;
    float top = 0.0f, ground;
    const int16_t *relief;
    bool deck;

    memset(cell, 0, sizeof(*cell));
    ground = VoxelRelief_LiftAt(x + 0.5f, z + 0.5f);
    cell->lift = StandsAt(x + 0.5f, z + 0.5f, &deck);
    if (inst == NULL)
    {
        /* Indoors the room ends in black; outdoors in the map's border,
         * which is mostly trees - and black too round the rooms of a map the
         * game calls a cave, as the Abandoned Ship's. */
        if (!indoor)
            indoor = VoxelAtlas_IsVoid(VoxelWorld_Instance(0), VoxelWorld_BorderMetatile(x, z));
        cell->kind = indoor ? GROUND_VOID : GROUND_PLAIN;
        cell->top = indoor ? 0.0f : 2.0f;
        cell->blocked = true;
        return;
    }
    shape = VoxelWorld_ClassifyTile(x, z);
    /* (a cave's black that has height is a wall's, and stands in the way) */
    if (shape == VOXEL_SHAPE_VOID
     || (VoxelAtlas_IsVoid(inst, VoxelWorld_GetMetatileId(x, z)) && VoxelRelief_Cell(inst, x, z) == NULL))
    {
        cell->kind = GROUND_VOID;
        cell->blocked = true;
        return;
    }
    cell->kind = KindOf(VoxelWorld_GetMetatileBehavior(x, z));
    cell->blocked = VoxelWorld_GetCollision(x, z) != 0;
    metatile = VoxelWorld_GetMetatileId(x, z);
    /* A bridge over the sea is over it all the same where nobody up there
     * walks: its edges, its piles, and all of it for who is under it. */
    if (!deck && VoxelWorld_GetMetatileBehavior(x, z) == MB_BRIDGE_OVER_OCEAN
     && !(relief = VoxelRelief_Cell(inst, x, z)))
        cell->kind = GROUND_WATER;
    /* (the bridge itself is under the feet of who is on its deck) */
    if (VoxelBuildings_CellAt(inst, x, z, NULL, &top) && (top -= cell->lift - ground) > cell->top)
        cell->top = top;
    /* A deck's shut cell is its railing. */
    if (deck && cell->blocked && cell->top < BATTLE_RAILING)
        cell->top = BATTLE_RAILING;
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

void VoxelBattle_BeginStage(void)
{
    const struct ObjectEvent *player = &gObjectEvents[VoxelWorld_PlayerObject()];
    const VoxelMapInstance *current = VoxelWorld_Instance(0);
    bool surfing = TestPlayerAvatarFlags(PLAYER_AVATAR_FLAG_SURFING) != 0;
    bool wild = !(gBattleTypeFlags & (BATTLE_TYPE_TRAINER | BATTLE_TYPE_LINK | BATTLE_TYPE_RECORDED_LINK
                                      | BATTLE_TYPE_FRONTIER | BATTLE_TYPE_EREADER_TRAINER));
    int frontX = 0, frontZ = 0;
    float px, pz;
    uint8_t here, front, want[2];

    memset(&sStage, 0, sizeof(sStage));
    sStage.indoor = current != NULL && current->indoor;
    sStage.elevation = player->currentElevation;
    sStage.room = NULL;
    for (unsigned i = 0; current != NULL && i < ARRAY_COUNT(sRooms); ++i)
        if (sRooms[i].layout == current->layoutId)
            sStage.room = &sRooms[i];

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

    StageHunt_Begin(&sStage.hunt, px + 0.5f, pz + 0.5f, (gBattleTypeFlags & BATTLE_TYPE_DOUBLE) != 0, want,
                    sStage.room != NULL && sStage.room->crowd <= BATTLE_ROOM_LAST);
}

bool VoxelBattle_StepStage(unsigned cells, unsigned candidates, float *targetX, float *targetZ,
                           float *ground, float *pitch, float *distance, float *fov)
{
    const StageHunt *hunt = &sStage.hunt;
    const StageSearch *shot = &hunt->search;
    float nearX, nearZ;

    if (!sStage.done)
    {
        if (!StageHunt_Step(&sStage.hunt, cells, candidates))
            return false;
        sStage.done = true;
        sStage.roomy = sStage.room != NULL && StageCrowded(&hunt->faults, (float)sStage.room->crowd / 100.0f);
        CtrLog_Write(CTR_LOG_VIDEO, "VOXEL battle stage: wants %u/%u, target %.1f,%.1f (%+.1f,%+.1f from the "
                     "player's spot) score %.1f, shot %u, feet %s, covered %.2f, black %.2f, crowded %.2f, "
                     "%u spots, %u cells%s%s",
                     hunt->want[0], hunt->want[1], hunt->bestX, hunt->bestZ,
                     hunt->bestX + hunt->nearX - hunt->playerX, hunt->bestZ + hunt->nearZ - hunt->playerZ,
                     hunt->bestScore, hunt->bestShot, hunt->faults.feet ? "BAD" : "good", hunt->faults.cover,
                     hunt->faults.black, hunt->faults.crowd, hunt->scored, sGridRead,
                     sStage.indoor ? " indoor" : "", sStage.roomy ? ", a room made of its tiles" : "");
        for (int side = 0; side < 2; ++side)
        {
            sStage.feetX[side] = hunt->bestX + shot->feetX[side];
            sStage.feetZ[side] = hunt->bestZ + shot->feetZ[side];
        }
    }
    if (sStage.roomy)
    {
        /* The open shot, on whole cells, where the player is: the world
         * there is built, and the flight ends over it. */
        *pitch = sStagePitch[0];
        StageShot(*pitch, distance, fov);
        *targetX = floorf(hunt->playerX) + 0.5f;
        *targetZ = floorf(hunt->playerZ);
        *ground = 0.0f;
        return true;
    }
    *pitch = sStagePitch[hunt->bestShot];
    StageShot(*pitch, distance, fov);
    /* The ground is the near battler's, whose picture is the larger, and is
     * drawn where the relief moves it, as the player is (VoxelRelief_ShiftAt). */
    nearX = hunt->bestX + hunt->nearX;
    nearZ = hunt->bestZ + hunt->nearZ;
    *targetX = hunt->bestX;
    *ground = StandsAt(nearX, nearZ, NULL);
    /* A deck is drawn as far south again as it is high, the whole of it. */
    *targetZ = hunt->bestZ + VoxelRelief_ShiftAt(nearX, nearZ) + *ground - VoxelRelief_LiftAt(nearX, nearZ);
    return true;
}

void VoxelBattle_MarkRoom(uint16_t layoutId, uint8_t *used)
{
    for (unsigned i = 0; i < ARRAY_COUNT(sRooms); ++i)
    {
        const BattleRoom *room = &sRooms[i];

        if (room->layout != layoutId)
            continue;
        used[room->floor] = used[room->foot] = 2;
        for (unsigned k = 0; k < room->pools; ++k)
            used[room->pool[k]] = 2;
        for (unsigned row = room->bottom / 16u; room->columns != 0 && row * 16u < room->top; ++row)
            for (unsigned k = 0; k < room->columns; ++k)
                used[room->wall[row][k]] = 2;
        for (unsigned k = 0; k < room->spots; ++k)
            used[room->spot[k].id] = 2;
    }
}

const BattleRoom *VoxelBattle_Room(void)
{
    return sStage.done && sStage.roomy ? sStage.room : NULL;
}

/* Rows over the picture a shake shows. */
#define BATTLE_WALL_SPARE 12.0f

void VoxelBattle_Ground(float line, float *back, float *front, float *backHalf, float *frontHalf, float *tall)
{
    BattleView view;
    float pitch = sStagePitch[sStage.roomy ? 0 : sStage.hunt.bestShot], distance, fov;

    StageShot(pitch, &distance, &fov);
    ViewInit(&view, pitch, distance, fov);
    ScreenToGround(&view, CTR_GAME_WIDTH, line, backHalf, back);
    ScreenToGround(&view, CTR_GAME_WIDTH, CTR_GAME_HEIGHT, frontHalf, front);
    {
        /* The line of sight through that row, where it crosses the wall. */
        float ny = (CTR_GAME_HEIGHT / 2 + BATTLE_WALL_SPARE) / (CTR_GAME_HEIGHT / 2);
        float dy = -view.sinP + ny * view.tanY * view.cosP, dz = -view.cosP - ny * view.tanY * view.sinP;

        *tall = view.eyeY + dy * (*back - view.eyeZ) / dz;
    }
}

/* ── Shadows ────────────────────────────────────────────────────────────── */

/* A shadow's strength in full light, as the field's sprites cast it
 * (VOXEL_CAST_SHADOW_ALPHA), a little more: here it is all that sets a
 * Pokemon on its ground. */
#define BATTLE_CAST_ALPHA 0.44f
/* And what is left of it at the least, with no sun up or in the scenery's own
 * shade: a Pokemon with none floats. */
#define BATTLE_CAST_LEAST 0.45f
/* The pictures' lowest rows are their feet's outline: the shadow starts this
 * many pixels up, under them. */
#define BATTLE_CAST_TUCK 2.0f
/* A room's lamp: overhead, a little behind the camera's right shoulder. */
#define BATTLE_LAMP_DX -0.28f
#define BATTLE_LAMP_DZ 0.42f

bool8 CtrBattleAnim_MonOnBg(u8 battler); // battle_anim.c
u8 GetBattlerElevation(u8 battler, u16 species); // battle_anim_mons.c

/* How a side's shadow falls and how dark, a pixel of its picture at a time:
 * a tile up is a tile of the picture, and a tile along the ground is drawn
 * foreshortened by the camera's pitch. Worked out when the sun moves. */
static void CastLight(unsigned side, float *slideX, float *slideY, float *alpha)
{
    static struct { const void *stage; uint32_t key; float x; float light; } sLit[2];
    float pitch = sStagePitch[sStage.roomy ? 0 : sStage.hunt.bestShot] * DEG_TO_RAD;
    float dx = BATTLE_LAMP_DX, dz = BATTLE_LAMP_DZ, light = 0.8f;

#if CTR_VOXEL_LIGHTING
    if (!sStage.indoor && !VoxelWorld_Underground())
    {
        float x = sStage.feetX[side], z = sStage.feetZ[side];

        dx = gVoxelSun.dx;
        dz = gVoxelSun.dz;
        if (sLit[side].stage != &sStage || sLit[side].key != gVoxelSun.key || sLit[side].x != x + z * 1024.0f)
        {
            sLit[side].stage = sStage.done ? &sStage : NULL;
            sLit[side].key = gVoxelSun.key;
            sLit[side].x = x + z * 1024.0f;
            sLit[side].light = VoxelLighting_LitAlone(x, StandsAt(x, z, NULL) + 0.05f, z) < 1.0f ? 0.0f : 1.0f;
        }
        light = fmaxf(sLit[side].light * gVoxelSun.strength, BATTLE_CAST_LEAST);
    }
#endif
    *slideX = dx;
    *slideY = dz * sinf(pitch);
    *alpha = BATTLE_CAST_ALPHA * light;
}

/* The last row of a 64x64 picture with anything in it, from 0. */
static int PictureFoot(unsigned tile)
{
    const uint8_t *pixels = (const uint8_t *)OBJ_VRAM0 + tile * 32u;

    for (int row = 63; row > 0; --row)
        for (int column = 0; column < 8; ++column)
            if (*(const uint32_t *)(const void *)(pixels + ((row >> 3) * 8 + column) * 32 + (row & 7) * 4) != 0)
                return row;
    return 0;
}

/* How high over the lowest foot another one may be and still be on the ground,
 * further back, rather than in the air. */
#define BATTLE_CAST_BACK 12

/* A picture's other feet (VoxelBattleCast.rise). A column with none goes from
 * one of its neighbours' to the other's. */
static void CastRise(const struct Sprite *sprite, bool flip, int8_t rise[9])
{
    const uint8_t *pixels = (const uint8_t *)OBJ_VRAM0 + sprite->oam.tileNum * 32u;
    int foot = PictureFoot(sprite->oam.tileNum), column[8], last = -1;

    for (int i = 0; i < 8; ++i)
    {
        int tile = flip ? 7 - i : i;

        column[i] = -1;
        for (int up = 0; up <= BATTLE_CAST_BACK && up <= foot && column[i] < 0; ++up)
        {
            int row = foot - up;

            if (*(const uint32_t *)(const void *)(pixels + ((row >> 3) * 8 + tile) * 32 + (row & 7) * 4) != 0)
                column[i] = up;
        }
    }
    for (int i = 0; i < 8; ++i)
        if (column[i] >= 0)
        {
            for (int j = last + 1; j < i; ++j)
                column[j] = last < 0 ? column[i]
                          : column[last] + (column[i] - column[last]) * (j - last) / (i - last);
            last = i;
        }
    for (int j = last + 1; j < 8; ++j)
        column[j] = last < 0 ? 0 : column[last];
    for (int i = 0; i <= 8; ++i)
        rise[i] = (int8_t)((column[i > 0 ? i - 1 : 0] + column[i < 8 ? i : 7]) / 2);
}

/*
 * The line a battler's feet stand on, and how far over it a floating one is.
 * The game's own line (gMonFrontPicCoords) is off by some pixels for many of
 * them, and a shadow that far from the feet is nobody's: the picture says
 * where they are. Its lowest frame does - one that lifts its feet, jumping,
 * leaves the ground.
 */
static float CastGround(unsigned battler, const struct Sprite *sprite, float *hover)
{
    static struct { const void *anims; uint32_t key; int foot; } sFoot[MAX_BATTLERS_COUNT];
    unsigned species = (uint16_t)sprite->data[2];
    bool enemy = GetBattlerSide(battler) != B_SIDE_PLAYER;
    uint32_t key = species | (uint32_t)gBattlerPartyIndexes[battler] << 16 | (uint32_t)gBattlerSpriteIds[battler] << 24;
    bool mon = enemy ? species < NUM_SPECIES && sprite->anims == gMonFrontAnimsPtrTable[species]
                     : sprite->anims == gAnims_MonPic;
    int foot = PictureFoot(sprite->oam.tileNum);

    if (!mon)
        key = gBattlerSpriteIds[battler];
    if (sFoot[battler].anims != sprite->anims || sFoot[battler].key != key || foot > sFoot[battler].foot)
    {
        sFoot[battler].anims = sprite->anims;
        sFoot[battler].key = key;
        sFoot[battler].foot = foot;
    }
    *hover = 0.0f;
    foot = sFoot[battler].foot + 1 - 32;
    if (gBattleSpritesDataPtr->battlerData[battler].behindSubstitute)
        return GetSubstituteSpriteDefault_Y(battler) + foot - BATTLE_CAST_TUCK;
    /* (a trainer's picture is where it was put; it only comes and goes) */
    if (!mon)
        return sprite->y + foot - BATTLE_CAST_TUCK;
    if (enemy)
        *hover = GetBattlerElevation(battler, species);
    return GetBattlerSpriteDefault_Y(battler) + *hover + foot - BATTLE_CAST_TUCK;
}

unsigned VoxelBattle_Casts(VoxelBattleCast *out, unsigned max)
{
    unsigned count = 0;

    if (!gMain.inBattle || gBattleSpritesDataPtr == NULL)
        return 0;
    for (unsigned b = 0; b < gBattlersCount && b < MAX_BATTLERS_COUNT && count < max; ++b)
    {
        unsigned id = gBattlerSpriteIds[b];
        bool enemy = GetBattlerSide(b) != B_SIDE_PLAYER;
        const struct Sprite *sprite;
        VoxelBattleCast *cast = &out[count];

        if ((gAbsentBattlerFlags & (1u << b)) || id >= MAX_SPRITES)
            continue;
        sprite = &gSprites[id];
        /* (a move draws a Pokemon on a background and hides its sprite, which
         * goes on moving with it) */
        if (!sprite->inUse || (sprite->invisible && !CtrBattleAnim_MonOnBg(b))
         || sprite->oam.shape != SPRITE_SHAPE(64x64) || sprite->oam.size != SPRITE_SIZE(64x64)
         || sprite->oam.bpp != ST_OAM_4BPP)
            continue;
        cast->x = sprite->x + sprite->x2;
        cast->y = sprite->y + sprite->y2;
        if (sprite->coordOffsetEnabled)
        {
            cast->x += gSpriteCoordOffsetX;
            cast->y += gSpriteCoordOffsetY;
        }
        cast->ground = CastGround(b, sprite, &cast->hover);
        cast->a = cast->d = 1.0f;
        cast->b = cast->c = 0.0f;
        cast->flipX = cast->flipY = false;
        if (sprite->oam.affineMode & ST_OAM_AFFINE_ON_MASK)
        {
            const struct OamMatrix *m = &gOamMatrices[sprite->oam.matrixNum & 31];
            float det = ((float)m->a * m->d - (float)m->b * m->c) / 256.0f;

            if (fabsf(det) < 1.0f)
                continue;
            cast->a = m->d / det;
            cast->b = -m->b / det;
            cast->c = -m->c / det;
            cast->d = m->a / det;
        }
        else
        {
            cast->flipX = (sprite->oam.matrixNum & ST_OAM_HFLIP) != 0;
            cast->flipY = (sprite->oam.matrixNum & ST_OAM_VFLIP) != 0;
        }
        memset(cast->rise, 0, sizeof(cast->rise));
        if (cast->hover == 0.0f && !cast->flipY)
            CastRise(sprite, cast->flipX, cast->rise);
        cast->tile = sprite->oam.tileNum;
        cast->palette = sprite->oam.paletteNum;
        CastLight(enemy, &cast->slideX, &cast->slideY, &cast->alpha);
        /* One fading in or out takes its shadow with it. */
        if (sprite->oam.objMode == ST_OAM_OBJ_BLEND)
        {
            unsigned eva = GetGpuReg(REG_OFFSET_BLDALPHA) & 31;

            cast->alpha *= (eva > 16 ? 16 : eva) / 16.0f;
        }
        ++count;
    }
    return count;
}
