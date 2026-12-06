/*
 * Reader for voxel/relief.bin (game data); see voxel_relief.h and the generator,
 * scripts/gen_voxel_relief.py.
 *
 * Layout (little endian):
 *   "VXL4", u16 layouts, u16 side (5)
 *   layouts x 14: u16 layout id, u16 cells, u16 width (bit 15: once a
 *                 level map's, no longer read; bit 14: wide, its
 *                 cells' heights are s16 pixels; bits 10-13: the south
 *                 seam's ease, 8 px a unit, see EaseAt), u16 height (bit 15:
 *                 drawn; bit 14: heights in units of 2 pixels; bits 10-13:
 *                 the belt's courses, see VoxelRelief_Belt), u32 offset,
 *                 s16 base (pixels: the level the whole map stands at)
 *   cells x (2 + 25): u8 x, u8 y, int8 heights[25] (row major, over the base);
 *   on a wide map x (2 + 50): u8 x, u8 y, s16 heights[25] - a mountain more
 *   than a signed byte of 2-pixel units tall (16 levels) over its base
 *
 * then the cut tiles (see VoxelRelief_Cut): u16 variants, u16 cells;
 *   variants x 36: u16 layout drawing the tileset, u16 metatile, u16 rows[16]
 *                  (bit set: background)
 *   cells x 14:    u16 layout, u8 x, u8 y, u16 variant, s16 foot (pixels),
 *                  u16 metatile of the ground behind it (0xFFFF: none),
 *                  u16 metatile its cliff walls are drawn with (0xFFFF: none),
 *                  u8 sides (bits 0-3: stretches of its west edge column, 4-7:
 *                  of its east one, that have rock for a wall to hang from),
 *                  u8 flags, `sides` bits 8-15 to VoxelRelief_Cut (1: all its
 *                  background is the plain ground behind it - written, no
 *                  longer read; 2: VOXEL_RELIEF_GOES_ON; 4:
 *                  VOXEL_RELIEF_BLOCK_WALLS; 8: VOXEL_RELIEF_THIN_DECK;
 *                  16: VOXEL_RELIEF_FACE_TOP; 32: VOXEL_RELIEF_GOES_ON_FACE; 64: VOXEL_RELIEF_GOES_ON_SOUTH)
 *   then, if the map's fixes fill its edges (VoxelRelief_EdgeFill), "EDGE",
 *   u16 stretches, u16 0; stretches x 18: u16 layout, u8 edge (1 west, 2
 *   east, 4 north, 8 south), u8 flags (2: `top` given; bits 4-7: metatile
 *   0-3 is water), s16 first, s16 last (the cells along the edge, -1 -1:
 *   all of it), s16 top (pixels over the map's base: where the fill's top
 *   stands), u16 metatiles[4] (the map's own ids: a 2x2 block tiled out as
 *   the game's border block is, VoxelRelief_EdgeFillAt)
 *   then, if the fixes list layouts under the open sky though the game types
 *   their maps as caves (VoxelRelief_OpenAir), "OPEN", u16 layouts, u16 0;
 *   layouts x 2: u16 layout, sorted (after "UNDR", when there is one)
 *   then, if any door or cave mouth of the map's faces stands upright (the
 *   lean leaves them vertical, at the foot of the face; VoxelRelief_Upright),
 *   "UPRT", u16 cells, u16 0, cells x 4: u16 layout, u8 x, u8 y, sorted by
 *   layout, y, x - the opening's cells (its foot, the warp, and the cell above
 *   it when the drawing goes on up into it); the generator writes it last,
 *   from the final lattices (gen_voxel_relief.apply_tail_tables)
 *   then, if any stairs up a face are drawn as steps (VoxelRelief_Steps),
 *   "STEP", u16 cells, u16 0, cells x 6: u16 layout, u8 x, u8 y, u16 riser
 *   mask (bit r: pixel row r of the cell's drawing, 0 north, is a riser), sorted
 *   by layout, y, x; after "UPRT" (any of "EDGE", "UPRT", "STEP" may be
 *   absent, in this order)
 *   and last u32 the table's offset, "CUTS".
 *
 * A point's depth is its height in the world, its map's base and its own
 * ((u, h, v + h)), so the file does not carry it. The heights are decoded to
 * pixels at load: a drawn mountain can stand taller than a signed byte of
 * pixels.
 */
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

/* Host tests define PORT_LOG away rather than link the console's logger. */
#ifndef PORT_LOG
#include "port_log.h"
#endif

#include "voxel_relief.h"
#include "voxel_who.h"
#include "voxel_file.h"

#ifndef VOXEL_RELIEF_PATH
#define VOXEL_RELIEF_PATH "voxel/relief.bin"
#endif
#define GRID (VOXEL_RELIEF_SIDE * VOXEL_RELIEF_SIDE)
#define CELL_BYTES (2 + GRID)
#define WIDE_CELL_BYTES (2 + 2 * GRID)
#define ROW_BYTES 14

/*
 * Cells are searched, not indexed: every map with a ledge has a few dozen
 * lifted cells, and a dense index of each map's every cell cost more heap
 * than all of them. The generator writes them row by row, x within y.
 */
typedef struct
{
    uint16_t layoutId, width, height, count;
    int16_t base;          /* pixels */
    bool drawn;            /* the relief is all of this map's terrain */
    uint8_t belt;          /* courses the border stands, as drawn (0: as ever) */
    uint8_t ease;          /* the south seam's ease, 8 px a unit (EaseAt) */
    uint8_t easeRows;      /* the last rows it is spread over */
    int faceTile;          /* the cliff wall its cut cells hang most often, -1 */
    const uint8_t *cells;  /* into sBlob: x, y and the stored heights */
    uint8_t stride;        /* bytes a cell: CELL_BYTES, or WIDE_CELL_BYTES */
    int16_t *heights;      /* GRID per cell, pixels */
    /* Where each row's cells start (height + 1 entries; NULL: search them
     * all): Find searches the one row, a handful of cells, rather than the
     * map's thousands - a dozen probes a stride apart, each a cache miss on
     * the console, for every cell the memo had not kept. */
    uint16_t *rows;
    /* A drawn map's surface where it stands, for the sun to be stopped by:
     * its height (pixels) at the middle of every lattice step of world X and
     * Z, not of the drawing's rows - a point of the drawing lies as far
     * south as it is high, so the table runs past the map's south edge as
     * many cells as its highest point is tall (SURFACE_SPAN at least). The
     * middles, not the lattice points: a block's wall stands on a lattice
     * line, and a point on it held one side's height or the other's, so
     * between it and the next the block's edge sloped a quarter tile into
     * the block or out of it (a shadow a quarter tile short, or long). */
    int8_t *surface;       /* in units of surfaceUnit pixels */
    uint8_t surfaceUnit;   /* 2, or 4 where 2 do not reach its top */
    uint16_t surfaceW, surfaceH;
    /* The highest and the lowest of it over each world cell, two bytes a
     * cell in the table's units (VoxelRelief_SurfaceTop): the lighting asks
     * for every cell its rays cross, and read them off thirty-six samples. */
    int8_t *surfaceCell;
    float top;             /* its highest point, tiles */
} ReliefLayout;

#define SURFACE_SPAN 6
/* How far north of a row past every map's cells SurfaceAt looks for the map
 * whose table reaches it (as the lighting's DRAWN_PAST_ROWS). */
#define SURFACE_PAST_ROWS 16
/* A rise between two lattice points of a drawing's column this high (pixels)
 * is a wall, not a slope (BuildSurface): half a level. */
#define SURFACE_WALL 8

/*
 * The cells last found, by their place in an 8x8 tiling of the layout: a
 * ground cell asks for itself, its eight neighbours (the face terms), its depth,
 * lift and shift and its walls' neighbours, a dozen and more searches of the
 * same few cells, and a ray over a mountain asks again cell by cell. Exact: a
 * cell is known by its layout and place, and a miss only searches. Cleared
 * with the layouts it points at (VoxelRelief_Shutdown).
 */
#define FIND_MEMO_SIDE 8u
typedef struct
{
    const ReliefLayout *layout;
    int16_t x, y;
    int k;
} FindMemo;
static FindMemo sFindMemoOf[VOXEL_THREADS][FIND_MEMO_SIDE * FIND_MEMO_SIDE];
#define sFindMemo (sFindMemoOf[VOXEL_WHO])

static int Find(const ReliefLayout *l, const VoxelMapInstance *inst, int x, int y);

/* The upright cells last asked for (VoxelRelief_Upright), by their place in the
 * same 8x8 tiling: every relief cell of a chunk and every walker's step asks.
 * Exact, as the Find memo is: a slot is one layout and cell, a miss searches. */
typedef struct
{
    int layoutId;
    int16_t x, y;       /* the layout's own cells */
    bool used, upright;
    float top, foot;
} UprightMemo;
static UprightMemo sUprightMemoOf[VOXEL_THREADS][FIND_MEMO_SIDE * FIND_MEMO_SIDE];
#define sUprightMemo (sUprightMemoOf[VOXEL_WHO])

/* The rows a south seam's ease is spread over (VoxelRelief_Stretch): six a
 * level, at most half the map; voxel_relief_fixes.py ease_rows. */
static unsigned EaseRows(const ReliefLayout *l)
{
    unsigned rows = (6u * 8u * l->ease + 15u) / 16u;

    return rows < l->height / 2u ? rows : l->height / 2u;
}
static bool BuildSurface(ReliefLayout *l);

static uint8_t *sBlob;
static ReliefLayout *sLayouts;
static unsigned sLayoutCount;
/* The layouts by id (their entry + 1, 0 for none): every height, lift and
 * shadow-ray step asks which layout a map is, and a scan of them all was the
 * bulk of what a step on a mountain cost. */
