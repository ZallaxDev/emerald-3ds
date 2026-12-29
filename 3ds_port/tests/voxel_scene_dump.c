/* What the console builds for one map, chunk by chunk, dumped for the
 * previews and checks of scripts/voxel_engine_view.py: the engine's own code
 * (voxel_mesh_builder.c, voxel_tree.c, voxel_building.c, voxel_lighting.c,
 * voxel_relief.c, voxel_sign.c) over the shipped data (romfs/voxel/*.bin),
 * each chunk built as ctr_voxel.c JobStep builds it - ground row by row,
 * trees, models - into a builder of the console's capacity
 * (VOXEL_CHUNK_SCRATCH), so whatever the console would refuse is refused
 * here too and counted.
 *
 *     voxel_scene_dump IN OUT
 *
 * IN (written by the script): u16 layout id (1-based, gMapLayouts order),
 * u16 width, u16 height, u16 flags (1 indoor, 2 the General primary
 * tileset, 4 Dewford's secondary), width*height u16 metatile ids, then
 * width*height u8 visual shapes (voxel_world.c ClassifyTile as the script
 * reads the behaviours: VoxelVisualShape); optionally u16 n and n u8, one per
 * layout id 1..n: bit 0 its primary tileset is this map's, bit 1 its
 * secondary (voxel_world.c VariantFits: which ground variant of a metatile
 * id is drawn from this map's tilesets - two tilesets can both have one of
 * 0x20F less its upper layer). Optionally, then: u16 the layout's 2x2 border
 * block, u8 for each of them whether it draws nothing but black
 * (voxel_atlas.c VoidBits), u8 how many cells of the belt past the map to
 * build: the belt (VoxelMesh_EmitBorder) round the map, each chunk of it
 * after the map's chunks, as ctr_voxel.c JOB_BORDER builds it (the border
 * tiled from the map's origin; no edge fills, no neighbours).
 *
 * OUT: u32 chunks; per chunk: i16 cx, cy, u32 count, dropped, terrainCount,
 * buildingFirst, statics, i32 page; per static: u32 pageModel, u32 lit,
 * f32 x, y, z (world tiles); then count vertices of f32 x, y, z, u, v,
 * shade, positions in world tiles. Terrain uv are slots of a virtual atlas
 * (id i in slot i of a 64x64 grid), trees' of the tree atlas, models' of
 * their page.
 *
 * On stderr: the time the ground rows took (they cast the shadow rays, the
 * phase that makes chunks slow on the console), for before/after timings;
 * with -DSCENE_LIGHT_COUNTERS also the rays' steps and relief tests. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "voxel_mesh_builder.h"
#include "voxel_regions.h"
#include "voxel_atlas.h"
#include "voxel_building.h"
#include "voxel_relief.h"
#include "voxel_sign.h"
#include "voxel_tree.h"
#if CTR_VOXEL_LIGHTING
#include "voxel_lighting.h"
#endif

#ifdef _WIN32
#include <windows.h>
static double Seconds(void)
{
    LARGE_INTEGER t, f;

    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&f);
    return (double)t.QuadPart / (double)f.QuadPart;
}
#else
#include <time.h>
static double Seconds(void)
{
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + t.tv_nsec * 1e-9;
}
#endif

#define GRID 64u
/* ctr_voxel.c: VOXEL_CHUNK, VOXEL_CHUNK_SCRATCH (with lighting),
 * VOXEL_CHUNK_STATICS */
#define CHUNK 8
#if CTR_VOXEL_LIGHTING
#define SCRATCH (8192u + 64u * 18u)
#else
#define SCRATCH 8192u
#endif
#define STATICS 32u

/* voxel_tree.c compares a map's secondary tileset against their addresses */
const char gTileset_Dewford[1], gTileset_Fortree[1], gTileset_Mauville[1], gTileset_Lavaridge[1],
    gTileset_Rustboro[1], gTileset_Lilycove[1], gTileset_EverGrande[1],
    gTileset_BattleFrontierOutsideWest[1], gTileset_Mossdeep[1], gTileset_Fallarbor[1];
static const char sGeneral[1], sOther[1];

static VoxelMapInstance sMap;
static VoxelAtlasMap sAtlas;
static uint16_t *sCells;
static uint8_t *sShapes;

