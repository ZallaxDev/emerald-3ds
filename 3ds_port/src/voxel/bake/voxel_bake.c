/*
 * Bakes a map's chunks for every hour's sun (voxel_baked_format.h): the
 * console's own builder, run on the host over the game's own maps, once a
 * sun, its light left as numbers (voxel_bake_light.h). What the suns build
 * alike is kept once; each primitive has the set of suns it is there under.
 *
 *     voxel_bake MAPS OUT group.num.layoutId
 *
 * MAPS and the block's place in baked.bin are scripts/gen_voxel_baked.py's.
 * OUT gets the layout's block; stdout one line of counts for the script.
 */
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "3ds_daynight.h"
#include "voxel_bake_game.h"
#include "voxel_bake_light.h"
#include "../voxel_atlas.h"
#include "../voxel_baked.h"
#include "../voxel_baked_format.h"
#include "../voxel_building.h"
#include "../voxel_mesh_builder.h"
#include "../voxel_regions.h"
#include "../voxel_relief.h"
#include "../voxel_sign.h"
#include "../voxel_tree.h"
#include "../voxel_vertex_pack.h"

#define CHUNK 8
/* (every sun's build has room: the console's own limit is checked on what
 * comes out, `indices`) */
#define SCRATCH 60000u
#define CONSOLE_SCRATCH 9344u     /* ctr_voxel.c VOXEL_CHUNK_SCRATCH */
#define CONSOLE_STATICS 32u       /* ctr_voxel.c VOXEL_CHUNK_STATICS */

/* ── The atlas ─────────────────────────────────────────────────────────────
 * A virtual one, 64 ids a row, each a unit square with its neighbours a unit
 * off: a coordinate says the id and where in its drawing. */
#define GRID 64u
#define SOLID_FIRST (GRID * GRID - VOXEL_SOLID_SLOTS)

void VoxelAtlas_SlotUV(unsigned slot, float *u0, float *v0, float *u1, float *v1)
{
    *u0 = 2.0f * (float)(slot % GRID);
    *u1 = *u0 + 1.0f;
    *v0 = 2.0f * (float)(slot / GRID);
    *v1 = *v0 + 1.0f;
}

void VoxelAtlas_SolidUV(VoxelSolidColor color, float *u0, float *v0, float *u1, float *v1)
{
    VoxelAtlas_SlotUV(SOLID_FIRST + (unsigned)color, u0, v0, u1, v1);
}

/* (told while an atlas is composed, and asked only of rooms) */
bool VoxelAtlas_IsVoid(const VoxelMapInstance *inst, int metatile)
{
    (void)inst;
    (void)metatile;
    return false;
}

/* (the buildings' pages: never drawn here) */
void VoxelGrade_Texels(void) {}

static void *Grow(void *data, size_t size)
{
    void *grown = realloc(data, size);

    if (grown == NULL)
    {
        fprintf(stderr, "voxel_bake: out of memory\n");
        exit(1);
    }
    return grown;
}

/* ── What the suns build ───────────────────────────────────────────────── */

typedef struct { uint32_t w[3]; } Keys;

typedef struct
{
    int16_t x, y, z, u, v, pad;
    int32_t light;   /* a light's number; RAW | a material without one */
} Point;
#define RAW 0x40000000

typedef struct
{
    Point p[9];
    uint8_t kind, part, type, points;
    uint16_t id;     /* ground: its atlas id */
    int16_t cell;    /* where in the chunk it was built from */
    /* (what makes two the same ends here) */
    Keys keys;
    int32_t next;
    int cluster, at[9], segment;
} Primitive;

static Primitive *sPrims;
static unsigned sPrimCount, sPrimRoom;
#define PRIM_HASH (1u << 17)
static int32_t sPrimHash[PRIM_HASH];

static VoxelBakedMat sMats[VOXEL_BAKED_MAX_TABLE + 1u];
static Keys sMasks[VOXEL_BAKED_MAX_TABLE + 1u];
static struct { uint16_t mat, mask; } sLights[VOXEL_BAKED_MAX_TABLE + 1u];
static unsigned sMatCount, sMaskCount, sLightCount;

/* Why the chunk in hand is left to the console's builder, or NULL. */
static const char *sRefused;

static void Refuse(const char *why)
{
    if (sRefused == NULL)
        sRefused = why;
}

#define FIND_OR_ADD(table, count, value) \
    for (unsigned i = 0; i < (count); ++i) \
        if (memcmp(&(table)[i], &(value), sizeof(value)) == 0) \
            return i; \
    if ((count) == VOXEL_BAKED_MAX_TABLE) \
    { \
        Refuse("tables"); \
        return 0; \
    } \
    (table)[count] = (value); \
    return (count)++;

static unsigned MatOf(VoxelBakedMat mat)
{
    FIND_OR_ADD(sMats, sMatCount, mat)
}

static unsigned MaskOf(Keys mask)
{
    FIND_OR_ADD(sMasks, sMaskCount, mask)
}

static unsigned LightOf(unsigned mat, unsigned mask)
{
    for (unsigned i = 0; i < sLightCount; ++i)
        if (sLights[i].mat == mat && sLights[i].mask == mask)
            return i;
    if (sLightCount == VOXEL_BAKED_MAX_TABLE)
    {
        Refuse("tables");
        return 0;
    }
    sLights[sLightCount].mat = (uint16_t)mat;
    sLights[sLightCount].mask = (uint16_t)mask;
    return sLightCount++;
}

static const uint8_t sPoints[4] = {3, 4, 4, 9}, sIndices[4] = {3, 6, 6, 24};

/* A coordinate as a whole number of its units. A corner cut across a tile or
 * a model's face may fall between two: half a unit off at the most, which is
 * a sixteenth of a texel on the ground and a sixty-fourth or less elsewhere,
 * and the same for all who share the corner. */
static int16_t Whole(float value)
{
    float whole = floorf(value + 0.5f);

    if (whole < -32768.0f || whole > 32767.0f)
    {
        Refuse("a texture coordinate out of range");
        return 0;
    }
    return (int16_t)whole;
}

/* A primitive the sun `key` builds; `texW`, `texH` its texture's size in
 * units (trees, models). */
