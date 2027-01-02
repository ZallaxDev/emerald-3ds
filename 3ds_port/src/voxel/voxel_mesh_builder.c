/*
 * CPU geometry for the voxel overworld. See voxel_mesh_builder.h.
 *
 * The shapes, heights, face culling rules and the camera-side cutaway are
 * ported from the MIT-licensed src/platform/voxel/voxel_mesh.c of
 * pokeemerald-multiplatform (see NOTICE.md). The immediate-mode emission is
 * replaced by the builder, and the reference's 2048x2048 "wall consumed" array
 * is not ported at all: nothing here remembers what it has already emitted, so
 * a cell can be built without building its neighbours first.
 */

#include <math.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>

#include "voxel_mesh_builder.h"
#include "voxel_who.h"
#ifdef VOXEL_BAKE
#include "bake/voxel_bake_light.h"
#endif
#include "voxel_atlas.h"
#include "voxel_tree.h"
#include "voxel_lighting.h"
#include "voxel_sign.h"
#include "voxel_building.h"
#include "voxel_relief.h"
#include "voxel_regions.h"

/*
 * Face shades, from the greys the reference gives its untextured side faces.
 * Here every face is textured and the shade multiplies the sample, so the
 * ordering is what matters: a lit top, a bright south face towards the camera,
 * a dark north face away from it.
 */
#define SHADE_TOP   1.00f
#define SHADE_SOUTH 0.60f
#define SHADE_NORTH 0.50f
#define SHADE_WEST  0.65f
#define SHADE_EAST  0.55f

/*
 * Solid furniture parts barely vary with facing. The shades above are meant
 * for metatile art, which is bright; a flat colour that is already dark goes
 * to black when multiplied by 0.55, which is how the first build turned every
 * television into a hole in the floor. Enough variation to read as a box, no
 * more.
 */
#define SOLID_LIT   1.00f
#define SOLID_FRONT 0.94f
#define SOLID_BACK  0.88f
#define SOLID_SIDE  0.91f

static int sWindowX0, sWindowY0, sWindowW, sWindowH;

/*
 * Classification of each tile in the window, computed at most once per
 * rebuild. 0 means "not yet", otherwise shape + 1.
 *
 * VoxelWorld_ClassifyTile is not cheap - it reads the block, the collision of
 * up to five neighbours and the metatile behaviour, which reaches into the
 * asset layer - and the rebuild asks for the same tile about five times: once
 * for itself, and once as the neighbour of each of its four neighbours when
 * they decide which faces to cull.
 */
static uint8_t sShapes[VOXEL_WINDOW_MAX * VOXEL_WINDOW_MAX];

VoxelVisualShape VoxelMesh_Classify(int x, int y)
{
    int cx = x - sWindowX0, cy = y - sWindowY0;
    unsigned slot;
    VoxelVisualShape shape;

    if (cx < 0 || cx >= sWindowW || cy < 0 || cy >= sWindowH)
        return VoxelWorld_ClassifyTile(x, y);
    slot = (unsigned)(cy * VOXEL_WINDOW_MAX + cx);
    if (sShapes[slot] != 0)
        return (VoxelVisualShape)(sShapes[slot] - 1);
    shape = VoxelWorld_ClassifyTile(x, y);
    sShapes[slot] = (uint8_t)(shape + 1);
    return shape;
}

void VoxelBuilder_SetStretch(VoxelBuilder *builder, const VoxelMapInstance *inst)
{
    if (!VoxelRelief_Stretch(inst, &builder->stretchFrom, &builder->stretchTo, &builder->stretchAdd))
        builder->stretchAdd = 0.0f;
}

float VoxelBuilder_SunZ(const VoxelBuilder *builder, float z)
{
    const float add = builder->base;

    if (builder->stretchAdd <= 0.0f || z <= builder->stretchFrom)
        return z + add;
    if (z >= builder->stretchTo)
        return z + builder->stretchAdd + add;
    return builder->stretchFrom + (z - builder->stretchFrom)
         * (builder->stretchTo - builder->stretchFrom + builder->stretchAdd)
         / (builder->stretchTo - builder->stretchFrom) + add;
}

float VoxelBuilder_StretchZ(const VoxelBuilder *builder, float z)
{
    /* as far south as the base is high, less the lean of the ground it
     * stands on (voxel_relief.h) */
    return VoxelBuilder_SunZ(builder, z) - VoxelRelief_Lean() * (builder->base + builder->lift);
}

float VoxelBuilder_PlaceZ(const VoxelBuilder *builder, const VoxelVertex *v)
{
    float z = VoxelBuilder_StretchZ(builder, v->z + builder->shift);

    if (!builder->slope)
        return z;
    /* An opening's own surface (`upright`) is leant by its top's height, not
     * its own: the lift is in StretchZ already, so the top less it. At the
     * top's own height that is the very expression of a vertex of the slope,
     * and the two meet to the bit. */
    return z - VoxelRelief_Lean() * (builder->upright ? builder->uprightAt - builder->lift : v->y);
}

void VoxelBuilder_Init(VoxelBuilder *builder, VoxelVertex *storage, unsigned capacity)
{
    builder->vertices = storage;
    builder->capacity = capacity;
    builder->count = 0;
    builder->dropped = 0;
    builder->atlas = NULL;
    builder->uncovered = 0;
    builder->readIds = NULL;
    builder->readSlots = NULL;
    builder->readMixed = false;
    builder->originX = 0.0f;
    builder->originZ = 0.0f;
    builder->lift = 0.0f;
    builder->shift = 0.0f;
    builder->slope = false;
    builder->upright = false;
    builder->uprightAt = 0.0f;
    builder->leanRef = NULL;
    builder->base = 0.0f;
    builder->stretchFrom = builder->stretchTo = builder->stretchAdd = 0.0f;
    builder->artShaded = false;
    builder->lighting = false;
    builder->lightingRefine = true;
    builder->lightingConstant = -1.0f;
    builder->rounded = false;
    builder->vertexFace = false;
    builder->statics = NULL;
    builder->staticCapacity = 0;
    builder->staticCount = 0;
}

void VoxelBuilder_SetOrigin(VoxelBuilder *builder, int originX, int originZ)
{
    builder->originX = (float)originX;
    builder->originZ = (float)originZ;
}

/* Does not clear `uncovered`: a rebuild walks several instances and several
 * atlases, and the caller wants the total. VoxelBuilder_Init clears it. */
void VoxelBuilder_SetAtlas(VoxelBuilder *builder, const struct VoxelAtlasMap *atlas)
{
    builder->atlas = atlas;
}

void VoxelBuilder_Tri(VoxelBuilder *builder, const VoxelVertex *a,
                      const VoxelVertex *b, const VoxelVertex *c)
{
    if (builder->count + 3 > builder->capacity)
    {
        ++builder->dropped;
        return;
    }
    const VoxelVertex *v[3] = { a, b, c };

#ifdef VOXEL_BAKE
    gVoxelBakeTag[builder->count / 3u] = VOXEL_BAKE_TRIANGLE;
#endif
    for (int i = 0; i < 3; ++i)
    {
        VoxelVertex *out = &builder->vertices[builder->count++];

        *out = *v[i];
        out->x -= builder->originX;
        out->y += builder->lift + builder->base;
        out->z = VoxelBuilder_PlaceZ(builder, v[i]) - builder->originZ;
    }
}

void VoxelBuilder_Quad(VoxelBuilder *builder, const VoxelVertex *a, const VoxelVertex *b,
                       const VoxelVertex *c, const VoxelVertex *d)
{
#if CTR_VOXEL_LIGHTING
    if (builder->lighting)
    {
        VoxelLighting_Quad(builder, a, b, c, d);
        return;
    }
#endif
    /* Whole or not at all: half a quad is a sliver along its diagonal. */
    if (builder->count + 6 > builder->capacity)
    {
        builder->dropped += 2;
        return;
    }
    VoxelBuilder_Tri(builder, a, b, c);
    VoxelBuilder_Tri(builder, a, c, d);
#ifdef VOXEL_BAKE
    gVoxelBakeTag[builder->count / 3u - 2u] = VOXEL_BAKE_FIXED;
#endif
}

/* ── Window bookkeeping ─────────────────────────────────────────────────── */

static void WindowReset(int x0, int y0, int x1, int y1)
{
    sWindowX0 = x0;
    sWindowY0 = y0;
    sWindowW = x1 - x0;
    sWindowH = y1 - y0;
    if (sWindowW > VOXEL_WINDOW_MAX) sWindowW = VOXEL_WINDOW_MAX;
    if (sWindowH > VOXEL_WINDOW_MAX) sWindowH = VOXEL_WINDOW_MAX;
    /* Row by row rather than the whole 6.4 KiB: a chunk build opens a
     * rectangle of about 10x18, and clearing the other 6 KiB of a cache it
     * will never touch costs more than the classifications it saves. */
    for (int row = 0; row < sWindowH; ++row)
        memset(&sShapes[row * VOXEL_WINDOW_MAX], 0, (size_t)sWindowW);
}

/* ── UV lookup ──────────────────────────────────────────────────────────── */

/* An id's slot in the bound atlas, noted for the chunk's UV key. */
static unsigned SlotRead(VoxelBuilder *builder, unsigned id)
{
    unsigned slot = builder->atlas->slotOf[id];

    if (builder->readIds != NULL && id < VOXEL_METATILE_IDS)
    {
        uint32_t bit = 1u << (id & 31u);

        if (builder->readIds[id >> 5] & bit)
            builder->readMixed = builder->readMixed || builder->readSlots[id] != slot;
        else
        {
            builder->readIds[id >> 5] |= bit;
            builder->readSlots[id] = (uint16_t)slot;
        }
    }
    return slot;
}

/* Returns false when the atlas has no pixels for this tile's metatile; the
 * caller emits nothing, and `uncovered` has already asked for a rebuild. */
/* UVs of an explicit metatile id in the bound atlas. */
static bool MetatileUV(VoxelBuilder *builder, int metatileId,
                       float *u0, float *v0, float *u1, float *v1)
{
    unsigned slot;

    if (metatileId < 0 || metatileId >= (int)VOXEL_METATILE_IDS)
        return false;
    slot = SlotRead(builder, (unsigned)metatileId);
    if (slot == 0 || slot == VOXEL_SLOT_PENDING)
    {
        ++builder->uncovered;
        return false;
    }
    if (slot == VOXEL_SLOT_ABSENT)
        return false;
    VoxelAtlas_SlotUV(slot - 1, u0, v0, u1, v1);
    return true;
}

bool VoxelMesh_MetatileUV(VoxelBuilder *builder, int metatileId,
                          float *u0, float *v0, float *u1, float *v1)
{
    return MetatileUV(builder, metatileId, u0, v0, u1, v1);
}

bool VoxelMesh_TileUV(VoxelBuilder *builder, int x, int y,
                   float *u0, float *v0, float *u1, float *v1)
{
    unsigned slot;
    int metatile;

    /*
     * Nothing stands on a tile that belongs to no map on screen, and indoors
     * VOID is the black out-of-bounds filler. Asking either for its metatile
     * gives an id the atlas was never built with, which used to be counted as
     * a gap - so a wall whose top reached past the building had the atlas
     * rebuilt, every frame, for geometry that must not be drawn at all.
     */
    if (VoxelMesh_Classify(x, y) == VOXEL_SHAPE_VOID)
        return false;
    metatile = VoxelWorld_GetMetatileId(x, y);
    {
        const VoxelMapInstance *inst = VoxelWorld_GetInstanceAt(x, y);
        if (VoxelWorld_UsesTreeSprites(inst))
            metatile = VoxelTree_GroundMetatile(inst->secondaryTileset, metatile);
    }
    slot = SlotRead(builder, (unsigned)metatile);

    if (slot == 0 || slot == VOXEL_SLOT_PENDING)
    {
        ++builder->uncovered;
        return false;
    }
    if (slot == VOXEL_SLOT_ABSENT)
        return false;
    VoxelAtlas_SlotUV(slot - 1, u0, v0, u1, v1);
    return true;
}

/* ── Face emission ──────────────────────────────────────────────────────── */

/* Horizontal face at height `h`, spanning the tile inset from its edges. */
void VoxelMesh_Top(VoxelBuilder *b, float wx, float wz, float h, float inset,
                    float u0, float v0, float u1, float v1, float shade)
{
    float x0 = wx + inset, x1 = wx + 1.0f - inset;
    float z0 = wz + inset, z1 = wz + 1.0f - inset;

    VoxelBuilder_Quad(b,
        &(VoxelVertex){x0, h, z0, u0, v0, shade},
        &(VoxelVertex){x1, h, z0, u1, v0, shade},
        &(VoxelVertex){x1, h, z1, u1, v1, shade},
        &(VoxelVertex){x0, h, z1, u0, v1, shade});
}

void VoxelMesh_South(VoxelBuilder *b, float wx, float wz, float yBottom, float yTop,
                      float inset, float u0, float v0, float u1, float v1)
{
    float x0 = wx + inset, x1 = wx + 1.0f - inset, z = wz + 1.0f - inset;

    VoxelBuilder_Quad(b,
        &(VoxelVertex){x0, yBottom, z, u0, v1, SHADE_SOUTH},
        &(VoxelVertex){x1, yBottom, z, u1, v1, SHADE_SOUTH},
        &(VoxelVertex){x1, yTop,    z, u1, v0, SHADE_SOUTH},
        &(VoxelVertex){x0, yTop,    z, u0, v0, SHADE_SOUTH});
}

void VoxelMesh_North(VoxelBuilder *b, float wx, float wz, float yBottom, float yTop,
                      float inset, float u0, float v0, float u1, float v1)
{
    float x0 = wx + inset, x1 = wx + 1.0f - inset, z = wz + inset;

    VoxelBuilder_Quad(b,
        &(VoxelVertex){x1, yBottom, z, u0, v1, SHADE_NORTH},
        &(VoxelVertex){x0, yBottom, z, u1, v1, SHADE_NORTH},
        &(VoxelVertex){x0, yTop,    z, u1, v0, SHADE_NORTH},
        &(VoxelVertex){x1, yTop,    z, u0, v0, SHADE_NORTH});
}

void VoxelMesh_West(VoxelBuilder *b, float wx, float wz, float yBottom, float yTop,
                     float inset, float u0, float v0, float u1, float v1)
{
    float x = wx + inset, z0 = wz + inset, z1 = wz + 1.0f - inset;

    VoxelBuilder_Quad(b,
        &(VoxelVertex){x, yBottom, z0, u0, v1, SHADE_WEST},
        &(VoxelVertex){x, yBottom, z1, u1, v1, SHADE_WEST},
        &(VoxelVertex){x, yTop,    z1, u1, v0, SHADE_WEST},
        &(VoxelVertex){x, yTop,    z0, u0, v0, SHADE_WEST});
}

void VoxelMesh_East(VoxelBuilder *b, float wx, float wz, float yBottom, float yTop,
                     float inset, float u0, float v0, float u1, float v1)
{
    float x = wx + 1.0f - inset, z0 = wz + inset, z1 = wz + 1.0f - inset;

    VoxelBuilder_Quad(b,
        &(VoxelVertex){x, yBottom, z1, u0, v1, SHADE_EAST},
        &(VoxelVertex){x, yBottom, z0, u1, v1, SHADE_EAST},
        &(VoxelVertex){x, yTop,    z0, u1, v0, SHADE_EAST},
        &(VoxelVertex){x, yTop,    z1, u0, v0, SHADE_EAST});
}

/* ── Single tiles ───────────────────────────────────────────────────────── */

/* Height of the block a shape is drawn as, or 0 for a flat tile.
 * The values are the reference's. Terrain has none: what stands
 * up outdoors is modelled or read off its drawing, never raised from here.
 * Water lies flush with the ground: recessed, its rim drew a line along every
 * shore that the art, which already draws its own bank, does not have. */
static float ShapeHeight(VoxelVisualShape shape)
{
    switch (shape)
    {
    case VOXEL_SHAPE_DECAL:   return 0.02f; /* rugs and mats, just off the floor */
    case VOXEL_SHAPE_COUNTER: return 0.70f;
    default:                  return 0.0f;
    }
}

/* ── Furniture ──────────────────────────────────────────────────────────── */

/* A box of one flat colour, inset from the tile edges. Used for the parts the
 * reference draws untextured: table sides and legs, television bodies. */
static void EmitSolidBox(VoxelBuilder *b, float wx, float wz, VoxelSolidColor color,
                         float x0, float z0, float x1, float z1, float yBottom, float yTop)
{
    float u0, v0, u1, v1;

    /* Written out rather than routed through the face helpers, which span a
     * whole tile; a leg is a tenth of one. */
    VoxelAtlas_SolidUV(color, &u0, &v0, &u1, &v1);
    VoxelBuilder_Quad(b,
        &(VoxelVertex){wx + x0, yTop, wz + z0, u0, v0, SOLID_LIT},
        &(VoxelVertex){wx + x1, yTop, wz + z0, u1, v0, SOLID_LIT},
        &(VoxelVertex){wx + x1, yTop, wz + z1, u1, v1, SOLID_LIT},
        &(VoxelVertex){wx + x0, yTop, wz + z1, u0, v1, SOLID_LIT});
    /* South */
    VoxelBuilder_Quad(b,
        &(VoxelVertex){wx + x0, yBottom, wz + z1, u0, v1, SOLID_FRONT},
        &(VoxelVertex){wx + x1, yBottom, wz + z1, u1, v1, SOLID_FRONT},
        &(VoxelVertex){wx + x1, yTop,    wz + z1, u1, v0, SOLID_FRONT},
        &(VoxelVertex){wx + x0, yTop,    wz + z1, u0, v0, SOLID_FRONT});
    /* North */
    VoxelBuilder_Quad(b,
        &(VoxelVertex){wx + x1, yBottom, wz + z0, u0, v1, SOLID_BACK},
        &(VoxelVertex){wx + x0, yBottom, wz + z0, u1, v1, SOLID_BACK},
        &(VoxelVertex){wx + x0, yTop,    wz + z0, u1, v0, SOLID_BACK},
        &(VoxelVertex){wx + x1, yTop,    wz + z0, u0, v0, SOLID_BACK});
    /* West */
    VoxelBuilder_Quad(b,
        &(VoxelVertex){wx + x0, yBottom, wz + z0, u0, v1, SOLID_SIDE},
        &(VoxelVertex){wx + x0, yBottom, wz + z1, u1, v1, SOLID_SIDE},
        &(VoxelVertex){wx + x0, yTop,    wz + z1, u1, v0, SOLID_SIDE},
        &(VoxelVertex){wx + x0, yTop,    wz + z0, u0, v0, SOLID_SIDE});
    /* East */
    VoxelBuilder_Quad(b,
        &(VoxelVertex){wx + x1, yBottom, wz + z1, u0, v1, SOLID_SIDE},
        &(VoxelVertex){wx + x1, yBottom, wz + z0, u1, v1, SOLID_SIDE},
        &(VoxelVertex){wx + x1, yTop,    wz + z0, u1, v0, SOLID_SIDE},
        &(VoxelVertex){wx + x1, yTop,    wz + z1, u0, v0, SOLID_SIDE});
}

/*
 * Furniture: VoxelWorld_ClassifyTile announces televisions only (TABLE, BED
 * and DECAL are kept in the enum for the scene dumps but never produced).
 */
static void EmitFurniture(VoxelBuilder *builder, int x, int y,
                          float u0, float v0, float u1, float v1)
{
    float wx = (float)x, wz = (float)y;
    /* A television: a stand, a screen facing south, and a dark body. */
    const float stand = 0.3f, top = 1.0f;

    EmitSolidBox(builder, wx, wz, VOXEL_SOLID_GREY,
                 0.0f, 0.0f, 1.0f, 1.0f, 0.0f, stand);
    EmitSolidBox(builder, wx, wz, VOXEL_SOLID_BLACK,
                 0.0f, 0.3f, 1.0f, 0.8f, stand, top);
    /* The metatile's own art is the screen. */
    VoxelBuilder_Quad(builder,
        &(VoxelVertex){wx,        stand, wz + 0.79f, u0, v1, SHADE_SOUTH},
        &(VoxelVertex){wx + 1.0f, stand, wz + 0.79f, u1, v1, SHADE_SOUTH},
        &(VoxelVertex){wx + 1.0f, top,   wz + 0.79f, u1, v0, SHADE_SOUTH},
        &(VoxelVertex){wx,        top,   wz + 0.79f, u0, v0, SHADE_SOUTH});
}

/* A sign or a potted plant: the metatile stood upright across the tile. */
static void EmitUpright(VoxelBuilder *builder, int x, int y,
                        float u0, float v0, float u1, float v1)
{
    float wx = (float)x, wz = (float)y + 0.5f;
    const float height = 1.0f;

    VoxelBuilder_Quad(builder,
        &(VoxelVertex){wx,        0.0f,   wz, u0, v1, SHADE_TOP},
        &(VoxelVertex){wx + 1.0f, 0.0f,   wz, u1, v1, SHADE_TOP},
        &(VoxelVertex){wx + 1.0f, height, wz, u1, v0, SHADE_TOP},
        &(VoxelVertex){wx,        height, wz, u0, v0, SHADE_TOP});
}

/* Tall grass (voxel_tree.h): the atlas id of the cell's tuft and, in
 * `*floor`, the ground laid under it. -1 for any other cell. */
static int TuftCell(const VoxelMapInstance *inst, int x, int y, int *floor)
{
    int tuft;

    if (!VoxelWorld_UsesTreeSprites(inst))
        return -1;
    tuft = VoxelTree_Tuft(inst->secondaryTileset,
                          VoxelTree_GroundMetatile(inst->secondaryTileset, VoxelWorld_GetMetatileId(x, y)),
                          floor);
    return tuft < 0 ? -1 : (int)VOXEL_TUFT_FIRST + tuft;
}

bool VoxelMesh_TuftAt(int x, int y)
{
    const VoxelMapInstance *inst = VoxelWorld_GetInstanceAt(x, y);
    const int16_t *relief;
    float foot;
    int floor, ground, wall;
    unsigned sides;

    if (inst == NULL || TuftCell(inst, x, y, &floor) < 0)
        return false;
    relief = VoxelRelief_Cell(inst, x, y);
    if (relief == NULL)
        return VoxelWorld_ClassifyTile(x, y) == VOXEL_SHAPE_FLAT;
    /* as VoxelMesh_EmitGroundRow lays it */
    return !VoxelRelief_IsSlope(relief) && !VoxelSign_IsCell(inst, x, y)
        && VoxelRelief_Cut(inst, x, y, &foot, &ground, &wall, &sides) == -1;
}

/*
 * A tall grass cell's tufts, on the ground laid under them (the builder's
 * lift): the tile's rows in VOXEL_TUFT_ROWS cards, each stood up
 * VOXEL_TUFT_HEIGHT with its foot where its rows end. Its top is where the
 * drawing puts a point that high, (u, h, v + h), leant as the ground it
 * stands on leans (VoxelRelief_Lean): seen as the map is drawn, the tile is
 * the tile it was. u0..v1 are the tuft's (the tile less its ground).
 */
static void EmitTufts(VoxelBuilder *b, int x, int y, float u0, float v0, float u1, float v1)
{
    const float wx = (float)x, h = VOXEL_TUFT_HEIGHT;
    const float back = h * (1.0f - VoxelRelief_Lean());
    const bool slope = b->slope;

    b->slope = false;
    b->rounded = true;
    for (int k = 0; k < VOXEL_TUFT_ROWS; ++k)
    {
        const float r0 = (float)k / VOXEL_TUFT_ROWS, r1 = (float)(k + 1) / VOXEL_TUFT_ROWS;
        const float top = (float)y + r0 + back, foot = (float)y + r1;
        const float vt = v0 + (v1 - v0) * r0, vf = v0 + (v1 - v0) * r1;

        VoxelBuilder_Quad(b,
            &(VoxelVertex){wx,        h,    top,  u0, vt, SHADE_TOP},
            &(VoxelVertex){wx + 1.0f, h,    top,  u1, vt, SHADE_TOP},
            &(VoxelVertex){wx + 1.0f, 0.0f, foot, u1, vf, SHADE_TOP},
            &(VoxelVertex){wx,        0.0f, foot, u0, vf, SHADE_TOP});
    }
    b->rounded = false;
    b->slope = slope;
}

static void EmitTile(VoxelBuilder *builder, int x, int y, VoxelVisualShape shape)
{
    float wx = (float)x, wz = (float)y;
    float u0, v0, u1, v1;
    float h = ShapeHeight(shape);

    if (!VoxelMesh_TileUV(builder, x, y, &u0, &v0, &u1, &v1))
        return;

    switch (shape)
    {
    case VOXEL_SHAPE_FURNITURE:
        EmitFurniture(builder, x, y, u0, v0, u1, v1);
        return;
    case VOXEL_SHAPE_SIGN:
        EmitUpright(builder, x, y, u0, v0, u1, v1);
        return;
    default:
        break;
    }

    VoxelMesh_Top(builder, wx, wz, h, 0.0f, u0, v0, u1, v1, SHADE_TOP);
    if (h == 0.0f)
        return;

    {
        VoxelVisualShape south = VoxelMesh_Classify(x, y + 1);
        VoxelVisualShape north = VoxelMesh_Classify(x, y - 1);
        VoxelVisualShape west = VoxelMesh_Classify(x - 1, y);
        VoxelVisualShape east = VoxelMesh_Classify(x + 1, y);

        /* A face is hidden by the void and by a neighbour of the same height. */
        if (south != VOXEL_SHAPE_VOID && south != shape)
            VoxelMesh_South(builder, wx, wz, 0.0f, h, 0.0f, u0, v0, u1, v1);
        if (north != VOXEL_SHAPE_VOID && north != shape)
            VoxelMesh_North(builder, wx, wz, 0.0f, h, 0.0f, u0, v0, u1, v1);
        if (west != VOXEL_SHAPE_VOID && west != shape)
            VoxelMesh_West(builder, wx, wz, 0.0f, h, 0.0f, u0, v0, u1, v1);
        if (east != VOXEL_SHAPE_VOID && east != shape)
            VoxelMesh_East(builder, wx, wz, 0.0f, h, 0.0f, u0, v0, u1, v1);
    }
}

/*
 * A lifted cell: its own metatile laid on its relief lattice, every point of
 * the drawing at (u, h, v + h). Level cells need one quad; slopes take the
 * 4-pixel lattice. Shade 1: the drawing's own light is already in it.
 */
#if CTR_VOXEL_LIGHTING
/*
 * The sun's face term at lattice point (a, c) of cell (x, y), from the slope
 * a tile across: two points either side, reaching into the neighbouring
 * cells. The lattice follows the drawing pixel by pixel - a ledge's berm
 * rises 3 px on one row and 2 on the next - and a quad's own normal turned
 * that into stripes a quarter of a tile apart wherever a slope faces away
 * from the sun. The shape of a mountain or a berm is a tile or more across;
 * over an even span the alternation cancels out and the shape stays.
 *
 * Points (u, h, v + h): the surface's tangents are (1, hu, hu) and
 * (0, hv, 1 + hv), so its upward normal is (-hu, 1 + hv, -hv).
 */
static float ReliefHeight(const int16_t *const cells[3][3], int a, int c)
{
    const int n = VOXEL_RELIEF_SIDE - 1;
    int cx = a < 0 ? 0 : a > n ? 2 : 1, cz = c < 0 ? 0 : c > n ? 2 : 1;
    const int16_t *g = cells[cz][cx];

    if (g == NULL)
        return 0.0f;
    a -= (cx - 1) * n;
    c -= (cz - 1) * n;
    return (float)g[c * VOXEL_RELIEF_SIDE + a];
}

static float ReliefFace(const int16_t *const cells[3][3], int a, int c)
{
    /* pixels over four lattice steps (a tile): tiles per tile */
    float hu = (ReliefHeight(cells, a + 2, c) - ReliefHeight(cells, a - 2, c)) / 16.0f;
    float hv = (ReliefHeight(cells, a, c + 2) - ReliefHeight(cells, a, c - 2)) / 16.0f;


    /* The face as the sun finds it: upright, not leant as it is drawn
     * (VoxelBuilder_SunZ). A south face is a wall to the sun, in its own
     * shade, and casts a wall's shadow. */
#ifdef VOXEL_BAKE
    return VoxelBake_Normal(-hu, 1.0f + hv, -hv);
#else
    return VoxelLighting_Face(-hu, 1.0f + hv, -hv);
#endif
}
#endif

/* A cut tile's flat ground, on the relief's own lattice: every edge it
 * shares with a relief cell beside it has that cell's points on it, so no
 * T-junction opens a crack between them. */
