#include <stddef.h>
#include "voxel_tree.h"
#include "voxel_relief.h"
#include "voxel_regions.h"

struct Tileset;
extern const struct Tileset gTileset_Dewford;
extern const struct Tileset gTileset_Fortree;
extern const struct Tileset gTileset_Mauville;
extern const struct Tileset gTileset_Lavaridge;
extern const struct Tileset gTileset_Rustboro;
extern const struct Tileset gTileset_Lilycove;
extern const struct Tileset gTileset_EverGrande;
extern const struct Tileset gTileset_BattleFrontierOutsideWest;
extern const struct Tileset gTileset_Mossdeep;
extern const struct Tileset gTileset_Fallarbor;

/* Where gen_voxel_trees.py packs each tree, in texels. */
#define TEX_U(px) ((float)(px) / VOXEL_TREE_TEXTURE_DIM)
#define TEX_V(py) (1.0f - (float)(py) / VOXEL_TREE_TEXTURE_HEIGHT)

/* Ids from 0x200 are the secondary tileset's, the same number meaning a
 * different drawing on every map. */
#define SECONDARY_ID 0x200

/*
 * Fortree's houses, decks and bridges stand in the treetops (voxel_fortree.py
 * lifts them over the crowns): the cells they are drawn on are cells of the
 * wood, every one a small tree under them, as 22A is round them. The roof's
 * fronds (224-226), the hut and the deck (22B-22F, 233-237, 23B-23F), the
 * deck's front (243, 245-247) and a bridge over the wood (256, and 257, the
 * same plank trodden down while the player stands on it).
 */
static bool FortreeWood(int metatileId)
{
    return (metatileId >= 0x224 && metatileId <= 0x226)
        || (metatileId >= 0x22B && metatileId <= 0x22F)
        || (metatileId >= 0x233 && metatileId <= 0x237)
        || (metatileId >= 0x23B && metatileId <= 0x23F)
        || metatileId == 0x243
        || (metatileId >= 0x245 && metatileId <= 0x247)
        || metatileId == 0x256 || metatileId == 0x257;
}

/* Where a small trunk's ground is packed: the General one's at 48,32,
 * Dewford's at 80,0, and the trunks a secondary tileset draws on its own
 * ground (3: the General's own grass). -1 for any other metatile. */
enum { TRUNK_JUNGLE, TRUNK_GRASS_ROAD, TRUNK_VOLCAN, TRUNK_GENERAL, TRUNK_ACCESS, TRUNK_ASH, TRUNK_EVERGRANDE };

static int SmallTrunkGround(const void *secondaryTileset, int metatileId)
{
    if (secondaryTileset == &gTileset_Fortree && metatileId == 0x253)
        return 0; /* tree_small_trunk_jungle.png at 48,48 */
    /* 22A: the General's 0C6 with the crown drawn on both layers, in the
     * woods round Fortree's tree houses */
    if (secondaryTileset == &gTileset_Fortree && (metatileId == 0x22A || FortreeWood(metatileId)))
        return 3;
    if (secondaryTileset == &gTileset_Mauville && metatileId == 0x226)
        return 1; /* tree_small_trunk_grass_road.png at 80,16 */
    /* At a wood's way in, on the darker grass of its path: Rustboro's 307
     * (Route 104, Southern Island, Faraway Island) and Lavaridge's 201
     * (Route 112) */
    if ((secondaryTileset == &gTileset_Rustboro && metatileId == 0x307)
     || (secondaryTileset == &gTileset_Lavaridge && metatileId == 0x201))
        return TRUNK_ACCESS; /* tree_small_trunk_access.png at 112,32 */
    /* 21A, 3B8 and 203 inside a wood, where the next crown overlaps the
     * trunk (the General's 0C6), on the soil and on the dark rock */
    if (secondaryTileset == &gTileset_Lavaridge
     && (metatileId == 0x218 || metatileId == 0x21A || metatileId == 0x3B8 || metatileId == 0x203))
        return 2; /* tree_small_trunk_volcan.png at 64,32 */
    /* Mt Chimney's ashen small tree: on the soil (2CC) and inside its wood,
     * where the next crown overlaps the trunk (2CD, the General's 0C6) */
    if (secondaryTileset == &gTileset_Lavaridge && (metatileId == 0x2CC || metatileId == 0x2CD))
        return TRUNK_ASH; /* tree_small_trunk_ash.png at 112,128 */
    /* Ever Grande's small tree on its own grass (222), at a wood's edge */
    if (secondaryTileset == &gTileset_EverGrande && metatileId == 0x26A)
        return TRUNK_EVERGRANDE; /* tree_small_trunk_evergrande.png at 112,144 */
    return -1;
}

/*
 * Jagged Pass's large trees: the General's large tree drawn by Lavaridge's
 * tileset on its soil, green and ashen, both rows parts as the General's
 * are. Upper row alone, in a wood and in front of the rock; lower row alone,
 * in a wood and under the next tree's leaves (2B6-2B7, 2BE-2BF; 2D6-2D7).
 * 0-3 as VoxelTree_Part, -1 for any other; ashen or green in `ash`.
 */
static int LavaridgeLargePart(const void *secondaryTileset, int metatileId, bool *ash)
{
    int part = -1;
    bool ashen = true;

    if (secondaryTileset != &gTileset_Lavaridge)
        return -1;
    switch (metatileId)
    {
    case 0x2C0: case 0x2C2: case 0x2CE: part = 0; break;
    case 0x2C1: case 0x2C3: case 0x2CF: part = 1; break;
    case 0x2C8: case 0x2CA: case 0x2B6: case 0x2BF: part = 2; break;
    case 0x2C9: case 0x2CB: case 0x2B7: case 0x2BE: part = 3; break;
    case 0x2D8: case 0x2DA: case 0x2E4: part = 0; ashen = false; break;
    case 0x2D9: case 0x2DB: case 0x2E5: part = 1; ashen = false; break;
    case 0x2E0: case 0x2E2: case 0x2D6: part = 2; ashen = false; break;
    case 0x2E1: case 0x2E3: case 0x2D7: part = 3; ashen = false; break;
    }
    if (ash != NULL)
        *ash = ashen;
    return part;
}

/*
 * A cell of a large round tree's trunk row, 3x3: Mossdeep's (312-314) and
 * Birth Island's (Dewford's 338-33A). Its slice of the crown, in texels from
 * the art's left edge: 0, 16 or 32, and for Birth Island's trees drawn half
 * a cell over, four cells each, -8, 8, 24 and 40 (33B or 33F, 33C, 33D, 33E
 * or 350): the cells at either end hold half a column. HUGE_NONE for any
 * other cell; the art in `art`.
 */