static uint16_t *sLayoutIndex;
static unsigned sLayoutIndexSize;
static const uint8_t *sCutVariants, *sCutCells;
static unsigned sCutVariantCount, sCutCellCount;
static const uint8_t *sEdges;
static unsigned sEdgeCount;
static const uint8_t *sUpright;     /* "UPRT": u16 layout, u8 x, u8 y a cell */
static unsigned sUprightCount;
#define UPRIGHT_BYTES 4
static const uint8_t *sUnder;       /* "UNDR": u16 layout, u8 x, u8 y, u16 tile, u16 wall, s16 heights[25] */
static unsigned sUnderCount;
static int16_t *sUnderHeights;      /* the heights of each, aligned */
#define UNDER_BYTES 58
static const uint8_t *sOpenAir;     /* "OPEN": u16 layout under the open sky, sorted */
static unsigned sOpenAirCount;
#define OPEN_AIR_BYTES 2
static const uint8_t *sSteps;       /* "STEP": u16 layout, u8 x, u8 y, u16 riser mask a cell */
static unsigned sStepCount;
#define STEP_BYTES 6

/* The step cells last asked for (VoxelRelief_Steps), tiled as sFindMemo. */
typedef struct
{
    int layoutId;
    int16_t x, y;       /* the layout's own cells */
    bool used;
    uint16_t mask;      /* 0: not a step cell */
} StepMemo;
static StepMemo sStepMemoOf[VOXEL_THREADS][FIND_MEMO_SIDE * FIND_MEMO_SIDE];
#define sStepMemo (sStepMemoOf[VOXEL_WHO])
#define EDGE_BYTES 18
#define CUT_VARIANT_BYTES 36
#define CUT_CELL_BYTES 14

/* The cut cells last looked up, tiled as sFindMemo: a relief cell asks about
 * itself and its neighbours several times a build (its walls, its ground,
 * the cells beside it), each a search of every map's cut cells. Exact, and
 * cleared with the table (VoxelRelief_Shutdown). */
typedef struct
{
    bool used;
    int layoutId;
    int16_t x, y;
    int record;            /* index into sCutCells, -1: not cut */
} CutMemo;
static CutMemo sCutMemoOf[VOXEL_THREADS][FIND_MEMO_SIDE * FIND_MEMO_SIDE];
#define sCutMemo (sCutMemoOf[VOXEL_WHO])

/* floorf as a conversion and one correction: the library call it replaces was
 * made at every step of every shadow ray over a mountain. */
static inline int FloorI(float v)
{
    int i = (int)v;

    return (float)i > v ? i - 1 : i;
}

static unsigned U16(const uint8_t *p) { return (unsigned)p[0] | ((unsigned)p[1] << 8); }
static uint32_t U32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16)
         | ((uint32_t)p[3] << 24);
}

static void ForgetSeams(void);

/* ── Maps drawn from their own mesh (voxel/meshes.bin) ─────────────────── */

#ifndef VOXEL_MESHES_PATH
#ifdef VOXEL_HOST_FILES
#define VOXEL_MESHES_PATH "romfs/voxel/meshes.bin"
#else
#define VOXEL_MESHES_PATH "voxel/meshes.bin"
#endif
#endif
#define MESH_LAYOUT_BYTES 16
#define MESH_TRI_BYTES 28

typedef struct
{
    uint16_t layoutId, width, height;
    const uint32_t *index;      /* width * height + 1: each cell's first triangle */
    const VoxelMeshTri *tris;
} MeshLayout;

static uint8_t *sMeshBlob;
static MeshLayout *sMeshLayouts;
static unsigned sMeshLayoutCount;

_Static_assert(sizeof(VoxelMeshTri) == MESH_TRI_BYTES, "meshes.bin triangle layout");

static void MeshesShutdown(void)
{
    free(sMeshLayouts);
    free(sMeshBlob);
    sMeshLayouts = NULL;
    sMeshBlob = NULL;
    sMeshLayoutCount = 0;
}

/* Optional: without the file every map is drawn from its relief, as ever. */
static void MeshesInit(void)
{
    FILE *file = VoxelFile_Open(VOXEL_MESHES_PATH);
    long size;

    MeshesShutdown();
    if (file == NULL)
        return;
    fseek(file, 0, SEEK_END);
    size = ftell(file);
    fseek(file, 0, SEEK_SET);
    sMeshBlob = size >= 8 ? malloc((size_t)size) : NULL;
    if (sMeshBlob == NULL || fread(sMeshBlob, 1, (size_t)size, file) != (size_t)size
     || memcmp(sMeshBlob, "VXM1", 4) != 0)
        goto fail;
    fclose(file);
    file = NULL;
    sMeshLayoutCount = U16(sMeshBlob + 4);
    if (8 + (long)MESH_LAYOUT_BYTES * sMeshLayoutCount > size)
        goto fail;
    sMeshLayouts = calloc(sMeshLayoutCount ? sMeshLayoutCount : 1, sizeof(*sMeshLayouts));
    if (sMeshLayouts == NULL)
        goto fail;
    for (unsigned i = 0; i < sMeshLayoutCount; ++i)
    {
        const uint8_t *h = sMeshBlob + 8 + MESH_LAYOUT_BYTES * i;
        MeshLayout *m = &sMeshLayouts[i];
        uint32_t cells, io = U32(h + 8), to = U32(h + 12), tris;

        m->layoutId = (uint16_t)U16(h);
        m->width = (uint16_t)U16(h + 2);
        m->height = (uint16_t)U16(h + 4);
        cells = (uint32_t)m->width * m->height;
        if ((io & 3u) != 0 || (to & 3u) != 0 || io + 4u * (cells + 1u) > (uint32_t)size)
            goto fail;
        m->index = (const uint32_t *)(sMeshBlob + io);
        tris = m->index[cells];
        if (to + (uint64_t)MESH_TRI_BYTES * tris > (uint64_t)size)
            goto fail;
        m->tris = (const VoxelMeshTri *)(sMeshBlob + to);
    }
    PORT_LOG("[VIDEO] VOXEL meshes: %u map(s) drawn from their own mesh\n", sMeshLayoutCount);
    return;
fail:
    PORT_LOG("[VIDEO] VOXEL meshes: %s unreadable, ignored\n", VOXEL_MESHES_PATH);
    if (file != NULL)
        fclose(file);
    MeshesShutdown();
}

static const MeshLayout *MeshOf(const VoxelMapInstance *inst)
{
    if (inst == NULL)
        return NULL;
    for (unsigned i = 0; i < sMeshLayoutCount; ++i)
        if (sMeshLayouts[i].layoutId == (unsigned)inst->layoutId
         && sMeshLayouts[i].width == inst->width && sMeshLayouts[i].height == inst->height)
            return &sMeshLayouts[i];
    return NULL;
}

bool VoxelRelief_HasMesh(const VoxelMapInstance *inst)
{
    return MeshOf(inst) != NULL;
}

const VoxelMeshTri *VoxelRelief_MeshCell(const VoxelMapInstance *inst, int x, int y,
                                         unsigned *count)
{
    const MeshLayout *m = MeshOf(inst);
    int lx, ly;
    uint32_t cell;

    *count = 0;
    if (m == NULL)
        return NULL;
    lx = x - inst->originX;
    ly = y - inst->originY;
    if (lx < 0 || ly < 0 || lx >= m->width || ly >= m->height)
        return NULL;
    cell = (uint32_t)ly * m->width + (uint32_t)lx;
    *count = m->index[cell + 1] - m->index[cell];
    return *count != 0 ? &m->tris[m->index[cell]] : NULL;
}