static bool OnFloor(const int16_t *g, int i, int j, int floor)
{
    return g[j * VOXEL_RELIEF_SIDE + i] <= floor && g[j * VOXEL_RELIEF_SIDE + i + 1] <= floor
        && g[(j + 1) * VOXEL_RELIEF_SIDE + i] <= floor && g[(j + 1) * VOXEL_RELIEF_SIDE + i + 1] <= floor;
}

/* Where a cut tile's ground runs on under the rock beside it. */
static const int8_t kCutFill[][2] = { { 0, 1 }, { -1, 1 }, { 1, 1 }, { -1, 0 }, { 1, 0 } };

/* A wall's foot where a thin deck cuts it short (VOXEL_RELIEF_DECK_EDGE):
 * on the wall's own plane, from its top at `zt` towards the whole wall's foot
 * at `zb0` (height `b0`), as far as the cut foot `b` goes. Left at the whole
 * wall's depth, the deck's 4-pixel edge over a ground three levels down lay
 * three rows north under the planks, a strip of them sticking out of the
 * bridge's side (Victory Road B2F) */
static float DeckEdgeZ(float zt, float zb0, float t, float b0, float b)
{
    return t - b0 > 1e-4f && b > b0 ? zt + (zb0 - zt) * (t - b) / (t - b0) : zb0;
}

/* A cut tile's drawing, flat at its foot (the builder's lift), in the
 * relief's own grid: its quads meet the relief's at every lattice point and
 * leave no crack between them. */
/* Does the 4x4 pixel block (i, j) of a cut tile have rock in it? `rows` are
 * the tile's background bits (VoxelRelief_CutVariant): a clear bit is rock. */
static int CutRockPixels(const uint8_t *rows, int i, int j)
{
    int rock = 0;

    for (int py = 4 * j; py < 4 * j + 4; ++py)
    {
        unsigned bits = (unsigned)rows[2 * py] | ((unsigned)rows[2 * py + 1] << 8);

        for (int px = 4 * i; px < 4 * i + 4; ++px)
            if (!((bits >> px) & 1u))
                ++rock;
    }
    return rock;
}

/*
 * A cut tile's flat layer, at its foot. Where a block of the drawing has rock
 * in it the layer is `gu0..` - the plain ground behind it - and where it is all
 * background, the tile's own drawing (a shore's foam, a coast's edge): the
 * rock the drawing carries, flat at the foot, was a second copy of the lifted
 * rock, which the camera's perspective moves off it - a wedge stuck to the
 * ground beside the mountain. With no rows or no ground, the whole tile.
 */
static void EmitCutGround(VoxelBuilder *b, int x, int y, float u0, float v0, float u1, float v1,
                          const uint8_t *rows, const float *gnd, const int16_t *g, int floor)
{
    const int n = VOXEL_RELIEF_SIDE - 1;
    int lo = floor, hi = INT16_MIN;
    /* a mountain's rock, a level or more of it over the foot; a ledge's lip
     * keeps its whole drawing flat under it, as it always had. Over the
     * foot, not over the cell's own lowest point: a rim or a band's corner
     * lifted whole (its lattice flat a level up) left its rock drawn again
     * flat at the foot, seen past the rim as the mountain painted on the
     * ground behind it */
    bool mountain;

    for (int k = 0; g != NULL && k < VOXEL_RELIEF_SIDE * VOXEL_RELIEF_SIDE; ++k)
    {
        if (g[k] < lo) lo = g[k];
        if (g[k] > hi) hi = g[k];
    }
    mountain = g != NULL && hi - lo >= 16;
    for (int j = 0; j < n; ++j)
        for (int i = 0; i < n; ++i)
        {
            float xa = x + i / (float)n, xb = x + (i + 1) / (float)n;
            float za = y + j / (float)n, zb = y + (j + 1) / (float)n;
            float ua, ub, va, vb;
            int rock = rows != NULL ? CutRockPixels(rows, i, j) : 0;

            /* a block that is mostly rock lying on the foot stays its own
             * drawing: it is the flank itself there (EmitRelief leaves it to
             * this layer). Anywhere the rock is lifted, its copy flat at the
             * foot is a second outline beside the lifted one - a row of grey
             * teeth along a flank's foot -, and the ground is drawn */
            if (rows != NULL && gnd != NULL && rock > 0
             && (rock < 12 || (mountain && !OnFloor(g, i, j, floor))))
            {
                ua = gnd[0] + (gnd[2] - gnd[0]) * i / n; ub = gnd[0] + (gnd[2] - gnd[0]) * (i + 1) / n;
                va = gnd[1] + (gnd[3] - gnd[1]) * j / n; vb = gnd[1] + (gnd[3] - gnd[1]) * (j + 1) / n;
            }
            else
            {
                ua = u0 + (u1 - u0) * i / n; ub = u0 + (u1 - u0) * (i + 1) / n;
                va = v0 + (v1 - v0) * j / n; vb = v0 + (v1 - v0) * (j + 1) / n;
            }

            VoxelBuilder_Quad(b, &(VoxelVertex){xa, 0.0f, za, ua, va, SHADE_TOP},
                              &(VoxelVertex){xb, 0.0f, za, ub, va, SHADE_TOP},
                              &(VoxelVertex){xb, 0.0f, zb, ub, vb, SHADE_TOP},
                              &(VoxelVertex){xa, 0.0f, zb, ua, vb, SHADE_TOP});
        }
}

/* A cut tile cut along its diagonals (VoxelRelief_CutDiagonals). */
typedef VoxelCutDiagonals CutDiagonals;

/* A triangle of the cell, its vertices at pixels (X, Y) of the tile, cut by
 * the diagonals: what is left drawn as quads (a fan of the convex piece),
 * an odd one left over as a triangle. */
static void EmitCutTri(VoxelBuilder *b, const VoxelVertex *v0, const VoxelVertex *v1,
                       const VoxelVertex *v2, const float px[3][2], const CutDiagonals *cut)
{
    VoxelVertex poly[2][3 + 4];
    float pp[2][3 + 4][2];
    int n = 3, cur = 0;

    poly[0][0] = *v0; poly[0][1] = *v1; poly[0][2] = *v2;
    for (int i = 0; i < 3; ++i)
    {
        pp[0][i][0] = px[i][0];
        pp[0][i][1] = px[i][1];
    }
    for (int k = 0; k < cut->count && n > 0; ++k)
    {
        int m = 0, nxt = cur ^ 1;

        for (int i = 0; i < n; ++i)
        {
            int j = (i + 1) % n;
            float di = cut->a[k] * pp[cur][i][0] + cut->b[k] * pp[cur][i][1] - cut->c[k];
            float dj = cut->a[k] * pp[cur][j][0] + cut->b[k] * pp[cur][j][1] - cut->c[k];

            if (di <= 0.0f)
            {
                poly[nxt][m] = poly[cur][i];
                pp[nxt][m][0] = pp[cur][i][0];
                pp[nxt][m][1] = pp[cur][i][1];
                ++m;
            }
            if ((di < 0.0f && dj > 0.0f) || (di > 0.0f && dj < 0.0f))
            {
                float t = di / (di - dj);
                const VoxelVertex *p = &poly[cur][i], *q = &poly[cur][j];

                poly[nxt][m] = (VoxelVertex){ p->x + (q->x - p->x) * t, p->y + (q->y - p->y) * t,
                                              p->z + (q->z - p->z) * t, p->u + (q->u - p->u) * t,
                                              p->v + (q->v - p->v) * t,
#ifdef VOXEL_BAKE
                                              VoxelBake_MixShade(p->shade, q->shade, t) };
#else
                                              p->shade + (q->shade - p->shade) * t };
#endif
                pp[nxt][m][0] = pp[cur][i][0] + (pp[cur][j][0] - pp[cur][i][0]) * t;
                pp[nxt][m][1] = pp[cur][i][1] + (pp[cur][j][1] - pp[cur][i][1]) * t;
                ++m;
            }
        }
        n = m;
        cur = nxt;
    }
    for (int i = 1; i + 1 < n; i += 2)
    {
        if (i + 2 < n)
            VoxelBuilder_Quad(b, &poly[cur][0], &poly[cur][i], &poly[cur][i + 1], &poly[cur][i + 2]);
        else
        {
#if CTR_VOXEL_LIGHTING
            if (b->lighting)
                VoxelLighting_Tri(b, &poly[cur][0], &poly[cur][i], &poly[cur][i + 1]);
            else
#endif
                VoxelBuilder_Tri(b, &poly[cur][0], &poly[cur][i], &poly[cur][i + 1]);
        }
    }
}

/* A quad of the cell (p0..p3 at pixels px), split into two triangles as
 * VoxelBuilder_Quad splits it, each cut by the diagonals; whole when none
 * of them reaches it. */
static void EmitCutQuad(VoxelBuilder *b, const VoxelVertex *p0, const VoxelVertex *p1,
                        const VoxelVertex *p2, const VoxelVertex *p3, const float px[4][2],
                        const CutDiagonals *cut)
{
    bool inside = true, outside = false;

    for (int k = 0; k < cut->count; ++k)
    {
        int in = 0;

        for (int i = 0; i < 4; ++i)
            in += cut->a[k] * px[i][0] + cut->b[k] * px[i][1] <= cut->c[k];
        inside = inside && in == 4;
        outside = outside || in == 0;
    }
    if (outside)
        return;
    if (inside)
    {
        VoxelBuilder_Quad(b, p0, p1, p2, p3);
        return;
    }
    {
        const float t0[3][2] = { { px[0][0], px[0][1] }, { px[1][0], px[1][1] }, { px[2][0], px[2][1] } };
        const float t1[3][2] = { { px[0][0], px[0][1] }, { px[2][0], px[2][1] }, { px[3][0], px[3][1] } };

        EmitCutTri(b, p0, p1, p2, t0, cut);
        EmitCutTri(b, p0, p2, p3, t1, cut);
    }
}

/*
 * Ground run on under cell (x, y) at the builder's lift: a quad two pixels
 * past the cell, so that no ray between it and the floors beside it - a
 * pixel or two higher - finds the clear colour. Past a side where the cell
 * beyond is lower than the run on within those two pixels (a band falling
 * away from it) it stops at the cell's edge: past it, it stood over the
 * band's foot as a slit of ground along the joint.
 */
/* Under a deck (VOXEL_RELIEF_THIN_DECK) the run on is no sliver past a rim:
 * it is looked at whole, through the gap under the planks, and far up the
 * screen the view is shallow enough to pass between it and the floor north
 * of it, two pixels higher and two past its edge - a line of the clear
 * colour under Route 119's long bridge. There it goes six pixels under that
 * floor, the tile's first rows again. */
static bool sRunOnDeck;

static void EmitRunOn(VoxelBuilder *b, const VoxelMapInstance *inst, int x, int y,
                      float u0, float v0, float u1, float v1)
{
    static const int8_t kSide[4][2] = { { -1, 0 }, { 1, 0 }, { 0, -1 }, { 0, 1 } };
    const int n = VOXEL_RELIEF_SIDE;
    const float m = 2.0f / 16.0f, level = b->lift * 16.0f;
    float pad[4];

    for (int k = 0; k < 4; ++k)
    {
        int nx = x + kSide[k][0], ny = y + kSide[k][1];
        const int16_t *g;
        float low = 0.0f;

        pad[k] = m;
        if (VoxelWorld_GetInstanceAt(nx, ny) != inst)
            continue;
        g = VoxelRelief_Cell(inst, nx, ny);
        if (g != NULL)
        {
            low = INT16_MAX;
            for (int t = 0; t < n; ++t)
            {
                /* the neighbour's edge facing this cell, and its points a
                 * lattice step in: two pixels in is half way */
                int edge, in;

                if (k < 2)
                {
                    int a = k == 0 ? n - 1 : 0;
                    edge = t * n + a;
                    in = t * n + (k == 0 ? a - 1 : a + 1);
                }
                else
                {
                    int c = k == 2 ? n - 1 : 0;
                    edge = c * n + t;
                    in = (k == 2 ? c - 1 : c + 1) * n + t;
                }
                if (g[edge] < low) low = g[edge];
                if ((g[edge] + g[in]) * 0.5f < low) low = (g[edge] + g[in]) * 0.5f;
            }
        }
        if (low < level - 0.01f)
            pad[k] = 0.0f;
    }
    VoxelBuilder_Quad(b, &(VoxelVertex){x - pad[0], 0.0f, y - pad[2], u0, v0, SHADE_TOP},
                      &(VoxelVertex){x + 1 + pad[1], 0.0f, y - pad[2], u1, v0, SHADE_TOP},
                      &(VoxelVertex){x + 1 + pad[1], 0.0f, y + 1 + pad[3], u1, v1, SHADE_TOP},
                      &(VoxelVertex){x - pad[0], 0.0f, y + 1 + pad[3], u0, v1, SHADE_TOP});
    if (sRunOnDeck && pad[2] > 0.0f)
    {
        const float more = 4.0f / 16.0f, vm = v0 + (v1 - v0) * more;

        VoxelBuilder_Quad(b, &(VoxelVertex){x - pad[0], 0.0f, y - pad[2] - more, u0, v0, SHADE_TOP},
                          &(VoxelVertex){x + 1 + pad[1], 0.0f, y - pad[2] - more, u1, v0, SHADE_TOP},
                          &(VoxelVertex){x + 1 + pad[1], 0.0f, y - pad[2], u1, vm, SHADE_TOP},
                          &(VoxelVertex){x - pad[0], 0.0f, y - pad[2], u0, vm, SHADE_TOP});
    }
}

/* `metatile` >= 0 draws the cell with that atlas id (a cut tile's). With
 * `onFloor`, every quad lying on `floor` (pixels) is left out: the ground
 * drawn flat under it is that quad already, and the two would fight for
 * its depth. `rows`: the cut tile's background bits, cut along its
 * diagonals where it is a polygon (VoxelRelief_CutDiagonals). */
static void EmitReliefUV(VoxelBuilder *b, int x, int y, const int16_t *g, const int16_t *s,
                         float u0, float v0, float u1, float v1,
                         bool onFloor, int floor, const uint8_t *rows);

static void EmitRelief(VoxelBuilder *b, int x, int y, const int16_t *g, const int16_t *s,
                       int artY, int metatile, bool onFloor, int floor, const uint8_t *rows)
{
    float u0, v0, u1, v1;

    if (metatile >= 0 ? !MetatileUV(b, metatile, &u0, &v0, &u1, &v1)
                      : !VoxelMesh_TileUV(b, x, artY, &u0, &v0, &u1, &v1))
        return;
    EmitReliefUV(b, x, y, g, s, u0, v0, u1, v1, onFloor, floor, rows);
}

/* A tree's cell on a slope (voxel_tree.c): the trunk's ground, drawn from
 * the trees' texture at u0..v1, laid on the cell's relief. One on the rock
 * (VoxelMesh_TreeOnRock) is the ground pass's. */
void VoxelMesh_ReliefGround(VoxelBuilder *b, const VoxelMapInstance *inst, int x, int y,
                            float u0, float v0, float u1, float v1)
{
    const bool slope = b->slope;

    b->slope = true;
    EmitReliefUV(b, x, y, VoxelRelief_Cell(inst, x, y), VoxelRelief_Depth(inst, x, y),
                 u0, v0, u1, v1, false, 0, NULL);
    b->slope = slope;
}

/* Is a tree's cell drawn as the rock its cut record names (`wall` with
 * VOXEL_RELIEF_FACE_TOP, voxel_relief.h): a wood on a mountain's band, the
 * band under the trees? Its relief is then the ground pass's, in the tiles'
 * atlas: laid by the tree pass, drawn with the trees' texture, the band's
 * coordinates came out as stripes of leaves down Route 120's bank. */
bool VoxelMesh_TreeOnRock(const VoxelMapInstance *inst, int x, int y)
{
    float foot;
    int ground, wall = -1;
    unsigned sides = 0;

    return VoxelRelief_Cell(inst, x, y) != NULL
        && VoxelRelief_Cut(inst, x, y, &foot, &ground, &wall, &sides) != -1
        && (sides & VOXEL_RELIEF_FACE_TOP) && wall >= 0 && wall != VOXEL_RELIEF_NO_FACE;
}

/* Does the rectangle of lattice heights (or depths) from point (a0, c0),
 * wa steps across and wc down, lie on one plane, every point where its
 * corners put it? Exact: they are whole pixels. */
static bool SpanFlat(const int16_t *v, int a0, int c0, int wa, int wc)
{
    const int k0 = c0 * VOXEL_RELIEF_SIDE + a0;
    const int du = v[k0 + wa] - v[k0], dv = v[k0 + wc * VOXEL_RELIEF_SIDE] - v[k0];

    for (int c = 0; c <= wc; ++c)
        for (int a = 0; a <= wa; ++a)
            if (wa * wc * v[k0 + c * VOXEL_RELIEF_SIDE + a] != wa * wc * v[k0] + a * wc * du + c * wa * dv)
                return false;
    return true;
}

#if CTR_VOXEL_LIGHTING
/* Do the lattice's shades over that rectangle run as its corners' do - as
 * one quad's triangles draw them - within half a step of the eight bits a
 * colour is drawn in? The face term of a flank bends smoothly into the
 * cells round it. */
static bool SpanLinear(const float *shade, int a0, int c0, int wa, int wc)
{
    const int k0 = c0 * VOXEL_RELIEF_SIDE + a0;
    const float du = shade[k0 + wa] - shade[k0], dv = shade[k0 + wc * VOXEL_RELIEF_SIDE] - shade[k0];

    for (int c = 0; c <= wc; ++c)
        for (int a = 0; a <= wa; ++a)
            if (fabsf(shade[k0 + c * VOXEL_RELIEF_SIDE + a] - (shade[k0] + du * a / wa + dv * c / wc))
                >= 0.5f / 255.0f)
                return false;
    return true;
}
#endif

/* How far south, in the old space, a lattice point of a ledge's cell moves so
 * that the slope path (z - lean h) lands it at z - lean ref (VoxelBuilder.leanRef):
 * lean * (h - ref). Nothing for any other cell. */
static float LeanShift(const VoxelBuilder *b, const int16_t *g, int at)
{
    return b->leanRef != NULL ? VoxelRelief_Lean() * (g[at] / 16.0f - b->leanRef[at]) : 0.0f;
}

/* Is any quad of the rectangle from quad (i0, j0), wa by wc, drawn already? */
static bool SpanDrawn(unsigned drawn, int i0, int j0, int wa, int wc)
{
    const int n = VOXEL_RELIEF_SIDE - 1;

    for (int j = j0; j < j0 + wc; ++j)
        for (int i = i0; i < i0 + wa; ++i)
            if (drawn & (1u << (j * n + i)))
                return true;
    return false;
}

/* The rectangle of a relief cell's lattice from quad (i0, j0), wa quads
 * across and wc down, drawn as one quad; `face` the lattice's face terms
 * (vertexFace), or NULL. */
static void EmitReliefSpan(VoxelBuilder *b, int x, int y, const int16_t *g, const int16_t *s,
                           float u0, float v0, float u1, float v1, const float *face,
                           int i0, int j0, int wa, int wc, bool onFloor, int floor,
                           const uint8_t *rows, const CutDiagonals *cut)
{
    const int n = VOXEL_RELIEF_SIDE - 1;
    static const int di[4] = { 0, 1, 1, 0 }, dj[4] = { 0, 0, 1, 1 };
    VoxelVertex p[4];
    float raise = 0.0f, px[4][2];

    bool one = wa == 1 && wc == 1;

    if (one && onFloor && OnFloor(g, i0, j0, floor))
    {
        /* the flat layer under rock is plain ground (EmitCutGround):
         * rock on the foot is drawn, half a pixel over it */
        int rock = rows != NULL ? CutRockPixels(rows, i0, j0) : 0;

        if (rock == 0 || rock >= 12)
            return;         /* all ground, or the flat layer is the rock itself */
        raise = 0.5f / 16.0f;
    }
    for (int k = 0; k < 4; ++k)
    {
        int a = i0 + di[k] * wa, c = j0 + dj[k] * wc, at = c * VOXEL_RELIEF_SIDE + a;

        p[k] = (VoxelVertex){ x + a / (float)n, g[at] / 16.0f + raise,
                              y + c / (float)n + s[at] / 16.0f + LeanShift(b, g, at),
                              u0 + (u1 - u0) * a / n, v0 + (v1 - v0) * c / n,
                              face != NULL ? face[at] : SHADE_TOP };
        px[k][0] = 16.0f * a / n;
        px[k][1] = 16.0f * c / n;
    }
    /* Split along the crease: a mountain's corner is two planes meeting on
     * a diagonal of the cell (gen_voxel_relief.py), and a quad on it has its
     * two corners off the crease level with each other - cut the other way
     * it would fold across the crease. (A rectangle of several is flat.) */
    if (one && g[j0 * VOXEL_RELIEF_SIDE + i0] == g[(j0 + 1) * VOXEL_RELIEF_SIDE + i0 + 1]
     && g[j0 * VOXEL_RELIEF_SIDE + i0 + 1] != g[(j0 + 1) * VOXEL_RELIEF_SIDE + i0])
    {
        const float pr[4][2] = { { px[1][0], px[1][1] }, { px[2][0], px[2][1] },
                                 { px[3][0], px[3][1] }, { px[0][0], px[0][1] } };

        EmitCutQuad(b, &p[1], &p[2], &p[3], &p[0], pr, cut);
    }
    else
        EmitCutQuad(b, &p[0], &p[1], &p[2], &p[3], px, cut);
}

static void EmitReliefUV(VoxelBuilder *b, int x, int y, const int16_t *g, const int16_t *s,
                         float u0, float v0, float u1, float v1,
                         bool onFloor, int floor, const uint8_t *rows)
{
    const int n = VOXEL_RELIEF_SIDE - 1;
    CutDiagonals cut;

    VoxelRelief_CutDiagonals(rows, &cut);
    /* The drawing's own light is in it, a face's included: shadows only. */
    b->artShaded = true;
    if (!VoxelRelief_IsSlope(g) && !VoxelRelief_IsSlope(s))
    {
        float h = g[0] / 16.0f, d = s[0] / 16.0f;
        static const float kWhole[4][2] = { { 0, 0 }, { 16, 0 }, { 16, 16 }, { 0, 16 } };

        /* Through the lit quad, as all ground is: what stands in the sun
         * (a house beside the mountain) shades it. */
        EmitCutQuad(b, &(VoxelVertex){x, h, y + d, u0, v0, SHADE_TOP},
                    &(VoxelVertex){x + 1, h, y + d, u1, v0, SHADE_TOP},
                    &(VoxelVertex){x + 1, h, y + 1 + d, u1, v1, SHADE_TOP},
                    &(VoxelVertex){x, h, y + 1 + d, u0, v1, SHADE_TOP}, kWhole, &cut);
        b->artShaded = false;
        return;
    }
#if CTR_VOXEL_LIGHTING
    const VoxelMapInstance *inst = VoxelWorld_GetInstanceAt(x, y);
    const int16_t *cells[3][3];
    float face[VOXEL_RELIEF_SIDE * VOXEL_RELIEF_SIDE];

    /* The face table is read only by a lit build: an unlit one (indoors)
     * skips its 8 neighbour lookups and 25 normals. */
    if (b->lighting)
    {
        for (int dz = -1; dz <= 1; ++dz)
            for (int dx = -1; dx <= 1; ++dx)
                cells[dz + 1][dx + 1] = dx == 0 && dz == 0 ? g
                                      : VoxelWorld_GetInstanceAt(x + dx, y + dz) == inst
                                      ? VoxelRelief_Cell(inst, x + dx, y + dz) : NULL;
        for (int c = 0; c <= n; ++c)
            for (int a = 0; a <= n; ++a)
                face[c * VOXEL_RELIEF_SIDE + a] = ReliefFace(cells, a, c);
    }
    b->vertexFace = b->lighting;
    /* its shadows read ahead, with fewer rays (VoxelLighting_Lattice) */
    bool latticeLit = b->lighting && b->lightingConstant < 0.0f && !b->rounded;
    VoxelVertex lattice[VOXEL_RELIEF_SIDE * VOXEL_RELIEF_SIDE];

    if (latticeLit)
    {
        for (int c = 0; c <= n; ++c)
            for (int a = 0; a <= n; ++a)
            {
                int k = c * VOXEL_RELIEF_SIDE + a;

                lattice[k] = (VoxelVertex){ x + a / (float)n, g[k] / 16.0f,
                                            y + c / (float)n + s[k] / 16.0f + LeanShift(b, g, k),
                                            0.0f, 0.0f, face[k] };
            }
        VoxelLighting_Lattice(b, lattice);
    }
#endif
    /*
     * A rectangle of the lattice that is one plane, uncut, and lit as its
     * corners run across it is the same picture as one quad: its corners,
     * its texture's corners. Tried largest first - the whole cell, its
     * halves, its quarters, rows and columns of them - and what is left is
     * drawn quad by quad. A ramp's or a sloped flank's cell drew all sixteen,
     * and the mountains' routes put twice a town's vertices before the GPU
     * (Route 114: 66,000, 10 ms of an Old 3DS frame, port.log 2026-10-26).
     */
    static const int8_t kSpans[][2] = { { 4, 4 }, { 4, 2 }, { 2, 4 }, { 2, 2 }, { 4, 1 }, { 1, 4 },
                                        { 2, 1 }, { 1, 2 }, { 1, 1 } };
    unsigned drawn = 0;     /* the quads drawn so far, bit j * n + i */
    const float *faces = NULL;
#if CTR_VOXEL_LIGHTING
    float shade[VOXEL_RELIEF_SIDE * VOXEL_RELIEF_SIDE];
    bool shaded = false;

    if (b->vertexFace)
        faces = face;
#endif

    for (unsigned t = 0; t < sizeof(kSpans) / sizeof(kSpans[0]); ++t)
    {
        const int wa = kSpans[t][0], wc = kSpans[t][1];
        const bool one = wa == 1 && wc == 1;

        /* (a cut tile's quads are cut one by one) */
        if (!one && cut.count != 0)
            continue;
        for (int j0 = 0; j0 < n; j0 += wc)
            for (int i0 = 0; i0 < n; i0 += wa)
            {
                bool merge = one;

                if (SpanDrawn(drawn, i0, j0, wa, wc))
                    continue;
                if (!one && SpanFlat(g, i0, j0, wa, wc) && SpanFlat(s, i0, j0, wa, wc))
                {
                    merge = true;
                    for (int j = j0; j < j0 + wc && merge; ++j)
                        for (int i = i0; i < i0 + wa && merge; ++i)
                            merge = !onFloor || !OnFloor(g, i, j, floor);
#if CTR_VOXEL_LIGHTING
                    if (merge && latticeLit)
                    {
                        if (!shaded)
                            VoxelLighting_LatticeShades(b, lattice, shade);
                        shaded = true;
#ifdef VOXEL_BAKE
                        merge = VoxelBake_SpanLinear(shade, i0, j0, wa, wc);
#else
                        merge = SpanLinear(shade, i0, j0, wa, wc);
#endif
                    }
#endif
                }
                if (!merge)
                    continue;
                for (int j = j0; j < j0 + wc; ++j)
                    for (int i = i0; i < i0 + wa; ++i)
                        drawn |= 1u << (j * n + i);
                EmitReliefSpan(b, x, y, g, s, u0, v0, u1, v1, faces, i0, j0, wa, wc,
                               onFloor, floor, rows, &cut);
            }
    }
    b->vertexFace = false;
    b->artShaded = false;
}

/* ── Entry point ────────────────────────────────────────────────────────── */

void VoxelMesh_BeginWindow(int x0, int y0, int x1, int y1)
{
    WindowReset(x0, y0, x1, y1);
}

/*
 * Where the world does not close up, two maps meet at different levels
 * (voxel_relief.h: a map stands at its base) and the higher one's edge is a
 * step down to the other. It is closed by a skirt of the edge cell's own
 * drawing, hanging from the edge to the ground beyond it, so the seam is a
 * low wall and never a gap onto the clear colour.
 */
static bool BorderWaterLevel(int x, int y, float *level, float *shift);

/* A cell of the belt past the last map that is a tree's (VoxelTree_EmitBorder):
 * flat trunks and tilted crowns, nothing standing. */
static bool TreeBeltAt(int x, int y)
{
    const VoxelMapInstance *ring = VoxelWorld_Instance(0);

    return ring != NULL && VoxelWorld_GetInstanceAt(x, y) == NULL && VoxelWorld_UsesTreeSprites(ring)
        && VoxelTree_Part(ring->secondaryTileset, VoxelWorld_BorderMetatile(x, y)) >= 0;
}

