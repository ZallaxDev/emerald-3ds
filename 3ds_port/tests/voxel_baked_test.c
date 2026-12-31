/*
 * romfs/voxel/baked.bin against the console's own builder: the game stood in
 * outdoor maps, their chunks and their neighbours' built as ctr_voxel.c
 * builds them and read back from the file, the two compared triangle by
 * triangle; and what must send a chunk back to the builder does.
 *
 *     voxel_baked_test MAPS [step [part parts]]
 *
 * MAPS is gen_voxel_baked.py --world's. Each `step`-th map is looked at,
 * under suns that change from map to map, and then
 * with tiles changed as scripts change them. With a step of 1, every map in
 * every layout and every chunk of its neighbours the view reaches.
 */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "3ds_daynight.h"
#include "bake/voxel_bake_game.h"
#include "voxel_atlas.h"
#include "voxel_baked.h"
#include "voxel_building.h"
#include "voxel_lighting.h"
#include "voxel_mesh_builder.h"
#include "voxel_regions.h"
#include "voxel_relief.h"
#include "voxel_sign.h"
#include "voxel_tree.h"
#include "voxel_vertex_pack.h"

#define CHUNK 8
#define SCRATCH 9344u
#define STATICS 32u

static VoxelVertex sLive[SCRATCH];
static VoxelGpuVertex sPacked[SCRATCH], sBaked[VOXEL_BAKED_MAX_VERTICES];
static uint8_t sPage[SCRATCH / 3u], sWork[65536 + 16];
static uint16_t sIndex[SCRATCH];
static VoxelStaticDraw sLiveStatics[STATICS], sStatics[STATICS];
static VoxelAtlasMap sAtlas;
static uint32_t sReadIds[(VOXEL_METATILE_IDS + 31u) / 32u];
static uint16_t sReadSlots[VOXEL_METATILE_IDS];

/* as ctr_voxel.c JobStart and JobStep, under LOW */
static void BuildLive(VoxelBuilder *b, const VoxelMapInstance *inst, int x0, int y0, int x1, int y1,
                      unsigned *terrain, unsigned *models)
{
    VoxelBuildingCursor cursor = {0};
    VoxelPackStats stats = {0};

    VoxelBuilder_Init(b, sLive, SCRATCH);
    b->statics = sLiveStatics;
    b->staticCapacity = STATICS;
    VoxelBuilder_SetAtlas(b, &sAtlas);
    VoxelBuilder_SetOrigin(b, x0, y0);
    b->base = VoxelRelief_Base(inst);
    VoxelBuilder_SetStretch(b, inst);
    b->lighting = true;
    b->lightingRefine = true;
    VoxelMesh_BeginWindow(x0 - 1, y0 - VOXEL_CHUNK_MARGIN_NORTH, x1 + 1, y1 + 1);
    for (int y = y0; y < y1; ++y)
        VoxelMesh_EmitGroundRow(b, inst, x0, x1, y);
    *terrain = b->count;
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x)
            VoxelTree_EmitInstance(b, inst, x, y, x + 1, y + 1);
    *models = b->count;
    while (!VoxelBuildings_EmitSome(b, inst, x0, y0, x1, y1, &cursor, ~0u))
        ;
    for (unsigned i = 0; i < b->count; i += 3)
    {
        unsigned page = i < *terrain ? (unsigned)(sLive[i].u * 0.5f) : i < *models ? VOXEL_ATLAS_PAGES
                      : VOXEL_ATLAS_PAGES + 1u;

        sPage[i / 3u] = (uint8_t)page;
        for (unsigned k = 0; k < 3 && i < *terrain; ++k)
            sLive[i + k].u -= 2.0f * (float)page;
    }
    VoxelPack_Vertices(sLive, b->count, sPacked, &stats);
    assert(stats.errors == 0);
}

typedef struct
{
    int16_t p[3][3];
    uint8_t range;
    uint8_t first;   /* which of the triangle's own corners came first */
    bool taken;
    const VoxelGpuVertex *v[3];
    int next;
    unsigned when;
} Tri;

static Tri MakeTri(const VoxelGpuVertex *a, const VoxelGpuVertex *b, const VoxelGpuVertex *c, unsigned range)
{
    const VoxelGpuVertex *v[3] = {a, b, c};
    unsigned least = 0;
    Tri t;

    memset(&t, 0, sizeof(t));
    for (unsigned i = 1; i < 3; ++i)
        if (memcmp(&v[i]->x, &v[least]->x, 6) < 0)
            least = i;
    for (unsigned i = 0; i < 3; ++i)
    {
        t.v[i] = v[(least + i) % 3u];
        memcpy(t.p[i], &t.v[i]->x, 6);
    }
    t.range = (uint8_t)range;
    return t;
}