#define HUGE_NONE (-100)
enum { HUGE_MOSSDEEP, HUGE_BIRTH };

static int HugeSlice(const void *secondaryTileset, int metatileId, int *art)
{
    int slice = HUGE_NONE, kind = HUGE_MOSSDEEP;

    if (secondaryTileset == &gTileset_Mossdeep && metatileId >= 0x312 && metatileId <= 0x314)
        slice = (metatileId - 0x312) * 16;
    else if (secondaryTileset == &gTileset_Dewford)
    {
        kind = HUGE_BIRTH;
        switch (metatileId)
        {
        case 0x338: case 0x339: case 0x33A: slice = (metatileId - 0x338) * 16; break;
        case 0x33B: case 0x33F: slice = -8; break;
        case 0x33C: slice = 8; break;
        case 0x33D: slice = 24; break;
        case 0x33E: case 0x350: slice = 40; break;
        }
    }
    if (art != NULL)
        *art = kind;
    return slice;
}

/* The secret base's shrub of Route 119 and 120 (Fortree's): its row, left
 * end (270), middle (271, also twice) and right end (272), and the middle
 * opened (278, set by secret_base.c). 0-2 for its column of the art, 3 the
 * opened middle; -1 for any other. Each cell stands as a small tree, its
 * own column of the shrub a card two cells long. */
static int ShrubColumn(const void *secondaryTileset, int metatileId)
{
    if (secondaryTileset != &gTileset_Fortree)
        return -1;
    switch (metatileId)
    {
    case 0x270: return 0;
    case 0x271: return 1;
    case 0x272: return 2;
    case 0x278: return 3;
    default: return -1;
    }
}

/*
 * The 2x2 trees a secondary tileset draws with its own art: Mossdeep's round
 * tree (on grass and in the shallows) and the leaning tree of Route 113,
 * Fallarbor and Route 114 (on its brown soil and on the ash). Only the trunk
 * row is a tree part: its cell lays the trunk's ground and carries the crown,
 * the row above added over whatever stands there (EmitMissingRow), as the
 * crown row's own cells are their plain ground (VoxelTree_GroundMetatile).
 * In a wood the trees are staggered and a trunk's cell also holds the next
 * tree's crown top: it is that trunk. 2 for the left half, 3 the right; the
 * kind of ground in `ground`.
 */
enum { OWN_GRASS, OWN_SHALLOWS, OWN_SOIL, OWN_ASH, OWN_SAND };

static int OwnLargePart(const void *secondaryTileset, int metatileId, int *ground)
{
    int part = -1, kind = -1;

    if (secondaryTileset == &gTileset_Mossdeep)
        switch (metatileId)
        {
        /* on grass: alone (322-323, 326-327 unused) and in a wood (355-356) */
        case 0x322: case 0x326: case 0x355: part = 2; kind = OWN_GRASS; break;
        case 0x323: case 0x327: case 0x356: part = 3; kind = OWN_GRASS; break;
        /* in the shallows: alone (2F8-2F9) and in a wood (324-325) */
        case 0x2F8: case 0x324: part = 2; kind = OWN_SHALLOWS; break;
        case 0x2F9: case 0x325: part = 3; kind = OWN_SHALLOWS; break;
        /* on the sand (310-311) */
        case 0x310: part = 2; kind = OWN_SAND; break;
        case 0x311: part = 3; kind = OWN_SAND; break;
        }
    else if (secondaryTileset == &gTileset_Fallarbor)
        switch (metatileId)
        {
        /* on the brown soil: alone (20E-20F), in a wood (26B-26C,
         * 273-274) and on the soil's orange rim (2CA-2CB, 2CE-2CF) */
        case 0x20E: case 0x26C: case 0x273: case 0x2CA: case 0x2CF: part = 2; kind = OWN_SOIL; break;
        case 0x20F: case 0x26B: case 0x274: case 0x2CB: case 0x2CE: part = 3; kind = OWN_SOIL; break;
        /* on the ash: alone (20C-20D) and in a wood (26D-26E, 275-276) */
        case 0x20C: case 0x26E: case 0x275: part = 2; kind = OWN_ASH; break;
        case 0x20D: case 0x26D: case 0x276: part = 3; kind = OWN_ASH; break;
        }
    if (ground != NULL)
        *ground = kind;
    return part;
}

/* The plain ground under such a tree's cell: the tile its lower layer is.
 * -1 for any other. */
static int OwnLargeGround(const void *secondaryTileset, int metatileId)
{
    if (secondaryTileset == &gTileset_Mossdeep)
        switch (metatileId)
        {
        case 0x2F0: case 0x2F1: case 0x2F8: case 0x2F9: case 0x324: case 0x325:
            return 0x19E; /* the shallows, animated */
        case 0x31A: case 0x31B: return 0x001; /* grass */
        case 0x31C: case 0x31D: return 0x07C; /* the cliff's face */
        case 0x31E: case 0x31F: return 0x002; /* grass at a ledge */
        case 0x308: case 0x309: return 0x121; /* sand */
        /* the large round tree's upper rows: over grass, the sea, a
         * ledge's edge and the cliff's top corners */
        case 0x302: case 0x303: case 0x304: case 0x30A: case 0x30B: case 0x30C: return 0x001;
        case 0x2F2: case 0x2F3: case 0x2F4: return 0x170;
        case 0x2FB: case 0x301: case 0x305: return 0x002;
        case 0x2FA: return 0x0D3;
        case 0x2FC: return 0x0D4;
        }
    else if (secondaryTileset == &gTileset_Dewford)
        switch (metatileId)
        {
        /* Birth Island's large round trees' upper rows: over the sea, a
         * ledge's edge, grass and the lighter grass's corners */
        case 0x328: case 0x329: case 0x32A: return 0x170;
        case 0x330: case 0x331: case 0x332: return 0x002;
        case 0x32B: case 0x32C: case 0x32D: case 0x340:
        case 0x333: case 0x334: case 0x335: case 0x348: return 0x001;
        case 0x32E: return 0x1D0;
        case 0x32F: return 0x1D2;
        case 0x336: return 0x1E0;
        case 0x337: return 0x1E2;
        }
    else if (secondaryTileset == &gTileset_Fallarbor)
        switch (metatileId)
        {
        case 0x204: case 0x205: return 0x218; /* ash */
        case 0x206: case 0x207: return 0x279; /* brown soil */
        case 0x214: case 0x215: return 0x271; /* the soil's orange rim */
        case 0x2C2: case 0x2C3: return 0x269; /* the brick rock */
        case 0x2CC: case 0x2CD: return 0x170; /* water */
        }
    return -1;
}