static void Note(const VoxelVertex *const *v, unsigned type, unsigned kind, int cell, unsigned key,
                 float texW, float texH)
{
    Primitive p;
    VoxelPackStats stats = {0};
    float south = 0.0f, east = 0.0f;
    uint32_t hash = 2166136261u;

    memset(&p, 0, sizeof(p));
    p.kind = (uint8_t)kind;
    p.cell = (int16_t)cell;
    p.type = (uint8_t)type;
    p.points = sPoints[type];
    if (kind == VOXEL_BAKED_GROUND)
        p.id = (uint16_t)((unsigned)(v[0]->u * 0.5f) + GRID * (unsigned)(v[0]->v * 0.5f));
    for (unsigned i = 0; i < p.points; ++i)
    {
        Point *q = &p.p[i];
        float shade = v[i]->shade;

        q->x = VoxelPack_Quantise(v[i]->x, VOXEL_POS_SCALE, &stats);
        q->y = VoxelPack_Quantise(v[i]->y, VOXEL_POS_SCALE, &stats);
        q->z = VoxelPack_Quantise(v[i]->z, VOXEL_POS_SCALE, &stats);
        if (kind == VOXEL_BAKED_GROUND)
        {
            q->u = Whole((v[i]->u - 2.0f * (float)(p.id % GRID)) * 128.0f);
            q->v = Whole((v[i]->v - 2.0f * (float)(p.id / GRID)) * 128.0f);
            if (q->u < 0 || q->v < 0 || q->u > 128 || q->v > 128)
                Refuse("ground drawn past its tile");
        }
        else
        {
            q->u = Whole(v[i]->u * texW);
            q->v = Whole((1.0f - v[i]->v) * texH);
        }
        if (shade >= 2.0f)
            q->light = (int32_t)shade;
        else
            q->light = (int32_t)(RAW | MatOf((VoxelBakedMat){(uint16_t)lrintf(shade * 32768.0f), 0, 0, 0}));
        south += v[i]->z - v[i]->y;
        east += v[i]->x;
    }
    if (stats.errors != 0)
        Refuse("a vertex out of range");
    /* ctr_voxel.c SortPart: north-west, north-east, south-east, south-west */
    {
        bool isSouth = south >= 0.5f * CHUNK * p.points, isEast = east >= 0.5f * CHUNK * p.points;

        p.part = (uint8_t)(isSouth ? (isEast ? 2 : 3) : (isEast ? 1 : 0));
    }
    if (type == VOXEL_BAKED_TRI)
    {
        /* its least corner first: the same triangle however it came */
        unsigned least = 0;
        Point turned[3];

        for (unsigned i = 1; i < 3; ++i)
            if (memcmp(&p.p[i], &p.p[least], sizeof(Point)) < 0)
                least = i;
        for (unsigned i = 0; i < 3; ++i)
            turned[i] = p.p[(least + i) % 3u];
        memcpy(p.p, turned, sizeof(turned));
    }
    for (size_t i = 0; i < offsetof(Primitive, keys); ++i)
        hash = (hash ^ ((const uint8_t *)&p)[i]) * 16777619u;
    hash = (hash ^ hash >> 15) & (PRIM_HASH - 1u);
    for (int32_t i = sPrimHash[hash]; i != 0; i = sPrims[i - 1].next)
        if (memcmp(&sPrims[i - 1], &p, offsetof(Primitive, keys)) == 0)
        {
            sPrims[i - 1].keys.w[key >> 5] |= 1u << (key & 31u);
            return;
        }
    if (sPrimCount == sPrimRoom)
    {
        sPrimRoom = sPrimRoom != 0 ? sPrimRoom * 2u : 65536u;
        sPrims = Grow(sPrims, sPrimRoom * sizeof(*sPrims));
    }
    p.keys.w[key >> 5] = 1u << (key & 31u);
    p.next = sPrimHash[hash];
    sPrims[sPrimCount++] = p;
    sPrimHash[hash] = (int32_t)sPrimCount;
}

static bool SameVertex(const VoxelVertex *a, const VoxelVertex *b)
{
    return memcmp(a, b, sizeof(*a)) == 0;
}

/* The triangles from..end of the builder's, as the primitives they came of. */
static void Take(const VoxelVertex *v, unsigned from, unsigned end, unsigned kind, int cell, unsigned key,
                 float texW, float texH)
{
    while (from < end)
    {
        const VoxelVertex *t = v + from, *q[9];
        unsigned tag = gVoxelBakeTag[from / 3u];

        if (tag == VOXEL_BAKE_NINE)
        {
            /* four quads, each a b c, a c d (RawQuad, uncut) */
            q[0] = t;
            q[1] = t + 1;
            q[4] = t + 2;
            q[3] = t + 5;
            q[2] = t + 7;
            q[5] = t + 8;
            q[7] = t + 14;
            q[6] = t + 17;
            q[8] = t + 20;
            Note(q, VOXEL_BAKED_NINE, kind, cell, key, texW, texH);
            from += 24;
        }
        else if (tag == VOXEL_BAKE_FIXED || tag == VOXEL_BAKE_FREE
              || (from + 6u <= end && gVoxelBakeTag[from / 3u + 1u] == VOXEL_BAKE_TRIANGLE
                  && SameVertex(t, t + 3) && SameVertex(t + 2, t + 4)))
        {
            q[0] = t;
            q[1] = t + 1;
            q[2] = t + 2;
            q[3] = t + 5;
            Note(q, tag == VOXEL_BAKE_FREE ? VOXEL_BAKED_FREE : VOXEL_BAKED_FIXED, kind, cell, key, texW, texH);
            from += 6;
        }
        else
        {
            q[0] = t;
            q[1] = t + 1;
            q[2] = t + 2;
            Note(q, VOXEL_BAKED_TRI, kind, cell, key, texW, texH);
            from += 3;
        }
    }
}

/* ── The light ───────────────────────────────────────────────────────────── */

static bool KeyLit(const VoxelBakeLight *light, unsigned k)
{
    return (light->lit[k >> 5] >> (k & 31u) & 1u) != 0;
}