static uint32_t TriHash(const Tri *t)
{
    uint32_t h = 2166136261u ^ t->range;

    for (unsigned i = 0; i < sizeof(t->p); ++i)
        h = (h ^ ((const uint8_t *)t->p)[i]) * 16777619u;
    return (h ^ h >> 13) & 8191u;
}

static double Area(const VoxelGpuVertex *a, const VoxelGpuVertex *b, const VoxelGpuVertex *c)
{
    double ux = b->x - a->x, uy = b->y - a->y, uz = b->z - a->z;
    double vx = c->x - a->x, vy = c->y - a->y, vz = c->z - a->z;
    double x = uy * vz - uz * vy, y = uz * vx - ux * vz, z = ux * vy - uy * vx;

    return sqrt(x * x + y * y + z * z) / (2.0 * 512.0 * 512.0);
}

static struct
{
    unsigned chunks, entered, stale, refusedNear, near, liveTris, same, shades, shadesOff, worstShade;
    unsigned liveVertices, bakedVertices, uvOff, over, swapped, beside;
    double liveArea, bakedArea, worstUv, areaOff;
} sSum;

static const uint8_t *Block(int layoutId)
{
    static uint32_t frame;

    VoxelBaked_Want(layoutId, ++frame);
    while (VoxelBaked_ReadStep())
        ;
    return VoxelBaked_Find(layoutId, true);
}

static VoxelBakedMesh Room(void)
{
    VoxelBakedMesh m;

    memset(&m, 0, sizeof(m));
    m.vertices = sBaked;
    m.vertexRoom = VOXEL_BAKED_MAX_VERTICES;
    m.index = sIndex;
    m.indexRoom = SCRATCH;
    m.statics = sStatics;
    m.staticRoom = STATICS;
    m.work = sWork;
    m.workRoom = sizeof(sWork);
    memset(sReadIds, 0, sizeof(sReadIds));
    m.readIds = sReadIds;
    m.readSlots = sReadSlots;
    return m;
}