bool VoxelRelief_Init(void)
{
    FILE *file;
    long size;

    VoxelRelief_Shutdown();
    MeshesInit();
    file = VoxelFile_Open(VOXEL_RELIEF_PATH);
    if (file == NULL)
    {
        PORT_LOG("[VIDEO] VOXEL relief: %s absent, terrain stays level\n", VOXEL_RELIEF_PATH);
        return false;
    }
    fseek(file, 0, SEEK_END);
    size = ftell(file);
    fseek(file, 0, SEEK_SET);
    sBlob = size > 8 ? malloc((size_t)size) : NULL;
    if (sBlob == NULL || fread(sBlob, 1, (size_t)size, file) != (size_t)size
     || memcmp(sBlob, "VXL4", 4) != 0 || U16(sBlob + 6) != VOXEL_RELIEF_SIDE
     || memcmp(sBlob + size - 4, "CUTS", 4) != 0)
        goto fail;
    {
        uint32_t at = U32(sBlob + size - 8);

        if ((long)at + 4 > size - 8)
            goto fail;
        sCutVariantCount = U16(sBlob + at);
        sCutCellCount = U16(sBlob + at + 2);
        sCutVariants = sBlob + at + 4;
        sCutCells = sCutVariants + CUT_VARIANT_BYTES * sCutVariantCount;
        if ((long)(sCutCells - sBlob) + (long)(CUT_CELL_BYTES * sCutCellCount) > size - 8)
            goto fail;
        {
            const uint8_t *e = sCutCells + CUT_CELL_BYTES * sCutCellCount;

            if ((long)(e - sBlob) + 8 <= size - 8 && memcmp(e, "EDGE", 4) == 0)
            {
                sEdgeCount = U16(e + 4);
                sEdges = e + 8;
                if ((long)(sEdges - sBlob) + (long)(EDGE_BYTES * sEdgeCount) > size - 8)
                    goto fail;
                e = sEdges + EDGE_BYTES * sEdgeCount;
            }
            if ((long)(e - sBlob) + 8 <= size - 8 && memcmp(e, "UNDR", 4) == 0)
            {
                sUnderCount = U16(e + 4);
                sUnder = e + 8;
                if ((long)(sUnder - sBlob) + (long)(UNDER_BYTES * sUnderCount) > size - 8)
                    goto fail;
                sUnderHeights = malloc((size_t)(sUnderCount ? sUnderCount : 1) * GRID * sizeof(int16_t));
                if (sUnderHeights == NULL)
                    goto fail;
                for (unsigned k = 0; k < sUnderCount; ++k)
                    for (unsigned g = 0; g < GRID; ++g)
                        sUnderHeights[k * GRID + g] = (int16_t)U16(sUnder + k * UNDER_BYTES + 8 + 2 * g);
                e = sUnder + UNDER_BYTES * sUnderCount;
            }
            if ((long)(e - sBlob) + 8 <= size - 8 && memcmp(e, "OPEN", 4) == 0)
            {
                sOpenAirCount = U16(e + 4);
                sOpenAir = e + 8;
                if ((long)(sOpenAir - sBlob) + (long)(OPEN_AIR_BYTES * sOpenAirCount) > size - 8)
                    goto fail;
                e = sOpenAir + OPEN_AIR_BYTES * sOpenAirCount;
            }
            if ((long)(e - sBlob) + 8 <= size - 8 && memcmp(e, "UPRT", 4) == 0)
            {
                sUprightCount = U16(e + 4);
                sUpright = e + 8;
                if ((long)(sUpright - sBlob) + (long)(UPRIGHT_BYTES * sUprightCount) > size - 8)
                    goto fail;
                e = sUpright + UPRIGHT_BYTES * sUprightCount;
            }
            if ((long)(e - sBlob) + 8 <= size - 8 && memcmp(e, "STEP", 4) == 0)
            {
                sStepCount = U16(e + 4);
                sSteps = e + 8;
                if ((long)(sSteps - sBlob) + (long)(STEP_BYTES * sStepCount) > size - 8)
                    goto fail;
            }
        }
    }
    sLayoutCount = U16(sBlob + 4);
    if (8 + (unsigned long)ROW_BYTES * sLayoutCount > (unsigned long)size)
        goto fail;
    sLayouts = calloc(sLayoutCount ? sLayoutCount : 1, sizeof(*sLayouts));
    if (sLayouts == NULL)
        goto fail;
    for (unsigned i = 0; i < sLayoutCount; ++i)
    {
        const uint8_t *row = sBlob + 8 + ROW_BYTES * i;
        ReliefLayout *l = &sLayouts[i];
        unsigned cells = U16(row + 2);
        uint32_t offset = U32(row + 8);

        l->layoutId = (uint16_t)U16(row);
        l->base = (int16_t)U16(row + 12);
        l->width = (uint16_t)(U16(row + 4) & 0x03FF);
        unsigned unit = (U16(row + 6) & 0x4000) ? 2 : 1;
        bool wide = (U16(row + 4) & 0x4000) != 0;

        l->height = (uint16_t)(U16(row + 6) & 0x03FF);
        l->drawn = (U16(row + 6) & 0x8000) != 0;
        l->belt = (uint8_t)((U16(row + 6) >> 10) & 0x0F);
        l->ease = (uint8_t)((U16(row + 4) >> 10) & 0x0F);
        l->easeRows = EaseRows(l);
        l->cells = sBlob + offset;
        l->count = (uint16_t)cells;
        l->stride = wide ? WIDE_CELL_BYTES : CELL_BYTES;
        if (offset > (uint32_t)size || (uint32_t)cells * l->stride > (uint32_t)size - offset)
            goto fail;
        for (unsigned k = 1; k < cells; ++k)
        {
            const uint8_t *a = l->cells + (k - 1) * l->stride, *c = a + l->stride;
            if (a[1] > c[1] || (a[1] == c[1] && a[0] >= c[0]))
                goto fail;  /* not in row order: the search would miss cells */
        }
        /* (rows past 255 cannot be told apart by a cell's byte: no index) */
        l->rows = l->height <= 256u ? malloc(((size_t)l->height + 1u) * sizeof(*l->rows)) : NULL;
        if (l->rows != NULL)
        {
            unsigned k = 0;

            for (unsigned y = 0; y <= l->height; ++y)
            {
                while (k < cells && l->cells[k * l->stride + 1] < y)
                    ++k;
                l->rows[y] = (uint16_t)k;
            }
        }
        l->heights = malloc((size_t)(cells ? cells : 1) * GRID * sizeof(int16_t));
        if (l->heights == NULL)
            goto fail;
        for (unsigned k = 0; k < cells; ++k)
            for (unsigned g = 0; g < GRID; ++g)
                l->heights[k * GRID + g] = wide
                    ? (int16_t)U16(l->cells + k * WIDE_CELL_BYTES + 2 + 2 * g)
                    : (int16_t)((int8_t)l->cells[k * CELL_BYTES + 2 + g] * (int)unit);
    }
    fclose(file);
    /* each map's commonest cliff wall (VoxelRelief_FaceTile): its cut cells
     * are sorted by layout, so a run of them is one map's */
    for (unsigned i = 0; i < sLayoutCount; ++i)
        sLayouts[i].faceTile = -1;
    for (unsigned k = 0; k < sCutCellCount;)
    {
        unsigned layout = U16(sCutCells + CUT_CELL_BYTES * k), end = k;
        unsigned walls[8] = {0}, counts[8] = {0}, kinds = 0, best = 0;

        while (end < sCutCellCount && U16(sCutCells + CUT_CELL_BYTES * end) == layout)
        {
            unsigned wall = U16(sCutCells + CUT_CELL_BYTES * end + 10), j = 0;

            ++end;
            if (wall >= 0xFFFEu)
                continue;
            while (j < kinds && walls[j] != wall)
                ++j;
            if (j == kinds && kinds < 8)
                walls[kinds++] = wall;
            if (j < kinds)
                ++counts[j];
        }
        for (unsigned j = 1; j < kinds; ++j)
            if (counts[j] > counts[best])
                best = j;
        for (unsigned i = 0; kinds > 0 && i < sLayoutCount; ++i)
            if (sLayouts[i].layoutId == layout)
                sLayouts[i].faceTile = (int)walls[best];
        k = end;
    }
    for (unsigned i = 0; i < sLayoutCount; ++i)
        if (sLayouts[i].drawn && !BuildSurface(&sLayouts[i]))
        {
    PORT_LOG("[ERROR] VOXEL relief: no memory for a drawn map's surface\n");
            VoxelRelief_Shutdown();
            return false;
        }
    {
        unsigned most = 0;

        for (unsigned i = 0; i < sLayoutCount; ++i)
            if (sLayouts[i].layoutId > most)
                most = sLayouts[i].layoutId;
        sLayoutIndex = calloc((size_t)most + 1u, sizeof(*sLayoutIndex));
        if (sLayoutIndex != NULL)
        {
            sLayoutIndexSize = most + 1u;
            /* backwards: the first of two layouts of one id answers, as the scan did */
            for (unsigned i = sLayoutCount; i-- > 0;)
                sLayoutIndex[sLayouts[i].layoutId] = (uint16_t)(i + 1u);
        }
    }
    PORT_LOG("[VIDEO] VOXEL relief: %u layouts\n", sLayoutCount);
    return true;

fail:
    fclose(file);
    PORT_LOG("[ERROR] VOXEL relief: %s is truncated or malformed\n", VOXEL_RELIEF_PATH);
    VoxelRelief_Shutdown();
    return false;
}

void VoxelRelief_Shutdown(void)
{
    MeshesShutdown();
    for (unsigned i = 0; sLayouts != NULL && i < sLayoutCount; ++i)
    {
        free(sLayouts[i].surface);
        free(sLayouts[i].surfaceCell);
        free(sLayouts[i].heights);
        free(sLayouts[i].rows);
    }
    memset(sFindMemoOf, 0, sizeof(sFindMemoOf));
    memset(sCutMemoOf, 0, sizeof(sCutMemoOf));
    ForgetSeams();
    free(sLayouts);
    free(sLayoutIndex);
    sLayoutIndex = NULL;
    sLayoutIndexSize = 0;
    free(sBlob);
    sLayouts = NULL;
    sBlob = NULL;
    sLayoutCount = 0;
    sCutVariants = sCutCells = NULL;
    sCutVariantCount = sCutCellCount = 0;
    sEdges = NULL;
    sEdgeCount = 0;
    sUpright = NULL;
    sUprightCount = 0;
    memset(sUprightMemoOf, 0, sizeof(sUprightMemoOf));
    sSteps = NULL;
    sStepCount = 0;
    free(sUnderHeights);
    sUnderHeights = NULL;
    sUnder = NULL;
    sUnderCount = 0;
    sOpenAir = NULL;
    sOpenAirCount = 0;
    memset(sStepMemoOf, 0, sizeof(sStepMemoOf));
}

bool VoxelRelief_EdgeFill(unsigned layoutId, unsigned edge, int along, unsigned index, VoxelEdgeFill *fill)
{
    for (unsigned i = 0; i < sEdgeCount; ++i)
    {
        const uint8_t *e = sEdges + EDGE_BYTES * i;
        int first = (int16_t)U16(e + 4), last = (int16_t)U16(e + 6);

        if (U16(e) != layoutId || e[2] != edge)
            continue;
        if (first >= 0 && (along < first || along > last))
            continue;
        index &= 3u;
        fill->metatile = (int)U16(e + 10 + 2 * index);
        fill->water = (e[3] >> (4u + index) & 1u) != 0;
        fill->hasTop = (e[3] & 2) != 0;
        fill->top = (int16_t)U16(e + 8);
        return true;
    }
    return false;
}

bool VoxelRelief_EdgeFillAt(const VoxelMapInstance *ring, int worldX, int worldY, VoxelEdgeFill *fill)
{
    int lx, ly, cx, cy;
    unsigned index;

    if (sEdgeCount == 0 || ring == NULL || ring->indoor || ring->width <= 0 || ring->height <= 0)
        return false;
    lx = worldX - ring->originX;
    ly = worldY - ring->originY;
    cx = lx < 0 ? 0 : lx >= ring->width ? ring->width - 1 : lx;
    cy = ly < 0 ? 0 : ly >= ring->height ? ring->height - 1 : ly;
    /* which of the block's four: phased from the map's corner as the game's
     * border block is (fieldmap.c, MAP_OFFSET 7 past it: odd) */
    index = (unsigned)(lx & 1) | ((unsigned)(ly & 1) << 1);
    /* a corner past two edges: the west or east edge's first, then the
     * north or south one's */
    if (lx < 0 && VoxelRelief_EdgeFill((unsigned)ring->layoutId, 1, cy, index, fill))
        return true;
    if (lx >= ring->width && VoxelRelief_EdgeFill((unsigned)ring->layoutId, 2, cy, index, fill))
        return true;
    if (ly < 0 && VoxelRelief_EdgeFill((unsigned)ring->layoutId, 4, cx, index, fill))
        return true;
    if (ly >= ring->height && VoxelRelief_EdgeFill((unsigned)ring->layoutId, 8, cx, index, fill))
        return true;
    return false;
}