static bool FacesSun(const VoxelBakeLight *light, unsigned k)
{
    return light->n[1] - gVoxelBakeSuns[k].dx * light->n[0] - gVoxelBakeSuns[k].dz * light->n[2] > 0.0f;
}

static unsigned Count(Keys k)
{
    return (unsigned)(__builtin_popcount(k.w[0]) + __builtin_popcount(k.w[1]) + __builtin_popcount(k.w[2]));
}

typedef struct { unsigned light; Keys care, lit; } Wanted;

static int MoreCare(const void *a, const void *b)
{
    const Wanted *x = a, *y = b;
    unsigned cx = Count(x->care), cy = Count(y->care);

    return cx != cy ? (cx > cy ? -1 : 1) : (x->light > y->light) - (x->light < y->light);
}

/*
 * Each light in use to a material and a mask. A mask's bit is only read
 * where the face looks to that sun: elsewhere it is free, so a light takes a
 * mask already there that agrees where it matters, and the free bits of a
 * new one follow the hour before, which packs best.
 */
static void SettleLights(void)
{
    static Wanted *wanted;
    static int32_t *number;
    static unsigned room;
    unsigned count = 0;

    if (room < gVoxelBakeLightCount)
    {
        room = gVoxelBakeLightCount * 2u;
        wanted = Grow(wanted, room * sizeof(*wanted));
        number = Grow(number, room * sizeof(*number));
    }
    for (unsigned i = 0; i < gVoxelBakeLightCount; ++i)
        number[i] = -1;
    for (unsigned i = 0; i < sPrimCount; ++i)
        for (unsigned j = 0; j < sPrims[i].points; ++j)
        {
            int32_t light = sPrims[i].p[j].light;

            if (!(light & RAW) && number[light] < 0)
            {
                number[light] = 0;
                wanted[count++].light = (unsigned)light;
            }
        }
    for (unsigned i = 0; i < count; ++i)
    {
        Wanted *w = &wanted[i];
        VoxelBakeLight *light = &gVoxelBakeLights[w->light];
        bool last = true;

        VoxelBake_Visible(light);
        memset(&w->care, 0, sizeof(w->care));
        memset(&w->lit, 0, sizeof(w->lit));
        for (unsigned k = 1; k < VOXEL_BAKED_KEYS; ++k)
            if (FacesSun(light, k))
            {
                last = KeyLit(light, k);
                break;
            }
        for (unsigned step = 0; step < VOXEL_BAKED_KEYS; ++step)
        {
            /* the day through, the moon, the legacy sun */
            unsigned k = (step + 1u) % VOXEL_BAKED_KEYS;

            if (FacesSun(light, k))
            {
                last = KeyLit(light, k);
                w->care.w[k >> 5] |= 1u << (k & 31u);
            }
            if (last)
                w->lit.w[k >> 5] |= 1u << (k & 31u);
        }
    }
    qsort(wanted, count, sizeof(*wanted), MoreCare);
    for (unsigned i = 0; i < count; ++i)
    {
        const Wanted *w = &wanted[i];
        const VoxelBakeLight *light = &gVoxelBakeLights[w->light];
        VoxelBakedMat mat = {(uint16_t)lrintf(light->art * light->contact * 32768.0f),
                             (int16_t)lrintf(light->n[0] * 16384.0f), (int16_t)lrintf(light->n[1] * 16384.0f),
                             (int16_t)lrintf(light->n[2] * 16384.0f)};
        unsigned mask;

        for (mask = 0; mask < sMaskCount; ++mask)
        {
            uint32_t apart = 0;

            for (unsigned j = 0; j < 3; ++j)
                apart |= (sMasks[mask].w[j] ^ w->lit.w[j]) & w->care.w[j];
            if (apart == 0)
                break;
        }
        if (mask == sMaskCount)
            mask = MaskOf(w->lit);
        number[w->light] = (int32_t)LightOf(MatOf(mat), mask);
    }
    for (unsigned i = 0; i < sPrimCount; ++i)
        for (unsigned j = 0; j < sPrims[i].points; ++j)
        {
            int32_t *light = &sPrims[i].p[j].light;

            *light = *light & RAW ? (int32_t)LightOf((unsigned)*light & 0xFFFFu, 0) : number[*light];
        }
}

/* ── Clusters and segments ───────────────────────────────────────────────── */

typedef struct
{
    uint8_t kind;
    uint16_t id;
    int16_t cell;
    unsigned count;
    int next;
    Point p[256];
} Cluster;

static Cluster *sClusters;
static unsigned sClusterCount, sClusterRoom;

typedef struct { unsigned kind, part, cluster, mask, type, count, was, first; } Segment;
static Segment *sSegments;
static unsigned sSegmentCount;

static unsigned PlaceIn(Cluster *c, const Point *p, bool add)
{
    unsigned i;

    for (i = 0; i < c->count; ++i)
        if (memcmp(&c->p[i], p, sizeof(*p)) == 0)
            return i;
    if (add)
        c->p[c->count++] = *p;
    return i;
}

/* Each primitive into a cluster of its own drawing and cell with room for
 * its points: an index is a byte. */