bool VoxelTree_LaysGround(const void *secondaryTileset, int metatileId)
{
    int ground;

    /* in the shallows the ground pass lays the animated water itself */
    return !(metatileId >= SECONDARY_ID && OwnLargePart(secondaryTileset, metatileId, &ground) >= 0
             && ground == OWN_SHALLOWS);
}

int VoxelTree_Part(const void *secondaryTileset, int metatileId)
{
    if (metatileId >= SECONDARY_ID)
    {
        int part = OwnLargePart(secondaryTileset, metatileId, NULL);

        if (part >= 0)
            return part;
        part = LavaridgeLargePart(secondaryTileset, metatileId, NULL);
        if (part >= 0)
            return part;
        if (HugeSlice(secondaryTileset, metatileId, NULL) != HUGE_NONE)
            return VOXEL_TREE_HUGE;
        if (ShrubColumn(secondaryTileset, metatileId) >= 0)
            return VOXEL_TREE_SMALL;
        /* Dewford's small tree: the trunk on the sand (23A), and inside the
         * wood (243), where the next crown overlaps it. */
        if (secondaryTileset == &gTileset_Dewford
         && (metatileId == 0x23A || metatileId == 0x243))
            return VOXEL_TREE_SMALL;
        /* The General's small tree drawn over another ground: Fortree's
         * jungle floor, Route 111's pale grass, Route 112's volcanic soil. */
        if (SmallTrunkGround(secondaryTileset, metatileId) >= 0)
            return VOXEL_TREE_SMALL;
        /* Fortree's long grass at a patch's south edge, over another ground */
        if (secondaryTileset == &gTileset_Fortree
         && (metatileId == 0x208 || (metatileId >= 0x281 && metatileId <= 0x283)))
            return VOXEL_TREE_GRASS;
        return -1;
    }
    switch (metatileId)
    {
    /* The secret base's tree: its upper row, and the lower closed (026-027)
     * or opened (036-037, set by secret_base.c). */
    case 0x01E: return 0;
    case 0x01F: return 1;
    case 0x026: case 0x036: return 2;
    case 0x027: case 0x037: return 3;
    case 0x1D4: case 0x1D6: return 0; /* upper left, including forest edge */
    case 0x1D5: case 0x1D7: return 1;
    case 0x1DC: case 0x1DE: case 0x1E4: case 0x1E6: return 2;
    case 0x1DD: case 0x1DF: case 0x1E5: case 0x1E7: return 3;
    /* A large tree's lower row under a small tree's canopy top. */
    case 0x1EC: return 2;
    case 0x1ED: return 3;
    /* A lower row under the canopy top of a tree one column to the side, as
     * in staggered woods: 1F3 is the left half, 1F2 the right. */
    case 0x1F3: return 2;
    case 0x1F2: return 3;
    /* An upper row in front of a fence or rock (the Safari Zone's). */
    case 0x1FC: return 0;
    case 0x1FD: return 1;
    /* Small trees: the edge of a wood, and inside it where the next crown
     * overlaps the trunk. 1F4-1F5 also carry a neighbour's leaves. */
    case 0x016: case 0x017: case 0x0C6: case 0x0C7:
    case 0x1F4: case 0x1F5: return VOXEL_TREE_SMALL;
    case 0x015: return VOXEL_TREE_GRASS; /* long grass */
    default: return -1;
    }
}

/* Tall grass, and the ground it grows on. */
static const struct
{
    const void *secondaryTileset; /* NULL: the General's own */
    uint16_t metatile, floor;
} kTufts[VOXEL_TUFT_COUNT] = {
    { NULL, VOXEL_TUFT_SHAPE, VOXEL_TUFT_SHAPE_FLOOR },
    { &gTileset_Lavaridge, 0x206, 0x271 }, /* Jagged Pass: on its soil */
    /* the ash-covered grass (MB_ASHGRASS), drawn as the General's tufts:
     * Route 113's on its ash, Jagged Pass's on its soil */
    { &gTileset_Fallarbor, 0x20A, 0x218 },
    { &gTileset_Lavaridge, 0x207, 0x271 },
};

int VoxelTree_Tuft(const void *secondaryTileset, int metatileId, int *floor)
{
    for (int i = 0; i < VOXEL_TUFT_COUNT; ++i)
        if (kTufts[i].metatile == metatileId
         && (kTufts[i].secondaryTileset == NULL || kTufts[i].secondaryTileset == secondaryTileset))
        {
            if (floor != NULL)
                *floor = kTufts[i].floor;
            return i;
        }
    return -1;
}

bool VoxelTree_TuftSource(unsigned i, const void **secondaryTileset, unsigned *metatile,
                          unsigned *floor)
{
    if (i >= VOXEL_TUFT_COUNT)
        return false;
    *secondaryTileset = kTufts[i].secondaryTileset;
    *metatile = kTufts[i].metatile;
    *floor = kTufts[i].floor;
    return true;
}