bool VoxelRelief_EdgeFills(unsigned layoutId, unsigned i, int *metatile)
{
    for (unsigned k = 0; k < sEdgeCount; ++k)
    {
        const uint8_t *e = sEdges + EDGE_BYTES * k;

        if (U16(e) != layoutId)
            continue;
        if (i < 4u)
        {
            *metatile = (int)U16(e + 10 + 2 * i);
            return true;
        }
        i -= 4u;
    }
    return false;
}

unsigned VoxelRelief_CutCount(void)
{
    return sCutVariantCount;
}

bool VoxelRelief_CutVariant(unsigned i, unsigned *layout, unsigned *metatile,
                            const uint8_t **rows)
{
    const uint8_t *v;

    if (i >= sCutVariantCount)
        return false;
    v = sCutVariants + CUT_VARIANT_BYTES * i;
    *layout = U16(v);
    *metatile = U16(v + 2);
    *rows = v + 4;
    return true;
}

static const int8_t kCutDir[8][2] = { { 0, -1 }, { 0, 1 }, { -1, 0 }, { 1, 0 },
                                      { -1, -1 }, { 1, -1 }, { -1, 1 }, { 1, 1 } };

/* The rock's eight sides (its hull: a*i + b*j <= c over its pixels), and
 * whether it is that hull: a polygon. */
static bool CutHullOf(const uint8_t *rows, int c[8]);

/* The hulls last worked out, by their 16x16 rows: a map has a few dozen cut
 * shapes, and each cut cell of every build tested its 256 pixels against
 * eight sides twice over. Keyed by the rows' bytes themselves, whatever
 * buffer they are in; a slot only ever answers the very rows it holds. */
#define CUT_HULL_MEMO 32u
typedef struct
{
    uint8_t rows[32];
    int c[8];
    bool polygon, used;
} CutHullMemo;
static CutHullMemo sCutHullMemoOf[VOXEL_THREADS][CUT_HULL_MEMO];
#define sCutHullMemo (sCutHullMemoOf[VOXEL_WHO])

static bool CutHull(const uint8_t *rows, int c[8])
{
    uint32_t h = 2166136261u;
    CutHullMemo *memo;

    for (unsigned i = 0; i < 32; ++i)
        h = (h ^ rows[i]) * 16777619u;
    memo = &sCutHullMemo[(h ^ (h >> 16)) & (CUT_HULL_MEMO - 1u)];
    if (!memo->used || memcmp(memo->rows, rows, 32) != 0)
    {
        memcpy(memo->rows, rows, 32);
        memo->polygon = CutHullOf(rows, memo->c);
        memo->used = true;
    }
    memcpy(c, memo->c, sizeof(memo->c));
    return memo->polygon;
}

static bool CutHullOf(const uint8_t *rows, int c[8])
{
    int rock = 0;

    for (int k = 0; k < 8; ++k)
        c[k] = INT16_MIN;
    for (int j = 0; j < 16; ++j)
    {
        unsigned bits = (unsigned)rows[2 * j] | ((unsigned)rows[2 * j + 1] << 8);

        for (int i = 0; i < 16; ++i)
            if (!((bits >> i) & 1u))
            {
                ++rock;
                for (int k = 0; k < 8; ++k)
                    if (kCutDir[k][0] * i + kCutDir[k][1] * j > c[k])
                        c[k] = kCutDir[k][0] * i + kCutDir[k][1] * j;
            }
    }
    if (rock == 0 || rock == 256)
        return false;
    for (int j = 0; j < 16; ++j)
    {
        unsigned bits = (unsigned)rows[2 * j] | ((unsigned)rows[2 * j + 1] << 8);

        for (int i = 0; i < 16; ++i)
        {
            bool in = true;

            for (int k = 0; k < 8 && in; ++k)
                in = kCutDir[k][0] * i + kCutDir[k][1] * j <= c[k];
            if (in == (((bits >> i) & 1u) != 0))
                return false;
        }
    }
    return true;
}

void VoxelRelief_CutDiagonals(const uint8_t *rows, VoxelCutDiagonals *out)
{
    int c[8];

    out->count = 0;
    if (rows == NULL || !CutHull(rows, c))
        return;
    for (int k = 4; k < 8; ++k)
    {
        /* its value at the corner of the rock's rectangle (its horizontal
         * and vertical sides): a side that clips nothing more is none */
        int a = kCutDir[k][0], b = kCutDir[k][1];
        int corner = a * (a > 0 ? c[3] : -c[2]) + b * (b > 0 ? c[1] : -c[0]);

        if (c[k] >= corner)
            continue;
        out->a[out->count] = (int8_t)a;
        out->b[out->count] = (int8_t)b;
        /* through the outer corners of the rock's pixels along it */
        out->c[out->count] = (int16_t)(c[k] + (a > 0) + (b > 0));
        ++out->count;
    }
}

/* Does the polygon of sides `c` (through the outer corners of the rock's
 * pixels) take in part of pixel (i, j)? */
static bool CutTakes(const int c[8], int i, int j)
{
    for (int k = 0; k < 8; ++k)
    {
        int a = kCutDir[k][0], b = kCutDir[k][1];
        int least = a * (a > 0 ? i : i + 1) + b * (b > 0 ? j : j + 1);

        if (least >= c[k] + (a > 0) + (b > 0))
            return false;
    }
    return true;
}

void VoxelRelief_CutClear(const uint8_t *rows, uint16_t clear[16])
{
    VoxelCutDiagonals d;
    int c[8];

    for (int j = 0; j < 16; ++j)
        clear[j] = (uint16_t)((unsigned)rows[2 * j] | ((unsigned)rows[2 * j + 1] << 8));
    VoxelRelief_CutDiagonals(rows, &d);
    if (d.count == 0)
        return;
    CutHull(rows, c);
    /* a horizontal or vertical side a pixel long, where a 45-degree side
     * ends at the tile's edge, is no side: the staircase's last step (a
     * half of the tile cut corner to corner has its rock a pixel short of
     * the far corner). Cut there, the tile's corner pixel was left clear,
     * a notch at the end of the diagonal the relief itself (cut along its
     * 45-degree sides only) does not have */
    for (int k = 0; k < 4; ++k)
    {
        int gained = 0;

        if (c[k] >= (kCutDir[k][0] + kCutDir[k][1] > 0 ? 15 : 0))
            continue;
        ++c[k];
        for (int j = 0; j < 16 && gained <= 1; ++j)
            for (int i = 0; i < 16; ++i)
                if (((clear[j] >> i) & 1u) && kCutDir[k][0] * i + kCutDir[k][1] * j == c[k]
                 && CutTakes(c, i, j))
                    ++gained;
        if (gained != 1)
            --c[k];
    }
    for (int j = 0; j < 16; ++j)
        for (int i = 0; i < 16; ++i)
        {
            /* a background pixel the polygon (its sides through the outer
             * corners of the rock's pixels) takes in part of: drawn */
            if (((clear[j] >> i) & 1u) && CutTakes(c, i, j))
                clear[j] &= (uint16_t)~(1u << i);
        }
}

int VoxelRelief_CutFringe(const uint8_t *rows, const uint16_t clear[16], int x, int y)
{
    static const int8_t kAround[8][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1},
                                         {-1, -1}, {1, -1}, {-1, 1}, {1, 1}};
    unsigned row = (unsigned)rows[2 * y] | ((unsigned)rows[2 * y + 1] << 8);

    if (!((row >> x) & 1u) || ((clear[y] >> x) & 1u))
        return -1;
    for (int k = 0; k < 8; ++k)
    {
        int nx = x + kAround[k][0], ny = y + kAround[k][1];
        unsigned nrow;

        if (nx < 0 || nx > 15 || ny < 0 || ny > 15)
            continue;
        nrow = (unsigned)rows[2 * ny] | ((unsigned)rows[2 * ny + 1] << 8);
        if (!((nrow >> nx) & 1u))
            return ny * 16 + nx;
    }
    return -1;
}

int VoxelRelief_Cut(const VoxelMapInstance *inst, int x, int y, float *foot, int *ground,
                    int *wall, unsigned *sides)
{
    unsigned lo = 0, hi = sCutCellCount, key;
    const uint8_t *c;
    CutMemo *memo;

    if (inst == NULL || sCutCells == NULL)
        return -1;
    x -= inst->originX;
    y -= inst->originY;
    if (x < 0 || y < 0 || x > 255 || y > 255)
        return -1;
    memo = &sCutMemo[((unsigned)y & (FIND_MEMO_SIDE - 1u)) * FIND_MEMO_SIDE
                     + ((unsigned)x & (FIND_MEMO_SIDE - 1u))];
    if (!memo->used || memo->layoutId != inst->layoutId || memo->x != x || memo->y != y)
    {
        key = ((unsigned)inst->layoutId << 16) | ((unsigned)x << 8) | (unsigned)y;
        memo->used = true;
        memo->layoutId = inst->layoutId;
        memo->x = (int16_t)x;
        memo->y = (int16_t)y;
        memo->record = -1;
        while (lo < hi)
        {
            unsigned mid = (lo + hi) / 2;
            unsigned at;

            c = sCutCells + CUT_CELL_BYTES * mid;
            at = (U16(c) << 16) | ((unsigned)c[2] << 8) | c[3];
            if (at == key)
            {
                memo->record = (int)mid;
                break;
            }
            if (at < key)
                lo = mid + 1;
            else
                hi = mid;
        }
    }
    if (memo->record < 0)
        return -1;
    c = sCutCells + CUT_CELL_BYTES * (unsigned)memo->record;
    *foot = (int16_t)U16(c + 6) / 16.0f;
    *ground = U16(c + 8) == 0xFFFFu ? -1 : (int)U16(c + 8);
    *wall = U16(c + 10) == 0xFFFFu ? -1 : (int)U16(c + 10);
    *sides = (unsigned)c[12] | ((unsigned)c[13] << 8);
    return (int)U16(c + 4);
}