static void MakeClusters(void)
{
    static int32_t heads[1u << 16];
    static int *order;
    static Cluster *sorted;
    unsigned placed = 0;

    memset(heads, 0xFF, sizeof(heads));
    sClusterCount = 0;
    for (unsigned i = 0; i < sPrimCount; ++i)
    {
        Primitive *p = &sPrims[i];
        unsigned h = ((p->kind * 64u + (unsigned)p->cell) * 4096u + p->id) * 2654435761u >> 16;
        int c;

        for (c = heads[h]; c >= 0; c = sClusters[c].next)
        {
            Cluster *q = &sClusters[c];
            unsigned more = 0;

            if (q->kind != p->kind || q->id != p->id || q->cell != p->cell)
                continue;
            for (unsigned j = 0; j < p->points; ++j)
                more += PlaceIn(q, &p->p[j], false) == q->count;
            if (q->count + more <= 256u)
                break;
        }
        if (c < 0)
        {
            if (sClusterCount == sClusterRoom)
            {
                sClusterRoom = sClusterRoom != 0 ? sClusterRoom * 2u : 256u;
                sClusters = Grow(sClusters, sClusterRoom * sizeof(*sClusters));
            }
            c = (int)sClusterCount++;
            sClusters[c].kind = p->kind;
            sClusters[c].id = p->id;
            sClusters[c].cell = p->cell;
            sClusters[c].count = 0;
            sClusters[c].next = heads[h];
            heads[h] = c;
        }
        for (unsigned j = 0; j < p->points; ++j)
            p->at[j] = (int)PlaceIn(&sClusters[c], &p->p[j], true);
        p->cluster = c;
    }
    /* by kind, the ground first */
    order = Grow(order, (sClusterCount + 1u) * sizeof(*order));
    sorted = Grow(sorted, (sClusterCount + 1u) * sizeof(*sorted));
    for (unsigned kind = 0; kind < VOXEL_BAKED_KINDS; ++kind)
        for (unsigned c = 0; c < sClusterCount; ++c)
            if (sClusters[c].kind == kind)
            {
                order[c] = (int)placed;
                sorted[placed++] = sClusters[c];
            }
    memcpy(sClusters, sorted, sClusterCount * sizeof(*sClusters));
    for (unsigned i = 0; i < sPrimCount; ++i)
        sPrims[i].cluster = order[sPrims[i].cluster];
}

static int BySegment(const void *a, const void *b)
{
    const Segment *x = a, *y = b;

#define BY(field) if (x->field != y->field) return x->field < y->field ? -1 : 1;
    BY(kind) BY(part) BY(cluster) BY(mask) BY(type) BY(was)
#undef BY
    return 0;
}

static void MakeSegments(void)
{
    static int32_t heads[1u << 15];
    static unsigned *place;

    memset(heads, 0xFF, sizeof(heads));
    sSegments = Grow(sSegments, (sPrimCount + 1u) * sizeof(*sSegments));
    sSegmentCount = 0;
    for (unsigned i = 0; i < sPrimCount; ++i)
    {
        Primitive *p = &sPrims[i];
        Keys keys = p->keys;
        unsigned mask, h;
        int s;

        if (keys.w[0] == ~0u && keys.w[1] == ~0u && (keys.w[2] & 3u) == 3u)
            keys.w[2] = ~0u; /* always: mask 0 */
        mask = MaskOf(keys);
        h = (((unsigned)p->cluster * 16u + p->part * 4u + p->type) * 8192u + mask) * 2654435761u >> 17;
        for (;; h = (h + 1u) & ((1u << 15) - 1u))
        {
            s = heads[h];
            if (s < 0)
                break;
            if (sSegments[s].cluster == (unsigned)p->cluster && sSegments[s].part == p->part
             && sSegments[s].mask == mask && sSegments[s].type == p->type && sSegments[s].count < 256u)
                break;
        }
        if (s < 0)
        {
            if (sSegmentCount >= 20000u)
            {
                Refuse("segments");
                return;
            }
            s = heads[h] = (int32_t)sSegmentCount++;
            sSegments[s] = (Segment){p->kind, p->part, (unsigned)p->cluster, mask, p->type, 0, (unsigned)s, 0};
        }
        ++sSegments[s].count;
        p->segment = s;
    }
    qsort(sSegments, sSegmentCount, sizeof(*sSegments), BySegment);
    place = Grow(place, (sSegmentCount + 1u) * sizeof(*place));
    for (unsigned s = 0; s < sSegmentCount; ++s)
        place[sSegments[s].was] = s;
    for (unsigned i = 0; i < sPrimCount; ++i)
        sPrims[i].segment = (int)place[sPrims[i].segment];
}

/* ── Written out ─────────────────────────────────────────────────────────── */

typedef struct { uint8_t *data; size_t count, room; } Bytes;

static void Put(Bytes *b, const void *data, size_t count)
{
    if (b->count + count > b->room)
    {
        b->room = (b->count + count) * 2u + 65536u;
        b->data = Grow(b->data, b->room);
    }
    if (count != 0)
        memcpy(b->data + b->count, data, count);
    b->count += count;
}

static void Align(Bytes *b)
{
    static const uint8_t zero[4];

    Put(b, zero, (4u - (b->count & 3u)) & 3u);
}

/*
 * How the console finds a ground cluster's drawing: as the metatile of a
 * cell near by, or the ground under the tree of one, so the file names no
 * drawing of the game's; an id only for what the atlas makes of its own.
 * The cell is one the chunk's guard covers, or it might no longer be so.
 */
static unsigned TileOf(const VoxelBakedFile *file, const VoxelMapInstance *inst, int x0, int y0, int x1, int y1,
                       int cell, unsigned id, unsigned *literal)
{
    const int cx = x0 + cell % CHUNK, cy = y0 + cell / CHUNK;
    int best = 1 << 30;
    unsigned tile = 0;

    if (id >= SOLID_FIRST)
        return VOXEL_BAKED_TILE(VOXEL_BAKED_TILE_SOLID, id - SOLID_FIRST);
    if (id < VOXEL_METATILE_REAL)
        for (int y = y0 - file->north; y < y1 + file->south; ++y)
            for (int x = x0 - file->west; x < x1 + file->east; ++x)
            {
                int away = (abs(x - cx) + abs(y - cy)) * 2, metatile;
                unsigned kind = VOXEL_BAKED_TILE_CELL;

                if (x - x0 < -16 || x - x0 > 47 || y - y0 < -16 || y - y0 > 47 || away >= best)
                    continue;
                metatile = VoxelWorld_GetMetatileId(x, y);
                if (metatile < 0)
                    continue;
                if ((unsigned)metatile != id)
                {
                    if ((unsigned)VoxelTree_GroundMetatile(inst->secondaryTileset, metatile) != id)
                        continue;
                    kind = VOXEL_BAKED_TILE_UNDER;
                    if (++away >= best)
                        continue;
                }
                best = away;
                tile = VOXEL_BAKED_TILE(kind, VOXEL_BAKED_CELL(x - x0, y - y0));
            }
    if (best < 1 << 30)
        return tile;
    if (id < VOXEL_METATILE_REAL)
        ++*literal;
    return VOXEL_BAKED_TILE(VOXEL_BAKED_TILE_ID, id);
}

static unsigned sLiterals;

