/*
 * The 3D battle's own stage search (src/voxel/voxel_stage.inc) run from every
 * place of a map a battle starts at, and its shots measured: the part of
 * scripts/voxel_stage_scan.py that has to be fast.
 *
 *     voxel_stage_scan IN OUT
 *
 * IN: i32 x0, z0, w, h: the piece of world the file holds (cells), then per
 * cell u8 kind, u8 blocked, u8 slope, u8 plain, f32 top, f32 lift, u32 metatile; u32 n, then
 * per battle i32 x, z (the player's cell), u32 want0, want1, doubles.
 * OUT: per battle the floats of Measure.
 */
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "3ds_video.h"
#include "ctr_battle_layout.h"
#include "voxel_battle.h"
#include "voxel_stage.inc"
#include "voxel_room.h"

typedef struct
{
    uint8_t kind, blocked, slope, plain;
    float top, lift;
    uint32_t metatile;
} Cell;

typedef struct
{
    float shot, scored, score, x, z;
    /* Cells of the world read to choose it. */
    float read;
    /* Pixels a tile at each side's feet and at the bottom of the picture. */
    float near, far, front;
    /* Feet: 0 on the floor, 1 at another height than the other's, 2 inside
     * something, 3 over nothing. */
    float feet[2];
    /* Of each side's picture, what stands in front of it covers. */
    float cover[2];
    /* Of the picture over the text box, the share with nothing drawn. */
    float black;
    /* Pixels a tile of the nearest standing thing in the picture. */
    float biggest;
    /* How far the stage is from the player, tiles. */
    float away;
    /* Of the ground round the battlers, what is not open floor. */
    float crowd;
    /* Of the ground between them, what is not one floor. */
    float way;
    /* A room made of its own tiles is drawn instead. */
    float room;
    float level;
    /* A battler on a cell nobody walks. */
    float shut[2];
    /* The ground at a battler's feet out of sight. */
    float hid;
} Measure;

static Cell *sWorld;
static int32_t sX0, sZ0, sW, sH;

static StageCell WorldCell(int x, int z)
{
    StageCell cell = {GROUND_VOID, true, false, 0.0f, 0.0f};

    if (x >= sX0 && x < sX0 + sW && z >= sZ0 && z < sZ0 + sH)
    {
        const Cell *c = &sWorld[(z - sZ0) * sW + x - sX0];

        cell.kind = c->kind;
        cell.blocked = c->blocked != 0;
        cell.slope = c->slope != 0;
        cell.top = c->top;
        cell.lift = c->lift;
    }
    return cell;
}

static void StageRead(StageCell *cell, int x, int z)
{
    *cell = WorldCell(x, z);
}

/* What the line of sight through a screen point meets, a step at a time over
 * the cells as boxes: 0 nothing, 1 ground, 2 something standing. */
static int Look(const BattleView *v, float tx, float tz, float ground, float sx, float sy, float *depth,
                float *hitZ)
{
    float nx = (sx - CTR_GAME_WIDTH / 2) / (CTR_GAME_WIDTH / 2);
    float ny = (CTR_GAME_HEIGHT / 2 - sy) / (CTR_GAME_HEIGHT / 2);
    float dx = nx * v->tanX, dy = -v->sinP + ny * v->tanY * v->cosP, dz = -v->cosP - ny * v->tanY * v->sinP;

    for (float t = 1.0f; t < 90.0f; t += 0.05f)
    {
        float y = ground + v->eyeY + dy * t, z = tz + v->eyeZ + dz * t;
        StageCell cell;

        if (y > ground + 8.0f)
            continue;
        cell = WorldCell((int)floorf(tx + dx * t), (int)floorf(z));
        *depth = t;
        *hitZ = z;
        if (cell.kind == GROUND_VOID)
        {
            if (y < ground - 0.5f)
                return 0;
            continue;
        }
        if (y <= cell.lift + 0.02f)
            return y < cell.lift - 0.3f ? 2 : 1;
        if (cell.top > STAGE_TALL && y <= cell.lift + cell.top)
            return 2;
    }
    return 0;
}