static void Compare(const VoxelMapInstance *inst, const uint8_t *block, const VoxelBakedEntry *entry, int cx, int cy,
                    unsigned sun)
{
    static Tri tris[SCRATCH / 3u];
    static int heads[8192];
    const int x0 = inst->originX + cx * CHUNK, y0 = inst->originY + cy * CHUNK;
    const int x1 = x0 + CHUNK < inst->originX + inst->width ? x0 + CHUNK : inst->originX + inst->width;
    const int y1 = y0 + CHUNK < inst->originY + inst->height ? y0 + CHUNK : inst->originY + inst->height;
    VoxelBakedMesh m = Room();
    VoxelBuilder b;
    unsigned terrain, models, range = 0, part = 0;
    double liveArea = 0.0, bakedArea = 0.0;

    BuildLive(&b, inst, x0, y0, x1, y1, &terrain, &models);
    assert(VoxelBaked_Decode(block, entry, inst, cx, cy, &sAtlas, sun, VoxelLighting_Ambient(), &m));
    assert(m.uncovered == 0 && m.unique <= VOXEL_BAKED_MAX_VERTICES && m.count <= SCRATCH && m.count % 3u == 0);
    assert(m.staticCount == b.staticCount);
    for (unsigned i = 0; i < m.staticCount; ++i)
        assert(sStatics[i].pageModel == sLiveStatics[i].pageModel && sStatics[i].lit == sLiveStatics[i].lit
            && fabsf(sStatics[i].x - sLiveStatics[i].x) < 0.004f && fabsf(sStatics[i].y - sLiveStatics[i].y) < 0.004f
            && fabsf(sStatics[i].z - sLiveStatics[i].z) < 0.004f && sStatics[i].w == sLiveStatics[i].w
            && sStatics[i].d == sLiveStatics[i].d && fabsf(sStatics[i].top - sLiveStatics[i].top) < 0.004f);
    memset(heads, 0xFF, sizeof(heads));
    for (unsigned i = 0; i < b.count; i += 3)
    {
        Tri *t = &tris[i / 3u];
        uint32_t h;

        *t = MakeTri(&sPacked[i], &sPacked[i + 1], &sPacked[i + 2], sPage[i / 3u]);
        h = TriHash(t);
        t->next = heads[h];
        heads[h] = (int)(i / 3u);
        liveArea += Area(&sPacked[i], &sPacked[i + 1], &sPacked[i + 2]);
    }
    for (unsigned i = 0; i < m.count; i += 3)
    {
        Tri t;
        int32_t mid[2] = {0, 0};
        unsigned kind;

        while (i >= m.end[range][part])
            if (++part == VOXEL_BAKED_PARTS)
            {
                part = 0;
                ++range;
                assert(range < VOXEL_BAKED_RANGES);
            }
        kind = range < VOXEL_ATLAS_PAGES ? 0 : range - VOXEL_ATLAS_PAGES + 1u;
        assert(m.boxed[kind][part]);
        for (unsigned k = 0; k < 3; ++k)
        {
            const VoxelGpuVertex *v = &sBaked[sIndex[i + k]];
            const float at[3] = {v->x / 512.0f, v->y / 512.0f, (v->z - v->y) / 512.0f};
            const int32_t q[3] = {v->x, v->y, v->z};

            assert(sIndex[i + k] < m.unique);
            for (unsigned a = 0; a < 3; ++a)
            {
                assert(at[a] >= m.box[kind][part][a] && at[a] <= m.box[kind][part][a + 3u]);
                assert(q[a] >= m.lo[a] && q[a] <= m.hi[a]);
            }
            mid[0] += v->x;
            mid[1] += v->z - v->y;
        }
        (void)mid;
        t = MakeTri(&sBaked[sIndex[i]], &sBaked[sIndex[i + 1]], &sBaked[sIndex[i + 2]], range);
        bakedArea += Area(&sBaked[sIndex[i]], &sBaked[sIndex[i + 1]], &sBaked[sIndex[i + 2]]);
        /* of the triangles built just there (two drawings can share a place,
         * one over the other), the one drawn alike */
        {
            Tri *best = NULL;
            double least = 1e9;

            for (int at = heads[TriHash(&t)]; at >= 0; at = tris[at].next)
            {
                Tri *l = &tris[at];
                double apart = 0.0;

                if (l->taken || l->range != t.range || memcmp(l->p, t.p, sizeof(t.p)) != 0)
                    continue;
                for (unsigned k = 0; k < 3; ++k)
                    apart += fabs(l->v[k]->u - t.v[k]->u) + fabs(l->v[k]->v - t.v[k]->v);
                if (apart < least)
                {
                    least = apart;
                    best = l;
                }
            }
            if (best == NULL)
                continue;
            best->taken = true;
            best->when = i;
            ++sSum.same;
            for (unsigned k = 0; k < 3; ++k)
            {
                double u = fabs(best->v[k]->u - t.v[k]->u), v = fabs(best->v[k]->v - t.v[k]->v);
                unsigned off = (unsigned)abs(best->v[k]->shade - t.v[k]->shade);

                /* (ground: a texel is 1/512 across, 1/256 down) */
                if (range < VOXEL_ATLAS_PAGES)
                {
                    u *= 512.0;
                    v *= 256.0;
                    if (u > sSum.worstUv) sSum.worstUv = u;
                    if (v > sSum.worstUv) sSum.worstUv = v;
                }
                else if (u > 0.001 || v > 0.001)
                {
                    printf("FAIL layout %d chunk %d,%d sun %u range %u: texture %.5f,%.5f built, %.5f,%.5f baked\n",
                           inst->layoutId, cx, cy, sun, range, best->v[k]->u, best->v[k]->v, t.v[k]->u, t.v[k]->v);
                    ++sSum.uvOff;
                }
                ++sSum.shades;
                sSum.shadesOff += off > 16u;
                if (off > sSum.worstShade)
                    sSum.worstShade = off;
            }
        }
    }
    /* which of two drawings in one place is seen is the order they come in */
    for (unsigned i = 0; i < b.count / 3u; ++i)
        for (int at = tris[i].next; at >= 0; at = tris[at].next)
            if (tris[i].taken && tris[at].taken && tris[at].range == tris[i].range
             && memcmp(tris[at].p, tris[i].p, sizeof(tris[i].p)) == 0
             && (fabs(tris[at].v[0]->u - tris[i].v[0]->u) > 0.0001 || fabs(tris[at].v[0]->v - tris[i].v[0]->v) > 0.0001))
            {
                ++sSum.over;
                sSum.swapped += tris[at].when > tris[i].when; /* (`at` was built first) */
            }
    assert(m.end[VOXEL_BAKED_RANGES - 1u][VOXEL_BAKED_PARTS - 1u] == m.count);
    sSum.liveTris += b.count / 3u;
    sSum.liveVertices += b.count;
    sSum.bakedVertices += m.unique;
    sSum.liveArea += liveArea;
    sSum.bakedArea += bakedArea;
    if (fabs(liveArea - bakedArea) > 0.02 * (liveArea + 1.0))
    {
        printf("FAIL layout %d chunk %d,%d sun %u: %.2f tiles of surface built, %.2f baked\n",
               inst->layoutId, cx, cy, sun, liveArea, bakedArea);
        sSum.areaOff += 1.0;
    }
    ++sSum.chunks;
}