bool VoxelWorld_UsesTreeSprites(const VoxelMapInstance *m)
{
    return m != NULL && m->primaryTileset == sGeneral; /* as voxel_world.c */
}
const VoxelMapInstance *VoxelWorld_Instance(unsigned i) { return i == 0 ? &sMap : NULL; }
const VoxelMapInstance *VoxelWorld_GetInstanceAt(int x, int y)
{
    return x >= 0 && y >= 0 && x < sMap.width && y < sMap.height ? &sMap : NULL;
}
int VoxelWorld_GetMetatileId(int x, int y)
{
    if (!VoxelWorld_GetInstanceAt(x, y))
        return -1;
    return sCells[y * sMap.width + x];
}
VoxelVisualShape VoxelWorld_ClassifyTile(int x, int y)
{
    int id;

    if (!VoxelWorld_GetInstanceAt(x, y))
        return VOXEL_SHAPE_VOID;
    /* voxel_world.c: a tree's cell is flat, a sign by its region, then the
     * behaviour's shape (the script's) */
    id = VoxelWorld_GetMetatileId(x, y);
    if (VoxelWorld_UsesTreeSprites(&sMap)
     && (VoxelTree_Part(sMap.secondaryTileset, id) >= 0
         || VoxelTree_GroundMetatile(sMap.secondaryTileset, id) != id))
        return VOXEL_SHAPE_FLAT;
    if (VoxelRegions_RoleAt((unsigned)sMap.layoutId, x, y) == VOXEL_ROLE_SIGNPOST)
        return VOXEL_SHAPE_SIGN;
    return (VoxelVisualShape)sShapes[y * sMap.width + x];
}
static uint16_t sBorder[4];
static uint8_t sBorderVoid[4];
static int sBelt;
int VoxelWorld_BorderMetatile(int x, int y)
{
    if (sBelt == 0)
        return -1;
    return sBorder[(x & 1) | (y & 1) << 1];
}
bool VoxelAtlas_IsVoid(const VoxelMapInstance *inst, int metatile)
{
    (void)inst;
    for (unsigned i = 0; i < 4; ++i)
        if (sBelt != 0 && sBorderVoid[i] && sBorder[i] == metatile)
            return true;
    return false;
}
bool VoxelWorld_BorderIsWater(int x, int y) { (void)x; (void)y; return false; }
unsigned VoxelWorld_InstanceCount(void) { return 1; }
/* (one map a run: what the belt keeps by it is good throughout) */
unsigned VoxelWorld_InstanceBuilds(void) { return 1; }
/* the lighting caches what it casts by this: the map never changes here */
uint32_t VoxelWorld_BlockHash(int x0, int y0, int x1, int y1)
{
    uint32_t h = 2166136261u;

    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x)
            h = (h ^ (uint32_t)VoxelWorld_GetMetatileId(x, y)) * 16777619u;
    return h;
}
void VoxelWorld_GetPlayerWorldCoords(float *x, float *z) { *x = 0; *z = 0; }
void VoxelAtlas_SlotUV(unsigned slot, float *u, float *v, float *ue, float *ve)
{
    *u = (slot % GRID) / (float)GRID; *ue = *u + 1.0f / GRID;
    *v = (slot / GRID) / (float)GRID; *ve = *v + 1.0f / GRID;
}
void VoxelAtlas_SolidUV(VoxelSolidColor c, float *u, float *v, float *ue, float *ve)
{
    VoxelAtlas_SlotUV(GRID * GRID - 1 - (unsigned)c, u, v, ue, ve);
}

static void Put32(FILE *f, uint32_t v) { fwrite(&v, 4, 1, f); }

/* the IN file's tilesets per layout (voxel_world.c VariantFits) */
static uint8_t *sSameTilesets;
static unsigned sSameCount;

static bool DumpVariantFits(const VoxelMapInstance *inst, unsigned layout, unsigned metatile)
{
    (void)inst;
    if (layout < 1 || layout > sSameCount)
        return false;
    return (sSameTilesets[layout - 1] & (metatile < 512u ? 1u : 2u)) != 0;
}