/*
 * A cell's ground along one edge (d as EmitSeamSkirt's: north, south, west,
 * east), point by point of the lattice: heights in pixels over its base and
 * how far south each point stands, in cells from the edge's own row or
 * column. West, east and south, a cell with a cut record stands on its
 * foot: the rock over it closes those sides down to the base itself
 * (EmitCliffWalls). Everywhere else it is the edge as drawn, so a back is
 * closed right up to its edge and no further - one wall at the cell's
 * centre height stood half a level over a sloped back, a strip of the
 * tile's own drawing. `stands` (if wanted) has a bit a stretch of the edge
 * a wall may stand on: along a cut tile's back, not where its north row of
 * pixels is cleared - the wall showed through them as teeth, as on the map
 * (EmitNorthFace).
 */
static void SeamEdge(const VoxelMapInstance *inst, int x, int y, int d,
                     float h[VOXEL_RELIEF_SIDE], float z[VOXEL_RELIEF_SIDE], unsigned *stands)
{
    const int16_t *grid = VoxelRelief_Cell(inst, x, y);
    const int16_t *depth = VoxelRelief_Depth(inst, x, y);
    const unsigned last = VOXEL_RELIEF_SIDE - 1;
    float foot = 0.0f;
    int ground = -1, wall = -1;
    unsigned sides = 0;
    int cut = grid != NULL ? VoxelRelief_Cut(inst, x, y, &foot, &ground, &wall, &sides) : -1;
    bool onFoot = cut != -1 && d != 0 && wall >= 0;
    const uint8_t *rows = NULL;
    unsigned layout, metatile;

    if (stands != NULL)
    {
        *stands = ~0u;
        if (d == 0 && cut >= 0 && cut != VOXEL_RELIEF_NO_VARIANT
         && VoxelRelief_CutVariant((unsigned)cut, &layout, &metatile, &rows))
        {
            uint16_t clear[16];
            const unsigned px = 16 / (VOXEL_RELIEF_SIDE - 1);

            VoxelRelief_CutClear(rows, clear);
            for (unsigned k = 0; k + 1 < VOXEL_RELIEF_SIDE; ++k)
                if ((clear[0] >> (k * px)) & ((1u << px) - 1u))
                    *stands &= ~(1u << k);
        }
    }

    for (unsigned k = 0; k < VOXEL_RELIEF_SIDE; ++k)
    {
        unsigned i = d == 0 ? k : d == 1 ? last * VOXEL_RELIEF_SIDE + k
                   : k * VOXEL_RELIEF_SIDE + (d == 2 ? 0 : last);

        h[k] = onFoot ? foot * 16.0f : grid != NULL ? grid[i] : 0.0f;
        z[k] = (onFoot ? foot * 16.0f : depth != NULL ? depth[i] : 0.0f) / 16.0f;
    }
}

static void EmitSeamSkirt(VoxelBuilder *b, const VoxelMapInstance *inst, int x, int y)
{
    static const int kDir[4][2] = { {0, -1}, {0, 1}, {-1, 0}, {1, 0} };
    float wx = (float)x, southGap = 0.0f;
    float u0, v0, u1, v1;
    bool uv = false;

    for (int d = 0; d < 4; ++d)
    {
        int nx = x + kDir[d][0], ny = y + kDir[d][1];
        const VoxelMapInstance *other;
        float ourH[VOXEL_RELIEF_SIDE], ourZ[VOXEL_RELIEF_SIDE];
        float theirH[VOXEL_RELIEF_SIDE], theirZ[VOXEL_RELIEF_SIDE];
        float rebase16;
        unsigned stands;
        bool any = false;

        if (nx >= inst->originX && ny >= inst->originY
         && nx < inst->originX + inst->width && ny < inst->originY + inst->height)
            continue;
        other = VoxelWorld_GetInstanceAt(nx, ny);
        if (other == NULL && !inst->indoor && d != 1)
        {
            /*
             * The belt past the last map (VoxelMesh_EmitBorder) stands at the
             * base of instance 0. An edge lowered under it - Rustboro's sea,
             * Route 117's wood - left a step up to it with nothing in it, a
             * band of the clear colour along the map's edge. It is closed by
             * a wall of the edge cell's own drawing, from the edge up to the
             * belt. Not along the south edge: there the belt stands in front.
             * Its foot is the edge as the cell draws it, point by point of
             * the lattice: a rock or a slope at the edge stands each point at
             * its own height, and that far south (voxel_relief.h), and a foot
             * level at the centre's height left slivers of the clear under
             * it. Its top is where the belt stands, unmoved. Not round a
             * belt laid as the drawing (VoxelRelief_Belt): that meets every
             * edge at its height, and the map's faces close the steps. The
             * belt is drawn as far south as its base is high, as a map is
             * (VoxelBuilder_StretchZ): its top's edge is that far from ours.
             */
            const VoxelMapInstance *ring = VoxelWorld_Instance(0);
            float belt = ring != NULL ? VoxelRelief_Base(ring) - VoxelRelief_Base(inst) : 0.0f;
            const float beltZ = belt;
            const int16_t *grid = VoxelRelief_Cell(inst, x, y);
            const int16_t *depth = VoxelRelief_Depth(inst, x, y);
            const unsigned last = VOXEL_RELIEF_SIDE - 1;
            float footH[VOXEL_RELIEF_SIDE], footZ[VOXEL_RELIEF_SIDE], along[VOXEL_RELIEF_SIDE];
            float lowest, level, shift;

            if (ring == NULL || VoxelRelief_Belt(ring) != 0)
                continue;
            /* a belt of water lies at its own level (BorderWaterLevel), a
             * belt of land at its edge's (VoxelMesh_BorderLevel) */
            if (BorderWaterLevel(nx, ny, &level, &shift) || VoxelMesh_BorderLevel(nx, ny, &level, &shift))
                belt += level;
            lowest = belt;
            for (unsigned k = 0; k < VOXEL_RELIEF_SIDE; ++k)
            {
                /* the north row, or the west or east column */
                unsigned i = d == 0 ? k : k * VOXEL_RELIEF_SIDE + (d == 2 ? 0 : last);
                along[k] = k / (float)last;
                footH[k] = (grid ? grid[i] : 0) / 16.0f;
                footZ[k] = (float)y + (d == 0 ? 0.0f : along[k]) + (depth ? depth[i] : 0) / 16.0f;
                if (footH[k] < lowest)
                    lowest = footH[k];
            }
            if (lowest >= belt - 0.05f)
                continue;
            if (!uv && !(uv = VoxelMesh_TileUV(b, x, y, &u0, &v0, &u1, &v1)))
                return;
            for (unsigned k = 0; k < last; ++k)
            {
                float hA = belt - footH[k], hB = belt - footH[k + 1];
                float fA = hA < 1.0f ? hA : 1.0f, fB = hB < 1.0f ? hB : 1.0f;

                if (hA <= 0.05f && hB <= 0.05f)
                    continue;
                if (d == 0) /* faces south, on the map's north edge, where the belt's face ends */
                {
                    float xa = wx + along[k], xb = wx + along[k + 1];
                    float ua = u0 + (u1 - u0) * along[k], ub = u0 + (u1 - u0) * along[k + 1];

                    VoxelBuilder_Quad(b,
                        &(VoxelVertex){xa, footH[k],     footZ[k],     ua, v0 + (v1 - v0) * fA, SHADE_SOUTH},
                        &(VoxelVertex){xb, footH[k + 1], footZ[k + 1], ub, v0 + (v1 - v0) * fB, SHADE_SOUTH},
                        &(VoxelVertex){xb, belt,         (float)y + beltZ, ub, v0,              SHADE_SOUTH},
                        &(VoxelVertex){xa, belt,         (float)y + beltZ, ua, v0,              SHADE_SOUTH});
                }
                else
                {
                    float za = (float)y + along[k] + beltZ, zb = (float)y + along[k + 1] + beltZ;
                    float va = v0 + (v1 - v0) * along[k], vb = v0 + (v1 - v0) * along[k + 1];

                    if (d == 2) /* faces east, on the west edge */
                        VoxelBuilder_Quad(b,
                            &(VoxelVertex){wx, belt,         zb,           u0,                  vb, SHADE_EAST},
                            &(VoxelVertex){wx, belt,         za,           u0,                  va, SHADE_EAST},
                            &(VoxelVertex){wx, footH[k],     footZ[k],     u0 + (u1 - u0) * fA, va, SHADE_EAST},
                            &(VoxelVertex){wx, footH[k + 1], footZ[k + 1], u0 + (u1 - u0) * fB, vb, SHADE_EAST});
                    else /* faces west, on the east edge */
                        VoxelBuilder_Quad(b,
                            &(VoxelVertex){wx + 1.0f, belt,         za,           u1,                  va, SHADE_WEST},
                            &(VoxelVertex){wx + 1.0f, belt,         zb,           u1,                  vb, SHADE_WEST},
                            &(VoxelVertex){wx + 1.0f, footH[k + 1], footZ[k + 1], u1 - (u1 - u0) * fB, vb, SHADE_WEST},
                            &(VoxelVertex){wx + 1.0f, footH[k],     footZ[k],     u1 - (u1 - u0) * fA, va, SHADE_WEST});
                }
            }
            continue;
        }
        if (other == NULL && d == 1 && !inst->indoor && TreeBeltAt(nx, ny))
        {
            /*
             * South of the last map, a belt of trees: no wall stands in
             * front, its trunks lie flat at the belt's level. An edge lowered
             * under it on a drawn map ends that much further north, and the
             * slope from it up to the belt was open: through the crowns, the
             * clear colour at every tree (the Safari Zone's south-east, Route
             * 120). The edge cell's drawing goes on to the belt, point by
             * point of the lattice, as it does to a map at another level.
             */
            const VoxelMapInstance *ring = VoxelWorld_Instance(0);
            const int16_t *ours = VoxelRelief_Depth(inst, x, y);
            const int16_t *oursH = VoxelRelief_Cell(inst, x, y);
            const unsigned last = (VOXEL_RELIEF_SIDE - 1) * VOXEL_RELIEF_SIDE;
            float belt = (VoxelRelief_Base(ring) - VoxelRelief_Base(inst)) * 16.0f;
            /* (the belt as far south as its base is high, as the map is) */
            const float beltZ = (float)y + 1.0f + belt / 16.0f;
            float level, shift;

            if (oursH == NULL || VoxelRelief_Belt(ring) != 0)
                continue;
            if (VoxelMesh_BorderLevel(nx, ny, &level, &shift))
                belt += level * 16.0f;
            if (!uv && !(uv = VoxelMesh_TileUV(b, x, y, &u0, &v0, &u1, &v1)))
                return;
            for (unsigned k = 0; k + 1 < VOXEL_RELIEF_SIDE; ++k)
            {
                float hA = oursH[last + k], hB = oursH[last + k + 1];
                float zA = (float)y + 1.0f + (ours ? ours[last + k] : 0) / 16.0f;
                float zB = (float)y + 1.0f + (ours ? ours[last + k + 1] : 0) / 16.0f;
                float xa = wx + k / (float)(VOXEL_RELIEF_SIDE - 1);
                float xb = wx + (k + 1) / (float)(VOXEL_RELIEF_SIDE - 1);
                float ua = u0 + (u1 - u0) * k / (float)(VOXEL_RELIEF_SIDE - 1);
                float ub = u0 + (u1 - u0) * (k + 1) / (float)(VOXEL_RELIEF_SIDE - 1);

                if (belt - hA < 1.0f && belt - hB < 1.0f)
                    continue;
                VoxelBuilder_Quad(b,
                    &(VoxelVertex){xa, hA / 16.0f,   zA,                ua, v1, SHADE_TOP},
                    &(VoxelVertex){xb, hB / 16.0f,   zB,                ub, v1, SHADE_TOP},
                    &(VoxelVertex){xb, belt / 16.0f, beltZ,             ub, v0, SHADE_TOP},
                    &(VoxelVertex){xa, belt / 16.0f, beltZ,             ua, v0, SHADE_TOP});
            }
            continue;
        }
        if (other == NULL || other == inst || other->indoor)
            continue;
        /* both edges point by point, theirs over our base (a step where the
         * maps' bases differ, or where one edge stands over the other) */
        rebase16 = (VoxelRelief_Base(other) - VoxelRelief_Base(inst)) * 16.0f;
        SeamEdge(inst, x, y, d, ourH, ourZ, &stands);
        SeamEdge(other, nx, ny, d ^ 1, theirH, theirZ, NULL);
        for (unsigned k = 0; k < VOXEL_RELIEF_SIDE; ++k)
        {
            theirH[k] += rebase16;
            any = any || ourH[k] - theirH[k] > 0.8f;
        }
        if (d == 1)
        {
            /*
             * A point stands as far south as it is high in the world
             * (voxel_relief.h), its map's base and all, so two maps meeting
             * at one level meet in the same row. Should their edges still lie
             * a row apart, the edge cell's drawing goes on south, 1:1, from
             * our edge to theirs at every point of the lattice - the water's
             * own animated tile, a band's slope as it falls -, never a gap
             * onto the clear colour.
             */
            const int16_t *ours = VoxelRelief_Depth(inst, x, y);
            const int16_t *theirs = VoxelRelief_Depth(other, nx, ny);
            const int16_t *oursH = VoxelRelief_Cell(inst, x, y);
            const int16_t *theirsH = VoxelRelief_Cell(other, nx, ny);
            /* their heights over our base, in pixels (and their depths: our
             * builder draws our base's) */
            float rebase = (VoxelRelief_Base(other) - VoxelRelief_Base(inst)) * 16.0f;
            const unsigned last = (VOXEL_RELIEF_SIDE - 1) * VOXEL_RELIEF_SIDE;
            float hA[VOXEL_RELIEF_SIDE], zA[VOXEL_RELIEF_SIDE];
            float hB[VOXEL_RELIEF_SIDE], zB[VOXEL_RELIEF_SIDE];
            float gap = 0.0f;
            bool meets = true;

            /* our south edge and their north edge, point by point of the
             * lattice: the same ground (a band's slope too) a row apart */
            for (unsigned k = 0; k < VOXEL_RELIEF_SIDE; ++k)
            {
                hA[k] = oursH ? oursH[last + k] : 0.0f;
                zA[k] = (float)y + 1.0f + (ours ? ours[last + k] : 0) / 16.0f;
                hB[k] = (theirsH ? theirsH[k] : 0.0f) + rebase;
                zB[k] = (float)y + 1.0f + ((theirs ? theirs[k] : 0) + rebase) / 16.0f;
                if (zB[k] - zA[k] > gap)
                    gap = zB[k] - zA[k];
                if (fabsf(hB[k] - hA[k]) > 1.0f)
                    meets = false;
            }
            /* (a map with an ease meets it with no gap: VoxelRelief_Stretch) */
            if (gap > 0.02f && meets && !VoxelRelief_Stretch(inst, NULL, NULL, NULL))
            {
                /* A row of the drawing a cell of the gap: a gap of more than
                 * one (ground two levels under the base: Route 111's south
                 * end over Mauville) repeats the edge row, never stretches it. */
                unsigned rows = (unsigned)ceilf(gap - 0.02f);
                float vb;

                if (!uv && !(uv = VoxelMesh_TileUV(b, x, y, &u0, &v0, &u1, &v1)))
                    return;
                vb = v0 + (v1 - v0) * (gap / (float)rows < 1.0f ? gap / (float)rows : 1.0f);
                for (unsigned s = 0; s < rows; ++s)
                {
                    float f0 = s / (float)rows, f1 = (s + 1) / (float)rows;

                    for (unsigned k = 0; k + 1 < VOXEL_RELIEF_SIDE; ++k)
                    {
                        float xa = wx + k / (float)(VOXEL_RELIEF_SIDE - 1);
                        float xb = wx + (k + 1) / (float)(VOXEL_RELIEF_SIDE - 1);
                        float ua = u0 + (u1 - u0) * k / (float)(VOXEL_RELIEF_SIDE - 1);
                        float ub = u0 + (u1 - u0) * (k + 1) / (float)(VOXEL_RELIEF_SIDE - 1);
#define SEAM_H(i, f) ((hA[i] + (hB[i] - hA[i]) * (f)) / 16.0f)
#define SEAM_Z(i, f) (zA[i] + (zB[i] - zA[i]) * (f))
                        VoxelBuilder_Quad(b,
                            &(VoxelVertex){xa, SEAM_H(k, f0),     SEAM_Z(k, f0),     ua, v0, SHADE_TOP},
                            &(VoxelVertex){xb, SEAM_H(k + 1, f0), SEAM_Z(k + 1, f0), ub, v0, SHADE_TOP},
                            &(VoxelVertex){xb, SEAM_H(k + 1, f1), SEAM_Z(k + 1, f1), ub, vb, SHADE_TOP},
                            &(VoxelVertex){xa, SEAM_H(k, f1),     SEAM_Z(k, f1),     ua, vb, SHADE_TOP});
#undef SEAM_H
#undef SEAM_Z
                    }
                }
                /* a step down is hung from where the ground now ends */
                southGap = gap;
            }
        }
        if (!any)
            continue;
        if (!uv && !(uv = VoxelMesh_TileUV(b, x, y, &u0, &v0, &u1, &v1)))
            return;
        /* a wall of the cell's own drawing from their edge up to ours, each
         * stretch of the lattice where ours stands over theirs, at our
         * edge's points (a point h up stands h rows south) */
        for (unsigned k = 0; k + 1 < VOXEL_RELIEF_SIDE; ++k)
        {
            const float last = (float)(VOXEL_RELIEF_SIDE - 1);
            float ta = ourH[k] / 16.0f, tb = ourH[k + 1] / 16.0f;
            float la = fminf(theirH[k], ourH[k]) / 16.0f, lb = fminf(theirH[k + 1], ourH[k + 1]) / 16.0f;
            float fa = fminf(1.0f, ta - la), fb = fminf(1.0f, tb - lb);
            float ka = k / last, kb = (k + 1) / last;

            if ((ta - la <= 0.05f && tb - lb <= 0.05f) || !((stands >> k) & 1u))
                continue;
            if (d == 0) /* faces north, at the north edge */
            {
                float za = (float)y + ourZ[k], zb = (float)y + ourZ[k + 1];
                float ua = u0 + (u1 - u0) * ka, ub = u0 + (u1 - u0) * kb;

                VoxelBuilder_Quad(b,
                    &(VoxelVertex){wx + kb, tb, zb, ub, v0,                 SHADE_NORTH},
                    &(VoxelVertex){wx + ka, ta, za, ua, v0,                 SHADE_NORTH},
                    &(VoxelVertex){wx + ka, la, za, ua, v0 + (v1 - v0) * fa, SHADE_NORTH},
                    &(VoxelVertex){wx + kb, lb, zb, ub, v0 + (v1 - v0) * fb, SHADE_NORTH});
            }
            else if (d == 1) /* faces south, at the south edge */
            {
                float za = (float)y + 1.0f + ourZ[k] + southGap, zb = (float)y + 1.0f + ourZ[k + 1] + southGap;
                float ua = u0 + (u1 - u0) * ka, ub = u0 + (u1 - u0) * kb;

                VoxelBuilder_Quad(b,
                    &(VoxelVertex){wx + ka, ta, za, ua, v1,                 SHADE_SOUTH},
                    &(VoxelVertex){wx + kb, tb, zb, ub, v1,                 SHADE_SOUTH},
                    &(VoxelVertex){wx + kb, lb, zb, ub, v1 - (v1 - v0) * fb, SHADE_SOUTH},
                    &(VoxelVertex){wx + ka, la, za, ua, v1 - (v1 - v0) * fa, SHADE_SOUTH});
            }
            else
            {
                float za = (float)y + ka + ourZ[k], zb = (float)y + kb + ourZ[k + 1];
                float va = v0 + (v1 - v0) * ka, vb = v0 + (v1 - v0) * kb;

                if (d == 2) /* faces west, at the west edge */
                    VoxelBuilder_Quad(b,
                        &(VoxelVertex){wx, ta, za, u0,                 va, SHADE_WEST},
                        &(VoxelVertex){wx, tb, zb, u0,                 vb, SHADE_WEST},
                        &(VoxelVertex){wx, lb, zb, u0 + (u1 - u0) * fb, vb, SHADE_WEST},
                        &(VoxelVertex){wx, la, za, u0 + (u1 - u0) * fa, va, SHADE_WEST});
                else /* faces east, at the east edge */
                    VoxelBuilder_Quad(b,
                        &(VoxelVertex){wx + 1.0f, tb, zb, u1,                 vb, SHADE_EAST},
                        &(VoxelVertex){wx + 1.0f, ta, za, u1,                 va, SHADE_EAST},
                        &(VoxelVertex){wx + 1.0f, la, za, u1 - (u1 - u0) * fa, va, SHADE_EAST},
                        &(VoxelVertex){wx + 1.0f, lb, zb, u1 - (u1 - u0) * fb, vb, SHADE_EAST});
            }
        }
    }
}

/*
 * A cell's cliffs (voxel_relief.h), wherever its west, east or south edge
 * stands over its neighbour's. Down the west and east the rock's own edge
 * goes on to the ground, each pixel of the drawing's edge column drawn down
 * as far as the step falls: the camera sees such a wall edge on, and what
 * it shows is the rock's outline going down, never a sliver of anything
 * else (a cut tile's clear background stays clear down it too). Down the
 * south, the mountain's face (`wall`, or none for VOXEL_RELIEF_NO_FACE), a
 * level of it a level of the wall. Never the north edge, the back.
 */
/*
 * Whether a back stands as a wall straight up (EmitNorthFace): the cell north
 * of it in the same map half a level lower somewhere along the edge (Jagged
 * Pass's tops over landings half way down: at a whole level, the slit behind
 * them stayed open).
 */
#define VOXEL_NORTH_FACE_MIN 8      /* pixels: half a level */

static bool NorthFaceStands(const VoxelMapInstance *inst, int x, int y, const int16_t *g)
{
    const int n = VOXEL_RELIEF_SIDE - 1;
    const int16_t *o;

    if (VoxelWorld_GetInstanceAt(x, y - 1) != inst)
        return false;
    o = VoxelRelief_Cell(inst, x, y - 1);
    for (int k = 0; k <= n; ++k)
        if (g[k] - (o != NULL ? o[n * VOXEL_RELIEF_SIDE + k] : 0) >= VOXEL_NORTH_FACE_MIN)
            return true;
    return false;
}

/* a side's corners pushed south to the back's wall at z `wall` */
static void WallClip(float wall, float *za, float *zb, float *zc, float *zd)
{
    *za = fmaxf(*za, wall);
    *zb = fmaxf(*zb, wall);
    *zc = fmaxf(*zc, wall);
    *zd = fmaxf(*zd, wall);
}

/* a step between two stretches of a back's wall: the side of the rock at x,
 * from za to zb, from `bot` up to `top` pixels, a tile a level */
static void WallStep(VoxelBuilder *b, float x, float za, float zb, float bot, float top, bool west,
                     float u0, float v0, float u1, float v1)
{
    for (float h0 = bot; h0 < top; h0 = floorf(h0 / 16.0f + 1.0f) * 16.0f)
    {
        float h1 = fminf(top, floorf(h0 / 16.0f + 1.0f) * 16.0f), base = floorf(h0 / 16.0f) * 16.0f;
        float va = v1 + (v0 - v1) * (h0 - base) / 16.0f, vb = v1 + (v0 - v1) * (h1 - base) / 16.0f;
        float ua = u0 + (u1 - u0) * (za - floorf(za)), ub = ua + (u1 - u0) * fminf(1.0f, zb - za);

        if (west)
            VoxelBuilder_Quad(b, &(VoxelVertex){x, h0 / 16.0f, za, ua, va, SHADE_WEST},
                              &(VoxelVertex){x, h0 / 16.0f, zb, ub, va, SHADE_WEST},
                              &(VoxelVertex){x, h1 / 16.0f, zb, ub, vb, SHADE_WEST},
                              &(VoxelVertex){x, h1 / 16.0f, za, ua, vb, SHADE_WEST});
        else
            VoxelBuilder_Quad(b, &(VoxelVertex){x, h0 / 16.0f, zb, ub, va, SHADE_EAST},
                              &(VoxelVertex){x, h0 / 16.0f, za, ua, va, SHADE_EAST},
                              &(VoxelVertex){x, h1 / 16.0f, za, ua, vb, SHADE_EAST},
                              &(VoxelVertex){x, h1 / 16.0f, zb, ub, vb, SHADE_EAST});
    }
}

/* the part of a wall polygon at or under (sign 1) or at or over (sign -1)
 * `limit`, in height (or in z, `onZ`): its corners and where its edges
 * cross it */
static int ClipWall(const VoxelVertex *in, int n, float limit, float sign, bool onZ, VoxelVertex *out)
{
    int m = 0;

    for (int i = 0; i < n; ++i)
    {
        const VoxelVertex *a = &in[i], *c = &in[(i + 1) % n];
        float da = sign * ((onZ ? a->z : a->y) - limit), dc = sign * ((onZ ? c->z : c->y) - limit);

        if (da <= 0.0f)
            out[m++] = *a;
        if ((da < 0.0f && dc > 0.0f) || (da > 0.0f && dc < 0.0f))
        {
            float t = da / (da - dc);
            VoxelVertex v = *a;

            v.x += (c->x - a->x) * t;
            v.y += (c->y - a->y) * t;
            v.z += (c->z - a->z) * t;
            v.u += (c->u - a->u) * t;
            v.v += (c->v - a->v) * t;
            out[m++] = v;
        }
    }
    return m;
}

/* a fan from the first corner, two triangles a quad */
static void WallFan(VoxelBuilder *b, const VoxelVertex *p, int n)
{
    for (int i = 1; i + 1 < n; i += 2)
        VoxelBuilder_Quad(b, &p[0], &p[i], &p[i + 1], &p[i + 2 < n ? i + 2 : i + 1]);
}

/*
 * A wall standing more than a level, a tile a level: the quad `p` (its
 * corners round it, placed) cut in bands down from `top`, each band the
 * tile again, its row v0 at the band's top and v1 a level down. Stretched
 * over the whole height, a wall of a cave carved deep (Meteor Falls' sides,
 * nine levels and more) was one tile smeared to a few dark rows. A south
 * wall keeps the u of its corners; a west or east one (`across` 1 or -1)
 * takes it from where it stands in the world, a tile a cell of z from u0 to
 * u1 (-1: the other way), cut where the cells meet: on a drawn map its
 * points stand as far south as they are high, and such a wall runs over
 * several cells of z.
 */
static void WallBands(VoxelBuilder *b, const VoxelVertex p[4], float top, float v0, float v1,
                      int across, float u0, float u1, float span)
{
    float lo = fminf(fminf(p[0].y, p[1].y), fminf(p[2].y, p[3].y));

    /* (`span`: how much of a level v0..v1 covers - 1, the whole tile; less,
     * the lower part of a wall's own drawing, see EmitCliffWalls) */
    for (float band = top; band > lo + 1.0f / 64.0f; band -= span)
    {
        VoxelVertex under[8], piece[8];
        int n = ClipWall(p, 4, band, 1.0f, false, under);
        float zlo, zhi;

        n = ClipWall(under, n, band - span, -1.0f, false, piece);
        if (n < 3)
            continue;
        for (int i = 0; i < n; ++i)
            piece[i].v = v0 + (v1 - v0) * (band - piece[i].y) / span;
        if (across == 0)
        {
            WallFan(b, piece, n);
            continue;
        }
        zlo = zhi = piece[0].z;
        for (int i = 1; i < n; ++i)
        {
            zlo = fminf(zlo, piece[i].z);
            zhi = fmaxf(zhi, piece[i].z);
        }
        for (float cell = floorf(zlo); cell < zhi; cell += 1.0f)
        {
            VoxelVertex south[12], tile[12];
            int m = ClipWall(piece, n, cell + 1.0f, 1.0f, true, south);

            m = ClipWall(south, m, cell, -1.0f, true, tile);
            if (m < 3)
                continue;
            for (int i = 0; i < m; ++i)
                tile[i].u = across > 0 ? u0 + (u1 - u0) * (tile[i].z - cell) : u1 - (u1 - u0) * (tile[i].z - cell);
            WallFan(b, tile, m);
        }
    }
}