/* The chunk of a map stood a level higher: the same one, moved. */
static void Lifted(const VoxelMapInstance *inst, const uint8_t *block, const VoxelBakedEntry *entry, int cx, int cy,
                   unsigned sun)
{
    static VoxelGpuVertex before[VOXEL_BAKED_MAX_VERTICES];
    VoxelMapInstance higher = *inst;
    VoxelBakedMesh a = Room(), b;
    float south = 1.0f - VoxelRelief_Lean();

    assert(VoxelBaked_Decode(block, entry, inst, cx, cy, &sAtlas, sun, 0.7f, &a));
    memcpy(before, sBaked, a.unique * sizeof(before[0]));
    b = Room();
    higher.lift += 16;
    assert(VoxelBaked_Decode(block, entry, &higher, cx, cy, &sAtlas, sun, 0.7f, &b));
    assert(a.unique == b.unique && a.count == b.count);
    for (unsigned i = 0; i < a.unique; ++i)
        assert(sBaked[i].x == before[i].x && sBaked[i].y == before[i].y + 512
            && abs(sBaked[i].z - before[i].z - (int)(512.0f * south)) <= 1
            && sBaked[i].shade == before[i].shade && sBaked[i].u == before[i].u);
}

static VoxelSun SunOf(unsigned key)
{
    CtrDayNightSun sun = CtrDayNight_SunAt((key == VOXEL_BAKED_SUN_MOON ? 1410u : 240u + 15u * (key - 1u)) * 60000u);

    return key == 0 ? (VoxelSun){0.85f, 0.55f, 1.0f, 0} : (VoxelSun){sun.dx, sun.dz, sun.strength, sun.key};
}

/* A damaged chunk is refused or read within its bounds, never worse (the
 * sanitizers watch). */
static void Damage(const VoxelMapInstance *inst, const uint8_t *block, const VoxelBakedEntry *entry, int cx, int cy)
{
    const VoxelBakedLayout *unused = NULL;
    size_t bytes = entry->offset + entry->packed;
    uint8_t *copy = malloc(bytes);
    unsigned seed = 12345, refused = 0;

    (void)unused;
    for (unsigned round = 0; round < 200; ++round)
    {
        VoxelBakedEntry hurt = *entry;
        VoxelBakedMesh m = Room();

        memcpy(copy, block, bytes);
        if (round % 4u == 0)
            hurt.packed = (uint16_t)((seed = seed * 1103515245u + 12345u) >> 16) % entry->packed;
        else if (round % 4u == 1u)
            hurt.raw = (uint16_t)((seed = seed * 1103515245u + 12345u) >> 16);
        else
            for (unsigned k = 0; k < 1u + round % 7u; ++k)
            {
                seed = seed * 1103515245u + 12345u;
                copy[entry->offset + (seed >> 8) % entry->packed] ^= (uint8_t)(1u << (seed & 7u));
            }
        if (!VoxelBaked_Decode(copy, &hurt, inst, cx, cy, &sAtlas, 20, 0.7f, &m))
            ++refused;
        else
            for (unsigned i = 0; i < m.count; ++i)
                assert(sIndex[i] < m.unique);
    }
    assert(refused >= 100);
    free(copy);
}