int VoxelTree_GroundMetatile(const void *secondaryTileset, int metatileId)
{
    if (metatileId >= SECONDARY_ID)
    {
        int own = OwnLargeGround(secondaryTileset, metatileId);

        if (own >= 0)
            return own;
        /* Dewford's crown top over the sand. */
        if (secondaryTileset == &gTileset_Dewford && metatileId == 0x239)
            return 0x124;
        /* A secondary tileset's own small crown top over its ground, north
         * of a trunk, on the maps the relief does not clear it on (its
         * CANOPY record): the ground the crown is drawn over. */
        if ((secondaryTileset == &gTileset_Rustboro && metatileId == 0x2C0)
         || (secondaryTileset == &gTileset_Lilycove && metatileId == 0x277))
            return 0x079; /* rock (Southern Island, Route 123) */
        /* Route 112's crowns over its dark rock, where no slope of the
         * relief draws the rock instead */
        if (secondaryTileset == &gTileset_Lavaridge && (metatileId == 0x211 || metatileId == 0x20B))
            return metatileId == 0x211 ? 0x079 : 0x07D;
        /* Jagged Pass and Mt Chimney: the tips of a large crown, and the
         * ashen small crown's top, over the cell north of the tree (its
         * soil, the rock's edge or the rock's foot) */
        if (secondaryTileset == &gTileset_Lavaridge)
            switch (metatileId)
            {
            case 0x2D0: case 0x2D1: case 0x2DE: case 0x2DF: case 0x2C4: return 0x271;
            case 0x2D2: case 0x2D3: case 0x31A: case 0x31B: return 0x274;
            case 0x2D4: case 0x2E6: case 0x2C5: return 0x278;
            case 0x2D5: case 0x2E7: case 0x2C7: return 0x27A;
            case 0x2DC: case 0x2DD: case 0x2C6: return 0x279;
            }
        if (secondaryTileset == &gTileset_BattleFrontierOutsideWest && metatileId == 0x3F8)
            return 0x204;
        if (secondaryTileset == &gTileset_Mauville && metatileId == 0x2C1)
            return 0x205; /* Verdanturf's grass */
        if (secondaryTileset == &gTileset_EverGrande && metatileId == 0x262)
            return 0x222;
        if (secondaryTileset == &gTileset_Fortree && (metatileId == 0x316 || metatileId == 0x317))
            return 0x001; /* grass (Faraway Island) */
        /* Fortree's canopy over the next row's trunks (its crowns' tops,
         * as 00E-00F are the General's), and the cells under a palm's
         * crown and trunk (the palm stands as a model of its own) */
        if (secondaryTileset == &gTileset_Fortree
         && (metatileId == 0x244
             || (metatileId >= 0x248 && metatileId <= 0x24A)
             || (metatileId >= 0x250 && metatileId <= 0x252)
             || metatileId == 0x241 || metatileId == 0x25C || metatileId == 0x273))
            return 0x001;
        /* the secret base shrub's top, over grass and over the wood behind
         * it (the next crowns' tops, as 00E-00F are the General's) */
        if (secondaryTileset == &gTileset_Fortree
         && ((metatileId >= 0x279 && metatileId <= 0x27B)
             || metatileId == 0x2D7 || metatileId == 0x2DF || metatileId == 0x2E7))
            return 0x001;
        /* the crown's top over the path (the General's 00E-00F on it) */
        if (secondaryTileset == &gTileset_Fortree && (metatileId == 0x24B || metatileId == 0x24C))
            return 0x261;
        return metatileId;
    }
    switch (metatileId)
    {
    case 0x1C6: case 0x1C7: return 0x00D; /* tall grass without canopy */
    case 0x1CE: case 0x1CF: return 0x001; /* ordinary grass */
    /* A small tree's canopy top, over whatever it stood in front of. The
     * fence feet under 040 have no metatile of their own: grass. */
    case 0x00E: case 0x00F: case 0x040: return 0x001;
    case 0x01D: return 0x002; /* ledge edge */
    case 0x025: return 0x00D; /* tall grass */
    case 0x02D: return 0x0A1; /* reflective water */
    case 0x035: case 0x193: return 0x170; /* calm water */
    case 0x0CE: return 0x091; /* rock wall, sand base */
    default: return metatileId;
    }
}

/*
 * The trunk's ground. Where the cell's relief is level, one plate at its
 * height. On a piece of slope one level tall (a band, a face, a corner: a
 * wood on a mountain's rock, Route 112's trees on the crags' bands) the
 * relief itself, the trunk's drawing laid on it: a plate at the centre's
 * height stood off the slope round it, half a level over its foot and
 * under its top, the void seen either side. The tree stands at the
 * centre's height either way. Anything taller is still a plate (Route
 * 120's wood, its cells rising two levels along their south edge: drawn,
 * more of the void showed past them). Past the last map, no relief.
 */
static bool OneLevelSlope(const int16_t *g)
{
    int lo, hi;

    if (g == NULL)
        return false;
    lo = hi = g[0];
    for (unsigned i = 1; i < VOXEL_RELIEF_SIDE * VOXEL_RELIEF_SIDE; ++i)
    {
        lo = g[i] < lo ? g[i] : lo;
        hi = g[i] > hi ? g[i] : hi;
    }
    return hi - lo == 16;
}

static void EmitGround(VoxelBuilder *builder, const VoxelMapInstance *inst, int x, int y,
                       float u0, float v0, float u1, float v1)
{
    float lift = builder->lift, shift = builder->shift;

    /* on a mountain's rock the ground pass lays the rock (EmitTreeStep) */
    if (inst != NULL && VoxelMesh_TreeOnRock(inst, x, y))
        return;
    if (inst == NULL || !OneLevelSlope(VoxelRelief_Cell(inst, x, y)))
    {
        VoxelMesh_Top(builder, (float)x, (float)y, 0.0f, 0.0f, u0, v0, u1, v1, 1.0f);
        return;
    }
    builder->lift = 0.0f;
    builder->shift = 0.0f;
    VoxelMesh_ReliefGround(builder, inst, x, y, u0, v0, u1, v1);
    builder->lift = lift;
    builder->shift = shift;
}

/* The small crown is 16:32: width 1, length 2 tiles, at the same 50 degrees
 * and sunk the same way as the large one, standing on its one-cell trunk.
 * Dewford's own small tree has its art at 64,0, the General one at 32,32;
 * a trunk on a secondary tileset's ground keeps the General's crown.
 * Long grass is drawn the same: its tuft (16:32 at 80,32) leant back over
 * its floor (96,32), every cell of a patch alike. The tuft of the cell south
 * of a walker stands in front of it up to its shoulders, as the GBA's grass
 * covers all but its head. */
static VoxelTreeCard *sCards, *sNoted;
static unsigned sCardCapacity, sCardCount;

void VoxelTree_NoteCards(VoxelTreeCard *cards, unsigned capacity)
{
    if (cards != NULL)
    {
        sNoted = cards;
        sCardCount = 0;
    }
    sCards = cards;
    sCardCapacity = cards != NULL ? capacity : 0;
}

unsigned VoxelTree_CardsNoted(void)
{
    return sNoted != NULL ? sCardCount : 0;
}

const VoxelTreeCard *VoxelTree_NotedCards(void)
{
    return sNoted;
}