static void EmitCliffWalls(VoxelBuilder *b, const VoxelMapInstance *inst, int x, int y,
                           const int16_t *g, const int16_t *s, int wall, int art, int artY,
                           unsigned sides, bool backed)
{
    static const int16_t kLevel[VOXEL_RELIEF_SIDE * VOXEL_RELIEF_SIDE];
    const int n = VOXEL_RELIEF_SIDE - 1, R = VOXEL_RELIEF_SIDE;
    float f0, g0, f1, g1;      /* the face */
    float o0, p0, o1, p1;      /* the cell's own drawing */
    bool face = wall != VOXEL_RELIEF_NO_FACE && MetatileUV(b, wall, &f0, &g0, &f1, &g1);
    bool own = art >= 0 ? MetatileUV(b, art, &o0, &p0, &o1, &p1)
                        : VoxelMesh_TileUV(b, x, artY, &o0, &p0, &o1, &p1);
    /* a hand-built block: its west and east walls are the face as well */
    bool blockWalls = face && (sides & VOXEL_RELIEF_BLOCK_WALLS) != 0;
    /* a wall that is the lower part of its own drawing (VOXEL_RELIEF_WALL_FROM:
     * the bricks under a quay's kerb): that part again down the wall, not
     * the whole tile - the kerb stood again under the bricks, a level down */
    const unsigned from = VOXEL_RELIEF_WALL_FROM(sides);
    const float span = (4 - (int)from) / 4.0f;
    /* a back standing straight up (EmitNorthFace): the sides stop at it. Run
     * on at 45 degrees as the old sloped back was, their north end hung past
     * the wall as a fin over the lower ground beside it */
    const bool walled = backed && NorthFaceStands(inst, x, y, g);

    if (face && from != 0)
        g0 += (g1 - g0) * (float)from / 4.0f;
    for (int d = 0; d < 3; ++d)
    {
        int nx = x + (d == 0 ? -1 : d == 1 ? 1 : 0), ny = y + (d == 2 ? 1 : 0), st;
        const int16_t *o = NULL, *os = NULL;

        if (d == 2 ? !face : !(own || blockWalls))
            continue;
        if (VoxelWorld_GetInstanceAt(nx, ny) == inst)
        {
            o = VoxelRelief_Cell(inst, nx, ny);
            os = o != NULL ? VoxelRelief_Depth(inst, nx, ny) : NULL;
        }
        if (o == NULL)
            o = os = kLevel;
        if (!(sides & VOXEL_RELIEF_THIN_DECK) && o != kLevel)
        {
            /* beside a bridge's thin deck: the water under it runs up to
             * this cell's side, walled down to the water (seen past the
             * deck's edge, the gap under it showed the void). And behind
             * one, north of it: the mountain a street crosses over the
             * water goes on down under the deck's back, its south face */
            static int16_t under[VOXEL_RELIEF_SIDE * VOXEL_RELIEF_SIDE];
            float nfoot;
            int ng, nw;
            unsigned ns = 0;

            if (VoxelRelief_Cut(inst, nx, ny, &nfoot, &ng, &nw, &ns) != -1 && (ns & VOXEL_RELIEF_THIN_DECK))
            {
                /* (the ground laid under it by hand, where it has one) */
                const int16_t *laid = VoxelRelief_Under(inst, nx, ny, NULL, NULL);

                for (int i = 0; i < R * R; ++i)
                    under[i] = laid != NULL ? laid[i] : (int16_t)lroundf(nfoot * 16.0f);
                /* (and as far north as it is low, where that water lies: a
                 * point at height h stands h south of its drawing. Left at
                 * the deck's own depth the wall stood straight down, the
                 * water it should meet two rows north of its foot - the void
                 * seen between them from the deck's other side) */
                o = os = under;
            }
        }
        /* A wall the same all along the edge and more than a level tall
         * (the rock round a cave carved deep): one piece the edge long, cut
         * a tile a level (WallBands), not four */
        st = 1;
        if ((d == 2 ? face : blockWalls) && !(sides & VOXEL_RELIEF_THIN_DECK))
        {
            int a0 = d == 0 ? 0 : d == 1 ? n : n * R, c0 = d == 0 ? n : 0;
            int along = d == 2 ? 1 : R;
            bool same = g[a0] - o[c0] > 16;

            for (int k = 1; k <= n && same; ++k)
                same = g[a0 + k * along] == g[a0] && o[c0 + k * along] == o[c0]
                    && s[a0 + k * along] == s[a0] && os[c0 + k * along] == os[c0];
            if (same)
                st = n;
        }
        for (int k = 0; k < n; k += st)
        {
            /* ours at a and b, theirs at c and d, along the edge */
            int ia, ib, ic, id;
            float ta, tb, ba, bb, ba0, bb0, za, zb, zc, zd, xa, xb;

            if (d == 0)
            {
                ia = k * R; ib = (k + st) * R; ic = k * R + n; id = (k + st) * R + n;
            }
            else if (d == 1)
            {
                ia = k * R + n; ib = (k + st) * R + n; ic = k * R; id = (k + st) * R;
            }
            else
            {
                ia = n * R + k; ib = n * R + k + st; ic = k; id = k + st;
            }
            if (g[ia] - o[ic] <= 0 && g[ib] - o[id] <= 0)
                continue;
            /* The edge column's pixels of this stretch that the tile clears
             * are the ground beside the rock, not rock: no wall stands on
             * them (a flank's sand corner hung from the rock as a flat
             * yellow triangle) */
            if (d < 2 && !blockWalls && !((sides >> ((d == 0 ? 0u : 4u) + (unsigned)k)) & 1u))
                continue;
            ta = g[ia] / 16.0f; tb = g[ib] / 16.0f;
            ba = (g[ia] > o[ic] ? o[ic] : g[ia]) / 16.0f;
            bb = (g[ib] > o[id] ? o[id] : g[ib]) / 16.0f;
            ba0 = ba; bb0 = bb;
            if (sides & VOXEL_RELIEF_THIN_DECK)
            {
                ba = fmaxf(ba, ta - VOXEL_RELIEF_DECK_EDGE);
                bb = fmaxf(bb, tb - VOXEL_RELIEF_DECK_EDGE);
            }
            if (d == 2)
            {
                float ua = f0 + (f1 - f0) * k / n, ub = f0 + (f1 - f0) * (k + st) / n;
                float dva = (g1 - g0) * fminf(1.0f, ta - ba), dvb = (g1 - g0) * fminf(1.0f, tb - bb);

                xa = x + k / (float)n; xb = x + (k + st) / (float)n;
                za = y + 1 + s[ia] / 16.0f; zb = y + 1 + s[ib] / 16.0f;
                zc = y + 1 + os[ic] / 16.0f; zd = y + 1 + os[id] / 16.0f;
                zc = DeckEdgeZ(za, zc, ta, ba0, ba); zd = DeckEdgeZ(zb, zd, tb, bb0, bb);
                if (ta - ba > 1.0f || tb - bb > 1.0f || from != 0)
                {
                    const VoxelVertex p[4] = {{xa, ta, za, ua, g0, SHADE_SOUTH}, {xb, tb, zb, ub, g0, SHADE_SOUTH},
                                              {xb, bb, zd, ub, g0, SHADE_SOUTH}, {xa, ba, zc, ua, g0, SHADE_SOUTH}};

                    WallBands(b, p, fmaxf(ta, tb), g0, g1, 0, 0.0f, 0.0f, span);
                }
                else
                    VoxelBuilder_Quad(b, &(VoxelVertex){xa, ta, za, ua, g0, SHADE_SOUTH},
                                      &(VoxelVertex){xb, tb, zb, ub, g0, SHADE_SOUTH},
                                      &(VoxelVertex){xb, bb, zd, ub, g0 + dvb, SHADE_SOUTH},
                                      &(VoxelVertex){xa, ba, zc, ua, g0 + dva, SHADE_SOUTH});
            }
            else if (blockWalls)
            {
                /* the face down the side, as down the south, laid on the
                 * wall where it stands in the world: across it by its z,
                 * down it from the level its top is at (a taller wall
                 * stretches it). A block's side beside a face is two
                 * pieces (the rows of two cells): mapped by the world they
                 * read as the one wall they are. Seen from the east the
                 * south is on the left, so that one runs the other way. */
                float xe = (float)(d == 0 ? x : x + 1);
                float shade = d == 0 ? SHADE_WEST : SHADE_EAST;
                float zm, yt;

                za = y + k / (float)n + s[ia] / 16.0f;
                zb = y + (k + st) / (float)n + s[ib] / 16.0f;
                zc = y + k / (float)n + os[ic] / 16.0f;
                zd = y + (k + st) / (float)n + os[id] / 16.0f;
                zc = DeckEdgeZ(za, zc, ta, ba0, ba); zd = DeckEdgeZ(zb, zd, tb, bb0, bb);
                if (walled)
                    WallClip(y + (d == 0 ? fmaxf(s[0], s[1]) : fmaxf(s[n - 1], s[n])) / 16.0f, &za, &zb, &zc, &zd);
                zm = floorf((za + zb + zc + zd) * 0.25f);
                yt = ceilf(fmaxf(ta, tb) - 0.01f);
#define WALL_U(z) (d == 0 ? f0 + (f1 - f0) * fminf(1.0f, fmaxf(0.0f, (z) - zm)) \
                          : f1 - (f1 - f0) * fminf(1.0f, fmaxf(0.0f, (z) - zm)))
#define WALL_V(h) (g0 + (g1 - g0) * fminf(1.0f, fmaxf(0.0f, yt - (h))))
                if (yt - fminf(ba, bb) > 1.0f || from != 0)
                {
                    /* (facing east, its corners the other way round) */
                    const VoxelVertex p[4] = {
                        {xe, ta, za, 0.0f, 0.0f, shade}, {xe, tb, zb, 0.0f, 0.0f, shade},
                        {xe, bb, zd, 0.0f, 0.0f, shade}, {xe, ba, zc, 0.0f, 0.0f, shade}};
                    const VoxelVertex q[4] = {p[1], p[0], p[3], p[2]};

                    WallBands(b, d == 0 ? p : q, yt, g0, g1, d == 0 ? 1 : -1, f0, f1, span);
                }
                else if (d == 0) /* faces west */
                    VoxelBuilder_Quad(b, &(VoxelVertex){xe, ta, za, WALL_U(za), WALL_V(ta), shade},
                                      &(VoxelVertex){xe, tb, zb, WALL_U(zb), WALL_V(tb), shade},
                                      &(VoxelVertex){xe, bb, zd, WALL_U(zd), WALL_V(bb), shade},
                                      &(VoxelVertex){xe, ba, zc, WALL_U(zc), WALL_V(ba), shade});
                else        /* faces east */
                    VoxelBuilder_Quad(b, &(VoxelVertex){xe, tb, zb, WALL_U(zb), WALL_V(tb), shade},
                                      &(VoxelVertex){xe, ta, za, WALL_U(za), WALL_V(ta), shade},
                                      &(VoxelVertex){xe, ba, zc, WALL_U(zc), WALL_V(ba), shade},
                                      &(VoxelVertex){xe, bb, zd, WALL_U(zd), WALL_V(bb), shade});
#undef WALL_U
#undef WALL_V
            }
            else
            {
                /* the edge column of the drawing, half a pixel in */
                float ue = d == 0 ? o0 + (o1 - o0) / 32.0f : o1 - (o1 - o0) / 32.0f;
                float va = p0 + (p1 - p0) * k / n, vb = p0 + (p1 - p0) * (k + st) / n;
                float xe = (float)(d == 0 ? x : x + 1);

                za = y + k / (float)n + s[ia] / 16.0f;
                zb = y + (k + st) / (float)n + s[ib] / 16.0f;
                zc = y + k / (float)n + os[ic] / 16.0f;
                zd = y + (k + st) / (float)n + os[id] / 16.0f;
                zc = DeckEdgeZ(za, zc, ta, ba0, ba); zd = DeckEdgeZ(zb, zd, tb, bb0, bb);
                if (walled)
                    WallClip(y + (d == 0 ? fmaxf(s[0], s[1]) : fmaxf(s[n - 1], s[n])) / 16.0f, &za, &zb, &zc, &zd);
                /* lit as the drawing it goes on from: its own light is in
                 * it (EmitRelief), so the outline reads as one with it */
                b->artShaded = true;
                if (d == 0) /* faces west */
                    VoxelBuilder_Quad(b, &(VoxelVertex){xe, ta, za, ue, va, SHADE_TOP},
                                      &(VoxelVertex){xe, tb, zb, ue, vb, SHADE_TOP},
                                      &(VoxelVertex){xe, bb, zd, ue, vb, SHADE_TOP},
                                      &(VoxelVertex){xe, ba, zc, ue, va, SHADE_TOP});
                else        /* faces east */
                    VoxelBuilder_Quad(b, &(VoxelVertex){xe, tb, zb, ue, vb, SHADE_TOP},
                                      &(VoxelVertex){xe, ta, za, ue, va, SHADE_TOP},
                                      &(VoxelVertex){xe, ba, zc, ue, va, SHADE_TOP},
                                      &(VoxelVertex){xe, bb, zd, ue, vb, SHADE_TOP});
                b->artShaded = false;
            }
        }
    }
}

int VoxelMesh_DraftSlot(const VoxelMapInstance *inst, const struct VoxelAtlasMap *atlas,
                        int x, int y, unsigned *uncovered)
{
    int metatile;
    unsigned slot;

    /* Straight to the world, not through the window's cache: the build that
     * may be running keeps its own. Outdoors nothing is void. */
    if (inst->indoor && VoxelWorld_ClassifyTile(x, y) == VOXEL_SHAPE_VOID)
        return -1;
    metatile = VoxelWorld_GetMetatileId(x, y);
    /* The trunk's ground, not the card of the crown drawn over it. */
    if (VoxelWorld_UsesTreeSprites(inst))
        metatile = VoxelTree_GroundMetatile(inst->secondaryTileset, metatile);
    if (metatile < 0 || metatile >= (int)VOXEL_METATILE_REAL)
        return -1;
    slot = atlas->slotOf[metatile];
    if (slot == 0 || slot == VOXEL_SLOT_PENDING)
    {
        ++*uncovered;
        return -1;
    }
    if (slot == VOXEL_SLOT_ABSENT)
        return -1;
    return (int)slot - 1;
}

void VoxelMesh_DraftCell(VoxelBuilder *b, const VoxelMapInstance *inst, int x, int y, int slot)
{
    float u0, v0, u1, v1;

    VoxelAtlas_SlotUV((unsigned)slot, &u0, &v0, &u1, &v1);
    /* At the level its relief puts it, as the ground of a modelled building
     * is: the draft is for seeing something, not for matching the slopes. */
    b->lift = VoxelRelief_CellLift(inst, x, y);
    b->shift = VoxelRelief_CellShift(inst, x, y);
    VoxelMesh_Top(b, (float)x, (float)y, 0.0f, 0.0f, u0, v0, u1, v1, SHADE_TOP);
    b->lift = 0.0f;
    b->shift = 0.0f;
}

/*
 * The ground behind a terrace's rim, run on under the cell at `foot`: under a
 * cut tile's own run on (kCutFill), and two pixels past the cell all round:
 * the floors beside it stand a pixel or two higher, and a ray between them
 * would find the clear colour. Those of cells side by side overlap: a hair
 * apart, by parity, so two drawings never share a plane.
 */
static void EmitGroundRunOn(VoxelBuilder *b, const VoxelMapInstance *inst, int x, int y,
                            float foot, float u0, float v0, float u1, float v1)
{
    b->lift = foot - (2.0f + 0.125f * (float)((x + y) & 1)) / 16.0f;
    b->shift = b->lift;
    /* sunlit as the open ground it stands for: under the terrain's own
     * heights every ray is stopped, and the fill came out as a shadowed
     * olive patch */
    b->lightingConstant = 1.0f;
    EmitRunOn(b, inst, x, y, u0, v0, u1, v1);
    b->lightingConstant = -1.0f;
    b->lift = 0.0f;
    b->shift = 0.0f;
}

/*
 * A back's north side (a top, or a cut over the terrace behind). The game's
 * camera never looks at it, but from above, past a rim, it is the gap between
 * the two: a point h pixels up stands h/16 rows south, so a back k levels up
 * leaves k rows open. The flat ground run on under the cell (EmitGroundRunOn)
 * closes one; past that, the ground of the cell north goes on flat, at its
 * own south edge's height, up to this cell's north edge, and there the
 * mountain's back stands straight up to the top: a cliff wall, a tile a
 * level of its wall (the cell's own, else the map's commonest - VoxelRelief_
 * FaceTile; the ground behind where the map has none). From the game's 45
 * degrees both lie hidden behind the top's edge, as before; from above, the
 * ground behind shows, as in the drawing; from the side, a cliff. Laid as one
 * 45-degree slope instead it was a sheet stretched down to the ground, seen
 * from any camera but the game's. Route 112's rough slope stands backs nine
 * levels over the plateau behind it. The wall stands only behind a whole top
 * (wallTile -1 otherwise: the ground alone): through a cut tile's cleared
 * pixels it showed as teeth. Where the top slopes along its edge the wall
 * goes in steps square to the north (below), and the cell's sides stop at it
 * (EmitCliffWalls).
 */
static void EmitNorthFace(VoxelBuilder *b, const VoxelMapInstance *inst, int x, int y,
                          const int16_t *g, const int16_t *s, int wallTile, int groundTile)
{
    static const int16_t kFlat[VOXEL_RELIEF_SIDE * VOXEL_RELIEF_SIDE];
    const int n = VOXEL_RELIEF_SIDE - 1;
    const int16_t *o, *os;
    float u0, v0, u1, v1, gu0, gv0, gu1, gv1;
    int lo = INT16_MAX, hi = INT16_MIN;
    bool standing, ground;

    if (!NorthFaceStands(inst, x, y, g))
        return;
    o = VoxelRelief_Cell(inst, x, y - 1);
    os = o != NULL ? VoxelRelief_Depth(inst, x, y - 1) : NULL;
    if (o == NULL)
        o = os = kFlat;
    /* (their south edge, ours north) */
    o += n * VOXEL_RELIEF_SIDE;
    os += n * VOXEL_RELIEF_SIDE;
    for (int k = 0; k <= n; ++k)
    {
        lo = o[k] < lo ? o[k] : lo;
        hi = g[k] > hi ? g[k] : hi;
    }
    standing = wallTile >= 0 && MetatileUV(b, wallTile, &u0, &v0, &u1, &v1);
    ground = groundTile >= 0 && MetatileUV(b, groundTile, &gu0, &gv0, &gu1, &gv1);
    if (!standing && !ground)
        return;
    for (int k = 0; k < n; ++k)
    {
        float xs[2] = { x + k / (float)n, x + (k + 1) / (float)n };
        float bot[2] = { o[k], o[k + 1] }, top[2] = { g[k], g[k + 1] };
        float zb[2] = { y + os[k] / 16.0f, y + os[k + 1] / 16.0f };
        float zt[2] = { y + s[k] / 16.0f, y + s[k + 1] / 16.0f };
        float ua = u1 - (u1 - u0) * k / n, ub = u1 - (u1 - u0) * (k + 1) / n;

        for (int e = 0; e < 2; ++e)
            if (top[e] < bot[e])
                top[e] = bot[e];
        /* square to the north, under the top's edge: where the top slopes
         * along the edge, the edge runs aslant (a point h up stands h rows
         * south), and a wall on it faced the camera, a fin over the lower
         * ground beside it. So a step of the wall a stretch, each at the
         * stretch's south end, the steps closed between them */
        zt[0] = zt[1] = fmaxf(zt[0], zt[1]);
        if (standing && k + 1 < n)
        {
            float zn = y + fmaxf(s[k + 1], s[k + 2]) / 16.0f;

            if (fabsf(zn - zt[1]) > 0.001f)
                WallStep(b, xs[1], fminf(zn, zt[1]), fmaxf(zn, zt[1]), o[k + 1], g[k + 1] > o[k + 1] ? g[k + 1] : o[k + 1],
                         zn < zt[1], u0, v0, u1, v1);
        }
        /* the wall, band by band of a level, the tile's top at the band's
         * top and read from behind (as VoxelMesh_North) */
        for (int band = lo; standing && band < hi; band += 16)
        {
            float h[2][2];
            bool any = false;

            for (int e = 0; e < 2; ++e)
            {
                h[e][0] = fmaxf(bot[e], (float)band);
                h[e][1] = fminf(top[e], (float)(band + 16));
                if (h[e][1] < h[e][0])
                    h[e][1] = h[e][0];
                any = any || h[e][1] > h[e][0];
            }
            if (!any)
                continue;
#define NORTH_V(hh) (v1 + (v0 - v1) * ((hh) - band) / 16.0f)
            VoxelBuilder_Quad(b, &(VoxelVertex){xs[1], h[1][0] / 16.0f, zt[1], ub, NORTH_V(h[1][0]), SHADE_NORTH},
                              &(VoxelVertex){xs[0], h[0][0] / 16.0f, zt[0], ua, NORTH_V(h[0][0]), SHADE_NORTH},
                              &(VoxelVertex){xs[0], h[0][1] / 16.0f, zt[0], ua, NORTH_V(h[0][1]), SHADE_NORTH},
                              &(VoxelVertex){xs[1], h[1][1] / 16.0f, zt[1], ub, NORTH_V(h[1][1]), SHADE_NORTH});
#undef NORTH_V
        }
        /* the ground behind, flat from the north cell's edge to the wall's
         * foot, a pixel under it (the fill run on under the cell lies two
         * under), a tile a row so that it is not stretched */
        if (!ground)
            continue;
        b->lightingConstant = 1.0f;
        for (int e = 0; e < 2; ++e)
            bot[e] -= 1.0f;
        {
            float za = fminf(zb[0], zb[1]), zz = fmaxf(zt[0], zt[1]);

            for (float row = floorf(za); row < zz; row += 1.0f)
            {
                float p[2][2], hh[2];
                bool any = false;

                for (int e = 0; e < 2; ++e)
                {
                    p[e][0] = fmaxf(zb[e], row);
                    p[e][1] = fminf(zt[e], row + 1.0f);
                    if (p[e][1] < p[e][0])
                        p[e][1] = p[e][0];
                    any = any || p[e][1] > p[e][0];
                    hh[e] = bot[e] / 16.0f;
                }
                if (!any)
                    continue;
#define GROUND_V(zz_) (gv0 + (gv1 - gv0) * ((zz_) - row))
                VoxelBuilder_Quad(b, &(VoxelVertex){xs[0], hh[0], p[0][0], gu0 + (gu1 - gu0) * k / n, GROUND_V(p[0][0]), SHADE_TOP},
                                  &(VoxelVertex){xs[1], hh[1], p[1][0], gu0 + (gu1 - gu0) * (k + 1) / n, GROUND_V(p[1][0]), SHADE_TOP},
                                  &(VoxelVertex){xs[1], hh[1], p[1][1], gu0 + (gu1 - gu0) * (k + 1) / n, GROUND_V(p[1][1]), SHADE_TOP},
                                  &(VoxelVertex){xs[0], hh[0], p[0][1], gu0 + (gu1 - gu0) * k / n, GROUND_V(p[0][1]), SHADE_TOP});
#undef GROUND_V
            }
        }
        b->lightingConstant = -1.0f;
    }
}

/*
 * A tree's cell where a wood climbs a step (voxel_terraces.py, "a wood's
 * step"): its ground is the tree pass's, one flat square at its level
 * (voxel_tree.c), but the step is the relief's - the lower ground run on
 * under the cell, and its walls of the tree's own drawing. Left to the tree
 * pass alone, every step between a lifted tree and a lower one was open onto
 * the clear colour (the Safari Zone's south-west wood).
 */
static void EmitTreeStep(VoxelBuilder *b, const VoxelMapInstance *inst, int x, int y)
{
    const int16_t *relief = VoxelRelief_Cell(inst, x, y);
    float foot = 0.0f, u0, v0, u1, v1;
    int ground = -1, wall = -1;
    unsigned sides = 0xFF;
    int cut;

    if (relief == NULL)
        return;
    cut = VoxelRelief_Cut(inst, x, y, &foot, &ground, &wall, &sides);
    if (cut == -1)
        return;
    if (cut == VOXEL_RELIEF_NO_VARIANT && ground >= 0 && MetatileUV(b, ground, &u0, &v0, &u1, &v1))
        EmitGroundRunOn(b, inst, x, y, foot, u0, v0, u1, v1);
    /* on the rock: the rock's drawing on its relief, the tree pass's
     * ground left out (VoxelMesh_TreeOnRock) */
    if (VoxelMesh_TreeOnRock(inst, x, y) && MetatileUV(b, wall, &u0, &v0, &u1, &v1))
        EmitReliefUV(b, x, y, relief, VoxelRelief_Depth(inst, x, y), u0, v0, u1, v1, false, 0, NULL);
    if (wall >= 0)
        EmitCliffWalls(b, inst, x, y, relief, VoxelRelief_Depth(inst, x, y), wall, -1, y, sides, false);
}

/*
 * What an opening leaves of the slope. A door or cave mouth cut in a south
 * face (VoxelRelief_Upright) stands in one vertical plane (VoxelBuilder.upright)
 * at its foot: leant by the foot's height it is exactly where the drawing has
 * it, at the foot of the cliff (a plane leant by its top, sunk into the slope,
 * was a slot two tiles deep: rejected). Higher up the slope has moved back
 * north of it, so the opening's upper part stands out of the rock as a porch,
 * and what the slope lost there is closed from its rim to the plane, lattice
 * point by lattice point (five of them):
 *   west and east: a cheek in the plane x = const, facing outwards, the rock
 *     the porch is cut from, textured by where it stands in the world
 *     (WallBands, as the block walls: a tile a level, across by z) so the
 *     cells of a run read as one piece of rock; the neighbour's wall, else
 *     the map's face tile; with none, the edge column of the cell's drawing
 *     as the cliff walls take it;
 *   north (the topmost cell's): the roof, level at the opening's top, from the
 *     plane back to the slope, lean * (top - foot) deep: the rock seen from
 *     above - the cell north of it when that is a level top at that height
 *     (the terrace's own), else the ground the cell's cut record names, else
 *     the map's face tile - a tile a tile of depth, mirrored from the edge it
 *     meets;
 *   south: nothing where the foot is level (zero width); where a point of the
 *     foot row is higher than the foot, a strip of the cell's own bottom row.
 * Not across an edge shared with another cell of the same opening (same top).
 * With lean 0 the opening lies on its face and nothing is stitched.
 *
 * All corners of a stitch go through the ordinary slope path: the plane's
 * are the old-space points moved by what the lean will then move them by, so
 * after it they land on the plane (UnplaceZ).
 */
typedef struct
{
    float x, h, z, zu;     /* old space: the slope's point, and its z on the plane */
} StitchPoint;

/* the z at which a slope vertex, placed (StretchZ and the lean), lands on `placed` */
static float UnplaceZ(const VoxelBuilder *b, float placed)
{
    const float add = b->base - VoxelRelief_Lean() * (b->base + b->lift);
    const float w = placed - add;

    if (b->stretchAdd <= 0.0f || w <= b->stretchFrom)
        return w;
    if (w >= b->stretchTo + b->stretchAdd)
        return w - b->stretchAdd;
    return b->stretchFrom + (w - b->stretchFrom) * (b->stretchTo - b->stretchFrom)
         / (b->stretchTo - b->stretchFrom + b->stretchAdd);
}

/* Is (x, y) another cell of an opening whose top is `top`? */
static bool SameOpening(int x, int y, float top)
{
    const VoxelMapInstance *inst = VoxelWorld_GetInstanceAt(x, y);
    float t;

    return inst != NULL && VoxelRelief_Upright(inst, x, y, &t, NULL) && fabsf(t - top) < 0.001f;
}

/* Do the first three corners span a plane (the lighting takes its normal
 * from them)? */
static bool CornersSpan(const VoxelVertex p[4])
{
    float ux = p[1].x - p[0].x, uy = p[1].y - p[0].y, uz = p[1].z - p[0].z;
    float vx = p[2].x - p[0].x, vy = p[2].y - p[0].y, vz = p[2].z - p[0].z;
    float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;

    return nx * nx + ny * ny + nz * nz > 1e-10f;
}

/* The corners of a cheek in a plane x = const wound to face east (+1) or west
 * (-1), and begun at a corner the first three of which span it. */
static void FaceCheek(VoxelVertex p[4], float facing)
{
    float nx = 0.0f;

    for (int i = 0; i < 4; ++i)
        nx += (p[i].y - p[(i + 1) & 3].y) * (p[i].z + p[(i + 1) & 3].z);
    if (nx * facing < 0.0f)
    {
        VoxelVertex t = p[1];

        p[1] = p[3];
        p[3] = t;
    }
    if (!CornersSpan(p))
    {
        VoxelVertex t0 = p[0], t1 = p[1];

        p[0] = p[2];
        p[1] = p[3];
        p[2] = t0;
        p[3] = t1;
    }
}