static void Guards(void)
{
    /* the first map with a baked chunk well inside it */
    const VoxelMapInstance *inst = VoxelWorld_Instance(0);
    const uint8_t *block = Block(inst->layoutId);
    int cx = inst->width / CHUNK / 2, cy = inst->height / CHUNK / 2;
    int x = cx * CHUNK + 3, y = cy * CHUNK + 3;
    const VoxelBakedEntry *entry;
    unsigned was = (unsigned)VoxelWorld_GetMetatileId(x, y);

    assert(block != NULL);
    entry = VoxelBaked_Entry(block, inst, cx, cy);
    assert(entry != NULL);
    Damage(inst, block, entry, cx, cy);
    /* a tile a script changed, in the chunk and in the shade's reach */
    VoxelBakeGame_SetBlock(x, y, was ^ 1u);
    assert(VoxelBaked_Entry(block, inst, cx, cy) == NULL);
    if (cy > 0)
        assert(VoxelBaked_Entry(block, inst, cx, cy - 1) != NULL || cy < 2);
    VoxelBakeGame_SetBlock(x, y, was);
    /* (its whole block again: the collision and elevation count too) */
    assert(VoxelBaked_Entry(block, inst, cx, cy) == NULL
        || VoxelBaked_Entry(block, inst, cx, cy) == entry);
    assert(VoxelBaked_Entry(block, inst, -1, 0) == NULL && VoxelBaked_Entry(block, inst, 0, 999) == NULL);
}

static unsigned Random(unsigned below)
{
    static unsigned seed = 20261231u;

    seed = seed * 1103515245u + 12345u;
    return (seed >> 8) % below;
}

/* What scripts do to a map entered (doors, puzzles, bases): tiles of its own
 * put elsewhere. A chunk still read from the file must be the one the
 * console would build now, however far the change is from it. */
static void Changed(unsigned sun)
{
    const VoxelMapInstance *inst = VoxelWorld_Instance(0);
    const uint8_t *block = Block(inst->layoutId);

    for (unsigned round = 0; block != NULL && round < 6u; ++round)
    {
        const int w = 1 + (int)Random(3), h = 1 + (int)Random(3);
        const int x = (int)Random((unsigned)inst->width), y = (int)Random((unsigned)inst->height);
        const int fx = (int)Random((unsigned)inst->width), fy = (int)Random((unsigned)inst->height);
        unsigned was[3][3] = {{0}};

        for (int j = 0; j < h; ++j)
            for (int i = 0; i < w; ++i)
                if (x + i < inst->width && y + j < inst->height)
                {
                    was[j][i] = VoxelBakeGame_Block(x + i, y + j);
                    VoxelBakeGame_SetBlock(x + i, y + j, VoxelBakeGame_Block((fx + i) % inst->width,
                                                                             (fy + j) % inst->height));
                }
        for (int cy = y / CHUNK - 3; cy <= y / CHUNK + 3; ++cy)
            for (int cx = x / CHUNK - 3; cx <= x / CHUNK + 3; ++cx)
            {
                const VoxelBakedEntry *entry = VoxelBaked_Entry(block, inst, cx, cy);

                if (entry == NULL)
                    continue;
                ++sSum.beside;
                Compare(inst, block, entry, cx, cy, sun);
            }
        for (int j = 0; j < h; ++j)
            for (int i = 0; i < w; ++i)
                if (x + i < inst->width && y + j < inst->height)
                    VoxelBakeGame_SetBlock(x + i, y + j, was[j][i]);
    }
}