int main(int argc, char **argv)
{
    FILE *in, *out;
    uint32_t n;

    if (argc != 3 || (in = fopen(argv[1], "rb")) == NULL || (out = fopen(argv[2], "wb")) == NULL
     || fread(&sX0, 4, 1, in) != 1 || fread(&sZ0, 4, 1, in) != 1 || fread(&sW, 4, 1, in) != 1
     || fread(&sH, 4, 1, in) != 1)
        return 2;
    sWorld = malloc(sizeof(Cell) * (size_t)sW * (size_t)sH);
    if (fread(sWorld, sizeof(Cell), (size_t)sW * (size_t)sH, in) != (size_t)sW * (size_t)sH
     || fread(&n, 4, 1, in) != 1)
        return 2;
    for (uint32_t i = 0; i < n; ++i)
    {
        int32_t at[2];
        uint32_t w[3];
        uint8_t want[2];
        StageHunt h;
        Measure m;
        const BattleView *v;
        float ground, fx, fz;
        unsigned black = 0, seen = 0;

        memset(&m, 0, sizeof(m));
        if (fread(at, 4, 2, in) != 2 || fread(w, 4, 3, in) != 3)
            return 2;
        want[0] = (uint8_t)w[0];
        want[1] = (uint8_t)w[1];
        StageHunt_Begin(&h, at[0] + 0.5f, at[1] + 0.5f, (w[2] & 1) != 0, want, (w[2] & 2) != 0 && (w[2] >> 8) <= BATTLE_ROOM_LAST);
        while (!StageHunt_Step(&h, 1u << 30, 1u << 20))
            ;
        v = &h.search.view;
        ground = WorldCell((int)floorf(h.bestX + h.search.feetX[0]), (int)floorf(h.bestZ + h.search.feetZ[0])).lift;
        m.shot = (float)h.bestShot;
        m.scored = (float)h.scored;
        m.score = h.bestScore;
        m.read = (float)sGridRead;
        m.x = h.bestX;
        m.z = h.bestZ;
        fx = h.bestX + h.search.feetX[0] - at[0] - 0.5f;
        fz = h.bestZ + h.search.feetZ[0] - at[1] - 0.5f;
        m.away = sqrtf(fx * fx + fz * fz);
        for (unsigned f = 0; f < h.search.feet; ++f)
        {
            StageCell cell = WorldCell((int)floorf(h.bestX + h.search.feetX[f]),
                                       (int)floorf(h.bestZ + h.search.feetZ[f]));
            float depth = v->eyeY * v->sinP + (v->eyeZ - h.search.feetZ[f]) * v->cosP;
            float fault = cell.kind == GROUND_VOID ? 3.0f : cell.top > STAGE_TALL ? 2.0f
                        : fabsf(cell.lift - ground) > STAGE_LEVEL ? 1.0f : 0.0f;

            if (f < 2)
                *(f == 0 ? &m.near : &m.far) = CTR_GAME_HEIGHT / 2 / (v->tanY * depth);
            if (fault > m.feet[f & 1])
                m.feet[f & 1] = fault;
        }
        {
            float a, b;

            ScreenToGround(v, CTR_GAME_WIDTH / 2, CTR_GAME_HEIGHT, &a, &b);
            m.front = CTR_GAME_HEIGHT / 2 / (v->tanY * (v->eyeY * v->sinP + (v->eyeZ - b) * v->cosP));
        }
        for (int sy = 4; sy < CTR_BATTLE_BOX_TOP; sy += 8)
            for (int sx = 4; sx < CTR_GAME_WIDTH; sx += 8)
            {
                float depth = 0.0f, z = 0.0f;
                int what = Look(v, h.bestX, h.bestZ, ground, (float)sx, (float)sy, &depth, &z);

                ++seen;
                if (what == 0)
                    ++black;
                if (what != 2)
                    continue;
                if (CTR_GAME_HEIGHT / 2 / (v->tanY * depth) > m.biggest)
                    m.biggest = CTR_GAME_HEIGHT / 2 / (v->tanY * depth);
                for (int side = 0; side < 2; ++side)
                {
                    const float *r = h.search.rect[side];

                    if ((float)sx >= r[0] && (float)sx < r[2] && (float)sy >= r[1] && (float)sy < r[3]
                     && z > h.bestZ + h.search.feetZ[side])
                        m.cover[side] += 64.0f / ((r[2] - r[0]) * (r[3] - r[1]));
                }
            }
        m.black = (float)black / (float)seen;
        m.crowd = h.faults.crowd;
        m.way = h.faults.way;
        m.level = h.faults.level;
        m.hid = h.faults.hid;
        for (int i = 0; i < 2; ++i)
            m.shut[i] = WorldCell((int)floorf(h.bestX + h.search.feetX[i]),
                                  (int)floorf(h.bestZ + h.search.feetZ[i])).blocked;
        m.room = (w[2] & 2) != 0 && StageCrowded(&h.faults, (float)(w[2] >> 8) / 100.0f);
        fwrite(&m, sizeof(m), 1, out);
    }
    fclose(in);
    return fclose(out) == 0 ? 0 : 1;
}