static void StitchCheek(VoxelBuilder *b, const StitchPoint *e, bool west, float top,
                        bool tiled, float f0, float g0, float f1, float g1,
                        float o0, float p0, float o1, float p1)
{
    const float shade = west ? SHADE_WEST : SHADE_EAST;       /* what the cheek faces */
    const float ue = west ? o0 + (o1 - o0) / 32.0f : o1 - (o1 - o0) / 32.0f;
    const float yt = ceilf(top - 0.01f);

    for (int k = 0; k < VOXEL_RELIEF_SIDE - 1; ++k)
    {
        const StitchPoint *a = &e[k], *c = &e[k + 1];
        const float va = p0 + (p1 - p0) * k / (VOXEL_RELIEF_SIDE - 1);
        const float vb = p0 + (p1 - p0) * (k + 1) / (VOXEL_RELIEF_SIDE - 1);
        VoxelVertex p[4] = {
            { a->x, a->h, a->z,  ue, va, shade }, { c->x, c->h, c->z,  ue, vb, shade },
            { c->x, c->h, c->zu, ue, vb, shade }, { a->x, a->h, a->zu, ue, va, shade } };

        if (fabsf(a->z - a->zu) < 1e-5f && fabsf(c->z - c->zu) < 1e-5f)
            continue;
        FaceCheek(p, west ? -1.0f : 1.0f);
        if (tiled)
            WallBands(b, p, yt, g0, g1, west ? 1 : -1, f0, f1, 1.0f);
        else
        {
            b->artShaded = true;
            for (int i = 0; i < 4; ++i)
                p[i].shade = SHADE_TOP;
            VoxelBuilder_Quad(b, &p[0], &p[1], &p[2], &p[3]);
            b->artShaded = false;
        }
    }
}

/* A level strip from the slope's edge (depth 0) to the plane, the tile's row
 * v0 at depth 0 to v1 a tile on, a tile of depth at a time, each the mirror of
 * the one before: the ground beside the edge goes on past it. `constant`: one
 * row of the tile (v0) instead. */
static void StitchStrip(VoxelBuilder *b, const StitchPoint *e, bool constant,
                        float u0, float v0, float u1, float v1)
{
    b->artShaded = true;
    for (int k = 0; k < VOXEL_RELIEF_SIDE - 1; ++k)
    {
        const StitchPoint *a = &e[k], *c = &e[k + 1];
        const float da = fabsf(a->z - a->zu), dc = fabsf(c->z - c->zu), dmax = fmaxf(da, dc);
        const float sa = a->zu < a->z ? -1.0f : 1.0f, sc = c->zu < c->z ? -1.0f : 1.0f;
        const float ua = u0 + (u1 - u0) * k / (VOXEL_RELIEF_SIDE - 1);
        const float uc = u0 + (u1 - u0) * (k + 1) / (VOXEL_RELIEF_SIDE - 1);

        if (dmax < 1e-5f)
            continue;
        for (int piece = 0; (float)piece < dmax - 1e-5f; ++piece)
        {
            const float d0 = (float)piece, d1 = fminf(dmax, (float)piece + 1.0f);
            float zs[2][2], vs[2][2];

            for (int s = 0; s < 2; ++s)
            {
                const StitchPoint *q = s == 0 ? a : c;
                const float dq = s == 0 ? da : dc, sg = s == 0 ? sa : sc;

                for (int t = 0; t < 2; ++t)
                {
                    float d = fminf(t == 0 ? d0 : d1, dq);

                    zs[s][t] = q->z + sg * d;
                    vs[s][t] = constant ? v0
                             : (piece & 1) ? v1 - (v1 - v0) * (d - d0) : v0 + (v1 - v0) * (d - d0);
                }
            }
            VoxelBuilder_Quad(b, &(VoxelVertex){a->x, a->h, zs[0][0], ua, vs[0][0], SHADE_TOP},
                              &(VoxelVertex){c->x, c->h, zs[1][0], uc, vs[1][0], SHADE_TOP},
                              &(VoxelVertex){c->x, c->h, zs[1][1], uc, vs[1][1], SHADE_TOP},
                              &(VoxelVertex){a->x, a->h, zs[0][1], ua, vs[0][1], SHADE_TOP});
        }
    }
    b->artShaded = false;
}

static void EmitUprightStitches(VoxelBuilder *b, const VoxelMapInstance *inst, int x, int y,
                                const int16_t *g, const int16_t *s, float top, float foot)
{
    const float lean = VoxelRelief_Lean();
    const int n = VOXEL_RELIEF_SIDE - 1, R = VOXEL_RELIEF_SIDE;
    const float lift = b->lift, shift = b->shift;
    const bool upright = b->upright;
    float f0 = 0.0f, g0 = 0.0f, f1 = 0.0f, g1 = 0.0f, o0 = 0.0f, p0 = 0.0f, o1 = 1.0f, p1 = 1.0f;
    bool own, tiled = false;
    StitchPoint edge[4][VOXEL_RELIEF_SIDE];     /* west, east, south, north */

    if (lean <= 0.0f)
        return;
    b->upright = false;
    b->lift = 0.0f;
    b->shift = 0.0f;
    for (int d = 0; d < 4; ++d)
        for (int k = 0; k <= n; ++k)
        {
            const int i = d == 0 ? 0 : d == 1 ? n : k, j = d == 2 ? n : d == 3 ? 0 : k;
            StitchPoint *q = &edge[d][k];
            const float h = g[j * R + i] / 16.0f;
            const float z = y + j / (float)n + s[j * R + i] / 16.0f;

            q->x = x + i / (float)n;
            q->h = h;
            q->z = z;
            q->zu = fabsf(h - foot) > 1e-4f ? UnplaceZ(b, VoxelBuilder_StretchZ(b, z) - lean * (foot - h)) : z;
        }
    /* the cheeks: the rock's face where a neighbour or the map has one, else
     * the cell's own drawing at its edge */
    for (int side = 0; side < 2 && !tiled; ++side)
    {
        const int nx = side == 0 ? x - 1 : x + 1;
        float nfoot;
        int ground, wall = -1;
        unsigned sides;

        if (VoxelWorld_GetInstanceAt(nx, y) != inst)
            continue;
        if (VoxelRelief_Cut(inst, nx, y, &nfoot, &ground, &wall, &sides) != -1
         && wall >= 0 && wall != VOXEL_RELIEF_NO_FACE)
            tiled = MetatileUV(b, wall, &f0, &g0, &f1, &g1);
    }
    if (!tiled)
    {
        const int wall = VoxelRelief_FaceTile(inst);

        tiled = wall >= 0 && wall != VOXEL_RELIEF_NO_FACE && MetatileUV(b, wall, &f0, &g0, &f1, &g1);
    }
    own = VoxelMesh_TileUV(b, x, y, &o0, &p0, &o1, &p1);
    if (tiled || own)
    {
        if (!SameOpening(x - 1, y, top))
            StitchCheek(b, edge[0], true, top, tiled, f0, g0, f1, g1, o0, p0, o1, p1);
        if (!SameOpening(x + 1, y, top))
            StitchCheek(b, edge[1], false, top, tiled, f0, g0, f1, g1, o0, p0, o1, p1);
    }
    /* the foot row, where a point of it is higher than the foot */
    if (own && !SameOpening(x, y + 1, top))
        StitchStrip(b, edge[2], true, o0, p1 - (p1 - p0) / 32.0f, o1, p1);
    /* the roof */
    if (!SameOpening(x, y - 1, top))
    {
        float u0, v0, u1, v1;
        const int16_t *ng = VoxelWorld_GetInstanceAt(x, y - 1) == inst ? VoxelRelief_Cell(inst, x, y - 1) : NULL;
        bool level = VoxelWorld_GetInstanceAt(x, y - 1) == inst;
        float cfoot;
        int ground = -1, cwall;
        unsigned csides;

        /* the cell north is a level top at the opening's height: its own
         * drawing, from its south edge (its last row) */
        for (int k = 0; ng != NULL && k < R * R; ++k)
            level = level && ng[k] == (int)lroundf(top * 16.0f);
        level = level && (ng != NULL || fabsf(top) < 1e-4f);
        if (level && VoxelMesh_TileUV(b, x, y - 1, &u0, &v0, &u1, &v1))
            StitchStrip(b, edge[3], false, u0, v1, u1, v0);
        else if (VoxelRelief_Cut(inst, x, y, &cfoot, &ground, &cwall, &csides) != -1 && ground >= 0
              && MetatileUV(b, ground, &u0, &v0, &u1, &v1))
            StitchStrip(b, edge[3], false, u0, v1, u1, v0);
        else if (tiled)
            StitchStrip(b, edge[3], false, f0, g1, f1, g0);
        else if (own)
            StitchStrip(b, edge[3], true, o0, p0, o1, p1);
    }
    b->upright = upright;
    b->lift = lift;
    b->shift = shift;
}

/*
 * Ledges keep their drawn shape. A ledge is a berm on the ground (the
 * generator's ledge_berms), its lip a few pixels tall; leant by each point's
 * own height the lip is stretched and a corner's pieces come out as spikes
 * where they meet the mountain's leant face. Its cell is leant by the line
 * from its column's north point to its south point instead (leanRef): its
 * north and south edges are the ground's beside it, to the bit.
 *
 * Which cells: the ledge role of the regions table (voxel_regions.h: the
 * cartridge's own jump behaviours, MB_JUMP_*) - and the junction piece where a ledge steps, a cell no one can jump from
 * with a ledge beside it across and one along (gen_voxel_relief.ledge_cells).
 * Which of them matter: the ones whose column is not a straight line; a face,
 * a side, a flat top have ref = h and are left alone.
 */
static bool LedgeRole(const VoxelMapInstance *inst, int x, int y)
{
    return VoxelWorld_GetInstanceAt(x, y) == inst
        && VoxelRegions_RoleAt((unsigned)inst->layoutId, x - inst->originX, y - inst->originY) == VOXEL_ROLE_LEDGE;
}

static bool LedgeCell(const VoxelMapInstance *inst, int x, int y)
{
    if (LedgeRole(inst, x, y))
        return true;
    return (LedgeRole(inst, x - 1, y) || LedgeRole(inst, x + 1, y))
        && (LedgeRole(inst, x, y - 1) || LedgeRole(inst, x, y + 1));
}

/* Is every row of the lattice its north row: a ledge running north and south? */
static bool LedgeStraight(const int16_t *g)
{
    for (int k = VOXEL_RELIEF_SIDE; k < VOXEL_RELIEF_SIDE * VOXEL_RELIEF_SIDE; ++k)
        if (g[k] != g[k % VOXEL_RELIEF_SIDE])
            return false;
    return true;
}

/*
 * The reference heights of a ledge's cell (tiles): each column's line from
 * its north row's reference to its south row's. False when every point is on
 * it already.
 *
 * A row's reference is its points' own heights - the cell north or south of
 * it leans by them - but for a row shared with another ledge cell where the
 * ledge turns (one of the two is not a straight run north-south): there the
 * whole row takes its highest point's. A lip that faces east or west has its
 * foot lower than its crest, so leant by their own heights the foot stands
 * further south than the crest; along a run that only slants the lip, but at
 * the run's end, where it turns into the piece that joins it to another run,
 * the foot ended lean * (the lip's height) south of the crest and the ground
 * inside the corner ran on into it as a spike (Route 112 (17, 43); user,
 * 2026-11-11). With the shared row leant as one, the corner piece keeps its
 * drawing whole and the run's first cell takes the slant up over its length.
 */
static const int16_t *LedgeLattice(const VoxelMapInstance *inst, int x, int y)
{
    return VoxelWorld_GetInstanceAt(x, y) == inst ? VoxelRelief_Cell(inst, x, y) : NULL;
}

/* Does row d (0 north, 1 south) of a ledge's cell take its highest point's
 * height: shared with another ledge cell where the ledge turns? */
static bool LedgeTurn(const VoxelMapInstance *inst, int x, int y, const int16_t *g, int d)
{
    const int ny = y + (d == 0 ? -1 : 1);
    const int16_t *o = LedgeLattice(inst, x, ny);

    return o != NULL && LedgeCell(inst, x, ny) && !(LedgeStraight(g) && LedgeStraight(o));
}

/* The references of a cell's north and south rows (tiles); row `own` (0, 1;
 * -1 none) by its own heights whatever turns there. */
static void LedgeEdges(const VoxelMapInstance *inst, int x, int y, const int16_t *g, int own,
                       float edge[2][VOXEL_RELIEF_SIDE])
{
    const int n = VOXEL_RELIEF_SIDE - 1, R = VOXEL_RELIEF_SIDE;

    for (int d = 0; d < 2; ++d)
    {
        const int row = d == 0 ? 0 : n * R;
        const bool turn = d != own && LedgeTurn(inst, x, y, g, d);
        int top = g[row];

        for (int i = 1; i <= n; ++i)
            if (g[row + i] > top)
                top = g[row + i];
        for (int i = 0; i <= n; ++i)
            edge[d][i] = (turn ? top : g[row + i]) / 16.0f;
    }
}

/*
 * A turning row that leans by its own heights after all. Granite Cave 1F
 * (13, 9): the piece joining the ledge along a landing's back to the one down
 * its side stood upright (the row it shares with that one taken up to its
 * top), the ledge beside it leant from its top to its foot, and that ledge's
 * top hung a quarter cell out over the corner (user, 2026-12-07). Only where
 * all of this holds:
 *  - the row falls from one ground to another (its ends a step apart), and
 *    one of its two cells is the piece that joins two runs, no one's to jump
 *    from (a ledge's own corner cell is drawn as an arc and keeps the turn);
 *  - a ledge beside one of the two cells, west or east, has the same column
 *    of heights, that column falls to the row (an inner corner: round an
 *    outer one the turn stays - Lilycove's rings), the turn leaves it leant
 *    another way than that ledge leans it and the row's own heights the very
 *    same;
 *  - the piece's ground falls with both runs, a valley between them (the
 *    point inside the corner under the row's top): a piece level up to its
 *    corner is the arc the turn keeps whole (Lilycove, the Safari Zone,
 *    Route 112 - there a peak stood out of the corner; user, 2026-12-07);
 *  - no side of the two cells is left further off the cell beside it.
 * The row is two cells': both ask this of both.
 */
static bool LedgeRowOwn(const VoxelMapInstance *inst, int x, int y, const int16_t *g, int d)
{
    const int n = VOXEL_RELIEF_SIDE - 1, R = VOXEL_RELIEF_SIDE;
    const int row = d == 0 ? 0 : n * R, oy = y + (d == 0 ? -1 : 1);
    bool meets = false;

    if (g[row] == g[row + n] || !LedgeTurn(inst, x, y, g, d))
        return false;
    if (LedgeRole(inst, x, y) && LedgeRole(inst, x, oy))
        return false;
    for (int k = 0; k < 2; ++k)
    {
        const int cy = k == 0 ? y : oy, cd = k == 0 ? d : 1 - d, rc = cd == 0 ? 0 : n * R;
        const int16_t *c = k == 0 ? g : LedgeLattice(inst, x, cy);
        float old[2][VOXEL_RELIEF_SIDE], own[2][VOXEL_RELIEF_SIDE], side[2][VOXEL_RELIEF_SIDE];

        if (c == NULL)
            return false;
        LedgeEdges(inst, x, cy, c, -1, old);
        LedgeEdges(inst, x, cy, c, cd, own);
        for (int w = 0; w < 2; ++w)
        {
            const int qx = x + (w == 0 ? -1 : 1), i = w == 0 ? 0 : n, qi = n - i;
            const int16_t *q = LedgeLattice(inst, qx, cy);
            const bool ledge = q != NULL && LedgeCell(inst, qx, cy);
            bool same = q != NULL, wasOn = true, nowOn = true;
            float wasOut = 0.0f, nowOut = 0.0f;

            for (int j = 0; same && j <= n; ++j)
                same = c[j * R + i] == q[j * R + qi];
            if (ledge && same)
                LedgeEdges(inst, qx, cy, q, -1, side);
            for (int j = 0; j <= n; ++j)
            {
                const float t = j / (float)n, h = c[j * R + i] / 16.0f;
                const float was = old[0][i] + (old[1][i] - old[0][i]) * t;
                const float now = own[0][i] + (own[1][i] - own[0][i]) * t;
                /* (what the cell beside leans that column by: a ledge its
                 * reference, anything else the heights) */
                const float rq = ledge && same ? side[0][qi] + (side[1][qi] - side[0][qi]) * t : h;

                if (fabsf(was - rq) > 1e-4f)
                    wasOn = false;
                if (fabsf(now - rq) > 1e-4f)
                    nowOn = false;
                wasOut += fabsf(was - rq);
                nowOut += fabsf(now - rq);
            }
            if (nowOut > wasOut + 1e-4f)
                return false;
            if (ledge && same && !wasOn && nowOn
             && c[(cd == 0 ? 0 : n) * R + i] < c[(cd == 0 ? n : 0) * R + i])
            {
                const int jr = cd == 0 ? 1 : n - 1, ir = i == 0 ? 1 : n - 1;
                int top = c[rc];

                for (int a = 1; a <= n; ++a)
                    if (c[rc + a] > top)
                        top = c[rc + a];
                if (c[jr * R + ir] < top)
                    meets = true;
            }
        }
    }
    return meets;
}

static bool LedgeRef(const VoxelMapInstance *inst, int x, int y, const int16_t *g,
                     float ref[VOXEL_RELIEF_SIDE * VOXEL_RELIEF_SIDE])
{
    const int n = VOXEL_RELIEF_SIDE - 1, R = VOXEL_RELIEF_SIDE;
    float edge[2][VOXEL_RELIEF_SIDE], own[2][VOXEL_RELIEF_SIDE];
    bool any = false;

    LedgeEdges(inst, x, y, g, -1, edge);
    for (int d = 0; d < 2; ++d)
        if (LedgeRowOwn(inst, x, y, g, d))
        {
            LedgeEdges(inst, x, y, g, d, own);
            memcpy(edge[d], own[d], sizeof edge[d]);
        }
    for (int j = 0; j <= n; ++j)
        for (int i = 0; i <= n; ++i)
        {
            ref[j * R + i] = edge[0][i] + (edge[1][i] - edge[0][i]) * j / (float)n;
            if (fabsf(ref[j * R + i] - g[j * R + i] / 16.0f) > 1e-4f)
                any = true;
        }
    return any;
}

/* Where a ledge's west or east edge (displaced by the reference) is not the
 * leant edge of the cell beside it, a strip closes the two, textured with the
 * cell's own edge column as the cliff walls take it. Not across an edge shared
 * with another ledge's cell with the same column of heights: that one is
 * displaced the same way. */
static void EmitLedgeStitches(VoxelBuilder *b, const VoxelMapInstance *inst, int x, int y,
                              const int16_t *g, const int16_t *s, const float *ref)
{
    const int n = VOXEL_RELIEF_SIDE - 1, R = VOXEL_RELIEF_SIDE;
    const float lean = VoxelRelief_Lean();
    const float lift = b->lift, shift = b->shift;
    const float *saved = b->leanRef;
    float o0, p0, o1, p1;

    if (lean <= 0.0f || !VoxelMesh_TileUV(b, x, y, &o0, &p0, &o1, &p1))
        return;
    b->leanRef = NULL;
    b->lift = 0.0f;
    b->shift = 0.0f;
    for (int d = 0; d < 2; ++d)
    {
        const int nx = x + (d == 0 ? -1 : 1), edge = d == 0 ? 0 : n, other = d == 0 ? n : 0;
        const int16_t *ng = VoxelWorld_GetInstanceAt(nx, y) == inst ? VoxelRelief_Cell(inst, nx, y) : NULL;
        const float ue = d == 0 ? o0 + (o1 - o0) / 32.0f : o1 - (o1 - o0) / 32.0f;
        /* the cell beside it, a ledge's too with the same column of heights:
         * displaced by its own reference, and the strip closes the two
         * displaced edges (the same, more often than not: nothing) */
        float nref[VOXEL_RELIEF_SIDE * VOXEL_RELIEF_SIDE];
        bool same = ng != NULL && LedgeCell(inst, nx, y);

        for (int j = 0; j <= n && same; ++j)
            same = ng[j * R + other] == g[j * R + edge];
        if (same)
            LedgeRef(inst, nx, y, ng, nref);
        for (int j = 0; j < n; ++j)
        {
            const int at = j * R + edge, bt = (j + 1) * R + edge;
            const float ha = g[at] / 16.0f, hb = g[bt] / 16.0f;
            const float za = y + j / (float)n + s[at] / 16.0f, zb = y + (j + 1) / (float)n + s[bt] / 16.0f;
            const float ea = same ? lean * (ha - nref[j * R + other]) : 0.0f;
            const float eb = same ? lean * (hb - nref[(j + 1) * R + other]) : 0.0f;
            const float da = lean * (ha - ref[at]) - ea, db = lean * (hb - ref[bt]) - eb;
            const float xe = (float)(d == 0 ? x : x + 1);
            VoxelVertex p[4] = {
                { xe, ha, za + ea, ue, p0 + (p1 - p0) * j / n, SHADE_TOP },
                { xe, hb, zb + eb, ue, p0 + (p1 - p0) * (j + 1) / n, SHADE_TOP },
                { xe, hb, zb + eb + db, ue, p0 + (p1 - p0) * (j + 1) / n, SHADE_TOP },
                { xe, ha, za + ea + da, ue, p0 + (p1 - p0) * j / n, SHADE_TOP } };

            /* (level along the edge, the displaced edge lies on the leant one:
             * nothing to close) */
            if ((fabsf(da) < 1e-6f && fabsf(db) < 1e-6f) || g[at] == g[bt])
                continue;
            FaceCheek(p, d == 0 ? -1.0f : 1.0f);
            b->artShaded = true;
            VoxelBuilder_Quad(b, &p[0], &p[1], &p[2], &p[3]);
            b->artShaded = false;
        }
    }
    b->leanRef = saved;
    b->lift = lift;
    b->shift = shift;
}

/*
 * Stairs up a south face are drawn as steps (VoxelRelief_Steps). The cell is
 * a plain face - the lattice falls from its north row (height hN) to its
 * south row (hS) - and the drawing is the stairs' stripes: rows of tread and
 * rows of riser (the mask's bits). Leant, that face is a ramp with stripes
 * painted on it; here the stripes are the surface:
 *
 *   in the world as drawn (the placed z of PlaceZ, p, against the height h)
 *   the profile is a staircase from the face's north edge point to its south
 *   edge point. Each run of riser rows is a vertical strip (one p) that
 *   takes its share of the fall hN - hS, by its rows among all riser rows;
 *   each run of tread rows is a level strip (one h) that takes its share of
 *   the depth the slope covers, pS - pN, by its rows among all tread rows.
 *   Both ends are the lattice's own edge vertices, to the bit, so a flight
 *   goes on across cells (the mask's phase with it) and meets the ground
 *   and the terraces at either end exactly where the ramp did.
 *
 * A tread goes through the slope path (old-space z for placed p:
 * UnplaceZ(p + lean h)), level either way. A riser is old-space slanted by
 * that, and LightFace, which turns a face the sheared way up (ny < 0 first,
 * then the lean added), reads a south wall that is slanted so as the one that
 * faces north - dark in the sun, with the wrong normal for the shadows. So
 * a riser is an upright surface like an opening's (VoxelBuilder.upright): its
 * two ends at one old z, leant alike by the height of the end that is the
 * lattice's own (or of its top), a true wall to the lighting, and the end on
 * the lattice meets it to the bit.
 *
 * The flight's outer sides: where the cell beside it is not a step cell
 * drawn alike (the cliff's face, a rail, a wall) its straight slope edge and
 * this staircase part. The little triangles between them are drawn in the
 * plane x = const with the cell's own edge column, facing out where the
 * steps stand out of the slope's line, facing in where a mask would put them
 * under it (split where the two cross).
 *
 * Not for a cell the ground pass draws another way (a sign, a model, a tree,
 * a cut record, an opening): StepCell says. Walkers keep the mean slope.
 */
typedef struct
{
    float p, h;     /* placed z (VoxelBuilder_PlaceZ), height in tiles */
    float z;        /* the old-space z the slope path places at p */
    float v;        /* the tile's row, 0 to 1 */
    float side;     /* which side of the slope's line: > 0 outside it */
} StepPoint;

/* Is cell (x, y) drawn by EmitSteps - everything but its own drawing, which
 * the ground pass reads for it, being the ramp's case too? */
static bool StepCell(const VoxelMapInstance *inst, int x, int y, unsigned *risers)
{
    float foot;
    int ground, wall, art, cut;
    unsigned sides;

    if (VoxelRelief_Lean() <= 0.0f || VoxelWorld_GetInstanceAt(x, y) != inst
     || VoxelRelief_Cell(inst, x, y) == NULL || !VoxelRelief_Steps(inst, x, y, risers)
     || VoxelMesh_Classify(x, y) == VOXEL_SHAPE_VOID)
        return false;
    if (VoxelSign_IsCell(inst, x, y) || VoxelSign_HeadGround(inst, x, y, &art)
     || VoxelBuildings_CellAt(inst, x, y, NULL, NULL))
        return false;
    /* A cut record with a variant draws its own art on the relief; one
     * without (the ground a terrace's rim runs on over) leaves the relief
     * as it is, and the flight's middle cells carry one - but a tree's rock
     * (FACE_TOP) is drawn with its wall. */
    cut = VoxelRelief_Cut(inst, x, y, &foot, &ground, &wall, &sides);
    if (cut != -1 && (cut != VOXEL_RELIEF_NO_VARIANT || (sides & VOXEL_RELIEF_FACE_TOP)))
        return false;
    return !(VoxelWorld_UsesTreeSprites(inst)
          && VoxelTree_Part(inst->secondaryTileset, VoxelWorld_GetMetatileId(x, y)) >= 0);
}

/* A triangle, lit as the face it is (the quad's path, minus the second half). */
static void EmitLitTri(VoxelBuilder *b, const VoxelVertex *p0, const VoxelVertex *p1, const VoxelVertex *p2)
{
#if CTR_VOXEL_LIGHTING
    if (b->lighting)
    {
        VoxelLighting_Tri(b, p0, p1, p2);
        return;
    }
#endif
    VoxelBuilder_Tri(b, p0, p1, p2);
}

/* The triangle of three points of a side in the plane x = xe (ue the tile's
 * edge column, v0..v1 its rows), wound to face `facing` (-1 west, +1 east). */
static void EmitStepSideTri(VoxelBuilder *b, float xe, float ue, float v0, float v1, float facing,
                            const StepPoint *a, const StepPoint *c, const StepPoint *d)
{
    VoxelVertex p[3] = { { xe, a->h, a->z, ue, v0 + (v1 - v0) * a->v, SHADE_TOP },
                         { xe, c->h, c->z, ue, v0 + (v1 - v0) * c->v, SHADE_TOP },
                         { xe, d->h, d->z, ue, v0 + (v1 - v0) * d->v, SHADE_TOP } };
    const float uy = p[1].y - p[0].y, uz = p[1].z - p[0].z, vy = p[2].y - p[0].y, vz = p[2].z - p[0].z;
    const float nx = uy * vz - uz * vy;

    if (fabsf(nx) < 1e-9f)
        return;
    if (nx * facing < 0.0f)
    {
        const VoxelVertex t = p[1];

        p[1] = p[2];
        p[2] = t;
    }
    EmitLitTri(b, &p[0], &p[1], &p[2]);
}

/* The polygon q[0..n) (its last point back to its first along the slope's
 * line), in the plane x = xe, as triangles: ears clipped in (p, h). */
static void EmitStepSide(VoxelBuilder *b, float xe, float ue, float v0, float v1, float facing,
                         const StepPoint *q, int count)
{
    int idx[48], n = count;
    float area = 0.0f;

    for (int i = 0; i < n; ++i)
    {
        const StepPoint *a = &q[i], *c = &q[(i + 1) % n];

        idx[i] = i;
        area += a->p * c->h - c->p * a->h;
    }
    if (fabsf(area) < 1e-9f)
        return;
    if (area < 0.0f)    /* counter-clockwise in (p, h) */
        for (int i = 0; i < n / 2; ++i)
        {
            const int t = idx[i];

            idx[i] = idx[n - 1 - i];
            idx[n - 1 - i] = t;
        }
    while (n > 3)
    {
        int ear = -1;

        for (int i = 0; i < n && ear < 0; ++i)
        {
            const StepPoint *a = &q[idx[(i + n - 1) % n]], *c = &q[idx[i]], *d = &q[idx[(i + 1) % n]];
            const float turn = (c->p - a->p) * (d->h - c->h) - (c->h - a->h) * (d->p - c->p);
            bool clear = turn > 1e-9f;

            for (int k = 0; k < n && clear; ++k)
            {
                const StepPoint *o = &q[idx[k]];
                float s0, s1, s2;

                if (o == a || o == c || o == d)
                    continue;
                s0 = (c->p - a->p) * (o->h - a->h) - (c->h - a->h) * (o->p - a->p);
                s1 = (d->p - c->p) * (o->h - c->h) - (d->h - c->h) * (o->p - c->p);
                s2 = (a->p - d->p) * (o->h - d->h) - (a->h - d->h) * (o->p - d->p);
                clear = !(s0 > 1e-9f && s1 > 1e-9f && s2 > 1e-9f);
            }
            if (clear)
                ear = i;
        }
        if (ear < 0)
        {
            /* no ear (collinear points): drop one that adds no area */
            ear = 0;
            for (int i = 0; i < n; ++i)
            {
                const StepPoint *a = &q[idx[(i + n - 1) % n]], *c = &q[idx[i]], *d = &q[idx[(i + 1) % n]];

                if (fabsf((c->p - a->p) * (d->h - c->h) - (c->h - a->h) * (d->p - c->p)) <= 1e-9f)
                {
                    ear = i;
                    break;
                }
            }
        }
        else
            EmitStepSideTri(b, xe, ue, v0, v1, facing, &q[idx[(ear + n - 1) % n]], &q[idx[ear]],
                            &q[idx[(ear + 1) % n]]);
        for (int i = ear; i + 1 < n; ++i)
            idx[i] = idx[i + 1];
        --n;
    }
    if (n == 3)
        EmitStepSideTri(b, xe, ue, v0, v1, facing, &q[idx[0]], &q[idx[1]], &q[idx[2]]);
}