static void WriteChunk(Bytes *out, const VoxelBakedFile *file, const VoxelMapInstance *inst, int x0, int y0,
                       int x1, int y1, const VoxelStaticDraw *statics, unsigned staticCount)
{
    VoxelBakedChunk h;
    int32_t box[VOXEL_BAKED_KINDS * 4u][6], lo[3] = {0, 0, 0}, hi[3] = {0, 0, 0};
    unsigned vertices = 0, ground = 0, most = 0;
    uint8_t *index;
    unsigned at = 0;
    bool any = false, wide = sLightCount > 256u || sMatCount > 256u || sMaskCount > 256u;

    memset(&h, 0, sizeof(h));
    for (unsigned i = 0; i < VOXEL_BAKED_KINDS * 4u; ++i)
        for (unsigned a = 0; a < 3; ++a)
        {
            box[i][a] = INT32_MAX;
            box[i][a + 3u] = INT32_MIN;
        }
    for (unsigned i = 0; i < sPrimCount; ++i)
    {
        const Primitive *p = &sPrims[i];
        int32_t *b = box[p->kind * 4u + p->part];

        h.boxes |= (uint16_t)(1u << (p->kind * 4u + p->part));
        for (unsigned j = 0; j < p->points; ++j)
        {
            int32_t q[3] = {p->p[j].x, p->p[j].y, p->p[j].z}, s[3] = {q[0], q[1], q[2] - q[1]};

            for (unsigned a = 0; a < 3; ++a)
            {
                if (!any || q[a] < lo[a]) lo[a] = q[a];
                if (!any || q[a] > hi[a]) hi[a] = q[a];
                if (s[a] < b[a]) b[a] = s[a];
                if (s[a] > b[a + 3u]) b[a + 3u] = s[a];
            }
            any = true;
        }
    }
    for (unsigned k = 0; k < VOXEL_BAKED_KEYS; ++k)
    {
        unsigned indices = 0;

        for (unsigned i = 0; i < sPrimCount; ++i)
            if (sPrims[i].keys.w[k >> 5] >> (k & 31u) & 1u)
                indices += sIndices[sPrims[i].type];
        if (indices > most)
            most = indices;
    }
    for (unsigned c = 0; c < sClusterCount; ++c)
    {
        vertices += sClusters[c].count;
        if (sClusters[c].kind == VOXEL_BAKED_GROUND)
            ground += sClusters[c].count;
    }
    if (vertices > VOXEL_BAKED_MAX_VERTICES)
        Refuse("vertices");
    if (most > CONSOLE_SCRATCH)
        Refuse("triangles");
    if (sClusterCount > VOXEL_BAKED_MAX_TABLE || sSegmentCount > 65535u)
        Refuse("tables");
    if (staticCount > CONSOLE_STATICS)
        Refuse("static models");
    if (sRefused != NULL)
        return;
    h.vertices = (uint16_t)vertices;
    h.groundVertices = (uint16_t)ground;
    h.masks = (uint16_t)sMaskCount;
    h.mats = (uint16_t)sMatCount;
    h.lights = (uint16_t)sLightCount;
    h.clusters = (uint16_t)sClusterCount;
    h.segments = (uint16_t)sSegmentCount;
    h.indices = (uint16_t)most;
    h.statics = (uint8_t)staticCount;
    h.flags = wide ? VOXEL_BAKED_WIDE : 0;
    for (unsigned a = 0; a < 3; ++a)
    {
        h.lo[a] = (int16_t)lo[a];
        h.hi[a] = (int16_t)hi[a];
    }
    Put(out, &h, sizeof(h));
    Put(out, sMasks, sMaskCount * sizeof(*sMasks));
    Put(out, sMats, sMatCount * sizeof(*sMats));
    for (unsigned i = 0; i < sLightCount; ++i)
        if (wide)
            Put(out, &sLights[i], 4);
        else
            Put(out, (uint8_t[2]){(uint8_t)sLights[i].mat, (uint8_t)sLights[i].mask}, 2);
    Align(out);
    for (unsigned c = 0; c < sClusterCount; ++c)
    {
        Cluster *q = &sClusters[c];
        int16_t least[3] = {INT16_MAX, INT16_MAX, INT16_MAX};
        VoxelBakedCluster w;

        for (unsigned i = 0; i < q->count; ++i)
        {
            if (q->p[i].x < least[0]) least[0] = q->p[i].x;
            if (q->p[i].y < least[1]) least[1] = q->p[i].y;
            if (q->p[i].z < least[2]) least[2] = q->p[i].z;
        }
        w = (VoxelBakedCluster){.tile = q->kind == VOXEL_BAKED_GROUND
                ? (uint16_t)TileOf(file, inst, x0, y0, x1, y1, q->cell, q->id, &sLiterals) : 0,
            .last = (uint8_t)(q->count - 1u), .kind = q->kind, .x = least[0], .y = least[1], .z = least[2]};
        Put(out, &w, sizeof(w));
        for (unsigned i = 0; i < q->count; ++i)
        {
            if (q->p[i].x - least[0] > INT16_MAX || q->p[i].y - least[1] > INT16_MAX
             || q->p[i].z - least[2] > INT16_MAX)
                Refuse("a cluster too wide");
            q->p[i].x -= least[0];
            q->p[i].y -= least[1];
            q->p[i].z -= least[2];
        }
    }
    Align(out);
    for (unsigned i = 0, s = 0; i < VOXEL_BAKED_KINDS * 4u; ++i)
        if (h.boxes >> i & 1u)
        {
            unsigned end = s;
            VoxelBakedGroup g;

            while (end < sSegmentCount && sSegments[end].kind * 4u + sSegments[end].part == i)
                ++end;
            g = (VoxelBakedGroup){(uint16_t)(end - s), (uint16_t)sSegments[s].cluster};
            Put(out, &g, sizeof(g));
            s = end;
        }
    for (unsigned i = 0; i < VOXEL_BAKED_KINDS * 4u; ++i)
        if (h.boxes >> i & 1u)
            for (unsigned a = 0; a < 6; ++a)
            {
                int16_t v = (int16_t)box[i][a];

                if (v != box[i][a])
                    Refuse("a box out of range");
                Put(out, &v, 2);
            }
    for (unsigned i = 0; i < staticCount; ++i)
    {
        VoxelPackStats stats = {0};
        const VoxelStaticDraw *s = &statics[i];
        VoxelBakedStatic w = {.pageModel = (uint16_t)s->pageModel, .w = (uint8_t)s->w, .d = (uint8_t)s->d,
            .top = VoxelPack_Quantise(s->top, VOXEL_POS_SCALE, &stats),
            .x = VoxelPack_Quantise(s->x, VOXEL_POS_SCALE, &stats),
            .y = VoxelPack_Quantise(s->y, VOXEL_POS_SCALE, &stats),
            .z = VoxelPack_Quantise(s->z, VOXEL_POS_SCALE, &stats)};

        if (stats.errors != 0 || w.pageModel != s->pageModel || (float)w.w != s->w || (float)w.d != s->d)
            Refuse("a static model out of range");
        Put(out, &w, sizeof(w));
    }
    Align(out);
    for (unsigned s = 0; s < sSegmentCount; ++s)
        Put(out, &(uint16_t){(uint16_t)sSegments[s].mask}, 2);
    for (unsigned s = 0; s < sSegmentCount; ++s)
    {
        unsigned step = s != 0 && sSegments[s - 1u].kind == sSegments[s].kind
                     && sSegments[s - 1u].part == sSegments[s].part
                      ? sSegments[s].cluster - sSegments[s - 1u].cluster : 0;

        if (step > 255u)
            Refuse("clusters far apart");
        Put(out, &(uint8_t){(uint8_t)step}, 1);
    }
    for (unsigned s = 0; s < sSegmentCount; ++s)
        Put(out, &(uint8_t){(uint8_t)(sSegments[s].count - 1u)}, 1);
    for (unsigned s = 0; s < sSegmentCount; ++s)
        Put(out, &(uint8_t){(uint8_t)sSegments[s].type}, 1);
    Align(out);
#define EACH_POINT(...) \
    for (unsigned c = 0; c < sClusterCount; ++c) \
        for (unsigned i = 0; i < sClusters[c].count; ++i) \
        { \
            const Point *q = &sClusters[c].p[i]; \
            __VA_ARGS__ \
        }
    EACH_POINT(Put(out, &q->x, 2); Put(out, &q->y, 2);)
    EACH_POINT(Put(out, &q->z, 2);)
    Align(out);
    EACH_POINT(if (sClusters[c].kind == VOXEL_BAKED_GROUND)
        Put(out, (uint8_t[2]){(uint8_t)q->u, (uint8_t)q->v}, 2);)
    Align(out);
    EACH_POINT(if (sClusters[c].kind != VOXEL_BAKED_GROUND) { Put(out, &q->u, 2); Put(out, &q->v, 2); })
    EACH_POINT(uint16_t light = (uint16_t)q->light; Put(out, &light, wide ? 2 : 1);)
    Align(out);
    for (unsigned s = 0; s < sSegmentCount; ++s)
    {
        sSegments[s].first = at;
        at += sSegments[s].count * sPoints[sSegments[s].type];
        sSegments[s].count = 0;
    }
    index = Grow(NULL, at + 1u);
    for (unsigned i = 0; i < sPrimCount; ++i)
    {
        Segment *s = &sSegments[sPrims[i].segment];

        for (unsigned j = 0; j < sPrims[i].points; ++j)
            index[s->first + s->count * sPrims[i].points + j] = (uint8_t)sPrims[i].at[j];
        ++s->count;
    }
    Put(out, index, at);
    free(index);
    Align(out);
}