void VoxelTree_EmitNotedCards(VoxelBuilder *builder)
{
    float lift = builder->lift, shift = builder->shift, base = builder->base;
    const bool slope = builder->slope;

    /* a crown stands upright: noted at the lift and base it stood at, moved
     * north with the ground under it (VoxelBuilder_StretchZ), never leant */
    builder->slope = false;
    for (unsigned k = 0; sNoted != NULL && k < sCardCount; ++k)
    {
        const VoxelTreeCard *card = &sNoted[k];

        builder->lift = card->lift;
        builder->shift = card->shift;
        builder->base = card->base;
        builder->rounded = true;
        VoxelBuilder_Quad(builder, &card->raw[0], &card->raw[1], &card->raw[2], &card->raw[3]);
        builder->rounded = false;
    }
    builder->lift = lift;
    builder->shift = shift;
    builder->base = base;
    builder->slope = slope;
}

/* A crown card, a b c d: noted (and emitted later, VoxelTree_EmitNotedCards)
 * where VoxelBuilder_Tri will write it, or emitted now. */
static void CrownCard(VoxelBuilder *builder, const VoxelVertex *a, const VoxelVertex *b,
                      const VoxelVertex *c, const VoxelVertex *d, float footX, float footY, float footZ)
{
    const VoxelVertex foot = {footX, footY, footZ, 0.0f, 0.0f, 0.0f};
    const VoxelVertex *in[5] = {a, b, c, d, &foot};
    VoxelTreeCard *card;

    if (sCards == NULL || sCardCount >= sCardCapacity)
    {
        builder->rounded = true;
        VoxelBuilder_Quad(builder, a, b, c, d);
        builder->rounded = false;
        return;
    }
    card = &sCards[sCardCount++];
    card->raw[0] = *a;
    card->raw[1] = *b;
    card->raw[2] = *c;
    card->raw[3] = *d;
    card->lift = builder->lift;
    card->shift = builder->shift;
    card->base = builder->base;
    for (int i = 0; i < 5; ++i)
    {
        VoxelVertex *out = i < 4 ? &card->corner[i] : &card->foot;

        *out = *in[i];
        out->x -= builder->originX;
        out->y += builder->lift + builder->base;
        out->z = VoxelBuilder_StretchZ(builder, out->z + builder->shift) - builder->originZ;
    }
}

static void EmitSmallCell(VoxelBuilder *builder, const VoxelMapInstance *inst, int x, int y,
                          const void *secondaryTileset, int metatileId, int part, bool rock)
{
    static const uint8_t kTrunks[][2] = {
        [TRUNK_JUNGLE] = { 48, 48 }, [TRUNK_GRASS_ROAD] = { 80, 16 }, [TRUNK_VOLCAN] = { 64, 32 },
        [TRUNK_GENERAL] = { 48, 32 }, [TRUNK_ACCESS] = { 112, 32 }, [TRUNK_ASH] = { 112, 128 },
        [TRUNK_EVERGRANDE] = { 112, 144 },
    };
    bool grass = part == VOXEL_TREE_GRASS;
    int ground = grass ? -1 : SmallTrunkGround(secondaryTileset, metatileId);
    bool dewford = !grass && metatileId >= SECONDARY_ID && ground < 0;
    bool ash = ground == TRUNK_ASH; /* its own crown, tree_small_crown_ash.png */
    /* the shrub: shrub_crown.png at 0,224 (shrub_crown_open.png at 48,224)
     * on shrub_floor.png at 64,112, the opened middle on the middle's */
    int shrub = grass ? -1 : ShrubColumn(secondaryTileset, metatileId);
    int cx = grass ? 80 : dewford ? 64 : ash ? 96 : 32, cy = dewford ? 0 : ash ? 128 : 32;
    int tx = ground >= 0 ? kTrunks[ground][0] : cx + 16, ty = ground >= 0 ? kTrunks[ground][1] : cy;

    if (shrub >= 0)
    {
        dewford = false;
        cx = shrub * 16;
        cy = 224;
        tx = 64 + (shrub == 3 ? 1 : shrub) * 16;
        ty = 112;
    }
    float wx = (float)x, wz = (float)y;
    /* Against a mountain's face (its rock right behind the crown's cell,
     * Route 110's cave) or under higher ground right behind the trunk (a
     * terrace's edge) the crown stands up steeper, its top at the trunk
     * cell's back edge: leant back at 50 degrees it ran into the rock and
     * came out of it wherever the rock falls away, a corner's slope, and
     * the higher ground's top cut it across. */
    const float rise = 1.532089f, run = rock ? 0.8f : 1.285575f;
    const float baseHeight = -0.10f;
    /* 0.15 further forward than half the large tree's: any less and the
     * leaves stand through the ground behind the trunk. Dewford's another
     * 0.15, so its crown stands over the shadow drawn on its sand. */
    float baseZ = wz + (dewford ? 0.975f : shrub >= 0 ? 0.95f : 0.825f);

    EmitGround(builder, inst, x, y, TEX_U(tx), TEX_V(ty), TEX_U(tx + 16), TEX_V(ty + 16));
    {
        VoxelVertex card[4] = {
            {wx,        baseHeight + rise, baseZ - run, TEX_U(cx),      TEX_V(cy),      1.0f},
            {wx + 1.0f, baseHeight + rise, baseZ - run, TEX_U(cx + 16), TEX_V(cy),      1.0f},
            {wx + 1.0f, baseHeight,        baseZ,       TEX_U(cx + 16), TEX_V(cy + 32), 1.0f},
            {wx,        baseHeight,        baseZ,       TEX_U(cx),      TEX_V(cy + 32), 1.0f},
        };

        if (grass)
        {
            builder->rounded = true;
            VoxelBuilder_Quad(builder, &card[0], &card[1], &card[2], &card[3]);
            builder->rounded = false;
        }
        else
            CrownCard(builder, &card[0], &card[1], &card[2], &card[3], wx + 0.5f, baseHeight, baseZ);
    }
}

/* A 2x2 tree's art: its crown (rows of `rowPx` texels), its trunk's ground,
 * and how far into the trunk row the crown's foot stands (`foot`, cells
 * from its north edge): on its trunk's shadow. The General's large tree,
 * and the secret base's, closed or open: their upper rows are the same
 * drawing. The secret base's shadow is drawn further south and its crown
 * has no margin under the trunk: at the large tree's foot it stood on the
 * shadow's north rim, the tree floating over the ground. */
typedef struct
{
    uint8_t crownX, crownY, rowPx, groundX, groundY;
    float foot;
    /* the ground is a transparent decal over the water the ground pass
     * lays (VoxelTree_LaysGround), not an opaque plate */
    bool decal;
} LargeArt;