/* The cell (x, y) as steps. False, nothing drawn, when its lattice is not
 * the plain staircase's (see the cases below): the caller draws the ramp. */
static bool EmitSteps(VoxelBuilder *b, const VoxelMapInstance *inst, int x, int y,
                      const int16_t *g, const int16_t *s, unsigned risers)
{
    enum { MAX_POINTS = 20, MAX_SIDE = 48 };
    const int n = VOXEL_RELIEF_SIDE - 1, R = VOXEL_RELIEF_SIDE;
    const float lean = VoxelRelief_Lean();
    StepPoint pt[MAX_POINTS];
    bool isRiser[MAX_POINTS];
    int count = 0, runs = 0, nR = 0, nT;
    float u0, v0, u1, v1, hN, hS, pN, pS, zN, zS, fall, depth;
    VoxelVertex vN, vS;

    risers &= 0xFFFFu;
    for (int r = 0; r < 16; ++r)
        nR += (int)((risers >> r) & 1u);
    nT = 16 - nR;
    if (lean <= 0.0f || nR == 0 || nT == 0 || b->lift != 0.0f || b->shift != 0.0f || b->leanRef != NULL)
        return false;
    /* a face whose rows are level across and spaced evenly, in depth too */
    for (int j = 0; j <= n; ++j)
        for (int i = 0; i <= n; ++i)
            if (s[j * R + i] != s[j * R] || g[j * R + i] != g[j * R]
             || n * s[j * R] != s[0] * (n - j) + s[n * R] * j)
                return false;
    if (!VoxelMesh_TileUV(b, x, y, &u0, &v0, &u1, &v1))
        return false;

    hN = g[0] / 16.0f;
    hS = g[n * R] / 16.0f;
    zN = y + 0 / (float)n + s[0] / 16.0f + LeanShift(b, g, 0);
    zS = y + n / (float)n + s[n * R] / 16.0f + LeanShift(b, g, n * R);
    vN = (VoxelVertex){ (float)x, hN, zN, 0.0f, 0.0f, SHADE_TOP };
    vS = (VoxelVertex){ (float)x, hS, zS, 0.0f, 0.0f, SHADE_TOP };
    pN = VoxelBuilder_PlaceZ(b, &vN);
    pS = VoxelBuilder_PlaceZ(b, &vS);
    fall = hN - hS;
    depth = pS - pN;
    if (fall <= 1e-4f || depth <= 1e-4f)
        return false;

    /* The profile's corners, north to south. */
    pt[0] = (StepPoint){ pN, hN, zN, 0.0f, 0.0f };
    count = 1;
    {
        int tc = 0, rc = 0;

        for (int r = 0, e; r < 16; r = e)
        {
            const bool ri = ((risers >> r) & 1u) != 0;

            for (e = r; e < 16 && (((risers >> e) & 1u) != 0) == ri; ++e)
                ;
            if (ri)
                rc += e - r;
            else
                tc += e - r;
            isRiser[runs] = ri;
            ++runs;
            if (count >= MAX_POINTS)
                return false;
            pt[count].h = rc == nR ? hS : hN - fall * rc / nR;
            pt[count].p = tc == nT ? pS : pN + depth * tc / nT;
            pt[count].z = UnplaceZ(b, pt[count].p + lean * pt[count].h);
            pt[count].v = e / 16.0f;
            ++count;
        }
    }
    /* its two ends are the lattice's own vertices, to the bit */
    pt[count - 1].z = zS;

    b->artShaded = true;
    for (int k = 0; k < runs; ++k)
    {
        const StepPoint *a = &pt[k], *c = &pt[k + 1];
        const float va = v0 + (v1 - v0) * a->v, vc = v0 + (v1 - v0) * c->v;

        if (!isRiser[k])
        {
            /* level ground, wound as the ground is */
            VoxelBuilder_Quad(b, &(VoxelVertex){ (float)x, a->h, a->z, u0, va, SHADE_TOP },
                              &(VoxelVertex){ x + 1.0f, a->h, a->z, u1, va, SHADE_TOP },
                              &(VoxelVertex){ x + 1.0f, c->h, c->z, u1, vc, SHADE_TOP },
                              &(VoxelVertex){ (float)x, c->h, c->z, u0, vc, SHADE_TOP });
        }
        else
        {
            /* a south wall; upright, leant by the height of the end that is
             * the lattice's (the north end of a flight's first run, the south
             * end of its last), else by its top's */
            const bool lastRun = k == runs - 1;
            const float zr = lastRun ? c->z : a->z;
            const float shade = b->lighting ? SHADE_TOP : SHADE_SOUTH;
            const bool upright = b->upright;
            const float uprightAt = b->uprightAt;

            b->upright = true;
            b->uprightAt = lastRun ? c->h : a->h;
            VoxelBuilder_Quad(b, &(VoxelVertex){ (float)x, c->h, zr, u0, vc, shade },
                              &(VoxelVertex){ x + 1.0f, c->h, zr, u1, vc, shade },
                              &(VoxelVertex){ x + 1.0f, a->h, zr, u1, va, shade },
                              &(VoxelVertex){ (float)x, a->h, zr, u0, va, shade });
            b->upright = upright;
            b->uprightAt = uprightAt;
        }
    }

    /* the sides, where the cell beside it is not drawn alike */
    for (int d = 0; d < 2; ++d)
    {
        const int nx = x + (d == 0 ? -1 : 1), edge = d == 0 ? 0 : n, other = d == 0 ? n : 0;
        const int16_t *ng = VoxelWorld_GetInstanceAt(nx, y) == inst ? VoxelRelief_Cell(inst, nx, y) : NULL;
        const int16_t *ns = ng != NULL ? VoxelRelief_Depth(inst, nx, y) : NULL;
        const float xe = (float)(d == 0 ? x : x + 1);
        const float ue = d == 0 ? u0 + (u1 - u0) / 32.0f : u1 - (u1 - u0) / 32.0f;
        unsigned nm = 0;
        bool alike = ng != NULL && ns != NULL && StepCell(inst, nx, y, &nm) && nm == risers;
        StepPoint ext[MAX_SIDE];
        int total = 0, from = 0;

        for (int j = 0; j <= n && alike; ++j)
            alike = ng[j * R + other] == g[j * R + edge] && ns[j * R + other] == s[j * R + edge];
        if (alike)
            continue;
        /* the path with the points where it crosses the slope's line, which
         * the line's side of each tells */
        for (int k = 0; k < count && total + 2 <= MAX_SIDE; ++k)
        {
            StepPoint q = pt[k];

            q.side = depth * (q.h - hN) + fall * (q.p - pN);
            if (fabsf(q.side) < 1e-6f)
                q.side = 0.0f;
            if (k > 0 && ((ext[total - 1].side > 0.0f && q.side < 0.0f)
                       || (ext[total - 1].side < 0.0f && q.side > 0.0f)))
            {
                const StepPoint *a = &ext[total - 1];
                const float t = a->side / (a->side - q.side);
                StepPoint m = { a->p + (q.p - a->p) * t, a->h + (q.h - a->h) * t, 0.0f,
                                a->v + (q.v - a->v) * t, 0.0f };

                m.z = UnplaceZ(b, m.p + lean * m.h);
                ext[total++] = m;
            }
            ext[total++] = q;
        }
        /* each stretch between two points on the line is a polygon with it */
        for (int k = 1; k < total; ++k)
            if (ext[k].side == 0.0f)
            {
                float outside = 0.0f;

                for (int m = from; m <= k; ++m)
                    outside += ext[m].side;
                if (k - from >= 2 && outside != 0.0f)
                    EmitStepSide(b, xe, ue, v0, v1, (d == 0 ? -1.0f : 1.0f) * (outside > 0.0f ? 1.0f : -1.0f),
                                 &ext[from], k - from + 1);
                from = k;
            }
    }
    b->artShaded = false;
    return true;
}

/* One row of the ground pass over [x0,x1), already clipped to the instance. */
/*
 * A map modelled by hand (VoxelRelief_HasMesh): its row of cells is its
 * mesh's triangles, each sampling its metatile from the atlas as the relief
 * does. They are in the relief's own space and are leant as it is
 * (`slope`, each vertex by its own height), so the south faces lean as the
 * mountains' do; the drawing's own light is in the drawn ones.
 * A drawn triangle shows what the map draws in its cell now, not when the
 * mesh was made: a script's setmetatile (Sootopolis's gym: the ice that
 * cracks, its stairs) is seen as on a map with no mesh. Under a model that
 * stands on the map (a gym's statue) it is the ground the model stands on
 * (the mesh's own word for it, VOXEL_MESH_BARE, else the model's),
 * or the model's own drawing lay painted on the floor round it. And a
 * triangle may be there only while its cell holds a metatile, or only while
 * it does not (the steps and the ice they replace). A piece of furniture of
 * the mesh (a column, a rock) stands upright on its ground instead of leaning.
 * With `foot` (world x0, z0, x1, z1) only those with their foot in it, as they
 * stand on level ground (VoxelMesh_EmitPieces).
 */
static void EmitMeshRow(VoxelBuilder *b, const VoxelMapInstance *inst, int x0, int x1, int y, const float foot[4])
{
    const float lift = b->lift, shift = b->shift;

    b->slope = foot == NULL;
    b->upright = false;
    b->leanRef = NULL;
    b->lift = 0.0f;
    b->shift = 0.0f;
    for (int x = x0; x < x1; ++x)
    {
        unsigned count;
        const VoxelMeshTri *t = VoxelRelief_MeshCell(inst, x, y, &count);
        const int here = count != 0 ? VoxelWorld_GetMetatileId(x, y) : -1;
        int shown = here, ground;
        bool model = false;

        if (count != 0 && (VoxelBuildings_BareVariant(inst, x, y, &ground)
                        || VoxelBuildings_CellAt(inst, x, y, &ground, NULL)) && ground >= 0)
        {
            shown = ground;
            model = true;
        }
        for (unsigned k = 0; k < count; ++k, ++t)
        {
            const bool drawn = (t->flags & VOXEL_MESH_DRAWN) != 0;
            const unsigned when = t->flags & VOXEL_MESH_BARE;
            const int stands = t->flags >> VOXEL_MESH_UPRIGHT_SHIFT;
            float u0, v0, u1, v1;
            VoxelVertex v[3];

            if ((when == VOXEL_MESH_WHILE && here != t->metatile)
             || (when == VOXEL_MESH_UNLESS && here == t->metatile))
                continue;
            if (!MetatileUV(b, drawn && !(model && when == VOXEL_MESH_BARE) ? shown : t->metatile, &u0, &v0, &u1, &v1)
             && !(drawn && shown != here && MetatileUV(b, here, &u0, &v0, &u1, &v1)))
                continue;
            for (int i = 0; i < 3; ++i)
                v[i] = (VoxelVertex){ inst->originX + t->p[i][0] / 256.0f, t->p[i][1] / 256.0f,
                                      inst->originY + t->p[i][2] / 256.0f,
                                      u0 + (u1 - u0) * (t->st[i][0] / 240.0f),
                                      v0 + (v1 - v0) * (t->st[i][1] / 240.0f),
                                      t->shade / 255.0f };
            if (foot != NULL)
            {
                float mx = (v[0].x + v[1].x + v[2].x) / 3.0f, mz = (v[0].z + v[1].z + v[2].z) / 3.0f;

                if (stands == 0 || mx < foot[0] || mz < foot[1] || mx > foot[2] || mz > foot[3])
                    continue;
                VoxelBuilder_Tri(b, &v[0], &v[1], &v[2]);
                continue;
            }
            b->artShaded = drawn;
            b->upright = stands != 0;
            b->uprightAt = (float)(stands - 1) * 0.5f;
            EmitLitTri(b, &v[0], &v[1], &v[2]);
        }
    }
    b->artShaded = false;
    b->upright = false;
    b->lift = lift;
    b->shift = shift;
}

void VoxelMesh_EmitPieces(VoxelBuilder *builder, const VoxelMapInstance *inst, int x0, int z0, int x1, int z1)
{
    const float foot[4] = { (float)x0, (float)z0, (float)x1, (float)z1 };
    const bool slope = builder->slope;

    if (!VoxelRelief_HasMesh(inst))
        return;
    /* A piece's faces belong to the cells of the drawing they show: up to its
     * height north of its foot, and a cell round it. */
    for (int y = z0 - 3; y <= z1; ++y)
        if (y >= inst->originY && y < inst->originY + inst->height)
            EmitMeshRow(builder, inst, x0 - 1 > inst->originX ? x0 - 1 : inst->originX,
                        x1 + 1 < inst->originX + inst->width ? x1 + 1 : inst->originX + inst->width, y, foot);
    builder->slope = slope;
}

void VoxelMesh_EmitGroundRow(VoxelBuilder *builder, const VoxelMapInstance *inst,
                             int x0, int x1, int y)
{
    if (VoxelRelief_HasMesh(inst))
    {
        EmitMeshRow(builder, inst, x0, x1, y, NULL);
        return;
    }
    /* the relief leans (voxel_relief.h); what stands on it does not */
    builder->slope = true;
    for (int x = x0; x < x1; ++x)
        if (x == inst->originX || x == inst->originX + inst->width - 1
         || y == inst->originY || y == inst->originY + inst->height - 1)
            EmitSeamSkirt(builder, inst, x, y);
    for (int x = x0; x < x1; ++x)
    {
        VoxelVisualShape shape = VoxelMesh_Classify(x, y);

        builder->slope = true;
        /* The tree pass supplies both the trunk's ground and its crown; a
         * step it stands on is drawn here. A trunk in water leaves the
         * water to this pass (VoxelTree_LaysGround). */
        if (VoxelWorld_UsesTreeSprites(inst)
         && VoxelTree_Part(inst->secondaryTileset, VoxelWorld_GetMetatileId(x, y)) >= 0
         && VoxelTree_LaysGround(inst->secondaryTileset, VoxelWorld_GetMetatileId(x, y)))
        {
            EmitTreeStep(builder, inst, x, y);
            continue;
        }
        if (shape == VOXEL_SHAPE_VOID)
            continue;
        /* A lifted cell lays its own drawing on its relief. A slope - rock,
         * stairs - is nothing but that; a level lifted cell still carries
         * whatever stands on it, drawn below with the same lift. */
        {
            const int16_t *relief = VoxelRelief_Cell(inst, x, y);

            /* A building's cells are its model's: a mountain's foot that
             * runs on under a roof is not drawn over it. Not under a model
             * lower than a level standing on a slope (Lavaridge's benches
             * and the stones of its spring along the face under the
             * boardwalk): it hides no face, and its ground laid flat at the
             * cell's centre was a plate half a level up the face, the void
             * either side of it. Only a face or a corner one level tall:
             * a sea ramp under a rock, Rustboro's slopes under its fences
             * are still laid flat. */
            float modelTop;
            /* a model's cell it stands over nothing of, its drawing on the
             * face behind: the relief, drawn less the model */
            int bare = -1;

            if (relief != NULL && VoxelBuildings_CellAt(inst, x, y, NULL, &modelTop)
             && !VoxelBuildings_BareVariant(inst, x, y, &bare))
            {
                int lo = relief[0], hi = relief[0];

                for (unsigned i = 1; i < VOXEL_RELIEF_SIDE * VOXEL_RELIEF_SIDE; ++i)
                {
                    lo = relief[i] < lo ? relief[i] : lo;
                    hi = relief[i] > hi ? relief[i] : hi;
                }
                if (!(modelTop > 0.0f && modelTop < 1.0f && hi - lo == 16))
                {
                    /*
                     * A face or a corner a level tall behind a model (the
                     * Pokemon Center against Lilycove's cliff). Vertical, its
                     * cells lay behind the roof and the model hid them. Leant,
                     * the face stands back from the model: past the roof
                     * there is a strip of the void (Sootopolis, Fallarbor,
                     * Lilycove). The relief stays, drawn with the mountain's
                     * rock - the cell's own drawing is the roof's - from its
                     * cut record's wall, else the map's face tile, else a
                     * face beside it; with none, the plate as before. Lean 0:
                     * the plate.
                     */
                    float cutFoot, ru0, rv0, ru1, rv1;
                    int cutGround, cutWall = -1, rock;
                    unsigned cutSides;

                    if (hi - lo == 16 && VoxelRelief_Lean() > 0.0f
                     && !VoxelRelief_Upright(inst, x, y, NULL, NULL))
                    {
                        if (VoxelRelief_Cut(inst, x, y, &cutFoot, &cutGround, &cutWall, &cutSides) == -1
                         || cutWall < 0 || cutWall == VOXEL_RELIEF_NO_FACE)
                            cutWall = -1;
                        rock = cutWall >= 0 ? cutWall : VoxelRelief_FaceTile(inst);
                        if (rock == VOXEL_RELIEF_NO_FACE)
                            rock = -1;
                        /* a map with no face tile (Fallarbor): the drawing of
                         * the nearest cell along the row that is a face of the
                         * same height and has no model over it */
                        for (int d = 1; rock < 0 && d <= 4; ++d)
                            for (int side = -1; side <= 1 && rock < 0; side += 2)
                            {
                                const int nx = x + side * d;
                                const int16_t *ng = VoxelWorld_GetInstanceAt(nx, y) == inst
                                                  ? VoxelRelief_Cell(inst, nx, y) : NULL;
                                int nlo = INT16_MAX, nhi = INT16_MIN;

                                for (unsigned i = 0; ng != NULL && i < VOXEL_RELIEF_SIDE * VOXEL_RELIEF_SIDE; ++i)
                                {
                                    nlo = ng[i] < nlo ? ng[i] : nlo;
                                    nhi = ng[i] > nhi ? ng[i] : nhi;
                                }
                                if (ng != NULL && nhi - nlo == 16 && !VoxelBuildings_CellAt(inst, nx, y, NULL, NULL))
                                    rock = VoxelWorld_GetMetatileId(nx, y);
                            }
                        if (rock >= 0 && MetatileUV(builder, rock, &ru0, &rv0, &ru1, &rv1))
                        {
                            EmitRelief(builder, x, y, relief, VoxelRelief_Depth(inst, x, y), y, rock,
                                       false, 0, NULL);
                            continue;
                        }
                    }
                    relief = NULL;
                }
            }
            if (relief != NULL)
            {
                /* A signpost's drawing is the sign: its relief is laid with
                 * the ground round it, and the sign stands without its own. */
                bool sign = VoxelSign_IsCell(inst, x, y);
                float foot = 0.0f, u0, v0, u1, v1;
                int ground = -1, art = -1, wall = -1;
                unsigned sides = 0xFF;
                const uint8_t *cutRows = NULL;
                int cut = sign ? -1 : VoxelRelief_Cut(inst, x, y, &foot, &ground, &wall, &sides);
                /* the ground behind its back, for its north face (not a
                 * band going on under it, a deck, a canopy) */
                const int back = cut != -1 && !(sides & (VOXEL_RELIEF_GOES_ON | VOXEL_RELIEF_GOES_ON_SOUTH
                                                         | VOXEL_RELIEF_THIN_DECK | VOXEL_RELIEF_CANOPY))
                               ? ground : -1;
                const int backWall = wall;
                /* a back's wall stands only behind a whole top: a cut tile's
                 * cleared pixels showed it through as teeth (EmitNorthFace) */
                const bool backStands = cut == VOXEL_RELIEF_NO_VARIANT;

                /* that ground: the one matched to the drawing round the sign
                 * (the cell south of it without one) */
                if (sign && VoxelSign_Ground(inst, x, y, &art)
                 && !MetatileUV(builder, art, &u0, &v0, &u1, &v1))
                    art = -1;
                /* and the cell north of a sign whose head is drawn in it
                 * (a gym sign's round top): the ground under the head, as
                 * on a map with no relief - its drawing laid on the relief
                 * painted the head flat on the ground behind the sign */
                if (!sign && cut == -1 && VoxelSign_HeadGround(inst, x, y, &art)
                 && !MetatileUV(builder, art, &u0, &v0, &u1, &v1))
                    art = -1;
                if (bare >= 0 && MetatileUV(builder, bare, &u0, &v0, &u1, &v1))
                    art = bare;
                /* tall grass on level ground: the ground it grows on, and
                 * its tufts standing on it (EmitTufts) */
                float tuftU0 = 0.0f, tuftV0 = 0.0f, tuftU1 = 0.0f, tuftV1 = 0.0f;
                int tuftFloor = -1;
                const int tuft = !sign && cut == -1 && art < 0 && !VoxelRelief_IsSlope(relief)
                               ? TuftCell(inst, x, y, &tuftFloor) : -1;
                const bool tufts = tuft >= 0
                                && MetatileUV(builder, tuft, &tuftU0, &tuftV0, &tuftU1, &tuftV1)
                                && MetatileUV(builder, tuftFloor, &u0, &v0, &u1, &v1);

                if (tufts)
                    art = tuftFloor;

                /* A door or a cave mouth cut in a south face stands upright
                 * (VoxelRelief_Upright, EmitUprightStitches). */
                float ledgeLine[VOXEL_RELIEF_SIDE * VOXEL_RELIEF_SIDE];
                float openingTop = 0.0f, openingFoot = 0.0f;
                const bool opening = !sign && VoxelRelief_Upright(inst, x, y, &openingTop, &openingFoot);

                builder->uprightAt = openingFoot;
                /* a ledge's cell keeps its shape under the lean (LedgeCell) */
                const float *ledgeRef = !sign && !opening && VoxelRelief_Lean() > 0.0f
                                     && LedgeCell(inst, x, y) && LedgeRef(inst, x, y, relief, ledgeLine)
                                      ? ledgeLine : NULL;

                /* a canopy cleared: its variant on its relief, over a plate
                 * of the ground under the crown; the rest as a cell with no
                 * variant (VOXEL_RELIEF_CANOPY) */
                int canopy = -1, plate = -1;

                if (cut >= 0 && cut < (int)VOXEL_CUTS && (sides & VOXEL_RELIEF_CANOPY))
                {
                    if (MetatileUV(builder, (int)(VOXEL_CUT_FIRST + (unsigned)cut), &u0, &v0, &u1, &v1))
                        canopy = (int)(VOXEL_CUT_FIRST + (unsigned)cut);
                    if (canopy >= 0 && wall >= 0 && MetatileUV(builder, wall, &u0, &v0, &u1, &v1))
                        plate = wall;
                    wall = -1;
                    cut = VOXEL_RELIEF_NO_VARIANT;
                }

                /*
                 * A cut tile (voxel_relief.h): the cell's own drawing lies
                 * flat at its foot and its relief shows the rock alone, cut
                 * where its pixels end, leaving the quads on the foot to
                 * the flat drawing. Without a slot for the variant, the
                 * tile as it is.
                 */
                /*
                 * The ground behind a terrace's rim, run on under the cell
                 * two pixels under its own level (voxel_relief.h): only ever
                 * seen from above, past the rim's edge. The cell's relief
                 * is drawn as it is.
                 */
                if (cut == VOXEL_RELIEF_NO_VARIANT)
                {
                    /* (or the one south of it, a row back: a bridge's deck over
                     * a band whose row north is another plank) */
                    const int from = (sides & VOXEL_RELIEF_GOES_ON_SOUTH) ? y + 1 : y - 1;
                    const int16_t *laidUnder = NULL;
                    int underTile = -1, underWall = -1;
                    const int16_t *north = VoxelWorld_GetInstanceAt(x, from) == inst
                                         ? VoxelRelief_Cell(inst, x, from) : NULL;

                    if ((sides & (VOXEL_RELIEF_GOES_ON | VOXEL_RELIEF_GOES_ON_SOUTH)) && north != NULL)
                    {
                        /* the flank north of this top goes on under it, a row
                         * on and a pixel down, its own drawing (its cut
                         * variant if it has one) */
                        float nf, a0, b0, a1, b1;
                        int ng, nw, nart = -1;
                        unsigned ns;
                        int nc = VoxelRelief_Cut(inst, x, from, &nf, &ng, &nw, &ns);

                        const uint8_t *nrows = NULL;
                        unsigned nl, nm;

                        if ((sides & VOXEL_RELIEF_GOES_ON_FACE) && wall >= 0
                         && MetatileUV(builder, wall, &a0, &b0, &a1, &b1))
                        {
                            /* a corner cut along its rock: whole, as the
                             * band's side face, or the gap a steeper camera
                             * finds between it and this top showed the
                             * ground below */
                            nart = wall;
                        }
                        else if (nc >= 0 && nc < (int)VOXEL_CUTS
                         && MetatileUV(builder, (int)(VOXEL_CUT_FIRST + (unsigned)nc), &a0, &b0, &a1, &b1))
                        {
                            nart = (int)(VOXEL_CUT_FIRST + (unsigned)nc);
                            if (!VoxelRelief_CutVariant((unsigned)nc, &nl, &nm, &nrows))
                                nrows = NULL;
                        }
                        builder->lift = -1.0f / 16.0f;
                        builder->shift = builder->lift;
                        EmitRelief(builder, x, y, north, VoxelRelief_Depth(inst, x, from), from, nart,
                                   false, 0, nrows);
                        /* (under a deck it is looked at whole, and far up
                         * the screen the view passes between it and the band
                         * itself, a pixel higher: the same again under that
                         * band closes the joint - see sRunOnDeck) */
                        if ((sides & VOXEL_RELIEF_THIN_DECK) && from == y - 1)
                            EmitRelief(builder, x, from, north, VoxelRelief_Depth(inst, x, from), from, nart,
                                       false, 0, nrows);
                        builder->lift = 0.0f;
                        builder->shift = 0.0f;
                    }
                    /* (its `wall` was that face, no cliff of its own) */
                    if (sides & VOXEL_RELIEF_GOES_ON_FACE)
                        wall = -1;
                    
                    /* a deck with its ground laid under it by hand: that
                     * layer, its own lattice and tile, walled where it
                     * stands over the next cell's as a block of its wall */
                    if ((sides & VOXEL_RELIEF_THIN_DECK) && (laidUnder = VoxelRelief_Under(inst, x, y, &underTile, &underWall)) != NULL
                     && underTile >= 0)
                    {
                        EmitRelief(builder, x, y, laidUnder, laidUnder, y, underTile, false, 0, NULL);
                        EmitCliffWalls(builder, inst, x, y, laidUnder, laidUnder,
                                       underWall >= 0 ? underWall : (int)VOXEL_RELIEF_NO_FACE, underTile, y,
                                       VOXEL_RELIEF_BLOCK_WALLS | 0xFFu, false);
                    }
                    else if (ground >= 0 && MetatileUV(builder, ground, &u0, &v0, &u1, &v1))
                    {
                        sRunOnDeck = (sides & VOXEL_RELIEF_THIN_DECK) != 0;
                        EmitGroundRunOn(builder, inst, x, y, foot, u0, v0, u1, v1);
                        sRunOnDeck = false;
                    }
                    cut = -1;
                }
                else if (cut >= 0 && cut < (int)VOXEL_CUTS
                      && MetatileUV(builder, (int)(VOXEL_CUT_FIRST + (unsigned)cut), &u0, &v0, &u1, &v1)
                      && VoxelMesh_TileUV(builder, x, y, &u0, &v0, &u1, &v1))
                    art = (int)(VOXEL_CUT_FIRST + (unsigned)cut);
                else
                    cut = -1;
                if (cut >= 0)
                {
                    builder->lift = foot;
                    builder->shift = foot;
                    /*
                     * Its flat layer: with a ground behind it, that ground
                     * where the drawing has rock and the drawing where it is
                     * background (EmitCutGround); with none, the whole
                     * drawing. The rock the drawing carries, flat at the
                     * foot, showed as a dark wedge on the sand wherever the
                     * lifted rock did not cover it.
                     */
                    {
                        unsigned vLayout = 0, vMetatile = 0;
                        float gnd[4];

                        /* An opening's plate is what shows through the door's
                         * cleared pixels (Meteor Falls' cave mouth: the void
                         * without it). Flat at the cell's foot it lay behind
                         * the face's plane; leant by the opening's foot with
                         * the plane (VoxelBuilder.upright) it stays behind it,
                         * not on the cell's own foot, which is higher */
                        builder->upright = opening;
                        if (ground >= 0 && VoxelRelief_CutVariant((unsigned)cut, &vLayout, &vMetatile, &cutRows)
                         && MetatileUV(builder, ground, &gnd[0], &gnd[1], &gnd[2], &gnd[3]))
                            EmitCutGround(builder, x, y, u0, v0, u1, v1, cutRows, gnd,
                                          relief, (int)lroundf(foot * 16.0f));
                        else
                        {
                            cutRows = NULL;
                            EmitCutGround(builder, x, y, u0, v0, u1, v1, NULL, NULL, relief, 0);
                        }
                        builder->upright = false;
                    }
                    /* and the ground behind it, run on under the rock beside
                     * it, a pixel under its own level: only ever seen through
                     * the clear background, never beside anything drawn */
                    if (ground >= 0 && MetatileUV(builder, ground, &u0, &v0, &u1, &v1))
                        for (unsigned k = 0; k < sizeof(kCutFill) / sizeof(kCutFill[0]); ++k)
                        {
                            int nx = x + kCutFill[k][0], ny = y + kCutFill[k][1];
                            const int16_t *n = VoxelWorld_GetInstanceAt(nx, ny) == inst
                                             ? VoxelRelief_Cell(inst, nx, ny) : NULL;
                            int top = INT16_MIN;

                            for (unsigned g = 0; n != NULL && g < VOXEL_RELIEF_SIDE * VOXEL_RELIEF_SIDE; ++g)
                                if (n[g] > top)
                                    top = n[g];
                            float nu0 = u0, nv0 = v0, nu1 = u1, nv1 = v1, nfoot;
                            int nground, nwall;
                            unsigned nsides;

                            if (n == NULL || top <= (int)lroundf(foot * 16.0f))
                                continue;
                            nsides = 0;
                            int ncut = VoxelRelief_Cut(inst, nx, ny, &nfoot, &nground, &nwall, &nsides);

                            /* never under a deck: it is hollow, its own
                             * ground (laid by hand or run on at its foot)
                             * is what shows under it. Run on at this foot it
                             * floated there as a slab over the slope under
                             * a bridge's end (Victory Road B2F) */
                            if (ncut != -1 && (nsides & VOXEL_RELIEF_THIN_DECK))
                                continue;
                            /* what runs on under the neighbour is the ground
                             * the neighbour itself stands on, if it has one of
                             * its own: this tile's sea under the next tile's
                             * sand was a bar of water across the beach */
                            if (ncut != -1 && nground >= 0
                             && !MetatileUV(builder, nground, &nu0, &nv0, &nu1, &nv1))
                            {
                                nu0 = u0; nv0 = v0; nu1 = u1; nv1 = v1;
                            }
                            /* a hair apart by side: two cut tiles may run
                             * their grounds on under the same cell */
                            builder->lift = foot - (1.0f + 0.125f * (float)k) / 16.0f;
                            builder->shift = builder->lift;
                            /* lit as the ground it is seen beside, this
                             * tile's own at its foot: in full sun it was a
                             * bright wedge in the shade the rock casts. A
                             * world point, the map's base counted: without
                             * it, on a raised map (Route 120) the sample lay
                             * inside the rock and the fill was a dark square
                             * on the water beside every cut tile */
                            builder->lightingConstant = 1.0f;
#if CTR_VOXEL_LIGHTING
                            if (builder->lighting)
                                builder->lightingConstant = VoxelLighting_Sample(
                                    x + 0.5f, foot + builder->base + 0.05f,
                                    VoxelBuilder_SunZ(builder, y + 0.5f + foot));
#endif
                            EmitRunOn(builder, inst, nx, ny, nu0, nv0, nu1, nv1);
                            builder->lightingConstant = -1.0f;
                        }
                    builder->lift = 0.0f;
                    builder->shift = 0.0f;
                }
                /* a tree's cell on the rock: the rock's face, not the leaves;
                 * a model's cell on it (a bare one: the drawing under the
                 * model's, the grass under Verdanturf's Mart roof) drawn
                 * with the ground the hand chose behind it */
                if ((art < 0 || (bare >= 0 && art == bare)) && (sides & VOXEL_RELIEF_FACE_TOP) && wall >= 0
                 && MetatileUV(builder, wall, &u0, &v0, &u1, &v1))
                    art = wall;
                if (canopy >= 0)
                {
                    /* the ground the crown was drawn over, seen where its
                     * pixels are cleared */
                    if (plate >= 0)
                    {
                        /* (a pixel under it, not a pixel north: shifted
                         * too, its south edge left a hair of the void past
                         * the crown's cleared pixels there) */
                        builder->lift = -1.0f / 16.0f;
                        builder->shift = 0.0f;
                        builder->upright = opening;
                        EmitRelief(builder, x, y, relief, VoxelRelief_Depth(inst, x, y), y, plate,
                                   false, 0, NULL);
                        builder->upright = false;
                        builder->lift = 0.0f;
                        builder->shift = 0.0f;
                    }
                    art = canopy;
                }
                /* stairs up a face are steps, not a ramp with their stripes
                 * (EmitSteps); a cell drawn any other way here is not */
                unsigned stepRisers = 0;
                const bool steps = cut < 0 && art < 0 && canopy < 0 && !opening && ledgeRef == NULL
                                && StepCell(inst, x, y, &stepRisers)
                                && EmitSteps(builder, inst, x, y, relief, VoxelRelief_Depth(inst, x, y), stepRisers);

                if (!steps)
                {
                    builder->upright = opening;
                    builder->leanRef = ledgeRef;
                    EmitRelief(builder, x, y, relief, VoxelRelief_Depth(inst, x, y),
                               sign ? y + 1 : y, art, cut >= 0, (int)lroundf(foot * 16.0f), cutRows);
                    builder->leanRef = NULL;
                    builder->upright = false;
                }
                if (ledgeRef != NULL)
                    EmitLedgeStitches(builder, inst, x, y, relief, VoxelRelief_Depth(inst, x, y), ledgeRef);
                if (opening)
                    EmitUprightStitches(builder, inst, x, y, relief, VoxelRelief_Depth(inst, x, y), openingTop, openingFoot);
                if (wall >= 0)
                    EmitCliffWalls(builder, inst, x, y, relief, VoxelRelief_Depth(inst, x, y), wall,
                                   art, sign ? y + 1 : y, sides, back >= 0 && backStands);
                if (back >= 0)
                {
                    /* its back in its own cliff wall, else the map's */
                    int face = backWall >= 0 && backWall < VOXEL_RELIEF_NO_FACE ? backWall : VoxelRelief_FaceTile(inst);

                    EmitNorthFace(builder, inst, x, y, relief, VoxelRelief_Depth(inst, x, y),
                                  backStands ? (face >= 0 ? face : back) : -1, back);
                }
                if (VoxelRelief_IsSlope(relief))
                {
                    /* A signpost at the foot of a face stands on the ground
                     * under its board, three quarters of the way down the
                     * cell (voxel_sign.c's EmitSign). */
                    const int16_t *depth = VoxelRelief_Depth(inst, x, y);
                    const int under = 3 * VOXEL_RELIEF_SIDE + 2;

                    builder->lift = relief[under] / 16.0f;
                    builder->shift = depth[under] / 16.0f;
                    /* upright: it moves north with the ground under its
                     * foot (`lift`), it does not lean with it */
                    builder->slope = false;
                    VoxelSign_EmitStanding(builder, inst, x, y);
                    builder->slope = true;
                    builder->lift = 0.0f;
                    builder->shift = 0.0f;
                    continue;
                }
                builder->lift = VoxelRelief_CellLift(inst, x, y);
                builder->shift = VoxelRelief_CellShift(inst, x, y);
                builder->slope = false;
                if (tufts)
                    EmitTufts(builder, x, y, tuftU0, tuftV0, tuftU1, tuftV1);
                VoxelSign_EmitStanding(builder, inst, x, y);
                builder->slope = true;
                builder->lift = 0.0f;
                builder->shift = 0.0f;
                continue;
            }
        }
        /* A modelled building brings its own walls and roof; what is
         * left of its cells is the ground its drawing was painted over. */
        {
            int ground;
            float u0, v0, u1, v1;

            if (VoxelBuildings_CellAt(inst, x, y, &ground, NULL))
            {
                bool drawn = MetatileUV(builder, ground, &u0, &v0, &u1, &v1);

                /* A ground variant the atlas has no slot for (a full atlas)
                 * gives way to the cell's whole drawing: never a hole. */
                if (!drawn && ground >= (int)VOXEL_METATILE_REAL && ground < (int)VOXEL_METATILE_IDS
                 && SlotRead(builder, (unsigned)ground) == VOXEL_SLOT_ABSENT)
                    drawn = MetatileUV(builder, VoxelWorld_GetMetatileId(x, y), &u0, &v0, &u1, &v1);
                if (drawn)
                {
                    /* at the level the cell's relief puts it, as the model
                     * standing on it is: Route 104's sea, a level under its
                     * land, under a rock in it */
                    builder->lift = VoxelRelief_CellLift(inst, x, y);
                    builder->shift = VoxelRelief_CellShift(inst, x, y);
                    VoxelMesh_Top(builder, (float)x, (float)y, 0.0f, 0.0f,
                                  u0, v0, u1, v1, SHADE_TOP);
                    builder->lift = 0.0f;
                    builder->shift = 0.0f;
                }
                /* A model over a deck with its ground laid under it by
                 * hand (Lilycove's harbour, its back over the water and
                 * the cliff that runs on under it): that layer as under any
                 * deck - without it the gap under the model's floor showed
                 * the void down to the water beside it. */
                {
                    float cutFoot;
                    int cutGround, cutWall, underTile, underWall;
                    unsigned cutSides = 0;
                    const int16_t *laidUnder;

                    if (VoxelRelief_Cut(inst, x, y, &cutFoot, &cutGround, &cutWall, &cutSides) != -1
                     && (cutSides & VOXEL_RELIEF_THIN_DECK)
                     && (laidUnder = VoxelRelief_Under(inst, x, y, &underTile, &underWall)) != NULL
                     && underTile >= 0)
                    {
                        EmitRelief(builder, x, y, laidUnder, laidUnder, y, underTile, false, 0, NULL);
                        EmitCliffWalls(builder, inst, x, y, laidUnder, laidUnder,
                                       underWall >= 0 ? underWall : (int)VOXEL_RELIEF_NO_FACE, underTile, y,
                                       VOXEL_RELIEF_BLOCK_WALLS | 0xFFu, false);
                    }
                }
                /* a signpost in the model's cells stands in front of it
                 * (Lavaridge's gym sign on the gym's corner: the model is
                 * drawn without it); on a bridge it stands on its deck,
                 * lifted and moved south by the deck's height as its
                 * drawing is */
                if (VoxelSign_IsCell(inst, x, y))
                {
                    float deck = 0.0f;

                    if (!VoxelBuildings_DeckAt(inst, x + 0.5f, y + 0.5f, 0, &deck))
                        deck = 0.0f;
                    builder->lift = VoxelRelief_CellLift(inst, x, y) + deck;
                    builder->shift = VoxelRelief_CellShift(inst, x, y) + deck;
                    builder->slope = false;
                    VoxelSign_EmitStanding(builder, inst, x, y);
                    builder->slope = true;
                    builder->lift = 0.0f;
                    builder->shift = 0.0f;
                }
                continue;
            }
        }
        /* what stands on the ground from here on stands upright */
        builder->slope = false;
        if (VoxelSign_EmitCell(builder, inst, x, y))
            continue;
        /* A lamp's lantern stands on its post; under it, the ground. */
        {
            int ground;
            float u0, v0, u1, v1;

            if (VoxelSign_HeadGround(inst, x, y, &ground))
            {
                if (MetatileUV(builder, ground, &u0, &v0, &u1, &v1))
                    VoxelMesh_Top(builder, (float)x, (float)y, 0.0f, 0.0f,
                                  u0, v0, u1, v1, SHADE_TOP);
                continue;
            }
        }
        /* Tall grass: the ground it grows on, and its tufts standing on it. */
        {
            float u0, v0, u1, v1, f0, g0, f1, g1;
            int floor = -1;
            const int tuft = shape == VOXEL_SHAPE_FLAT ? TuftCell(inst, x, y, &floor) : -1;

            if (tuft >= 0 && MetatileUV(builder, tuft, &u0, &v0, &u1, &v1)
             && MetatileUV(builder, floor, &f0, &g0, &f1, &g1))
            {
                VoxelMesh_Top(builder, (float)x, (float)y, 0.0f, 0.0f, f0, g0, f1, g1, SHADE_TOP);
                EmitTufts(builder, x, y, u0, v0, u1, v1);
                continue;
            }
        }
        EmitTile(builder, x, y, shape);
    }
    builder->slope = false;
}