/* ── LZ4 ─────────────────────────────────────────────────────────────────── */

#define LZ_BITS 16u

static uint32_t LzWord(const uint8_t *p)
{
    uint32_t w;

    memcpy(&w, p, 4);
    return w;
}

static void LzLength(Bytes *out, unsigned n)
{
    for (; n >= 255u; n -= 255u)
        Put(out, &(uint8_t){255}, 1);
    Put(out, &(uint8_t){(uint8_t)n}, 1);
}

static void LzSequence(Bytes *out, const uint8_t *literals, unsigned count, unsigned away, unsigned match)
{
    unsigned m = match != 0 ? match - 4u : 0;

    Put(out, &(uint8_t){(uint8_t)((count < 15u ? count : 15u) << 4 | (m < 15u ? m : 15u))}, 1);
    if (count >= 15u)
        LzLength(out, count - 15u);
    Put(out, literals, count);
    if (match == 0)
        return;
    Put(out, (uint8_t[2]){(uint8_t)away, (uint8_t)(away >> 8)}, 2);
    if (m >= 15u)
        LzLength(out, m - 15u);
}

/*
 * One LZ4 block, the shortest its matches make: every place's longest match
 * (a chain of up to 256), then the cheapest way through from the end back.
 * A chunk is packed once and read for ever.
 */