const int16_t *VoxelRelief_Under(const VoxelMapInstance *inst, int x, int y, int *tile, int *wall)
{
    unsigned lo = 0, hi = sUnderCount, key;

    if (inst == NULL || sUnderCount == 0)
        return NULL;
    x -= inst->originX;
    y -= inst->originY;
    if (x < 0 || y < 0 || x > 255 || y > 255)
        return NULL;
    /* by layout, row, column */
    key = ((unsigned)inst->layoutId << 16) | ((unsigned)y << 8) | (unsigned)x;
    while (lo < hi)
    {
        unsigned mid = (lo + hi) / 2;
        const uint8_t *c = sUnder + UNDER_BYTES * mid;
        unsigned at = (U16(c) << 16) | ((unsigned)c[3] << 8) | c[2];

        if (at == key)
        {
            if (tile != NULL)
                *tile = U16(c + 4) == 0xFFFFu ? -1 : (int)U16(c + 4);
            if (wall != NULL)
                *wall = U16(c + 6) == 0xFFFFu ? -1 : (int)U16(c + 6);
            return sUnderHeights + mid * GRID;
        }
        if (at < key)
            lo = mid + 1;
        else
            hi = mid;
    }
    return NULL;
}

static float Sample(const int16_t *g, float worldX, float worldZ);

float VoxelRelief_UnderAt(const VoxelMapInstance *inst, float worldX, float worldZ)
{
    return Sample(VoxelRelief_Under(inst, FloorI(worldX), FloorI(worldZ), NULL, NULL), worldX, worldZ);
}

void VoxelRelief_ForEachCut(const VoxelMapInstance *inst, VoxelReliefCutVisit visit, void *ctx)
{
    unsigned lo = 0, hi = sCutCellCount, first;

    if (inst == NULL)
        return;
    /* (and what the layers under its raised floors are drawn with) */
    for (unsigned k = 0; k < sUnderCount; ++k)
    {
        const uint8_t *c = sUnder + UNDER_BYTES * k;

        if (U16(c) == (unsigned)inst->layoutId)
            visit((int)c[2], (int)c[3], U16(c + 4) == 0xFFFFu ? -1 : (int)U16(c + 4),
                  U16(c + 6) == 0xFFFFu ? -1 : (int)U16(c + 6), ctx);
    }
    if (sCutCells == NULL)
        return;
    first = (unsigned)inst->layoutId << 16;
    while (lo < hi)
    {
        unsigned mid = (lo + hi) / 2;
        const uint8_t *c = sCutCells + CUT_CELL_BYTES * mid;

        if (((unsigned)U16(c) << 16) < first)
            lo = mid + 1;
        else
            hi = mid;
    }
    for (; lo < sCutCellCount; ++lo)
    {
        const uint8_t *c = sCutCells + CUT_CELL_BYTES * lo;

        if (U16(c) != (unsigned)inst->layoutId)
            break;
        visit((int)c[2], (int)c[3],
              U16(c + 8) == 0xFFFFu ? -1 : (int)U16(c + 8),
              U16(c + 10) == 0xFFFFu ? -1 : (int)U16(c + 10), ctx);
    }
}

static const ReliefLayout *LayoutOf(const VoxelMapInstance *inst)
{
    if (inst == NULL)
        return NULL;
    if (sLayoutIndex != NULL)
    {
        unsigned k = (unsigned)inst->layoutId < sLayoutIndexSize ? sLayoutIndex[inst->layoutId] : 0u;

        return k != 0 ? &sLayouts[k - 1u] : NULL;
    }
    for (unsigned i = 0; i < sLayoutCount; ++i)
        if (sLayouts[i].layoutId == (unsigned)inst->layoutId)
            return &sLayouts[i];
    return NULL;
}

float VoxelRelief_Base(const VoxelMapInstance *inst)
{
    const ReliefLayout *l = LayoutOf(inst);

    if (inst == NULL)
        return 0.0f;
    return ((l != NULL ? l->base : 0) + inst->lift) / 16.0f;
}

/*
 * Hoenn does not close. Route 119 climbs six levels to Fortree's plateau, and
 * nothing on Routes 120 and 121 comes down again: Lilycove's sea stands where
 * Fortree does, the open sea round it (Routes 122 and 124) where Slateport's
 * does. Whatever level the world gives each map, some seam round that loop
 * asks for a step, and a step moved off one seam turns up at the next.
 *
 * No view sees the whole loop, though: only the maps round the player. So a
 * map is not placed at one level for good - each is placed from the map it
 * was reached by, as high as their seam asks, starting from the current map
 * (voxel_world.c AddConnections). The two sides of a seam always meet, and
 * what the loop adds up to is only ever where the view does not reach. A map
 * keeps the level it was placed at across a crossing (the new current map
 * keeps its lift), so nothing moves when the player walks over a seam.
 *
 * The step a seam asks: every cell along it compares the edge both maps
 * share, base and relief, the mean of its lattice points; the commonest
 * difference, where three cells in four agree on it (a seam whose maps only
 * differ in places - an island, a ledge - has none), in 4-pixel steps (a
 * lattice step of the sun's surface table). The pixels to add to `b`'s lift
 * for it to meet `a` as `a` stands; 0 for maps that do not touch.
 */
#define SEAM_CELLS_MAX 256

/*
 * Kept, as the relief it is read from never changes: the world is placed
 * again every frame (voxel_world.c BuildInstances), and its seams measured
 * with it took 2-3 ms of every frame round Route 110's eleven maps on an Old
 * 3DS, before the GPU could start (port.log, 2026-10-26: "VOXEL world parts
 * ... instances 2.92"). A seam is the two layouts, their sizes and where one
 * stands from the other.
 */
#define SEAM_MEMO 256u

static struct
{
    bool used;
    uint16_t layoutA, layoutB;
    int16_t dx, dy, widthA, heightA, widthB, heightB;
    int step;
} sSeamMemo[SEAM_MEMO];

static int SeamStepOf(const VoxelMapInstance *a, const VoxelMapInstance *b);

static void ForgetSeams(void)
{
    memset(sSeamMemo, 0, sizeof(sSeamMemo));
}

int VoxelRelief_SeamStep(const VoxelMapInstance *a, const VoxelMapInstance *b)
{
    int dx, dy;
    unsigned key;

    if (a == NULL || b == NULL)
        return 0;
    dx = b->originX - a->originX;
    dy = b->originY - a->originY;
    key = ((unsigned)a->layoutId * 73856093u ^ (unsigned)b->layoutId * 19349663u
         ^ (unsigned)dx * 83492791u ^ (unsigned)dy * 2654435761u) % SEAM_MEMO;
    if (!sSeamMemo[key].used || sSeamMemo[key].layoutA != a->layoutId
     || sSeamMemo[key].layoutB != b->layoutId || sSeamMemo[key].dx != dx || sSeamMemo[key].dy != dy
     || sSeamMemo[key].widthA != a->width || sSeamMemo[key].heightA != a->height
     || sSeamMemo[key].widthB != b->width || sSeamMemo[key].heightB != b->height)
    {
        sSeamMemo[key].used = true;
        sSeamMemo[key].layoutA = (uint16_t)a->layoutId;
        sSeamMemo[key].layoutB = (uint16_t)b->layoutId;
        sSeamMemo[key].dx = (int16_t)dx;
        sSeamMemo[key].dy = (int16_t)dy;
        sSeamMemo[key].widthA = (int16_t)a->width;
        sSeamMemo[key].heightA = (int16_t)a->height;
        sSeamMemo[key].widthB = (int16_t)b->width;
        sSeamMemo[key].heightB = (int16_t)b->height;
        sSeamMemo[key].step = SeamStepOf(a, b);
    }
    return sSeamMemo[key].step;
}

static int SeamStepOf(const VoxelMapInstance *a, const VoxelMapInstance *b)
{
    const ReliefLayout *la = LayoutOf(a), *lb = LayoutOf(b);
    const unsigned last = VOXEL_RELIEF_SIDE - 1;
    int diff[SEAM_CELLS_MAX];
    int from, to, ax, ay, bx, by, dx, dy;
    unsigned ai, aj, bi, bj, di, dj, count = 0, best = 0, n = 0;
    int step = 0;

    if (a == NULL || b == NULL || (la == NULL && lb == NULL))
        return 0;
    if (a->originX + a->width == b->originX || b->originX + b->width == a->originX)
    {
        bool east = a->originX + a->width == b->originX;

        from = a->originY > b->originY ? a->originY : b->originY;
        to = a->originY + a->height < b->originY + b->height ? a->originY + a->height
                                                             : b->originY + b->height;
        ax = east ? a->originX + a->width - 1 : a->originX;
        bx = east ? b->originX : b->originX + b->width - 1;
        ay = by = from;
        dx = 0, dy = 1;
        ai = east ? last : 0, bi = east ? 0 : last, aj = bj = 0, di = 0, dj = 1;
    }
    else if (a->originY + a->height == b->originY || b->originY + b->height == a->originY)
    {
        bool south = a->originY + a->height == b->originY;

        from = a->originX > b->originX ? a->originX : b->originX;
        to = a->originX + a->width < b->originX + b->width ? a->originX + a->width
                                                           : b->originX + b->width;
        ay = south ? a->originY + a->height - 1 : a->originY;
        by = south ? b->originY : b->originY + b->height - 1;
        ax = bx = from;
        dx = 1, dy = 0;
        aj = south ? last : 0, bj = south ? 0 : last, ai = bi = 0, di = 1, dj = 0;
    }
    else
        return 0;
    for (int c = from; c < to && n < SEAM_CELLS_MAX; ++c, ++n)
    {
        const int16_t *ga = VoxelRelief_Cell(a, ax + dx * (c - from), ay + dy * (c - from));
        const int16_t *gb = VoxelRelief_Cell(b, bx + dx * (c - from), by + dy * (c - from));
        int sum = 0;

        for (unsigned p = 0; p < VOXEL_RELIEF_SIDE; ++p)
        {
            unsigned ka = (aj + dj * p) * VOXEL_RELIEF_SIDE + ai + di * p;
            unsigned kb = (bj + dj * p) * VOXEL_RELIEF_SIDE + bi + di * p;

            sum += (la != NULL ? la->base : 0) + (ga != NULL ? ga[ka] : 0)
                 - (lb != NULL ? lb->base : 0) - (gb != NULL ? gb[kb] : 0);
        }
        /* to the nearest 4 pixels */
        diff[n] = (int)floorf(sum / (4.0f * VOXEL_RELIEF_SIDE) + 0.5f) * 4;
    }
    for (unsigned i = 0; i < n; ++i)
    {
        count = 0;
        for (unsigned j = 0; j < n; ++j)
            count += diff[j] == diff[i];
        if (count > best)
        {
            best = count;
            step = diff[i];
        }
    }
    return n != 0 && 4u * best >= 3u * n ? step : 0;
}