void VoxelMesh_EmitInstance(VoxelBuilder *builder, const VoxelMapInstance *inst,
                            int x0, int y0, int x1, int y1)
{
    if (inst == NULL || builder->atlas == NULL)
        return;
    if (x0 < inst->originX) x0 = inst->originX;
    if (y0 < inst->originY) y0 = inst->originY;
    if (x1 > inst->originX + inst->width) x1 = inst->originX + inst->width;
    if (y1 > inst->originY + inst->height) y1 = inst->originY + inst->height;
    if (x1 <= x0 || y1 <= y0)
        return;

    /*
     * The ground, with the relief it is lifted on and the small things that
     * stand on it cell by cell (signs, furniture). The staging buffer is
     * finite, and this goes first so that it is never what gets refused:
     * losing the floor leaves a hole straight through the world to the clear
     * colour. Trees and modelled buildings follow in passes of their own.
     */
    for (int y = y0; y < y1; ++y)
        VoxelMesh_EmitGroundRow(builder, inst, x0, x1, y);
}

/*
 * The world past the last map.
 *
 * The window reaches beyond every instance on purpose, and until now those
 * tiles were VOID and drew nothing, so a town ended on a plate over the clear
 * colour and the horizon was a black wedge. The 2D game tiles the layout's 2x2
 * border block outwards for ever; this stands the same block up.
 *
 * Two courses, because that is what the block's own drawing measures: it is a
 * 2x2 pattern tiled, so a column through it reads one row, the other, the
 * first again - two distinct drawings, by the same rule every other column
 * here is heighted with. Laid flat instead, a border of trees reads as a leaf
 * carpet.
 *
 * Instance 0 only: the border belongs to the map the player is standing on,
 * and running it for every connection would stack four copies of it on the
 * same tiles.
 *
 * A map can say how tall its belt stands (VoxelRelief_Belt): a cave carved
 * out of the rock, its edges standing that high all round. Then the block is
 * laid as the drawing lays everything else, each of its cells at (u, h,
 * v + h): stood the map's courses and as many rows south of where the 2D game
 * tiles it, it meets the rock at the map's edges without a step or a gap -
 * stood where it is tiled, it left a trench along the north edge as wide as
 * it is tall, and doubled the rock along the south one.
 */
#define VOXEL_BORDER_COURSES 2
/* The first metatile of a secondary tileset (NUM_METATILES_IN_PRIMARY). */
#define VOXEL_BELT_SECONDARY_ID 0x200

static bool BorderAt(int x, int y)
{
    const VoxelMapInstance *inst = VoxelWorld_GetInstanceAt(x, y);
    if (inst == NULL)
        return true;
    /* Outdoor classifiers never produce VOID inside an instance. Do not read
     * metatiles, attributes and neighbours just to discover there is no belt. */
    if (!inst->indoor)
        return false;
    return VoxelMesh_Classify(x, y) == VOXEL_SHAPE_VOID;
}

/*
 * A belt of water (Slateport's sea, Lilycove's, every route's out at sea)
 * is no wall: stood two courses up like a wood it was a step of sea standing
 * over the map's own, a raised rim round the whole of the harbour. Water lies
 * flush with the ground (ShapeHeight), and the belt's lies flush with the
 * map's: at the level of the map's edge cell nearest it when that is water
 * (a sea lowered under the land, Rustboro's, goes on at its own level), at
 * the map's ground otherwise. Over instance 0's base, as the belt is built.
 */
/* How far along a map's edge a belt of water looks for the map's sea. */
#define VOXEL_BORDER_SEA_SEARCH 12

/*
 * Whose a belt cell is: the outdoor map whose edge it goes on from, and that
 * map's edge cell nearest (the corner's past a corner). Not always the map
 * the player is on: north of Route 121, seen from Route 120 beside it, the
 * belt followed Route 120's east edge - a plateau - and stood as a shelf of
 * wood over Route 121's low ground, a dark face down to it, until the player
 * crossed and the whole of it dropped. Each map's surroundings are its own
 * from wherever they are seen, and the same from either side of a crossing.
 *
 * The nearest map, as fieldmap.c counts it for the border block
 * (MapGridGetCameraBorderAt) - but in the corner two maps make, straight
 * north or south of one and straight west or east of the other, the one
 * whose edge stands lower there. Nearest alone cut the corner along its
 * diagonal: a ridge that crosses the seam (Route 120's, cut by Route 121's
 * north edge) went on into the corner as a wedge of steps. Lower, it ends
 * where the map beside it ends it, row for row, as the drawing has it.
 *
 * Level with each other, the map straight north or south has the corner:
 * its belt runs on along its edge up to the side of the map beside it, a
 * straight line down that side. The nearer of the two shared it along the
 * diagonal, which shows wherever their borders are not the same drawing
 * (VoxelWorld_BorderMetatile): north of Route 121, beside Lilycove's west
 * edge, a wedge of Lilycove's sea in steps through Route 121's wood.
 */
#define VOXEL_BELT_CORNER_REACH 16 /* cells: past it the far map has no say */

/*
 * How high a map's edge stands where the belt at (x, y) goes on from it: the
 * edge cell's outer side, not its middle. North or south of the map, the
 * side the belt touches, point by point where it slopes along the edge
 * (BeltRamp), and past its corners the corner's point; west or
 * east of it, the side's south corner - a row of face is a step at its foot,
 * where the face stands (as the caves' fills, cave_pieces.edges). The middle
 * of a face on the edge is half a level under its top: a belt laid there
 * stood a step under the ground beside it, faces that end at one height and
 * the belt past them stepping down along the edge (Victory Road 1F's north,
 * where the rock's face meets the edge beside its top). A point stands as far
 * south as it is high (VoxelRelief_Depth is the heights), so the level is the
 * belt's depth as well.
 */
static float BeltEdgeLift(const VoxelMapInstance *inst, int x, int y, int ex, int ey)
{
    const int16_t *g = VoxelRelief_Cell(inst, ex, ey);
    const int side = VOXEL_RELIEF_SIDE;
    int top;

    if (g == NULL)
        return VoxelRelief_CellLift(inst, ex, ey);
    if (y != ey)
    {
        const int16_t *row = g + (y < ey ? 0 : (side - 1) * side);
        int low = row[0], high = row[0];

        for (int i = 1; i < side; ++i)
        {
            low = row[i] < low ? row[i] : low;
            high = row[i] > high ? row[i] : high;
        }
        /* (a side that slopes along the edge - a ramp down to it - is
         * followed point by point, BeltRamp: its level is its lowest, the
         * slope standing over it; past the corner, the corner's point) */
        top = x < ex ? row[0] : x > ex ? row[side - 1] : low < high ? low : high;
    }
    else
        top = g[(side - 1) * side + (x < ex ? 0 : side - 1)];
    return (float)top / 16.0f;
}

static float BeltEdgeLevel(const VoxelMapInstance *inst, int x, int y, int ex, int ey)
{
    return VoxelRelief_Base(inst) + BeltEdgeLift(inst, x, y, ex, ey);
}

/*
 * What a map would stand at a belt cell, for the corner's choice: its edge's
 * level, or where its fixes fill the cell to a height of their own, that
 * height. A fill was the nearest map's whatever stood beside it, and with a
 * height it is a plateau: Route 111's rock, two levels up along its west and
 * east, came down to Routes 117 and 118 and shared their north with them
 * along the diagonal, a stair of cliffs over their wood. As any edge, it
 * ends where a lower map beside it begins. `kept`: a fill with no height
 * (a sea laid past an edge) - that one is the place's, by hand, and stays.
 */
static float BeltCornerLevel(const VoxelMapInstance *inst, int x, int y, int ex, int ey, bool *kept)
{
    VoxelEdgeFill fill;

    *kept = false;
    if (!VoxelRelief_EdgeFillAt(inst, x, y, &fill))
        return BeltEdgeLevel(inst, x, y, ex, ey);
    if (!fill.hasTop || fill.water)
    {
        *kept = true;
        return BeltEdgeLevel(inst, x, y, ex, ey);
    }
    return VoxelRelief_Base(inst) + (float)fill.top / 16.0f;
}

/*
 * The answers, kept: a belt cell is asked for its metatile, its level and
 * its faces a dozen times as its square is built, and its neighbours ask
 * again - the owner, its edge cell, and the owner's fill there (a search of
 * every fill each time). Good until the maps are placed again
 * (VoxelWorld_InstanceBuilds): the owner, the levels of the edges and the
 * fills all follow from which maps stand where.
 */
#define VOXEL_BELT_MEMO 256u

typedef struct
{
    int x, y, edgeX, edgeY;
    const VoxelMapInstance *owner;
    uint32_t stamp;
    bool hasFill;
    VoxelEdgeFill fill;
    /* ... and its levels, as a belt of water and as one of land
     * (BorderWaterLevel, VoxelMesh_BorderLevel): each cell is asked for both
     * by itself and by the four cells round it, at every face and again for
     * its trees. Bit 0: known; bit 1: the answer. */
    uint8_t water, land;
    float waterLevel, waterShift, landLevel, landShift;
} BeltMemo;
static BeltMemo sBeltMemoOf[VOXEL_THREADS][VOXEL_BELT_MEMO];
#define sBeltMemo (sBeltMemoOf[VOXEL_WHO])

static const VoxelMapInstance *BeltOwnerFind(int x, int y, int *edgeX, int *edgeY);

/* The cell's entry, found now if it was not: NULL with no map at all. */
static const BeltMemo *BeltLookup(int x, int y)
{
    BeltMemo *memo = &sBeltMemo[((unsigned)x * 31u + (unsigned)y) % VOXEL_BELT_MEMO];
    /* never 0, the empty slot's */
    uint32_t stamp = (uint32_t)VoxelWorld_InstanceBuilds() << 1 | 1u;

    if (VoxelWorld_Instance(0) == NULL)
        return NULL;
    if (memo->stamp == stamp && memo->x == x && memo->y == y)
        return memo;
    memo->owner = BeltOwnerFind(x, y, &memo->edgeX, &memo->edgeY);
    memo->hasFill = memo->owner != NULL && VoxelRelief_EdgeFillAt(memo->owner, x, y, &memo->fill);
    memo->water = memo->land = 0;
    memo->x = x;
    memo->y = y;
    memo->stamp = stamp;
    return memo;
}

const VoxelMapInstance *VoxelMesh_BeltOwner(int x, int y, int *edgeX, int *edgeY)
{
    const BeltMemo *memo = BeltLookup(x, y);

    if (memo == NULL)
        return NULL;
    *edgeX = memo->edgeX;
    *edgeY = memo->edgeY;
    return memo->owner;
}

static const VoxelMapInstance *BeltOwnerFind(int x, int y, int *edgeX, int *edgeY)
{
    /* nearest of all; nearest straight north or south; straight west or east */
    const VoxelMapInstance *best[3] = {NULL, NULL, NULL}, *inst;
    long bestDistance[3] = {0, 0, 0};
    int bestX[3] = {0, 0, 0}, bestY[3] = {0, 0, 0};
    unsigned pick = 0;

    *edgeX = *edgeY = 0;
    for (unsigned i = 0; (inst = VoxelWorld_Instance(i)) != NULL; ++i)
    {
        int ex, ey;
        long dx, dy, distance;

        if (inst->indoor || inst->width <= 0 || inst->height <= 0)
            continue;
        ex = x < inst->originX ? inst->originX
           : x >= inst->originX + inst->width ? inst->originX + inst->width - 1 : x;
        ey = y < inst->originY ? inst->originY
           : y >= inst->originY + inst->height ? inst->originY + inst->height - 1 : y;
        dx = x - ex, dy = y - ey;
        distance = dx * dx + dy * dy;
        for (unsigned k = 0; k < 3; ++k)
        {
            if ((k == 1 && dx != 0) || (k == 2 && dy != 0))
                continue;
            /* as near as another: the lower layout - never the map the
             * player is on, or the cells between two maps changed hands at
             * the crossing */
            if (best[k] != NULL
             && (distance > bestDistance[k]
              || (distance == bestDistance[k] && inst->layoutId > best[k]->layoutId)))
                continue;
            best[k] = inst;
            bestDistance[k] = distance;
            bestX[k] = ex;
            bestY[k] = ey;
        }
    }
    if (best[0] == NULL)
        return NULL;
    /* the nearest, unless a map straight across from the cell, near enough
     * to be seen with it, stands lower there - and not where the nearest's
     * fixes fill past its edge with no height of their own: that was
     * chosen for the place, by hand (BeltCornerLevel) */
    {
        const long reach = (long)VOXEL_BELT_CORNER_REACH * VOXEL_BELT_CORNER_REACH;
        float lowest = 0.0f;
        bool measured = false, kept = false;

        for (unsigned k = 1; k < 3; ++k)
        {
            float level;

            if (best[k] == NULL || best[k] == best[0] || bestDistance[k] > reach || kept)
                continue;
            if (!measured)
            {
                lowest = BeltCornerLevel(best[0], x, y, bestX[0], bestY[0], &kept);
                measured = true;
                if (kept)
                    continue;
            }
            level = BeltCornerLevel(best[k], x, y, bestX[k], bestY[k], &(bool){false});
            /* (k 1, straight north or south: level with the nearest is
             * enough; the map west or east must stand lower than both) */
            if (level < lowest - 1.0f / 32.0f || (k == 1 && level <= lowest + 1.0f / 32.0f))
            {
                lowest = level;
                pick = k;
            }
        }
    }
    *edgeX = bestX[pick];
    *edgeY = bestY[pick];
    return best[pick];
}

/* How far a map stands over the one the belt is built on (instance 0, at
 * whose base the belt's builder stands): a height, and as every height is
 * drawn, as far south. */
static float BeltRebase(const VoxelMapInstance *owner)
{
    const VoxelMapInstance *ring = VoxelWorld_Instance(0);

    return owner == ring || ring == NULL ? 0.0f : VoxelRelief_Base(owner) - VoxelRelief_Base(ring);
}

/*
 * The fill past a map's edge at a belt cell, its owner's (relief_fixes.json
 * "edges"): a neighbour's as well as the current map's, so a face filled
 * with sea is sea from the next map too. The belt is drawn with the current
 * map's atlas, so only where the fill's metatile is one its tilesets hold:
 * the same primary, and the same secondary for a secondary's metatile.
 */
bool VoxelMesh_BeltFill(int x, int y, VoxelEdgeFill *fill)
{
    const VoxelMapInstance *ring = VoxelWorld_Instance(0), *owner;
    const BeltMemo *memo;

    if (ring == NULL || ring->indoor || (memo = BeltLookup(x, y)) == NULL || !memo->hasFill)
        return false;
    owner = memo->owner;
    *fill = memo->fill;
    if (owner == ring)
        return true;
    return owner->primaryTileset == ring->primaryTileset
        && (fill->metatile < VOXEL_BELT_SECONDARY_ID || owner->secondaryTileset == ring->secondaryTileset);
}

static bool BorderWaterLevelFind(int x, int y, float *level, float *shift);

static bool BorderWaterLevel(int x, int y, float *level, float *shift)
{
    BeltMemo *memo = (BeltMemo *)BeltLookup(x, y);
    bool is;

    if (memo == NULL)
        return BorderWaterLevelFind(x, y, level, shift);
    if (memo->water & 1u)
    {
        /* (level and shift are written only for a belt of water, as found) */
        if (memo->water & 2u)
        {
            *level = memo->waterLevel;
            *shift = memo->waterShift;
        }
        return (memo->water & 2u) != 0;
    }
    is = BorderWaterLevelFind(x, y, level, shift);
    /* (the search read no other belt cell: the entry is still this cell's) */
    if (is)
    {
        memo->waterLevel = *level;
        memo->waterShift = *shift;
    }
    memo->water = (uint8_t)(1u | (is ? 2u : 0u));
    return is;
}