static void Pack(Bytes *out, const uint8_t *data, unsigned n)
{
    int32_t *head = Grow(NULL, sizeof(int32_t) << LZ_BITS), *chain = Grow(NULL, (n + 1u) * sizeof(*chain));
    uint32_t *cost = Grow(NULL, (n + 1u) * sizeof(*cost));
    uint16_t *length = Grow(NULL, (n + 1u) * sizeof(*length)), *away = Grow(NULL, (n + 1u) * sizeof(*away));
    uint16_t *take = Grow(NULL, (n + 1u) * sizeof(*take));
    /* the format: the last match begins 12 bytes from the end, 5 are literal */
    unsigned lastStart = n > 12u ? n - 12u : 0, lastEnd = n > 5u ? n - 5u : 0, from = 0;

    memset(head, 0xFF, sizeof(int32_t) << LZ_BITS);
    memset(length, 0, (n + 1u) * sizeof(*length));
    for (unsigned i = 0; i < lastStart; ++i)
    {
        uint32_t h = LzWord(data + i) * 2654435761u >> (32u - LZ_BITS);
        int32_t c = head[h];

        for (unsigned tries = 256; c >= 0 && tries != 0 && i - (unsigned)c <= 65535u; c = chain[c], --tries)
            if (LzWord(data + c) == LzWord(data + i))
            {
                unsigned l = 4;

                while (i + l < lastEnd && data[(unsigned)c + l] == data[i + l])
                    ++l;
                if (i + l <= lastEnd && l > length[i])
                {
                    length[i] = (uint16_t)(l > 65535u ? 65535u : l);
                    away[i] = (uint16_t)(i - (unsigned)c);
                }
            }
        chain[i] = head[h];
        head[h] = (int32_t)i;
    }
    cost[n] = 0;
    for (unsigned i = n; i-- > 0;)
    {
        cost[i] = cost[i + 1u] + 16u; /* (sixteenths of a byte; a long run's lengths are next to nothing) */
        take[i] = 0;
        for (unsigned l = length[i]; l >= 4u; l = l > 24u ? l / 2u + 4u < l ? l / 2u + 4u : l - 1u : l - 1u)
        {
            uint32_t c = cost[i + l] + 3u * 16u + (l >= 19u ? ((l - 19u) / 255u + 1u) * 16u : 0);

            if (c <= cost[i])
            {
                cost[i] = c;
                take[i] = (uint16_t)l;
            }
        }
    }
    for (unsigned i = 0; i < n;)
        if (take[i] != 0)
        {
            LzSequence(out, data + from, i - from, away[i], take[i]);
            i += take[i];
            from = i;
        }
        else
            ++i;
    LzSequence(out, data + from, n - from, 0, 0);
    free(head);
    free(chain);
    free(cost);
    free(length);
    free(away);
    free(take);
}

/* ── A layout ────────────────────────────────────────────────────────────── */

static void MakeSuns(void)
{
    gVoxelBakeSuns[0] = (VoxelSun){0.85f, 0.55f, 1.0f, 0};
    for (unsigned k = 1; k < VOXEL_BAKED_KEYS; ++k)
    {
        /* 23:30: the moon at its full */
        CtrDayNightSun sun = CtrDayNight_SunAt((k == VOXEL_BAKED_SUN_MOON ? 1410u : 240u + 15u * (k - 1u)) * 60000u);

        gVoxelBakeSuns[k] = (VoxelSun){sun.dx, sun.dz, sun.strength, sun.key};
    }
}

/* As far as VoxelLighting_Hash reads for each of the suns. */
static void MakeReach(VoxelBakedFile *file)
{
    file->north = VOXEL_CHUNK_MARGIN_NORTH + 1;
    file->south = 2;
    file->west = file->east = 1;
    for (unsigned k = 0; k < VOXEL_BAKED_KEYS; ++k)
    {
        int x = (int)ceilf(fabsf(gVoxelBakeSuns[k].dx) * VOXEL_LIGHT_REACH);
        int z = (int)ceilf(fabsf(gVoxelBakeSuns[k].dz) * VOXEL_LIGHT_REACH);
        uint8_t *side = gVoxelBakeSuns[k].dx > 0.0f ? &file->west : &file->east;

        if (x + 1 > *side)
            *side = (uint8_t)(x + 1);
        if (gVoxelBakeSuns[k].dz > 0.0f && z + 1 > file->north)
            file->north = (uint8_t)(z + 1);
        if (gVoxelBakeSuns[k].dz < 0.0f && z + 2 > file->south)
            file->south = (uint8_t)(z + 2);
    }
}

static void BakeChunk(Bytes *out, const VoxelBakedFile *file, const VoxelMapInstance *inst, int x0, int y0,
                      int x1, int y1, float pageW, float pageH)
{
    static VoxelVertex vertices[SCRATCH];
    static VoxelStaticDraw statics[64];
    static VoxelAtlasMap atlas;
    VoxelBuilder b;

    for (unsigned i = 0; i < VOXEL_METATILE_IDS; ++i)
        atlas.slotOf[i] = (uint16_t)(i + 1u);
    sRefused = NULL;
    sPrimCount = sMatCount = sMaskCount = sLightCount = 0;
    memset(sPrimHash, 0, sizeof(sPrimHash));
    VoxelBake_Clear();
    MaskOf((Keys){{~0u, ~0u, ~0u}}); /* mask 0: always */
    for (unsigned key = 0; key < VOXEL_BAKED_KEYS; ++key)
    {
        VoxelBuildingCursor models = {0};
        unsigned done;

        gVoxelBakeSun = key;
        /* as ctr_voxel.c JobStart and JobStep build a map's chunk */
        VoxelBuilder_Init(&b, vertices, SCRATCH);
        b.statics = statics;
        b.staticCapacity = 64;
        VoxelBuilder_SetAtlas(&b, &atlas);
        VoxelBuilder_SetOrigin(&b, x0, y0);
        b.base = VoxelRelief_Base(inst);
        VoxelBuilder_SetStretch(&b, inst);
        b.lighting = true;
        b.lightingRefine = true;
        VoxelMesh_BeginWindow(x0 - 1, y0 - VOXEL_CHUNK_MARGIN_NORTH, x1 + 1, y1 + 1);
        for (int y = y0; y < y1; ++y)
            for (int x = x0; x < x1; ++x)
            {
                done = b.count;
                VoxelMesh_EmitGroundRow(&b, inst, x, x + 1, y);
                Take(vertices, done, b.count, VOXEL_BAKED_GROUND, (y - y0) * CHUNK + x - x0, key, 1.0f, 1.0f);
            }
        for (int y = y0; y < y1; ++y)
            for (int x = x0; x < x1; ++x)
            {
                done = b.count;
                VoxelTree_EmitInstance(&b, inst, x, y, x + 1, y + 1);
                Take(vertices, done, b.count, VOXEL_BAKED_TREES, (y - y0) * CHUNK + x - x0, key,
                     128.0f * 32.0f, 256.0f * 32.0f);
            }
        done = b.count;
        while (!VoxelBuildings_EmitSome(&b, inst, x0, y0, x1, y1, &models, ~0u))
            ;
        Take(vertices, done, b.count, VOXEL_BAKED_MODELS, 0, key, pageW, pageH);
        if (b.dropped != 0 || b.uncovered != 0)
            Refuse("the builder's own limits");
    }
    SettleLights();
    MakeClusters();
    MakeSegments();
    if (sRefused == NULL)
        WriteChunk(out, file, inst, x0, y0, x1, y1, statics, b.staticCount);
}

