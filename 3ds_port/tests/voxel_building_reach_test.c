/*
 * VoxelBuildings_Reaches against what the squares place: on every map, in
 * every layout, each model a square of 8 cells emits past itself lies in the
 * box given for that square, and no map has more such squares than there is
 * room for. A square left out is one whose building the renderer does not
 * look for on screen: ground is seen where it stands (the Battle Frontier).
 *
 *     voxel_building_reach_test MAPS      (gen_voxel_baked.py --world's)
 */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "bake/voxel_bake_game.h"
#include "voxel_building.h"
#include "voxel_mesh_builder.h"
#include "voxel_regions.h"
#include "voxel_relief.h"

#define CHUNK 8
#define SCRATCH 120000u

/* (every model by its own triangles: no list for the static ones) */
static VoxelVertex sVertices[SCRATCH];

int main(int argc, char **argv)
{
    unsigned maps = 0, squares = 0, most = 0, wrong = 0;

    assert(argc > 1);
    VoxelBakeGame_Load(argv[1]);
    assert(VoxelRegions_Init() && VoxelRelief_Init() && VoxelBuildings_Init());
    for (unsigned i = 0; i < VoxelBakeGame_Maps(); ++i)
    {
        const VoxelMapInstance *inst;
        const VoxelBuildingReach *reach;
        int group, num, layoutId;
        unsigned count;

        VoxelBakeGame_Map(i, &group, &num, &layoutId);
        assert(VoxelBakeGame_Enter(group, num, layoutId));
        VoxelWorld_BuildInstances();
        inst = VoxelWorld_Instance(0);
        reach = VoxelBuildings_Reaches(inst, CHUNK, &count);
        maps += count != 0;
        squares += count;
        most = count > most ? count : most;
        if (count >= VOXEL_BUILDING_REACHES)
        {
            printf("FAIL layout %d: %u squares, no room for more\n", layoutId, count);
            ++wrong;
        }
        for (int cy = 0; cy * CHUNK < inst->height; ++cy)
            for (int cx = 0; cx * CHUNK < inst->width; ++cx)
            {
                const VoxelBuildingReach *r = NULL;
                /* its own ground, a cell past it all round */
                float lo[2] = {(float)(cx * CHUNK - 1), (float)(cy * CHUNK - 1)};
                float hi[2] = {(float)((cx + 1) * CHUNK + 1), (float)((cy + 1) * CHUNK + 1)};
                VoxelBuildingCursor cursor = {0};
                VoxelBuilder b;
                float past = 0.0f;

                for (unsigned k = 0; k < count; ++k)
                    if (reach[k].cx == cx && reach[k].cy == cy)
                        r = &reach[k];
                VoxelBuilder_Init(&b, sVertices, SCRATCH);
                b.base = VoxelRelief_Base(inst);
                while (!VoxelBuildings_EmitSome(&b, inst, inst->originX + cx * CHUNK, inst->originY + cy * CHUNK,
                                                inst->originX + (cx + 1) * CHUNK, inst->originY + (cy + 1) * CHUNK,
                                                &cursor, ~0u))
                    ;
                assert(b.count < SCRATCH);
                for (unsigned k = 0; k < b.count; ++k)
                {
                    const float x = sVertices[k].x - (float)inst->originX, y = sVertices[k].y - b.base;
                    const float z = sVertices[k].z - (float)inst->originY - (1.0f - VoxelRelief_Lean()) * b.base;
                    float own, off = 1000.0f;

                    if (r != NULL)
                    {
                        off = fmaxf(fmaxf(r->x0 - x, x - r->x1), fmaxf(r->y0 - y, y - r->y1));
                        off = fmaxf(off, fmaxf(r->z0 - z, z - r->z1));
                    }
                    /* (what stands over the square's own cells is seen with it) */
                    own = fmaxf(fmaxf(fmaxf(lo[0] - x, x - hi[0]), fmaxf(lo[1] - z, z - hi[1])), y - 2.5f);
                    off = fminf(off, own);
                    past = fmaxf(past, off);
                }
                if (past > 0.05f)
                {
                    printf("FAIL layout %d square %d,%d: a model %.2f tiles past the box\n", layoutId, cx, cy, past);
                    ++wrong;
                }
            }
    }
    printf("%u maps with buildings past their square, %u squares, at most %u in one\n", maps, squares, most);
    if (wrong != 0)
        return 1;
    puts("PASS building reaches: every model a square places is in the box it is looked for by");
    return 0;
}