/*
 * A map's sea: its lowest water cell, where that lies under the map's base
 * (a map lifted to meet its neighbours keeps its sea down at its own level).
 * A belt of water past a stretch of land edge with no sea near it along the
 * edge (BorderWaterLevel) lies there instead of at the base. Never over the
 * base: a pond up on a map is no sea. Kept per map until the maps are placed
 * again (VoxelWorld_InstanceBuilds), as the belt's memo.
 */
typedef struct
{
    const VoxelMapInstance *map;
    uint32_t stamp;
    bool has;
    int x, y;
} MapSeaMemo;
static MapSeaMemo sMapSeaOf[VOXEL_THREADS][4];
#define sMapSea (sMapSeaOf[VOXEL_WHO])

static bool MapSea(const VoxelMapInstance *map, int *sx, int *sy)
{
    const uint32_t stamp = (uint32_t)VoxelWorld_InstanceBuilds() << 1 | 1u;
    MapSeaMemo *memo = &sMapSea[((uintptr_t)map >> 4) % 4u];
    float low = 0.0f;

    if (memo->stamp != stamp || memo->map != map)
    {
        memo->map = map;
        memo->stamp = stamp;
        memo->has = false;
        for (int y = map->originY; y < map->originY + map->height; ++y)
            for (int x = map->originX; x < map->originX + map->width; ++x)
            {
                float lift;

                if (VoxelWorld_GetInstanceAt(x, y) != map || VoxelMesh_Classify(x, y) != VOXEL_SHAPE_WATER)
                    continue;
                lift = VoxelRelief_CellLift(map, x, y);
                if (lift < low)
                {
                    low = lift;
                    memo->has = true;
                    memo->x = x;
                    memo->y = y;
                }
            }
    }
    if (!memo->has)
        return false;
    *sx = memo->x;
    *sy = memo->y;
    return true;
}

static bool BorderWaterLevelFind(int x, int y, float *level, float *shift)
{
    const VoxelMapInstance *ring = VoxelWorld_Instance(0), *owner;
    int ex, ey;
    float rebase;

    VoxelEdgeFill fill;

    if (ring == NULL || ring->indoor || VoxelRelief_Belt(ring) != 0
     || !VoxelWorld_BorderIsWater(x, y))
        return false;
    owner = VoxelMesh_BeltOwner(x, y, &ex, &ey);
    if (owner == NULL)
        return false;
    rebase = BeltRebase(owner);
    /* (a fill the map's fixes give a height: there, laid on from the map's
     * edge as it is drawn - shifted by its own height instead, a fill set
     * lower than the edge stood rows away from it, a trench between) */
    if (VoxelMesh_BeltFill(x, y, &fill) && fill.hasTop)
    {
        *level = (float)fill.top / 16.0f + rebase;
        *shift = VoxelRelief_CellShift(owner, ex, ey) + rebase;
        return true;
    }
    *level = rebase;
    *shift = rebase;
    /* Where the map's edge is land, the nearest of its sea along the edge:
     * a sea filled past an edge (VoxelWorld_BorderMetatile) lies level with
     * the map's, not raised to the belt's base beside a stretch of shore. */
    if (VoxelMesh_Classify(ex, ey) != VOXEL_SHAPE_WATER)
    {
        bool alongY = x < owner->originX || x >= owner->originX + owner->width;

        for (int k = 1; k <= VOXEL_BORDER_SEA_SEARCH; ++k)
        {
            int ax = alongY ? ex : ex - k, ay = alongY ? ey - k : ey;
            int bx = alongY ? ex : ex + k, by = alongY ? ey + k : ey;

            if (VoxelWorld_GetInstanceAt(ax, ay) == owner && VoxelMesh_Classify(ax, ay) == VOXEL_SHAPE_WATER)
            {
                ex = ax, ey = ay;
                break;
            }
            if (VoxelWorld_GetInstanceAt(bx, by) == owner && VoxelMesh_Classify(bx, by) == VOXEL_SHAPE_WATER)
            {
                ex = bx, ey = by;
                break;
            }
        }
    }
    /* none along the edge: the map's own sea, where it lies under its base
     * (MapSea) - Ever Grande, lifted 11 levels to meet its neighbours, had
     * its sea west, east and north of the mountain at the base, a sheet of
     * water over the cliffs and a wall down to the sea round the south */
    if (VoxelMesh_Classify(ex, ey) != VOXEL_SHAPE_WATER)
        MapSea(owner, &ex, &ey);
    if (VoxelMesh_Classify(ex, ey) == VOXEL_SHAPE_WATER)
    {
        *level = VoxelRelief_CellLift(owner, ex, ey) + rebase;
        *shift = VoxelRelief_CellShift(owner, ex, ey) + rebase;
    }
    return true;
}

/*
 * A belt of land stood at the base of the map the player is on, and a map
 * whose edge is lifted over its base ended in a cliff down to it: Route
 * 120's east edge, three levels up, over a wood three levels down. It stands
 * at the level of the map's edge cell nearest it instead (the corner's past
 * a corner), as a belt of water does (BorderWaterLevel); settings.txt's
 * voxel_border_edge=0 puts it back at the base, to compare.
 */
static bool sBorderFollowsEdge = true;

void VoxelMesh_SetBorderFollowsEdge(bool on)
{
    /* (the levels kept were found under the other answer) */
    if (on != sBorderFollowsEdge)
        memset(sBeltMemoOf, 0, sizeof(sBeltMemoOf));
    sBorderFollowsEdge = on;
}

static bool BorderLevelFind(int x, int y, float *level, float *shift);

/*
 * How far a fill given a height stands in depth: as its map's edge cell
 * (VoxelRelief_CellShift, the cell's middle), but where it lies west or east
 * of the map in the cell's own row at a height of that cell's own - a row of
 * face goes on past the edge as a step at its foot (the caves' fills,
 * cave_pieces.edges) - where that height stands: at the face's middle the
 * step stood half a level off the face it goes on from. A fill at a height
 * the cell does not reach (Route 111's rock over its sand) is laid as ever.
 */
static float FillShift(const VoxelMapInstance *owner, int y, int ex, int ey, int top)
{
    const int16_t *g = VoxelRelief_Cell(owner, ex, ey);
    const float shift = VoxelRelief_CellShift(owner, ex, ey);
    int low, high;

    if (g == NULL || ey != y)
        return shift;
    low = high = g[0];
    for (int i = 1; i < VOXEL_RELIEF_SIDE * VOXEL_RELIEF_SIDE; ++i)
    {
        low = g[i] < low ? g[i] : low;
        high = g[i] > high ? g[i] : high;
    }
    if (low == high || top < low || top > high)
        return shift;
    return shift + (float)(top - g[2 * VOXEL_RELIEF_SIDE + 2]) / 16.0f;
}


bool VoxelMesh_BorderLevel(int x, int y, float *level, float *shift)
{
    BeltMemo *memo = (BeltMemo *)BeltLookup(x, y);
    bool is;

    if (memo == NULL)
        return BorderLevelFind(x, y, level, shift);
    if (!(memo->land & 1u))
    {
        is = BorderLevelFind(x, y, level, shift);
        memo->landLevel = *level;
        memo->landShift = *shift;
        memo->land = (uint8_t)(1u | (is ? 2u : 0u));
        return is;
    }
    *level = memo->landLevel;
    *shift = memo->landShift;
    return (memo->land & 2u) != 0;
}

static bool BorderLevelFind(int x, int y, float *level, float *shift)
{
    const VoxelMapInstance *ring = VoxelWorld_Instance(0), *owner;
    int ex, ey;
    float rebase;

    VoxelEdgeFill fill;

    *level = 0.0f;
    *shift = 0.0f;
    if (ring == NULL || ring->indoor || VoxelRelief_Belt(ring) != 0
     || VoxelWorld_GetInstanceAt(x, y) != NULL)
        return false;
    /* its own map's edge (VoxelMesh_BeltOwner), over the base the belt is
     * built on */
    owner = VoxelMesh_BeltOwner(x, y, &ex, &ey);
    if (owner == NULL)
        return false;
    rebase = BeltRebase(owner);
    /* a fill the map's fixes give a height stands its top there, laid on
     * from the map's edge as it is drawn (BorderWaterLevel) */
    if (VoxelMesh_BeltFill(x, y, &fill) && fill.hasTop && !fill.water)
    {
        *level = (float)fill.top / 16.0f - (float)VOXEL_BORDER_COURSES + rebase;
        *shift = FillShift(owner, y, ex, ey, fill.top) + rebase;
        return true;
    }
    if (!sBorderFollowsEdge)
        return false;
    *level = rebase;
    *shift = rebase;
    if (VoxelMesh_Classify(ex, ey) == VOXEL_SHAPE_WATER)
        return owner != ring;
    {
        const float lift = BeltEdgeLift(owner, x, y, ex, ey);

        *level += lift;
        *shift += lift;
    }
    return true;
}

/*
 * The profile a belt cell north or south of its map follows: the edge cell's
 * side it touches, its five points (levels over the belt's base), where they
 * are not one height. A ramp running along the edge (Magma Hideout 3F's south,
 * down a level a cell) stood as a block per cell at one height, a stair past
 * the edge beside the slope; laid on the points it is the slope going on. Its
 * depth is its height, as every point's (VoxelRelief_Depth). False where the
 * side is flat, past the corners, where a fill stands or the edge is water.
 */
static bool BeltRamp(int x, int y, float out[VOXEL_RELIEF_SIDE])
{
    const VoxelMapInstance *ring = VoxelWorld_Instance(0), *owner;
    const int16_t *g, *row;
    VoxelEdgeFill fill;
    int ex, ey;
    bool varies = false;
    float rebase;

    if (ring == NULL || ring->indoor || VoxelRelief_Belt(ring) != 0 || !sBorderFollowsEdge
     || VoxelWorld_GetInstanceAt(x, y) != NULL)
        return false;
    owner = VoxelMesh_BeltOwner(x, y, &ex, &ey);
    if (owner == NULL || y == ey || x != ex || VoxelMesh_Classify(ex, ey) == VOXEL_SHAPE_WATER)
        return false;
    if (VoxelMesh_BeltFill(x, y, &fill) && fill.hasTop && !fill.water)
        return false;
    g = VoxelRelief_Cell(owner, ex, ey);
    if (g == NULL)
        return false;
    row = g + (y < ey ? 0 : (VOXEL_RELIEF_SIDE - 1) * VOXEL_RELIEF_SIDE);
    rebase = BeltRebase(owner);
    for (int i = 0; i < VOXEL_RELIEF_SIDE; ++i)
    {
        varies |= row[i] != row[0];
        out[i] = rebase + (float)row[i] / 16.0f;
    }
    return varies;
}

/* A belt cell's level at its west or east side (east: true): its ramp's end
 * there, or its level. */
static float BeltSideLevel(int x, int y, bool east, float level)
{
    float ramp[VOXEL_RELIEF_SIDE];

    return BeltRamp(x, y, ramp) ? ramp[east ? VOXEL_RELIEF_SIDE - 1 : 0] : level;
}

/*
 * What a step along the belt shows on its faces: the cliff of the map the
 * cell goes on from (VoxelRelief_FaceTile), where its edge steps and no fill
 * says otherwise. The cell's own drawing stood on end was a wood's canopy
 * for a wall wherever a mountain met the map's edge; with the map's rock it
 * is the same mountain going on. False where the map has no cliff or the
 * current atlas does not hold it: the cell's drawing, as before.
 */
static bool BeltFaceUV(VoxelBuilder *builder, int x, int y, float *u0, float *v0, float *u1, float *v1)
{
    const VoxelMapInstance *ring = VoxelWorld_Instance(0), *owner;
    VoxelEdgeFill fill;
    int ex, ey, face;

    if (ring == NULL || VoxelMesh_BeltFill(x, y, &fill))
        return false;
    owner = VoxelMesh_BeltOwner(x, y, &ex, &ey);
    if (owner == NULL || owner->primaryTileset != ring->primaryTileset)
        return false;
    face = VoxelRelief_FaceTile(owner);
    if (face < 0 || (face >= VOXEL_BELT_SECONDARY_ID && owner->secondaryTileset != ring->secondaryTileset))
        return false;
    return MetatileUV(builder, face, u0, v0, u1, v1);
}

/*
 * How many courses a belt cell stands over its level. A wood's tiles stand
 * two, as the trees they draw (laid flat they read as a carpet of leaves),
 * and so does a fill given a height, counted down from its top
 * (VoxelMesh_BorderLevel). Ground does not: a border of bare rock
 * (Lavaridge's, Mt. Chimney's, Jagged Pass's, Route 112's) stood two courses
 * was a wall of ground tiles on end all round the map, and every step along
 * it a hole - its faces are drawn from the levels (EmitBorderSteps), two
 * courses under the tops they should join. Laid at its level it is the
 * map's own ground going on. Only where the map's trees are sprites: there
 * a cell that is no tree is ground; elsewhere the border is the hedge it
 * always was.
 */
static unsigned BeltStand(int x, int y)
{
    const VoxelMapInstance *ring = VoxelWorld_Instance(0);
    VoxelEdgeFill fill;

    if (ring == NULL || !VoxelWorld_UsesTreeSprites(ring))
        return VOXEL_BORDER_COURSES;
    if (VoxelMesh_BeltFill(x, y, &fill) && fill.hasTop && !fill.water)
        return VOXEL_BORDER_COURSES;
    return VoxelTree_Part(ring->secondaryTileset, VoxelWorld_BorderMetatile(x, y)) >= 0
         ? VOXEL_BORDER_COURSES : 0u;
}

/* A belt cell's top over the one north of it, seen from above: a block
 * standing at its level is drawn as far south as it is high, so a step up
 * from the cell north left the rows between the two tops open (the belt
 * beside Route 112's slope, each row a level over the last). As on the map
 * (EmitNorthFace): the north cell's top goes on flat up to this cell's north
 * edge, and there a wall stands straight up to this top, a tile a level.
 * Beside the map (west or east of it) the flat part is capped down the
 * belt's courses: the map's edge cell stands that much lower. */
static void EmitBorderNorth(VoxelBuilder *b, int x, int y, float low, float lowShift,
                            float top, float shift, float u0, float v0, float u1, float v1,
                            float fu0, float fv0, float fu1, float fv1)
{
    const float c = (float)BeltStand(x, y - 1), za = y + lowShift, zb = y + shift;

    if (top - low < 1.0f / 16.0f || zb <= za)
        return;
    for (float band = floorf(low); band < top; band += 1.0f)
    {
        float h0 = fmaxf(low, band), h1 = fminf(top, band + 1.0f);
        float va = fv1 + (fv0 - fv1) * (h0 - band), vb = fv1 + (fv0 - fv1) * (h1 - band);

        if (h1 <= h0)
            continue;
        VoxelBuilder_Quad(b, &(VoxelVertex){(float)x + 1.0f, h0, zb, fu0, va, SHADE_NORTH},
                          &(VoxelVertex){(float)x, h0, zb, fu1, va, SHADE_NORTH},
                          &(VoxelVertex){(float)x, h1, zb, fu1, vb, SHADE_NORTH},
                          &(VoxelVertex){(float)x + 1.0f, h1, zb, fu0, vb, SHADE_NORTH});
    }
    for (float row = floorf(za); row < zb; row += 1.0f)
    {
        float p0 = fmaxf(za, row), p1 = fminf(zb, row + 1.0f);

        if (p1 <= p0)
            continue;
        VoxelBuilder_Quad(b, &(VoxelVertex){(float)x, low, p0, u0, v0 + (v1 - v0) * (p0 - row), SHADE_TOP},
                          &(VoxelVertex){(float)x + 1.0f, low, p0, u1, v0 + (v1 - v0) * (p0 - row), SHADE_TOP},
                          &(VoxelVertex){(float)x + 1.0f, low, p1, u1, v0 + (v1 - v0) * (p1 - row), SHADE_TOP},
                          &(VoxelVertex){(float)x, low, p1, u0, v0 + (v1 - v0) * (p1 - row), SHADE_TOP});
    }
    for (int side = 0; side < 2; ++side)
    {
        float cx = (float)(x + side);

        if (VoxelWorld_GetInstanceAt(x + (side ? 1 : -1), y) == NULL)
            continue;
        if (side)
            VoxelBuilder_Quad(b, &(VoxelVertex){cx, low - c, za, u0, v1, SHADE_TOP},
                              &(VoxelVertex){cx, low - c, zb, u1, v1, SHADE_TOP},
                              &(VoxelVertex){cx, low, zb, u1, v0, SHADE_TOP},
                              &(VoxelVertex){cx, low, za, u0, v0, SHADE_TOP});
        else
            VoxelBuilder_Quad(b, &(VoxelVertex){cx, low - c, zb, u1, v1, SHADE_TOP},
                              &(VoxelVertex){cx, low - c, za, u0, v1, SHADE_TOP},
                              &(VoxelVertex){cx, low, za, u0, v0, SHADE_TOP},
                              &(VoxelVertex){cx, low, zb, u1, v0, SHADE_TOP});
    }
}

/* How far a belt cell's block stands over its level: its courses
 * (BeltStand), none for a tree's (drawn as sprites over its ground). */
static float BeltSolid(int x, int y)
{
    return TreeBeltAt(x, y) ? 0.0f : (float)BeltStand(x, y);
}

/*
 * A fill given a height, west or east of its map, stepping down to the row
 * south of it: the step is the map's row of face there going on past the
 * edge (the fills follow the edge cells' feet, so it stands where that face
 * does), drawn with that cell's own tile - not the fill's ground stood on
 * end, a dark band beside the cave's face - and lit as the map's drawing is
 * (SHADE_TOP: a face that shows the map's own drawing, as a mesh's,
 * gen_voxel_meshes.py). False where it is none of that.
 */
static bool BeltStepFaceUV(VoxelBuilder *builder, int x, int y, float *u0, float *v0, float *u1, float *v1)
{
    const VoxelMapInstance *owner;
    VoxelEdgeFill fill;
    int ex, ey;

    if (!VoxelMesh_BeltFill(x, y, &fill) || !fill.hasTop || fill.water)
        return false;
    owner = VoxelMesh_BeltOwner(x, y + 1, &ex, &ey);
    if (owner == NULL || ey != y + 1 || (x >= owner->originX && x < owner->originX + owner->width)
     || VoxelWorld_GetInstanceAt(ex, ey) != owner)
        return false;
    return MetatileUV(builder, VoxelWorld_GetMetatileId(ex, ey), u0, v0, u1, v1);
}

/* The faces of a belt cell over a lower one beside it, west, east or south:
 * its own drawing from the other's top up to its own (a step along the belt
 * where the map's edge steps or its fills do), or down to a belt of water
 * from its level (the courses over it are the column's own faces,
 * VoxelMesh_EmitBorder); north, the wall up from the top there
 * (EmitBorderNorth). Tops, not levels, beside land: two fills that stand
 * their courses a level apart left the step between their tops open, the
 * face drawn two courses under it (past Meteor Falls' west edge, where the
 * cave's rock comes down a row of face at a time). */
static void EmitBorderSteps(VoxelBuilder *builder, int x, int y, float level, float shift)
{
    static const int kDir[3][2] = { {0, 1}, {1, 0}, {-1, 0} };
    float u0, v0, u1, v1, other, otherShift;
    float fu0, fv0, fu1, fv1;
    const float stand = (float)BeltStand(x, y), solid = BeltSolid(x, y);
    /* the faces' drawing, looked up at the first face: most cells have none */
    bool faced = false;

    if (!MetatileUV(builder, VoxelWorld_BorderMetatile(x, y), &u0, &v0, &u1, &v1))
        return;
    fu0 = u0, fv0 = v0, fu1 = u1, fv1 = v1;
    for (int d = 0; d < 3; ++d)
    {
        int nx = x + kDir[d][0], ny = y + kDir[d][1];
        float top = level;

        if (VoxelWorld_GetInstanceAt(nx, ny) != NULL)
            continue;
        /* (a belt of water beside it lies at its own level) */
        if (!BorderWaterLevel(nx, ny, &other, &otherShift))
        {
            VoxelMesh_BorderLevel(nx, ny, &other, &otherShift);
            /* (beside each other west and east, two ramps meet at their
             * ends: BeltRamp) */
            if (d != 0)
            {
                other = BeltSideLevel(nx, ny, d == 2, other);
                top = BeltSideLevel(x, y, d == 1, top);
            }
            other += BeltSolid(nx, ny);
            top += solid;
        }
        if (other >= top - 0.05f)
            continue;
        if (!faced)
        {
            faced = true;
            if (!BeltFaceUV(builder, x, y, &fu0, &fv0, &fu1, &fv1))
                fu0 = u0, fv0 = v0, fu1 = u1, fv1 = v1;
        }
        if (d == 0)
        {
            float su0, sv0, su1, sv1, z = (float)y + shift + 1.0f;

            if (BeltStepFaceUV(builder, x, y, &su0, &sv0, &su1, &sv1))
                VoxelBuilder_Quad(builder, &(VoxelVertex){(float)x, other, z, su0, sv1, SHADE_TOP},
                                  &(VoxelVertex){(float)x + 1.0f, other, z, su1, sv1, SHADE_TOP},
                                  &(VoxelVertex){(float)x + 1.0f, top, z, su1, sv0, SHADE_TOP},
                                  &(VoxelVertex){(float)x, top, z, su0, sv0, SHADE_TOP});
            else
                VoxelMesh_South(builder, (float)x, (float)y + shift, other, top, 0.0f, fu0, fv0, fu1, fv1);
        }
        else if (d == 1)
            VoxelMesh_East(builder, (float)x, (float)y + shift, other, top, 0.0f, fu0, fv0, fu1, fv1);
        else
            VoxelMesh_West(builder, (float)x, (float)y + shift, other, top, 0.0f, fu0, fv0, fu1, fv1);
    }
    if (VoxelWorld_GetInstanceAt(x, y - 1) == NULL)
    {
        float low;

        if (BorderWaterLevel(x, y - 1, &other, &otherShift))
            low = other;
        else
        {
            VoxelMesh_BorderLevel(x, y - 1, &other, &otherShift);
            low = other + (float)BeltStand(x, y - 1);
        }
        /* (only where EmitBorderNorth draws a wall: its own test) */
        if (!faced && level + stand - low >= 1.0f / 16.0f && shift > otherShift
         && !BeltFaceUV(builder, x, y, &fu0, &fv0, &fu1, &fv1))
            fu0 = u0, fv0 = v0, fu1 = u1, fv1 = v1;
        EmitBorderNorth(builder, x, y, low, otherShift, level + stand, shift,
                        u0, v0, u1, v1, fu0, fv0, fu1, fv1);
    }
}

void VoxelMesh_EmitBorder(VoxelBuilder *builder, int x0, int y0, int x1, int y1)
{
    float u0, v0, u1, v1;
    unsigned drawn, courses;

    if (builder->atlas == NULL)
        return;
    /* Indoors the border is the black filler outside the rooms: stood up it
     * was a black wall two tiles tall round the room, and the south one hid
     * the doorway. The 2D game shows black there, and so does the clear. */
    if (VoxelWorld_Instance(0) != NULL && VoxelWorld_Instance(0)->indoor)
        return;
    /* A belt laid as the drawing (above): each cell stands `drawn` courses,
     * that many rows south. Its cells are the window's; their blocks may
     * stand past it. */
    drawn = VoxelWorld_Instance(0) != NULL ? VoxelRelief_Belt(VoxelWorld_Instance(0)) : 0u;
    /* The belt is relief: its blocks carry their height in their vertices
     * (the edge's level and the courses over it, builder->lift stays 0), so
     * each is leant by its own height as the map's edge is (voxel_relief.h).
     * A belt cell at level L is then sheared exactly as the edge cell at L
     * beside it, and the two still meet. */
    builder->slope = true;
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x)
        {
            float wx = (float)x, wz = (float)(y + (int)drawn);
            /* Only where the border meets something else: the inside of a
             * belt that reaches the whole way to the horizon is never seen,
             * and drawing it is most of the tiles in the window. */
            bool south, east, west;
            float level, shift, lift = 0.0f;

            if (!BorderAt(x, y))
                continue;
            /* The same black filler round the rooms the game files as
             * underground (the Abandoned Ship's): stood up it is the black
             * wall the indoor case above leaves out, and the south one hid
             * the rooms' last rows and the player in them. */
            if (VoxelAtlas_IsVoid(VoxelWorld_Instance(0), VoxelWorld_BorderMetatile(x, y)))
                continue;
            /* (ground lies at its level, a wood stands: BeltStand) */
            courses = drawn ? drawn : BeltStand(x, y);
            if (BorderWaterLevel(x, y, &level, &shift))
            {
                /* flat, and no faces: the map's own edge closes any step */
                if (MetatileUV(builder, VoxelWorld_BorderMetatile(x, y), &u0, &v0, &u1, &v1))
                    VoxelMesh_Top(builder, wx, wz + shift, level, 0.0f,
                                  u0, v0, u1, v1, SHADE_TOP);
                continue;
            }
            {
                float edge, edgeShift;

                if (VoxelMesh_BorderLevel(x, y, &edge, &edgeShift))
                    EmitBorderSteps(builder, x, y, edge, edgeShift);
                wz += edgeShift;
                lift = edge;
            }
            if (VoxelWorld_UsesTreeSprites(VoxelWorld_Instance(0))
             && VoxelTree_Part(VoxelWorld_Instance(0)->secondaryTileset,
                               VoxelWorld_BorderMetatile(x, y)) >= 0)
                continue; /* flat trunks and tilted crowns are appended later */
            /* a standing cell beside a flat one of water shows its face too */
            south = !BorderAt(x, y + 1) || BorderWaterLevel(x, y + 1, &level, &shift);
            east = !BorderAt(x + 1, y) || BorderWaterLevel(x + 1, y, &level, &shift);
            west = !BorderAt(x - 1, y) || BorderWaterLevel(x - 1, y, &level, &shift);
            /* Laid as drawn, a cell's top is its own drawing; stood where it
             * is tiled, the column reads the rows above it. */
            if (MetatileUV(builder, VoxelWorld_BorderMetatile(x, drawn || !courses ? y : y - (int)courses + 1),
                           &u0, &v0, &u1, &v1))
            {
                float ramp[VOXEL_RELIEF_SIDE];

                if (!drawn && BeltRamp(x, y, ramp))
                {
                    /* the slope of the map's side, point by point */
                    const float z = (float)y, step = 1.0f / (VOXEL_RELIEF_SIDE - 1);

                    for (int i = 0; i + 1 < VOXEL_RELIEF_SIDE; ++i)
                    {
                        float xa = wx + step * i, xb = xa + step;
                        float ua = u0 + (u1 - u0) * step * i, ub = ua + (u1 - u0) * step;
                        float ha = ramp[i], hb = ramp[i + 1];

                        VoxelBuilder_Quad(builder,
                            &(VoxelVertex){xa, (float)courses + ha, z + ha, ua, v0, SHADE_TOP},
                            &(VoxelVertex){xb, (float)courses + hb, z + hb, ub, v0, SHADE_TOP},
                            &(VoxelVertex){xb, (float)courses + hb, z + 1.0f + hb, ub, v1, SHADE_TOP},
                            &(VoxelVertex){xa, (float)courses + ha, z + 1.0f + ha, ua, v1, SHADE_TOP});
                    }
                }
                else
                    VoxelMesh_Top(builder, wx, wz, (float)courses + lift, 0.0f,
                                  u0, v0, u1, v1, SHADE_TOP);
            }
            /* Laid as drawn it meets the map at its own height: the map's
             * faces close every step there, and a wall of the belt's would
             * stand in the same place as the cave's north wall. */
            if (drawn || (!south && !east && !west))
                continue;
            for (int h = 0; h < (int)courses; ++h)
            {
                float yBottom = (float)h + lift, yTop = (float)(h + 1) + lift;

                if (!MetatileUV(builder, VoxelWorld_BorderMetatile(x, drawn ? y : y - h),
                                &u0, &v0, &u1, &v1))
                    continue;
                if (south) VoxelMesh_South(builder, wx, wz, yBottom, yTop, 0.0f, u0, v0, u1, v1);
                if (east) VoxelMesh_East(builder, wx, wz, yBottom, yTop, 0.0f, u0, v0, u1, v1);
                if (west) VoxelMesh_West(builder, wx, wz, yBottom, yTop, 0.0f, u0, v0, u1, v1);
            }
        }
    builder->slope = false;
}