int main(int argc, char **argv)
{
    static VoxelBakedFile file;
    int group, num, layoutId;
    const VoxelMapInstance *inst;
    VoxelBakedMap map;
    VoxelBakedEntry *entries;
    Bytes packed = {0}, raw = {0};
    unsigned chunks, page = 0, pageW = 0, pageH = 0, pageTexH = 0, baked = 0, refused = 0;
    uint64_t rawTotal = 0;
    unsigned mostRaw = 0, mostVertices = 0, mostIndices = 0;
    FILE *out;

    MakeSuns();
    MakeReach(&file);
    if (argc == 2 && strcmp(argv[1], "suns") == 0)
    {
        printf("%u %u %u %u %u\n", VOXEL_BAKED_VERSION, file.north, file.south, file.west, file.east);
        for (unsigned k = 0; k < VOXEL_BAKED_KEYS; ++k)
            printf("%.9g %.9g\n", gVoxelBakeSuns[k].dx, gVoxelBakeSuns[k].dz);
        return 0;
    }
    if (argc != 4 || sscanf(argv[3], "%d.%d.%d", &group, &num, &layoutId) != 3)
    {
        fprintf(stderr, "voxel_bake MAPS OUT group.num.layoutId\nvoxel_bake suns\n");
        return 2;
    }
    VoxelBakeGame_Load(argv[1]);
    if (!VoxelRegions_Init() || !VoxelRelief_Init() || !VoxelBuildings_Init())
    {
        fprintf(stderr, "voxel_bake: the voxel world's files do not load\n");
        return 1;
    }
    VoxelSign_Init();
    if (!VoxelBakeGame_Enter(group, num, layoutId))
    {
        fprintf(stderr, "voxel_bake: no map %d.%d with layout %d\n", group, num, layoutId);
        return 1;
    }
    VoxelWorld_BuildInstances();
    VoxelLighting_Reset();
    VoxelLighting_SetSun(gVoxelBakeSuns[1].dx, gVoxelBakeSuns[1].dz, 1.0f, gVoxelBakeSuns[1].key);
    inst = VoxelWorld_Instance(0);
    memset(&map, 0, sizeof(map));
    map.w = (uint16_t)((inst->width + CHUNK - 1) / CHUNK);
    map.h = (uint16_t)((inst->height + CHUNK - 1) / CHUNK);
    if (VoxelBuildings_PageOf(inst) >= 0)
    {
        page = (unsigned)VoxelBuildings_PageOf(inst);
        VoxelBuildings_PageSize(page, &pageW, &pageH, &pageTexH);
        map.pageW = (uint16_t)pageW;
        map.pageTexH = (uint16_t)pageTexH;
        /* the finest unit its texels fit a short in */
        for (map.uvShift = 7; (pageW > pageH ? pageW : pageH) << map.uvShift > 32767u; --map.uvShift)
            ;
    }
    chunks = (unsigned)map.w * map.h;
    entries = Grow(NULL, chunks * sizeof(*entries));
    memset(entries, 0, chunks * sizeof(*entries));
    for (unsigned i = 0; i < chunks && !inst->indoor; ++i)
    {
        int x0 = (int)(i % map.w) * CHUNK, y0 = (int)(i / map.w) * CHUNK;
        int x1 = x0 + CHUNK < inst->width ? x0 + CHUNK : inst->width;
        int y1 = y0 + CHUNK < inst->height ? y0 + CHUNK : inst->height;
        size_t at = packed.count;
        float unit = (float)(1u << map.uvShift);

        raw.count = 0;
        BakeChunk(&raw, &file, inst, x0, y0, x1, y1, (float)pageW * unit, (float)pageTexH * unit);
        if (sRefused == NULL && raw.count > VOXEL_BAKED_MAX_RAW)
            Refuse("bytes");
        if (sRefused == NULL)
        {
            uint8_t *check = Grow(NULL, raw.count);
            const VoxelBakedChunk *h = (const VoxelBakedChunk *)(const void *)raw.data;

            Pack(&packed, raw.data, (unsigned)raw.count);
            if (packed.count - at > 65535u)
                Refuse("bytes");
            else if (!VoxelBaked_Unpack(packed.data + at, packed.count - at, check, raw.count)
                  || memcmp(check, raw.data, raw.count) != 0)
            {
                fprintf(stderr, "voxel_bake: a chunk does not unpack to itself\n");
                return 1;
            }
            free(check);
            if (raw.count > mostRaw) mostRaw = (unsigned)raw.count;
            if (h->vertices > mostVertices) mostVertices = h->vertices;
            if (h->indices > mostIndices) mostIndices = h->indices;
        }
        if (sRefused != NULL)
        {
            packed.count = at;
            ++refused;
            fprintf(stderr, "layout %d chunk %u,%u is the builder's: %s\n", layoutId, i % map.w, i / map.w, sRefused);
            continue;
        }
        entries[i] = (VoxelBakedEntry){
            .offset = (uint32_t)(sizeof(map) + chunks * sizeof(*entries) + at),
            .guard = VoxelBaked_Guard(&file, inst, x0, y0, x1, y1),
            .packed = (uint16_t)(packed.count - at), .raw = (uint16_t)raw.count};
        rawTotal += raw.count;
        ++baked;
    }
    Align(&packed);
    out = fopen(argv[2], "wb");
    if (out == NULL || fwrite(&map, sizeof(map), 1, out) != 1
     || fwrite(entries, sizeof(*entries), chunks, out) != chunks
     || fwrite(packed.data, 1, packed.count, out) != packed.count || fclose(out) != 0)
    {
        fprintf(stderr, "voxel_bake: cannot write %s\n", argv[2]);
        return 1;
    }
    printf("{\"layout\": %d, \"chunks\": %u, \"baked\": %u, \"refused\": %u, \"raw\": %llu, \"packed\": %zu, "
           "\"mostRaw\": %u, \"mostVertices\": %u, \"mostIndices\": %u, \"literals\": %u}\n",
           layoutId, chunks, baked, refused, (unsigned long long)rawTotal, packed.count, mostRaw, mostVertices,
           mostIndices, sLiterals);
    return 0;
}