int main(int argc, char **argv)
{
    unsigned step = argc > 2 ? (unsigned)atoi(argv[2]) : 7u;
    unsigned part = argc > 3 ? (unsigned)atoi(argv[3]) : 0, parts = argc > 4 ? (unsigned)atoi(argv[4]) : 1u;
    bool guarded = false;
    double same, off;

    setvbuf(stdout, NULL, _IOLBF, 0);
    assert(argc > 1 && step != 0 && parts != 0);
    VoxelBakeGame_Load(argv[1]);
    assert(VoxelRegions_Init() && VoxelRelief_Init() && VoxelBuildings_Init());
    VoxelSign_Init();
    assert(VoxelBaked_Init());
    assert(VoxelBaked_SunKey(0.85f, 0.55f) == 0 && VoxelBaked_SunKey(3.0f, 0.5f) == -1);
    for (unsigned key = 0; key < VOXEL_BAKED_KEYS; ++key)
        assert(VoxelBaked_SunKey(SunOf(key).dx, SunOf(key).dz) == (int)key);
    for (unsigned i = 0; i < VOXEL_METATILE_IDS; ++i)
        sAtlas.slotOf[i] = (uint16_t)(i / VOXEL_SOLID_BASE * VOXEL_ATLAS_MAX_SLOTS + i % VOXEL_SOLID_BASE + 1u);
    for (unsigned i = part * step; i < VoxelBakeGame_Maps(); i += step * parts)
    {
        int group, num, layoutId;
        unsigned sun = 1u + i * 11u % (VOXEL_BAKED_KEYS - 1u);
        VoxelSun s = SunOf(sun);

        VoxelBakeGame_Map(i, &group, &num, &layoutId);
        assert(VoxelBakeGame_Enter(group, num, layoutId));
        VoxelWorld_BuildInstances();
        VoxelLighting_Reset();
        VoxelLighting_SetSun(s.dx, s.dz, s.strength, s.key);
        if (VoxelWorld_Instance(0)->indoor)
            continue;
        if (!guarded && VoxelWorld_Instance(0)->width >= 40 && VoxelWorld_Instance(0)->height >= 40)
        {
            Guards();
            guarded = true;
            assert(VoxelBakeGame_Enter(group, num, layoutId));
        }
        for (unsigned k = 0; k < VoxelWorld_InstanceCount(); ++k)
        {
            const VoxelMapInstance *inst = VoxelWorld_Instance(k);
            const uint8_t *block = inst->indoor ? NULL : Block(inst->layoutId);
            unsigned looked = 0;

            for (int cy = 0; block != NULL && cy * CHUNK < inst->height; ++cy)
                for (int cx = 0; cx * CHUNK < inst->width; ++cx)
                {
                    const VoxelBakedEntry *entry;
                    int ax = inst->originX + cx * CHUNK, ay = inst->originY + cy * CHUNK;
                    const VoxelMapInstance *here = VoxelWorld_Instance(0);

                    /* (as near as the view and its prefetch reach) */
                    if (k != 0 && (ax + CHUNK < -24 || ay + CHUNK < -24 || ax > here->width + 24
                                   || ay > here->height + 24))
                        continue;
                    entry = VoxelBaked_Entry(block, inst, cx, cy);
                    ++*(k == 0 ? &sSum.entered : &sSum.near);
                    if (entry == NULL)
                    {
                        sSum.refusedNear += k != 0;
                        if (k == 0)
                        {
                            const VoxelBakedMap *map = (const VoxelBakedMap *)(const void *)block;
                            const VoxelBakedEntry *had = (const VoxelBakedEntry *)(const void *)(map + 1)
                                                       + cy * map->w + cx;
                            float from, to, add;
                            /* baked, and not for the map as it is: a map
                             * edited since the bake, which the game would
                             * not say either - it builds the chunk itself */
                            bool stale = cx >= map->w || cy >= map->h
                                      || (had->raw != 0 && !VoxelRelief_Stretch(inst, &from, &to, &add));

                            printf("%s: layout %d chunk %d,%d is built, from its own map\n",
                                   stale ? "FAIL, stale" : "note", inst->layoutId, cx, cy);
                            sSum.stale += stale;
                        }
                        continue;
                    }
                    /* every chunk of the map, a few of its neighbours' */
                    if (k == 0 || step == 1u || looked++ % 5u == 0)
                        Compare(inst, block, entry, cx, cy, sun);
                    if (k == 0 && cx == cy)
                        Lifted(inst, block, entry, cx, cy, sun);
                }
        }
        Changed(sun);
    }
    VoxelBaked_Yield();
    assert(guarded || parts > 1);
    same = 100.0 * sSum.same / (sSum.liveTris + 1e-9);
    off = 100.0 * sSum.shadesOff / (sSum.shades + 1e-9);
    printf("%u chunks compared (%u of the maps entered, %u of their neighbours in reach, %u of those built again)\n",
           sSum.chunks, sSum.entered, sSum.near, sSum.refusedNear);
    printf("%u chunks compared beside tiles changed since the bake\n", sSum.beside);
    printf("triangles alike %.2f%%, surface %.4f%% apart, shades apart by over 1/1024: %.3f%% (worst %u/16384), "
           "ground texture at most %.3f texels off, vertices %u -> %u\n",
           same, 100.0 * fabs(sSum.liveArea - sSum.bakedArea) / sSum.liveArea, off, sSum.worstShade, sSum.worstUv,
           sSum.liveVertices, sSum.bakedVertices);
    printf("drawings one over another: %u, in another order: %u\n", sSum.over, sSum.swapped);
    assert(sSum.stale == 0); /* `make` again: baked.bin is older than a map */
    assert(sSum.uvOff == 0 && sSum.areaOff == 0.0 && same > 90.0 && off < 0.5 && sSum.worstUv < 0.08);
    puts("PASS baked chunks: as the console builds them, and refused where the world is another");
    return 0;
}