const int16_t *VoxelRelief_Cell(const VoxelMapInstance *inst, int x, int y)
{
    const ReliefLayout *l = LayoutOf(inst);
    int k = Find(l, inst, x, y);
    return k >= 0 ? l->heights + (unsigned)k * GRID : NULL;
}

const int16_t *VoxelRelief_Depth(const VoxelMapInstance *inst, int x, int y)
{
    return VoxelRelief_Cell(inst, x, y);
}

/*
 * A point once stood as far south as it was high over its own map's base, so
 * a map whose south edge was ground under its base met the map south of it at
 * one height but rows short of it: Route 111's, two levels under the plateau
 * it stands on, two rows north of Mauville's. A point now stands as far south
 * as it is high in the world (the base counts), and maps meeting at one height
 * meet in the same row: the generator writes no ease. It wrote those rows,
 * the ease (voxel_relief_fixes.py seam_eases), and the map's last rows are
 * drawn that much longer in the world - everything on them, ground, rock,
 * trees and walkers alike - so its edge meets the next map's with nothing
 * between them and no step to walk over.
 */
bool VoxelRelief_Stretch(const VoxelMapInstance *inst, float *from, float *to, float *add)
{
    const ReliefLayout *l = LayoutOf(inst);
    float a;

    if (l == NULL || l->ease == 0 || l->easeRows == 0)
        return false;
    a = 8.0f * l->ease / 16.0f;
    if (to != NULL)
        *to = (float)(inst->originY + l->height) - a;
    if (from != NULL)
        *from = (float)(inst->originY + l->height) - a - (float)l->easeRows;
    if (add != NULL)
        *add = a;
    return true;
}

float VoxelRelief_StretchZ(const VoxelMapInstance *inst, float z)
{
    float from, to, add;

    if (!VoxelRelief_Stretch(inst, &from, &to, &add) || z <= from)
        return z;
    if (z >= to)
        return z + add;
    return from + (z - from) * (to - from + add) / (to - from);
}

static int Find(const ReliefLayout *l, const VoxelMapInstance *inst, int x, int y)
{
    unsigned lo = 0, hi, key;
    FindMemo *memo;

    if (l == NULL)
        return -1;
    x -= inst->originX;
    y -= inst->originY;
    if (x < 0 || y < 0 || x >= l->width || y >= l->height)
        return -1;
    memo = &sFindMemo[((unsigned)y & (FIND_MEMO_SIDE - 1u)) * FIND_MEMO_SIDE
                      + ((unsigned)x & (FIND_MEMO_SIDE - 1u))];
    if (memo->layout == l && memo->x == x && memo->y == y)
        return memo->k;
    key = ((unsigned)y << 8) | (unsigned)x;
    hi = l->count;
    if (l->rows != NULL)
    {
        /* (keys are strictly increasing, Init: the one match is the one
         * the whole search finds) */
        lo = l->rows[y];
        hi = l->rows[y + 1];
    }
    memo->layout = l;
    memo->x = (int16_t)x;
    memo->y = (int16_t)y;
    memo->k = -1;
    while (lo < hi)
    {
        unsigned mid = (lo + hi) / 2;
        const uint8_t *c = l->cells + mid * l->stride;
        unsigned at = ((unsigned)c[1] << 8) | c[0];

        if (at == key)
        {
            memo->k = (int)mid;
            return (int)mid;
        }
        if (at < key)
            lo = mid + 1;
        else
            hi = mid;
    }
    return -1;
}

bool VoxelRelief_IsDrawn(const VoxelMapInstance *inst)
{
    const ReliefLayout *l = LayoutOf(inst);
    return l != NULL && l->drawn;
}

int VoxelRelief_FaceTile(const VoxelMapInstance *inst)
{
    const ReliefLayout *l = LayoutOf(inst);
    return l != NULL ? l->faceTile : -1;
}

unsigned VoxelRelief_Belt(const VoxelMapInstance *inst)
{
    const ReliefLayout *l = LayoutOf(inst);
    return l != NULL ? l->belt : 0u;
}

bool VoxelRelief_OpenAir(unsigned layoutId)
{
    for (unsigned i = 0; i < sOpenAirCount; ++i)
        if (U16(sOpenAir + OPEN_AIR_BYTES * i) == layoutId)
            return true;
    return false;
}

bool VoxelRelief_IsSlope(const int16_t *grid)
{
    for (unsigned i = 1; grid != NULL && i < VOXEL_RELIEF_SIDE * VOXEL_RELIEF_SIDE; ++i)
        if (grid[i] != grid[0])
            return true;
    return false;
}

float VoxelRelief_CellLift(const VoxelMapInstance *inst, int x, int y)
{
    const int16_t *g = VoxelRelief_Cell(inst, x, y);
    return g ? g[2 * VOXEL_RELIEF_SIDE + 2] / 16.0f : 0.0f;
}

float VoxelRelief_CellShift(const VoxelMapInstance *inst, int x, int y)
{
    const int16_t *g = VoxelRelief_Depth(inst, x, y);
    return g ? g[2 * VOXEL_RELIEF_SIDE + 2] / 16.0f : 0.0f;
}

static float Sample(const int16_t *g, float worldX, float worldZ);

static float sLean = VOXEL_RELIEF_LEAN_DEFAULT;

float VoxelRelief_Lean(void)
{
#ifdef VOXEL_HOST_FILES
    /* the host's tools: VOXEL_LEAN=0 draws the faces as they were */
    static bool read;

    if (!read)
    {
        const char *env = getenv("VOXEL_LEAN");

        read = true;
        if (env != NULL)
            VoxelRelief_SetLean((float)atof(env));
    }
#endif
    return sLean;
}

void VoxelRelief_SetLean(float lean)
{
    sLean = lean < 0.0f ? 0.0f : lean > 1.0f ? 1.0f : lean;
}

/* Openings stood upright (VoxelRelief_Upright)? Off: on the console the
 * porch that closes an upright mouth over a leaning face read as a box stuck
 * on the slope (user, 2026-11-11), so a mouth leans with its face like any
 * other drawing. settings.txt's voxel_upright_caves=1 and the host's
 * VOXEL_UPRIGHT=1 stand them up again, to compare. */
static bool sUprightOpenings = false;

void VoxelRelief_SetUprightOpenings(bool on)
{
    sUprightOpenings = on;
    memset(sUprightMemoOf, 0, sizeof(sUprightMemoOf));
    memset(sStepMemoOf, 0, sizeof(sStepMemoOf));
}

static bool UprightOpenings(void)
{
#ifdef VOXEL_HOST_FILES
    static bool read;

    if (!read)
    {
        const char *env = getenv("VOXEL_UPRIGHT");

        read = true;
        if (env != NULL)
            VoxelRelief_SetUprightOpenings(atoi(env) != 0);
    }
#endif
    return sUprightOpenings;
}

/* Is the cell (layout id, the layout's own x, y) in the "UPRT" table? A
 * binary search over its sorted records. */
static bool InUprightTable(int layoutId, int x, int y)
{
    unsigned lo = 0, hi = sUprightCount;
    uint32_t key;

    if (sUprightCount == 0 || x < 0 || y < 0 || x > 0xFF || y > 0xFF || layoutId < 0 || layoutId > 0xFFFF)
        return false;
    key = ((uint32_t)layoutId << 16) | ((uint32_t)y << 8) | (uint32_t)x;
    while (lo < hi)
    {
        unsigned mid = (lo + hi) / 2;
        const uint8_t *c = sUpright + mid * UPRIGHT_BYTES;
        uint32_t at = ((uint32_t)U16(c) << 16) | ((uint32_t)c[3] << 8) | c[2];

        if (at == key)
            return true;
        if (at < key)
            lo = mid + 1;
        else
            hi = mid;
    }
    return false;
}

/* The cell is in the table and its lattice falls south, every column (the
 * highest and lowest lattice points are returned, pixels). */
static bool UprightCell(const ReliefLayout *l, const VoxelMapInstance *inst, int x, int y,
                        int *highest, int *lowest)
{
    const int16_t *g;
    const unsigned south = (VOXEL_RELIEF_SIDE - 1) * VOXEL_RELIEF_SIDE;
    int k;

    if (!InUprightTable(inst->layoutId, x - inst->originX, y - inst->originY))
        return false;
    k = Find(l, inst, x, y);
    if (k < 0)
        return false;
    g = l->heights + (unsigned)k * GRID;
    for (unsigned i = 0; i < VOXEL_RELIEF_SIDE; ++i)
        if (g[i] <= g[south + i])
            return false;
    *highest = g[0];
    *lowest = g[south];
    for (unsigned i = 0; i < VOXEL_RELIEF_SIDE; ++i)
    {
        if (g[i] > *highest)
            *highest = g[i];
        if (g[south + i] < *lowest)
            *lowest = g[south + i];
    }
    return true;
}