static const LargeArt kLargeTree = { 0, 0, 18, 32, 0, 0.35f, false };
static const LargeArt kBaseTree = { 0, 64, 16, 96, 0, 0.66f, false };
static const LargeArt kBaseTreeOpen = { 32, 64, 16, 96, 0, 0.66f, false };
/* Jagged Pass's large trees: the General's crown on the soil's own trunk
 * (tree_trunk_soil.png at 64,128), and the ashen tree (its crown at 0,128,
 * tree_trunk_ash.png at 32,128) */
static const LargeArt kSoilTree = { 0, 0, 18, 64, 128, 0.35f, false };
static const LargeArt kAshTree = { 0, 128, 18, 32, 128, 0.35f, false };
/* A secondary tileset's own 2x2 trees: a 32x32 crown, trunk included, and
 * only the trunk row's ground (32x16); groundY is 16 texels above it, as the
 * trunk row is row 1. The foot stands the trunk's drawn foot on the middle
 * of its shadow. */
static const LargeArt kOwnTrees[] = {
    [OWN_GRASS] = { 64, 64, 16, 64, 80, 1.15f, false },    /* tree_base_mossdeep.png at 64,96 */
    [OWN_SHALLOWS] = { 64, 64, 16, 96, 80, 0.95f, true },  /* tree_base_water_mossdeep.png at 96,96 */
    [OWN_SOIL] = { 96, 64, 16, 0, 80, 1.00f, false },      /* tree_north_base_rock.png at 0,96 */
    [OWN_ASH] = { 96, 64, 16, 32, 80, 1.00f, false },      /* tree_north_base_ash.png at 32,96 */
    [OWN_SAND] = { 64, 64, 16, 48, 176, 0.95f, false },    /* tree_base_sand_mossdeep.png at 48,192 */
};

static const LargeArt *LargeArtOf(const void *secondaryTileset, int metatileId)
{
    int ground;

    if (metatileId >= SECONDARY_ID && OwnLargePart(secondaryTileset, metatileId, &ground) >= 0)
        return &kOwnTrees[ground];
    {
        bool ash;

        if (LavaridgeLargePart(secondaryTileset, metatileId, &ash) >= 0)
            return ash ? &kAshTree : &kSoilTree;
    }
    switch (metatileId)
    {
    case 0x01E: case 0x01F: case 0x026: case 0x027: return &kBaseTree;
    case 0x036: case 0x037: return &kBaseTreeOpen;
    default: return &kLargeTree;
    }
}

/* One row of a large crown: the card that stands over the cell (x, y) as
 * the half of row `row`, column `col`, of a tree whose trunk row is
 * y - row + 1. */
static void EmitCrownCard(VoxelBuilder *builder, const LargeArt *art, int x, int y, int col, int row,
                          bool steep)
{
    float wx = (float)x, wz = (float)y;
    float u0 = (art->crownX + col * 16.0f) / VOXEL_TREE_TEXTURE_DIM;
    float u1 = u0 + 16.0f / VOXEL_TREE_TEXTURE_DIM;
    float v0 = 1.0f - (art->crownY + row * (float)art->rowPx) / VOXEL_TREE_TEXTURE_HEIGHT;
    float v1 = v0 - (float)art->rowPx / VOXEL_TREE_TEXTURE_HEIGHT;
    /* The crown keeps its aspect ratio: width 2, length 2.25 tiles for the
     * large tree's 32:36, 2 for the secret base's 32:32. sin/cos(50
     * degrees), fixed in the world rather than camera billboarding.
     * Lower the transparent bottom margin into the ground so the visible
     * leaves overlap the trunk instead of exposing a horizontal cut. */
    const float length = art->rowPx / 8.0f;
    /* Against rock or higher ground behind the trunk, a tileset's own
     * tree stands up steeper as the small one does (EmitSmallCell): leant
     * back, its upper row ran into the rock. */
    const float rise = 0.766044f * length, run = (steep ? 0.4f : 0.642788f) * length;
    const float baseHeight = -0.10f;
    float baseZ = wz - row + 1.0f + art->foot;
    float top = 1.0f - row * 0.5f, bottom = top - 0.5f;

    /* A crown card: lit as the rounded crown it stands for. */
    VoxelVertex card[4] = {
        {wx,        baseHeight + top * rise,    baseZ - top * run,    u0, v0, 1.0f},
        {wx + 1.0f, baseHeight + top * rise,    baseZ - top * run,    u1, v0, 1.0f},
        {wx + 1.0f, baseHeight + bottom * rise, baseZ - bottom * run, u1, v1, 1.0f},
        {wx,        baseHeight + bottom * rise, baseZ - bottom * run, u0, v1, 1.0f},
    };

    /* the tree's foot: its middle, two cells across, on the trunk row */
    CrownCard(builder, &card[0], &card[1], &card[2], &card[3], wx - col + 1.0f, baseHeight, baseZ);
}

/*
 * A large round tree, 3x3 (HugeSlice): its trunk row's cell lays its slice
 * of the trunk row's ground and carries its column of the whole crown
 * (trunk included), up to 16x48 texels, three cells long at the 2x2 crowns'
 * 50 degrees, steeper against rock. Mossdeep's: tree_crown_mossdeep_large.png
 * at 0,176 on tree_base_mossdeep_large.png at 48,176; Birth Island's:
 * tree_crown_birth_large.png at 80,192 on tree_base_birth_large.png at
 * 0,112, the trunk row's ground with 8 texels of its grass either side, for
 * the trees half a cell over. A slice past the crown's edge (-8, 40) is half
 * a column, standing on its half of the cell. The rows above are their plain
 * ground (OwnLargeGround). Its foot stands 0.75 into the trunk row, the
 * trunk's drawn foot on the middle of its shadow.
 */
/* rows: the crown's drawn rows, down to its trunk's foot (Birth Island's
 * ends 4 texels above its art's bottom); the card ends there, so every
 * trunk stands on its shadow */
static const struct { uint8_t crownX, crownY, groundX, groundY, margin, rows; } kHugeArt[] = {
    [HUGE_MOSSDEEP] = { 0, 176, 48, 176, 0, 48 },
    [HUGE_BIRTH] = { 80, 192, 0, 112, 8, 44 },
};

