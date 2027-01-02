/*
 * What the 3D battle's stage search reads of every cell of one layout
 * (voxel_battle.c, ReadCell), for scripts/voxel_stage_scan.py: the engine's
 * own relief, buildings, trees and signs over the shipped data, with the host
 * stand-ins of tests/voxel_scene_dump.c, whose IN file this takes (its shapes
 * being the script's VoxelVisualShape of each cell).
 *
 *     voxel_stage_cells IN OUT
 *
 * OUT: per cell, row major: f32 top, f32 lift, f32 deck (a bridge over
 * it, above the lift; 0 none), u32 slope.
 */
#define main SceneDumpMain
#include "voxel_scene_dump.c"
#undef main

static float TopOf(int x, int z)
{
    float top = 0.0f, tree = 0.0f;
    int metatile = VoxelWorld_GetMetatileId(x, z);

    if (!VoxelBuildings_CellAt(&sMap, x, z, NULL, &top))
        top = 0.0f;
    if (VoxelWorld_UsesTreeSprites(&sMap))
    {
        int part = VoxelTree_Part(sMap.secondaryTileset, metatile);

        if (part >= 0 && part != VOXEL_TREE_GRASS)
            tree = part == VOXEL_TREE_SMALL ? 1.8f : 2.4f;
        else if (VoxelTree_GroundMetatile(sMap.secondaryTileset, metatile) != metatile)
            tree = 2.4f;
        if (tree > top)
            top = tree;
    }
    switch (VoxelWorld_ClassifyTile(x, z))
    {
    case VOXEL_SHAPE_SIGN:
        return top > 1.0f ? top : 1.0f;
    case VOXEL_SHAPE_FURNITURE:
    case VOXEL_SHAPE_TABLE:
    case VOXEL_SHAPE_COUNTER:
    case VOXEL_SHAPE_BED:
        return top > 0.8f ? top : 0.8f;
    default:
        return top;
    }
}

int main(int argc, char **argv)
{
    FILE *in, *out;
    uint16_t head[4];

    if (argc != 3 || (in = fopen(argv[1], "rb")) == NULL || fread(head, 2, 4, in) != 4)
        return 2;
    sMap.layoutId = head[0];
    sMap.width = head[1];
    sMap.height = head[2];
    sMap.indoor = (head[3] & 1) != 0;
    sMap.primaryTileset = (head[3] & 2) ? sGeneral : sOther;
    {
        static const char *const kSecondary[] = {
            sOther, gTileset_Dewford, gTileset_Fortree, gTileset_Mauville, gTileset_Lavaridge,
            gTileset_Rustboro, gTileset_Lilycove, gTileset_EverGrande,
            gTileset_BattleFrontierOutsideWest, gTileset_Mossdeep, gTileset_Fallarbor,
        };
        unsigned secondary = (head[3] >> 2) & 15u;

        sMap.secondaryTileset = secondary < sizeof(kSecondary) / sizeof(kSecondary[0])
                              ? kSecondary[secondary] : sOther;
    }
    sCells = malloc((size_t)head[1] * head[2] * 2);
    sShapes = malloc((size_t)head[1] * head[2]);
    if (fread(sCells, 2, (size_t)head[1] * head[2], in) != (size_t)head[1] * head[2]
     || fread(sShapes, 1, (size_t)head[1] * head[2], in) != (size_t)head[1] * head[2])
        return 2;
    fclose(in);
    if (!VoxelRelief_Init())
        return 3;
    VoxelRegions_Init();
    VoxelBuildings_Init();
    VoxelSign_Init();
    if ((out = fopen(argv[2], "wb")) == NULL)
        return 2;
    for (int z = 0; z < sMap.height; ++z)
        for (int x = 0; x < sMap.width; ++x)
        {
            const int16_t *relief = VoxelRelief_Cell(&sMap, x, z);
            float f[3] = {TopOf(x, z), VoxelRelief_LiftAt(x + 0.5f, z + 0.5f), 0.0f};
            uint32_t slope = relief != NULL && VoxelRelief_IsSlope(relief);

            /* (the elevation the Seaside Cycling Road is ridden at) */
            if (!VoxelBuildings_DeckAt(&sMap, x + 0.5f, z + 0.5f, 4, &f[2]))
                f[2] = 0.0f;
            fwrite(f, 4, 3, out);
            fwrite(&slope, 4, 1, out);
        }
    fclose(out);
    return 0;
}