bool VoxelRelief_Upright(const VoxelMapInstance *inst, int x, int y, float *top, float *foot)
{
    const ReliefLayout *l = LayoutOf(inst);
    UprightMemo *memo;
    int lx, ly, high, low, top_px, foot_px;

    if (sUprightCount == 0 || !UprightOpenings() || l == NULL)
        return false;
    lx = x - inst->originX;
    ly = y - inst->originY;
    memo = &sUprightMemo[((unsigned)ly & (FIND_MEMO_SIDE - 1u)) * FIND_MEMO_SIDE
                         + ((unsigned)lx & (FIND_MEMO_SIDE - 1u))];
    if (!(memo->used && memo->layoutId == inst->layoutId && memo->x == lx && memo->y == ly))
    {
        memo->used = true;
        memo->layoutId = inst->layoutId;
        memo->x = (int16_t)lx;
        memo->y = (int16_t)ly;
        memo->upright = UprightCell(l, inst, x, y, &high, &low);
        if (memo->upright)
        {
            /* its run along the column: the highest point of the topmost cell
             * of it, the lowest of the lowest (an opening is two cells; a
             * run is bounded all the same) */
            top_px = high;
            foot_px = low;
            for (int k = 1; k <= 4 && UprightCell(l, inst, x, y - k, &high, &low); ++k)
                if (high > top_px)
                    top_px = high;
            for (int k = 1; k <= 4 && UprightCell(l, inst, x, y + k, &high, &low); ++k)
                if (low < foot_px)
                    foot_px = low;
            memo->top = top_px / 16.0f;
            memo->foot = foot_px / 16.0f;
        }
    }
    if (!memo->upright)
        return false;
    if (top != NULL)
        *top = memo->top;
    if (foot != NULL)
        *foot = memo->foot;
    return true;
}

/* The riser mask of the cell (layout id, the layout's own x, y) in the "STEP"
 * table, 0 when it is not in it (a mask always has risers). A binary search
 * over its sorted records. */
static unsigned StepTableMask(int layoutId, int x, int y)
{
    unsigned lo = 0, hi = sStepCount;
    uint32_t key;

    if (sStepCount == 0 || x < 0 || y < 0 || x > 0xFF || y > 0xFF || layoutId < 0 || layoutId > 0xFFFF)
        return 0;
    key = ((uint32_t)layoutId << 16) | ((uint32_t)y << 8) | (uint32_t)x;
    while (lo < hi)
    {
        unsigned mid = (lo + hi) / 2;
        const uint8_t *c = sSteps + mid * STEP_BYTES;
        uint32_t at = ((uint32_t)U16(c) << 16) | ((uint32_t)c[3] << 8) | c[2];

        if (at == key)
            return U16(c + 4);
        if (at < key)
            lo = mid + 1;
        else
            hi = mid;
    }
    return 0;
}

/* A plain face: every column falls from the north row to the south row by
 * the same amount > 0, every row is level across, and the rows are equally
 * spaced (gen_voxel_relief.plain_face, the test the generator lists the table
 * by). */
static bool PlainFace(const int16_t *g)
{
    const int fall = g[0] - g[GRID - VOXEL_RELIEF_SIDE];
    const int step = (g[0] - g[GRID - VOXEL_RELIEF_SIDE]) / (int)(VOXEL_RELIEF_SIDE - 1);

    if (fall <= 0 || step * (int)(VOXEL_RELIEF_SIDE - 1) != fall)
        return false;
    for (unsigned j = 0; j < VOXEL_RELIEF_SIDE; ++j)
        for (unsigned i = 0; i < VOXEL_RELIEF_SIDE; ++i)
            if (g[j * VOXEL_RELIEF_SIDE + i] != g[0] - (int)j * step)
                return false;
    return true;
}

bool VoxelRelief_Steps(const VoxelMapInstance *inst, int x, int y, unsigned *risers)
{
    const ReliefLayout *l = LayoutOf(inst);
    StepMemo *memo;
    int lx, ly;

    if (sStepCount == 0 || l == NULL)
        return false;
    lx = x - inst->originX;
    ly = y - inst->originY;
    memo = &sStepMemo[((unsigned)ly & (FIND_MEMO_SIDE - 1u)) * FIND_MEMO_SIDE
                      + ((unsigned)lx & (FIND_MEMO_SIDE - 1u))];
    if (!(memo->used && memo->layoutId == inst->layoutId && memo->x == lx && memo->y == ly))
    {
        unsigned mask = StepTableMask(inst->layoutId, lx, ly);
        int k;

        memo->used = true;
        memo->layoutId = inst->layoutId;
        memo->x = (int16_t)lx;
        memo->y = (int16_t)ly;
        memo->mask = 0;
        if (mask != 0 && (k = Find(l, inst, x, y)) >= 0
            && PlainFace(l->heights + (unsigned)k * GRID)
            && !VoxelRelief_Upright(inst, x, y, NULL, NULL))
            memo->mask = (uint16_t)mask;
    }
    if (memo->mask == 0)
        return false;
    if (risers != NULL)
        *risers = memo->mask;
    return true;
}

/* The ground a walker stands on at a point, over the map's base: on a cell
 * of steps (VoxelRelief_Steps) the tread under it, as the mesh builder's
 * EmitSteps lays them - the cell's depth is its treads', each by its rows
 * among the tread rows, and a tread stands under as much of the fall as the
 * riser rows north of it are of all riser rows. Never under the slope's line:
 * the mean slope sank a walker's feet in the south half of every tread. */
static float GroundAt(const VoxelMapInstance *inst, float worldX, float worldZ)
{
    const int x = FloorI(worldX), y = FloorI(worldZ);
    const int16_t *g = VoxelRelief_Cell(inst, x, y);
    unsigned risers;

    if (g != NULL && VoxelRelief_Lean() > 0.0f && VoxelRelief_Steps(inst, x, y, &risers))
    {
        int nR = 0, rc = 0, tc = 0;
        float at;

        for (int r = 0; r < 16; ++r)
            nR += (int)((risers >> r) & 1u);
        at = (worldZ - y) * (float)(16 - nR);
        for (int r = 0; r < 16; ++r)
            if ((risers >> r) & 1u)
                ++rc;
            else if ((float)++tc > at)
                break;
        if (nR > 0 && nR < 16)
            return (g[0] - (float)(g[0] - g[GRID - VOXEL_RELIEF_SIDE]) * rc / nR) / 16.0f;
    }
    return Sample(g, worldX, worldZ);
}

/* How far north of a walker its ground is read too, tiles: it comes down a
 * riser over this much of the tread below instead of in one frame. */
#define STEP_EASE 0.15f

float VoxelRelief_LiftAt(float worldX, float worldZ)
{
    int x = FloorI(worldX), y = FloorI(worldZ);
    const VoxelMapInstance *inst = VoxelWorld_GetInstanceAt(x, y);
    float foot;

    /* a walker enters an opening on its floor, not up the slope: its plane
     * stands at the foot of the face (VoxelRelief_Upright), the floor is
     * behind it. With no lean the opening is the wall it was */
    if (VoxelRelief_Lean() > 0.0f && VoxelRelief_Upright(inst, x, y, NULL, &foot))
        return VoxelRelief_Base(inst) + foot;
    if (VoxelRelief_Lean() > 0.0f && VoxelRelief_Steps(inst, x, y, NULL))
    {
        /* the mean of the ground over the stretch just north: the treads
         * there are no lower, so the feet are never under a tread */
        float sum = 0.0f;

        for (int k = 0; k < 4; ++k)
        {
            const float z = worldZ - STEP_EASE * k / 3.0f;
            const VoxelMapInstance *at = VoxelWorld_GetInstanceAt(x, FloorI(z));

            sum += at == inst ? GroundAt(inst, worldX, z) : GroundAt(inst, worldX, (float)y);
        }
        return VoxelRelief_Base(inst) + sum / 4.0f;
    }
    return VoxelRelief_Base(inst) + Sample(VoxelRelief_Cell(inst, x, y), worldX, worldZ);
}

float VoxelRelief_ShiftAt(float worldX, float worldZ)
{
    int x = FloorI(worldX), y = FloorI(worldZ);
    const VoxelMapInstance *inst = VoxelWorld_GetInstanceAt(x, y);
    float shift, lift, foot;

    /* an opening's floor is flat, at its foot's level (VoxelRelief_LiftAt) */
    if (VoxelRelief_Lean() > 0.0f && VoxelRelief_Upright(inst, x, y, NULL, &foot))
        shift = lift = foot;
    else
    {
        shift = Sample(VoxelRelief_Depth(inst, x, y), worldX, worldZ);
        lift = Sample(VoxelRelief_Cell(inst, x, y), worldX, worldZ);
    }
    /* where it is drawn: on a map's eased rows, as its ground is, and as far
     * south again as its map's base is high (VoxelBuilder_StretchZ) */
    return VoxelRelief_StretchZ(inst, worldZ + shift) + VoxelRelief_Base(inst) - worldZ
         - VoxelRelief_Lean() * (VoxelRelief_Base(inst) + lift);
}

static float Sample(const int16_t *g, float worldX, float worldZ)
{
    int x = FloorI(worldX), y = FloorI(worldZ);
    float fx, fy, a, b;
    int i, j;

    if (g == NULL)
        return 0.0f;
    fx = (worldX - x) * (VOXEL_RELIEF_SIDE - 1);
    fy = (worldZ - y) * (VOXEL_RELIEF_SIDE - 1);
    i = (int)fx;
    j = (int)fy;
    if (i > VOXEL_RELIEF_SIDE - 2) i = VOXEL_RELIEF_SIDE - 2;
    if (j > VOXEL_RELIEF_SIDE - 2) j = VOXEL_RELIEF_SIDE - 2;
    fx -= i;
    fy -= j;
    a = g[j * VOXEL_RELIEF_SIDE + i] * (1 - fx) + g[j * VOXEL_RELIEF_SIDE + i + 1] * fx;
    b = g[(j + 1) * VOXEL_RELIEF_SIDE + i] * (1 - fx) + g[(j + 1) * VOXEL_RELIEF_SIDE + i + 1] * fx;
    return (a * (1 - fy) + b * fy) / 16.0f;
}

/* A cell's lattice point as it is drawn: on a cut tile (VoxelRelief_Cut) the
 * points over its clear background are the ground at its foot, drawn flat
 * under the rock - the lattice lifts them with the rock, and a ramp's cut
 * corner shaded the open ground beside it. */