static void EmitHugeCell(VoxelBuilder *builder, const VoxelMapInstance *inst, int x, int y, int slice,
                         int kind, bool rock)
{
    float wx = (float)x, wz = (float)y;
    const float length = 3.0f * (float)kHugeArt[kind].rows / 48.0f;
    const float rise = 0.766044f * length, run = (rock ? 0.4f : 0.642788f) * length;
    /* its foot well inside the trunk row: at the 2x2 trees' 1.15 it stood
     * south of its shadow. Not sunk: its roots reach the art's last row,
     * with no clear margin to lose in the ground. */
    const float baseHeight = 0.0f;
    float baseZ = wz + 0.75f;
    int c0 = slice < 0 ? 0 : slice, c1 = slice + 16 > 48 ? 48 : slice + 16;
    float x0 = wx + (float)(c0 - slice) / 16.0f, x1 = wx + (float)(c1 - slice) / 16.0f;
    float u0 = TEX_U(kHugeArt[kind].crownX + c0), u1 = TEX_U(kHugeArt[kind].crownX + c1);
    float v0 = TEX_V(kHugeArt[kind].crownY), v1 = TEX_V(kHugeArt[kind].crownY + kHugeArt[kind].rows);
    int gx = kHugeArt[kind].groundX + kHugeArt[kind].margin + slice;

    EmitGround(builder, inst, x, y, TEX_U(gx), TEX_V(kHugeArt[kind].groundY), TEX_U(gx + 16),
               TEX_V(kHugeArt[kind].groundY + 16));
    {
        VoxelVertex card[4] = {
            {x0, baseHeight + rise, baseZ - run, u0, v0, 1.0f},
            {x1, baseHeight + rise, baseZ - run, u1, v0, 1.0f},
            {x1, baseHeight,        baseZ,       u1, v1, 1.0f},
            {x0, baseHeight,        baseZ,       u0, v1, 1.0f},
        };

        /* the tree's foot: its middle, 24 texels into the crown */
        CrownCard(builder, &card[0], &card[1], &card[2], &card[3], wx + (24.0f - (float)slice) / 16.0f,
                  baseHeight, baseZ);
    }
}

/* A secondary tileset's 2x2 tree: its own (OwnLargePart) or the General's
 * drawn by it (Jagged Pass's). Against rock it stands up steeper. */
static bool SecondaryLarge(const void *secondaryTileset, int metatileId)
{
    return metatileId >= SECONDARY_ID
        && (OwnLargePart(secondaryTileset, metatileId, NULL) >= 0
            || LavaridgeLargePart(secondaryTileset, metatileId, NULL) >= 0);
}

/* The crown stands at (crownLift, crownShift), its trunk's; the ground at the
 * builder's, the cell's own. */
static void EmitCell(VoxelBuilder *builder, const VoxelMapInstance *inst, const void *secondaryTileset,
                     int x, int y, int part, int metatileId, bool rock, float crownLift, float crownShift)
{
    const LargeArt *art = LargeArtOf(secondaryTileset, metatileId);
    int col = part & 1, row = part >> 1;
    float u0 = (art->groundX + col * 16.0f) / VOXEL_TREE_TEXTURE_DIM;
    float u1 = u0 + 16.0f / VOXEL_TREE_TEXTURE_DIM;
    float v0 = 1.0f - (art->groundY + row * 16.0f) / VOXEL_TREE_TEXTURE_HEIGHT;
    float v1 = v0 - 16.0f / VOXEL_TREE_TEXTURE_HEIGHT;

    if (part == VOXEL_TREE_SMALL || part == VOXEL_TREE_GRASS)
    {
        EmitSmallCell(builder, inst, x, y, secondaryTileset, metatileId, part, rock);
        return;
    }
    if (part == VOXEL_TREE_HUGE)
    {
        int kind;
        int slice = HugeSlice(secondaryTileset, metatileId, &kind);

        EmitHugeCell(builder, inst, x, y, slice, kind, rock);
        return;
    }
    /* over the water: its roots and shadow just off the surface, where the
     * water shows through and keeps its animation */
    if (art->decal)
        VoxelMesh_Top(builder, (float)x, (float)y, 0.02f, 0.0f, u0, v0, u1, v1, 1.0f);
    else
        EmitGround(builder, inst, x, y, u0, v0, u1, v1);
    builder->lift = crownLift;
    builder->shift = crownShift;
    EmitCrownCard(builder, art, x, y, col, row, rock && SecondaryLarge(secondaryTileset, metatileId));
}

/* A tree part at a cell anywhere: this map's, the next map's (its own
 * tileset), or the repeated border's past the last map. */
int VoxelTree_PartAt(int x, int y)
{
    const VoxelMapInstance *at = VoxelWorld_GetInstanceAt(x, y);

    if (at == NULL)
    {
        at = VoxelWorld_Instance(0);
        return VoxelWorld_UsesTreeSprites(at)
             ? VoxelTree_Part(at->secondaryTileset, VoxelWorld_BorderMetatile(x, y)) : -1;
    }
    return VoxelWorld_UsesTreeSprites(at) ? VoxelTree_Part(at->secondaryTileset, VoxelWorld_GetMetatileId(x, y))
                                          : -1;
}

/*
 * The other row of a large tree whose half is drawn over by something else:
 * a hedge, a roof, a fence or a ledge of the secondary tileset, whose
 * metatile is not a tree part. The GBA draws the rest of the leaves in that
 * metatile's art; here its row of the crown is added over it, so the crown
 * is not cut in two. Its ground is left as it is. Only inside the map: across
 * its edge the neighbour's own cells answer.
 */
/*
 * A secondary tileset's own tree (OwnLargePart) never has its crown row's
 * cells as parts: its trunk always adds that row, across the map's edge too
 * (the next map's cell, or the border's, is another tree's or its ground),
 * and so does a trunk of the repeated border (inst NULL).
 */
static void EmitMissingRow(VoxelBuilder *builder, const VoxelMapInstance *inst, const void *secondaryTileset,
                           int x, int y, int part, int metatileId, bool rock)
{
    int row = part >> 1;
    int other = row == 0 ? y + 1 : y - 1;
    bool own = metatileId >= SECONDARY_ID && OwnLargePart(secondaryTileset, metatileId, NULL) >= 0;

    if (part == VOXEL_TREE_SMALL || part == VOXEL_TREE_GRASS || part == VOXEL_TREE_HUGE)
        return;
    if (own)
    {
        if (VoxelTree_PartAt(x, other) == (part ^ 2))
            return;
    }
    else
    {
        if (inst == NULL || other < inst->originY || other >= inst->originY + inst->height)
            return;
        if (VoxelTree_Part(inst->secondaryTileset, VoxelWorld_GetMetatileId(x, other)) == (part ^ 2))
            return;
    }
    EmitCrownCard(builder, LargeArtOf(secondaryTileset, metatileId), x, other, part & 1, row ^ 1,
                  rock && SecondaryLarge(secondaryTileset, metatileId));
}