int main(int argc, char **argv)
{
    static VoxelVertex verts[SCRATCH];
    VoxelStaticDraw statics[STATICS];
    FILE *in, *out;
    uint16_t head[4];
    uint32_t chunks = 0, total = 0, dropped = 0;
    long countAt;
    double groundSeconds = 0.0;

    if (argc != 3 || (in = fopen(argv[1], "rb")) == NULL)
        return 2;
    if (fread(head, 2, 4, in) != 4)
        return 2;
    sMap.layoutId = head[0];
    sMap.width = head[1];
    sMap.height = head[2];
    sMap.indoor = (head[3] & 1) != 0;
    sMap.primaryTileset = (head[3] & 2) ? sGeneral : sOther;
    /* bits 2-5: the secondary tileset voxel_tree.c tells apart */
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
    {
        uint16_t n;

        if (fread(&n, 2, 1, in) == 1 && n > 0)
        {
            sSameTilesets = malloc(n);
            if (sSameTilesets == NULL || fread(sSameTilesets, 1, n, in) != n)
                return 2;
            sSameCount = n;
            VoxelBuildings_SetVariantFits(DumpVariantFits);
        }
    }
    {
        uint8_t ring;

        if (fread(sBorder, 2, 4, in) == 4 && fread(sBorderVoid, 1, 4, in) == 4
         && fread(&ring, 1, 1, in) == 1)
            sBelt = ring;
    }
    fclose(in);
    for (unsigned i = 0; i < VOXEL_METATILE_IDS; ++i)
        sAtlas.slotOf[i] = (uint16_t)(i + 1);
    if (!VoxelRelief_Init())
        return 3;
    VoxelRegions_Init();
    VoxelBuildings_Init();
    VoxelSign_Init();
#if CTR_VOXEL_LIGHTING
    /* SHADOW QUALITY: VOXEL_SHADOWS=1 builds as HIGH (0, or unset, LOW) */
    if (getenv("VOXEL_SHADOWS") != NULL)
        VoxelLighting_SetQuality(atoi(getenv("VOXEL_SHADOWS")));
    /* VOXEL_SUN="dx,dz[,strength]": the clock's sun instead of the fixed one */
    if (getenv("VOXEL_SUN") != NULL)
    {
        float dx, dz, strength = 1.0f;

        if (sscanf(getenv("VOXEL_SUN"), "%f,%f,%f", &dx, &dz, &strength) >= 2)
            VoxelLighting_SetSun(dx, dz, strength, 0x5A11u);
    }
#endif
    if ((out = fopen(argv[2], "wb")) == NULL)
        return 2;
    countAt = ftell(out);
    Put32(out, 0);
    for (int cy = 0; cy * CHUNK < sMap.height; ++cy)
        for (int cx = 0; cx * CHUNK < sMap.width; ++cx)
        {
            int x0 = cx * CHUNK, y0 = cy * CHUNK, x1 = x0 + CHUNK, y1 = y0 + CHUNK;
            VoxelBuilder b;
            VoxelBuildingCursor cursor = { 0, 0, 0 };
            uint32_t terrainCount, buildingFirst;
            int16_t c[2] = { (int16_t)cx, (int16_t)cy };
            int page;

            if (x1 > sMap.width) x1 = sMap.width;
            if (y1 > sMap.height) y1 = sMap.height;
            VoxelBuilder_Init(&b, verts, SCRATCH);
            b.statics = statics;
            b.staticCapacity = STATICS;
            VoxelBuilder_SetAtlas(&b, &sAtlas);
            VoxelBuilder_SetOrigin(&b, x0, y0);
            b.base = VoxelRelief_Base(&sMap);
#if CTR_VOXEL_LIGHTING
            b.lighting = !sMap.indoor;
            b.lightingRefine = true;
#endif
            VoxelMesh_BeginWindow(x0 - 1, y0 - VOXEL_CHUNK_MARGIN_NORTH, x1 + 1, y1 + 1);
            {
                double start = Seconds();

                for (int row = y0; row < y1; ++row)
                    for (int col = x0; col < x1; ++col)
                        VoxelMesh_EmitGroundRow(&b, &sMap, col, col + 1, row);
                groundSeconds += Seconds() - start;
            }
            terrainCount = b.count;
            for (int row = y0; row < y1; ++row)
                for (int col = x0; col < x1; ++col)
                    VoxelTree_EmitInstance(&b, &sMap, col, row, col + 1, row + 1);
            buildingFirst = b.count;
            while (!VoxelBuildings_EmitSome(&b, &sMap, x0, y0, x1, y1, &cursor, 0xFFFFFFFFu))
                ;
            page = VoxelBuildings_PageOf(&sMap);
            fwrite(c, 2, 2, out);
            Put32(out, b.count);
            Put32(out, b.dropped);
            Put32(out, terrainCount);
            Put32(out, buildingFirst);
            Put32(out, b.staticCount);
            fwrite(&page, 4, 1, out);
            for (unsigned i = 0; i < b.staticCount; ++i)
            {
                float p[3] = { statics[i].x + x0, statics[i].y, statics[i].z + y0 };
                Put32(out, statics[i].pageModel);
                Put32(out, statics[i].lit);
                fwrite(p, 4, 3, out);
            }
            for (unsigned i = 0; i < b.count; ++i)
            {
                const VoxelVertex *v = &b.vertices[i];
                float f[6] = { v->x + x0, v->y, v->z + y0, v->u, v->v, v->shade };
                fwrite(f, 4, 6, out);
            }
            ++chunks;
            total += b.count;
            dropped += b.dropped;
        }
    /* the belt past the map, a chunk of it at a time round the map */
    for (int cy = -1; sBelt != 0 && (cy - 1) * CHUNK < sMap.height + sBelt; ++cy)
        for (int cx = -1; (cx - 1) * CHUNK < sMap.width + sBelt; ++cx)
        {
            int x0 = cx * CHUNK, y0 = cy * CHUNK, x1 = x0 + CHUNK, y1 = y0 + CHUNK;
            VoxelBuilder b;
            int16_t c[2] = { (int16_t)cx, (int16_t)cy };
            int page = -1;

            if (x1 <= -sBelt || y1 <= -sBelt || x0 >= sMap.width + sBelt || y0 >= sMap.height + sBelt)
                continue;
            if (x0 < -sBelt) x0 = -sBelt;
            if (y0 < -sBelt) y0 = -sBelt;
            if (x1 > sMap.width + sBelt) x1 = sMap.width + sBelt;
            if (y1 > sMap.height + sBelt) y1 = sMap.height + sBelt;
            VoxelBuilder_Init(&b, verts, SCRATCH);
            VoxelBuilder_SetAtlas(&b, &sAtlas);
            VoxelBuilder_SetOrigin(&b, cx * CHUNK, cy * CHUNK);
            b.base = VoxelRelief_Base(&sMap);
            VoxelMesh_BeginWindow(x0 - 1, y0 - VOXEL_CHUNK_MARGIN_NORTH, x1 + 1, y1 + 1);
            for (int row = y0; row < y1; ++row)
                for (int col = x0; col < x1; ++col)
                    VoxelMesh_EmitBorder(&b, col, row, col + 1, row + 1);
            if (b.count == 0)
                continue;
            fwrite(c, 2, 2, out);
            Put32(out, b.count);
            Put32(out, b.dropped);
            Put32(out, b.count);
            Put32(out, b.count);
            Put32(out, 0);
            fwrite(&page, 4, 1, out);
            for (unsigned i = 0; i < b.count; ++i)
            {
                const VoxelVertex *v = &b.vertices[i];
                float f[6] = { v->x + cx * CHUNK, v->y, v->z + cy * CHUNK, v->u, v->v, v->shade };
                fwrite(f, 4, 6, out);
            }
            ++chunks;
            total += b.count;
            dropped += b.dropped;
        }
    fseek(out, countAt, SEEK_SET);
    Put32(out, chunks);
    fclose(out);
    printf("%u chunks, %u vertices, %u triangles dropped\n", chunks, total, dropped);
    fprintf(stderr, "ground %.3f ms", groundSeconds * 1000.0);
#if CTR_VOXEL_LIGHTING
    fprintf(stderr, ", %u rays", VoxelLighting_Rays());
#ifdef SCENE_LIGHT_COUNTERS
    fprintf(stderr, ", %u steps, %u surface tests", VoxelLighting_Steps(),
            VoxelLighting_SurfaceTests());
#endif
#endif
    fprintf(stderr, "\n");
    return 0;
}