static int DrawnHeight(const ReliefLayout *l, const VoxelMapInstance *inst, int k,
                       unsigned x, unsigned y, unsigned a, unsigned b)
{
    /* (the table is built a column of cells at a time: one cell's record,
     * read once, answers its twenty-five points) */
    static const ReliefLayout *sOf;
    static unsigned sX, sY;
    static const uint8_t *sRows;
    static int sFoot;
    unsigned px = a * 4u, py = b * 4u;

    if (sOf != l || sX != x || sY != y)
    {
        float foot;
        int ground, wall, cut;
        unsigned sides, layout, metatile;

        sOf = l;
        sX = x;
        sY = y;
        sRows = NULL;
        cut = VoxelRelief_Cut(inst, (int)x, (int)y, &foot, &ground, &wall, &sides);
        if (cut >= 0 && cut != VOXEL_RELIEF_NO_VARIANT
         && VoxelRelief_CutVariant((unsigned)cut, &layout, &metatile, &sRows))
            sFoot = (int)lroundf(foot * 16.0f);
        else
            sRows = NULL;
    }
    if (sRows != NULL)
    {
        if (px > 15u) px = 15u;
        if (py > 15u) py = 15u;
        if ((((unsigned)sRows[2 * py] | ((unsigned)sRows[2 * py + 1] << 8)) >> px) & 1u)
            return sFoot;
    }
    return l->heights[(unsigned)k * GRID + b * VOXEL_RELIEF_SIDE + a];
}

/* Halfway between lattice columns a and a + 1 of cell column x, at lattice
 * row j: the middle of a quarter tile, never on a wall (a lattice point
 * is, between one side's height and the other's). */
static void MidPoint(const ReliefLayout *l, unsigned x, unsigned a, unsigned j, int *h, int *d)
{
    const unsigned n = VOXEL_RELIEF_SIDE - 1;
    unsigned y = j / n, b;
    int k;
    VoxelMapInstance inst;

    if (x >= l->width) x = l->width - 1u;
    if (y >= l->height) y = l->height - 1u;
    b = j - y * n;
    memset(&inst, 0, sizeof(inst));
    inst.layoutId = l->layoutId;
    k = Find(l, &inst, (int)x, (int)y);
    *h = k >= 0 ? (DrawnHeight(l, &inst, k, x, y, a, b)
                 + DrawnHeight(l, &inst, k, x, y, a + 1, b) + 1) / 2 : 0;
    *d = l->base + *h;
}

/* Each column of the drawing, walked down its rows, runs south through the
 * world as v + d: the height at the middle of every world lattice step it
 * passes is read off between the two points either side of it (the drawing
 * never folds over). */
static bool BuildSurface(ReliefLayout *l)
{
    const unsigned n = VOXEL_RELIEF_SIDE - 1, step = 16 / n;
    unsigned w = l->width * n, rows, span = SURFACE_SPAN;
    int top = 0, most = 0, deepest = l->base;

    /* The highest point stands as many cells south of its row as it is tall
     * in the world, and a byte of 2-pixel units holds 16 levels of it. */
    for (unsigned g = 0; g < (unsigned)l->count * GRID; ++g)
    {
        if (abs(l->heights[g]) > most)
            most = abs(l->heights[g]);
        if (l->base + l->heights[g] > deepest)
            deepest = l->base + l->heights[g];
    }
    if (deepest > 0 && (unsigned)(deepest + 15) / 16u + 1u > span)
        span = (unsigned)(deepest + 15) / 16u + 1u;
    l->surfaceUnit = most > 254 ? 4 : 2;
    rows = (l->height + span) * n;
    l->surface = calloc((size_t)w * rows, 1);
    if (l->surface == NULL)
        return false;
    l->surfaceW = (uint16_t)w;
    l->surfaceH = (uint16_t)rows;
    for (unsigned i = 0; i < w; ++i)
    {
        int h0, d0;
        unsigned k = 0;

        MidPoint(l, i / n, i % n, 0, &h0, &d0);
        for (unsigned j = 1; j <= l->height * n; ++j)
        {
            int h1, d1;
            float z0 = (float)((j - 1) * step) + d0, z1;

            MidPoint(l, i / n, i % n, j, &h1, &d1);
            z1 = (float)(j * step) + d1;
            for (; k < rows && ((float)k + 0.5f) * step <= z1; ++k)
            {
                float at = ((float)k + 0.5f) * step;
                float t = z1 > z0 ? (at - z0) / (z1 - z0) : 1.0f;
                int v;

                if (t < 0.0f) t = 0.0f;
                /* A wall rising to the next point: the ground below runs on
                 * to its foot, hidden behind it, and the wall stands
                 * straight up there, as the geometry has it. Read between
                 * the two points it was a slope up through that hidden
                 * ground, which shaded the strip north of every block - a
                 * square of shadow cut straight along the block's north
                 * edge, seen from a camera steeper than the drawing. The
                 * row before its foot already has its top: the surface
                 * rises across that row's step, never under the block's
                 * edge, which would let the sun through its top's lip. */
                if (h1 - h0 >= SURFACE_WALL)
                    t = at >= z1 ? 1.0f : 0.0f;
                v = (int)(h0 + (h1 - h0) * t + 0.5f);
                {
                    int u = l->surfaceUnit;
                    l->surface[k * w + i] = (int8_t)(v >= 0 ? (v + u / 2) / u : -((u / 2 - v) / u));
                }
                if (v > top) top = v;
            }
            h0 = h1;
            d0 = d1;
        }
    }
    l->top = top / 16.0f;
    {
        unsigned cellRows = rows / n;

        l->surfaceCell = malloc((size_t)l->width * cellRows * 2u);
        if (l->surfaceCell == NULL)
            return false;
        for (unsigned z = 0; z < cellRows; ++z)
            for (unsigned x = 0; x < l->width; ++x)
            {
                int high = 0, low = INT16_MAX;

                /* (SurfaceAt reads a sample past the cell's edge, half a
                 * step out) */
                for (int k = (int)(z * n) - 1; k <= (int)(z * n + n); ++k)
                    for (int i = (int)(x * n) - 1; i <= (int)(x * n + n); ++i)
                    {
                        int v = i < 0 || k < 0 || i >= (int)w || k >= (int)rows
                              ? 0 : l->surface[(unsigned)k * w + (unsigned)i];

                        if (v > high) high = v;
                        if (v < low) low = v;
                    }
                l->surfaceCell[(z * l->width + x) * 2u] = (int8_t)high;
                l->surfaceCell[(z * l->width + x) * 2u + 1u] = (int8_t)low;
            }
    }
    return true;
}

/* Between two samples of the surface `t` of the way: a slope, or a wall
 * (SURFACE_WALL) standing halfway between them, on the edge of their steps. */
static inline float Blend(float a, float b, float t)
{
    if (fabsf(b - a) >= (float)SURFACE_WALL)
        return t < 0.5f ? a : b;
    return a + (b - a) * t;
}

static float SurfacePoint(const ReliefLayout *l, int i, int k)
{
    if (i < 0 || k < 0 || i >= l->surfaceW || k >= l->surfaceH)
        return 0.0f;
    return (float)l->surfaceUnit * l->surface[k * l->surfaceW + i];
}

float VoxelRelief_SurfaceAt(float worldX, float worldZ)
{
    int x = FloorI(worldX), z = FloorI(worldZ);
    const VoxelMapInstance *inst = VoxelWorld_GetInstanceAt(x, z);

    /* past every map's cells: the map north of it, whose drawing (and table)
     * runs on as far south as it stands high (the lighting's Cell) */
    for (int up = 1; inst == NULL && up <= SURFACE_PAST_ROWS; ++up)
        inst = VoxelWorld_GetInstanceAt(x, z - up);
    return VoxelRelief_SurfaceOn(inst, worldX, worldZ);
}

float VoxelRelief_SurfaceOn(const VoxelMapInstance *inst, float worldX, float worldZ)
{
    const int n = VOXEL_RELIEF_SIDE - 1;
    const ReliefLayout *l = LayoutOf(inst);
    float fx, fz;
    int i, k;

    if (l == NULL || l->surface == NULL)
        return 0.0f;
    /* (the table's samples are the middles of its steps) */
    fx = (worldX - inst->originX) * n - 0.5f;
    /* the table is of the drawing on its base: a lift moves it south too */
    fz = (worldZ - inst->originY) * n - inst->lift / 4.0f - 0.5f;
    i = FloorI(fx);
    k = FloorI(fz);
    fx -= i;
    fz -= k;
    /* a slope between two samples, a wall halfway (on the step's edge) */
    return Blend(Blend(SurfacePoint(l, i, k), SurfacePoint(l, i + 1, k), fx),
                 Blend(SurfacePoint(l, i, k + 1), SurfacePoint(l, i + 1, k + 1), fx), fz)
           / 16.0f;
}

float VoxelRelief_SurfaceTop(const VoxelMapInstance *inst, int x, int z, float *bottom)
{
    const ReliefLayout *l = LayoutOf(inst);
    const int n = VOXEL_RELIEF_SIDE - 1;
    float top = 0.0f, low = 1000.0f;

    *bottom = 0.0f;
    if (l == NULL || l->surface == NULL)
        return 0.0f;
    x -= inst->originX;
    z -= inst->originY;
    if (inst->lift == 0 && l->surfaceCell != NULL)
    {
        const int8_t *cell;

        if (x < 0 || z < 0 || x >= l->width || z >= l->surfaceH / n)
            return 0.0f;
        cell = l->surfaceCell + ((unsigned)z * l->width + (unsigned)x) * 2u;
        *bottom = (float)(l->surfaceUnit * cell[1]) / 16.0f;
        return (float)(l->surfaceUnit * cell[0]) / 16.0f;
    }
    /* (a lift is in 4-pixel steps, one of the table's rows each; SurfaceAt
     * reads a sample past the cell's edge, half a step out) */
    for (int k = z * n - 1 - inst->lift / 4; k <= z * n + n - inst->lift / 4; ++k)
        for (int i = x * n - 1; i <= x * n + n; ++i)
        {
            float v = SurfacePoint(l, i, k);

            if (v > top)
                top = v;
            if (v < low)
                low = v;
        }
    *bottom = low / 16.0f;
    return top / 16.0f;
}

float VoxelRelief_DrawnTop(const VoxelMapInstance *inst)
{
    const ReliefLayout *l = LayoutOf(inst);
    return l != NULL && l->surface != NULL ? l->top : 0.0f;
}