/*
 * Does a tree whose trunk is at (x, y) stand against rock: a mountain's rock
 * behind the crown's cell, or ground higher than the trunk's right behind it
 * (the next terrace up, the next row of a wood climbing one: Route 112, 119),
 * or a 2x2 crown row standing on the rock itself (Fallarbor's brick by its
 * Pokemon Center)? Leant back, its crown ran into it.
 */
static bool AgainstRock(const VoxelMapInstance *inst, int x, int y, float lift)
{
    unsigned behind = VoxelRegions_RoleAt((unsigned)inst->layoutId, x - inst->originX, y - 2 - inst->originY);
    unsigned over = VoxelRegions_RoleAt((unsigned)inst->layoutId, x - inst->originX, y - 1 - inst->originY);
    int part = VoxelTree_Part(inst->secondaryTileset, VoxelWorld_GetMetatileId(x, y));
    bool large = part != VOXEL_TREE_SMALL && part != VOXEL_TREE_GRASS;

    if (part == VOXEL_TREE_HUGE)
    {
        /* a 3x3 crown leans back over three rows: the rock or the higher
         * ground right behind its top row, or under its rows */
        for (int dy = 1; dy <= 3; ++dy)
        {
            unsigned role = VoxelRegions_RoleAt((unsigned)inst->layoutId, x - inst->originX,
                                                y - dy - inst->originY);

            if (role == VOXEL_ROLE_CLIFF || role == VOXEL_ROLE_SHELF)
                return true;
            if (y - dy >= inst->originY && VoxelRelief_CellLift(inst, x, y - dy) > lift + 0.25f)
                return true;
        }
        return false;
    }
    if (behind == VOXEL_ROLE_CLIFF || behind == VOXEL_ROLE_SHELF)
        return true;
    if (large && (over == VOXEL_ROLE_CLIFF || over == VOXEL_ROLE_SHELF))
        return true;
    if (y - 1 >= inst->originY && VoxelRelief_CellLift(inst, x, y - 1) > lift + 0.25f)
        return true;
    /* a 2x2 crown leans back over two rows: the terrace over a cliff's
     * face north of its crown row (Mossdeep's woods under the cliffs) */
    return large && y - 2 >= inst->originY && VoxelRelief_CellLift(inst, x, y - 2) > lift + 0.25f;
}

void VoxelTree_EmitInstance(VoxelBuilder *builder, const VoxelMapInstance *inst,
                            int x0, int y0, int x1, int y1)
{
    if (!VoxelWorld_UsesTreeSprites(inst))
        return;
    if (x0 < inst->originX) x0 = inst->originX;
    if (y0 < inst->originY) y0 = inst->originY;
    if (x1 > inst->originX + inst->width) x1 = inst->originX + inst->width;
    if (y1 > inst->originY + inst->height) y1 = inst->originY + inst->height;
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x)
        {
            int metatileId = VoxelWorld_GetMetatileId(x, y);
            int part = VoxelTree_Part(inst->secondaryTileset, metatileId);
            if (part >= 0)
            {
                float lift = VoxelRelief_CellLift(inst, x, y);
                /* a secondary tileset's General-like tree has its upper row
                 * as a part too: it leans as its trunk row does */
                int ty = (part == 0 || part == 1) && SecondaryLarge(inst->secondaryTileset, metatileId)
                       && y + 1 < inst->originY + inst->height
                       && VoxelTree_Part(inst->secondaryTileset, VoxelWorld_GetMetatileId(x, y + 1)) == (part | 2)
                       ? y + 1 : y;
                float tyLift = ty == y ? lift : VoxelRelief_CellLift(inst, x, ty);
                bool rock = AgainstRock(inst, x, ty, tyLift);

                /* a 2x2 tree is one: both its columns stand alike, as
                 * either one's back is rock */
                if (part == VOXEL_TREE_HUGE)
                {
                    /* a 3x3 tree is one too: its columns alike (three, or
                     * four for one half a cell over) */
                    int slice = HugeSlice(inst->secondaryTileset, metatileId, NULL);
                    int left = x - (slice + 8) / 16, right = x + (47 - slice) / 16;

                    for (int other = left; other <= right; ++other)
                        if (other != x && other >= inst->originX && other < inst->originX + inst->width)
                            rock = rock || AgainstRock(inst, other, y, lift);
                }
                else if (part == 2 || part == 3 || ty != y)
                {
                    int other = (part & 1) == 0 ? x + 1 : x - 1;

                    if (other >= inst->originX && other < inst->originX + inst->width)
                        rock = rock || AgainstRock(inst, other, ty, tyLift);
                }
                builder->lift = lift;
                builder->shift = VoxelRelief_CellShift(inst, x, y);
                /* the upper row's crown at its trunk's lift, so a crown over
                 * a terrace's edge is not split between two levels */
                EmitCell(builder, inst, inst->secondaryTileset, x, y, part, metatileId, rock,
                         tyLift, VoxelRelief_CellShift(inst, x, ty));
                /* At the tree's own lift, so both rows meet. */
                EmitMissingRow(builder, inst, inst->secondaryTileset, x, y, part, metatileId, rock);
                builder->lift = 0.0f;
                builder->shift = 0.0f;
            }
        }
}

void VoxelTree_EmitBorder(VoxelBuilder *builder, int x0, int y0, int x1, int y1)
{
    const VoxelMapInstance *current = VoxelWorld_Instance(0);

    if (!VoxelWorld_UsesTreeSprites(current))
        return;
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x)
        {
            int metatileId, part;
            if (VoxelWorld_GetInstanceAt(x, y) != NULL)
                continue;
            metatileId = VoxelWorld_BorderMetatile(x, y);
            part = VoxelTree_Part(current->secondaryTileset, metatileId);
            if (part >= 0)
            {
                /* at its map edge's level (VoxelMesh_BorderLevel) */
                float level, shift;

                VoxelMesh_BorderLevel(x, y, &level, &shift);
                builder->lift = level;
                builder->shift = shift;
                EmitCell(builder, NULL, current->secondaryTileset, x, y, part, metatileId, false, level, shift);
                EmitMissingRow(builder, NULL, current->secondaryTileset, x, y, part, metatileId, false);
                builder->lift = 0.0f;
                builder->shift = 0.0f;
            }
        }
}
