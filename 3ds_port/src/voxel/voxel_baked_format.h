/*
 * romfs/voxel/baked.bin: the outdoor maps' chunks already built, for every
 * hour's sun at once (scripts/gen_voxel_baked.py makes it with the console's
 * own builder, voxel_baked.c reads it). Little endian, offsets not pointers.
 *
 *   VoxelBakedFile, then `suns` x VoxelBakedSun, then `layouts` x
 *   VoxelBakedLayout by layout id, then a block a layout:
 *     VoxelBakedMap, then w x h x VoxelBakedEntry by rows, then the chunks,
 *     each one LZ4 block.
 *
 * A chunk, unpacked - its sections one after another in this order, each
 * padded to 4 bytes:
 *   VoxelBakedChunk
 *   masks    masks x uint32_t[3]      bit k: under the sun of key k
 *   mats     mats x VoxelBakedMat
 *   lights   lights x {u8 mat, mask}, or {u16 mat, mask} if WIDE
 *   clusters clusters x VoxelBakedCluster
 *   groups   one a bit of `boxes`, x VoxelBakedGroup
 *   boxes    one a bit of `boxes`, x int16_t[6]  (x y z-y, least then most)
 *   statics  statics x VoxelBakedStatic
 *   segments u16 mask[], then u8 cluster step[], u8 count - 1[], u8 kind[]
 *   xy       vertices x int16_t[2]    from the cluster's corner
 *   z        vertices x int16_t
 *   uv       groundVertices x u8[2]   1/128 of a tile's drawing
 *   uv       the others x int16_t[2]  trees 1/32 texel, models 1/2^uvShift
 *   light    vertices x u8, or u16 if WIDE
 *   index    u8, 3, 4 or 9 a primitive, from the cluster's first vertex
 *
 * No drawing is in it, and its ground names the map's own cells wherever it
 * can: what is drawn there is looked up in the map the game has loaded.
 */
#ifndef VOXEL_BAKED_FORMAT_H
#define VOXEL_BAKED_FORMAT_H

#include <stdint.h>

#define VOXEL_BAKED_MAGIC "VXB1"
/* Bumped with any change to the format or to what the builder makes. */
#define VOXEL_BAKED_VERSION 1u

/* The suns: 0 the legacy one, 1..64 a quarter of an hour each from 04:00,
 * 65 the moon's place (its strength is the night's own). */
#define VOXEL_BAKED_KEYS 66u
#define VOXEL_BAKED_SUN_MOON 65u

/* The most a chunk may have (one with more is left to the builder). */
#define VOXEL_BAKED_MAX_VERTICES 4096u
#define VOXEL_BAKED_MAX_TABLE 1024u  /* masks, mats, lights, clusters */
#define VOXEL_BAKED_MAX_RAW 65532u

enum { VOXEL_BAKED_GROUND, VOXEL_BAKED_TREES, VOXEL_BAKED_MODELS, VOXEL_BAKED_KINDS };

/* A ground cluster's drawing: the kind in the top two bits. */
enum
{
    VOXEL_BAKED_TILE_CELL,   /* the map's metatile at a cell */
    VOXEL_BAKED_TILE_UNDER,  /* the ground under the tree at a cell (VoxelTree_GroundMetatile) */
    VOXEL_BAKED_TILE_ID,     /* an id of the atlas's own (variants, cut tiles, tufts) */
    VOXEL_BAKED_TILE_SOLID,  /* a flat colour (VoxelSolidColor) */
};
#define VOXEL_BAKED_TILE(kind, value) ((uint16_t)((unsigned)(kind) << 14 | (unsigned)(value)))
/* A cell, from the chunk's corner: -16..47 each way. */
#define VOXEL_BAKED_CELL(dx, dy) ((unsigned)((dx) + 16) | (unsigned)((dy) + 16) << 6)

/* A segment's primitives. */
enum
{
    VOXEL_BAKED_TRI,   /* 3 indices */
    VOXEL_BAKED_FIXED, /* 4: a quad cut a-c */
    VOXEL_BAKED_FREE,  /* 4: a quad cut where its light says */
    VOXEL_BAKED_NINE,  /* 9: a cell's 3 x 3 points, one quad or four as its light says */
};

#define VOXEL_BAKED_WIDE 1u

typedef struct
{
    char magic[4];
    uint32_t version;
    /* What it was made from, by size: another relief or other models, and it
     * is not this game's world. */
    uint32_t reliefBytes, buildingsBytes, regionsBytes, signsBytes;
    uint16_t suns, layouts;
    /* The cells a chunk's guard reads past each of its sides (north, south,
     * west, east): VoxelBaked_Guard. */
    uint8_t north, south, west, east;
    /* ... and by CRC-32, with meshes.bin: for the tools (dev_assets.py), as
     * the console does not read 50 MB at boot to know. */
    uint32_t madeFrom[5];
    uint32_t reserved[3];
} VoxelBakedFile;

typedef struct { float dx, dz; } VoxelBakedSun;

typedef struct
{
    uint32_t offset, bytes; /* its block in the file */
    uint32_t crc;           /* CRC-32 of the block */
    uint16_t layoutId, reserved;
} VoxelBakedLayout;

typedef struct
{
    uint16_t w, h;              /* chunks across and down */
    uint16_t pageW, pageTexH;   /* its models' page, as baked (0: none) */
    uint8_t uvShift, reserved[7];
} VoxelBakedMap;

typedef struct
{
    uint32_t offset;       /* in the layout's block */
    uint32_t guard;        /* VoxelBaked_Guard of the world it was built in */
    uint16_t packed, raw;  /* raw 0: not baked */
} VoxelBakedEntry;

typedef struct
{
    uint16_t vertices, groundVertices;
    uint16_t masks, mats, lights, clusters, segments;
    uint16_t boxes;        /* bit kind * 4 + part */
    uint16_t indices;      /* at most, under any sun */
    uint8_t statics, flags;
    int16_t lo[3], hi[3];  /* every vertex, 1/512 tile */
} VoxelBakedChunk;

/* What a vertex's shade is worked out from: its drawing's own light times its
 * contact (1/32768), and its normal (1/16384; none: `art` as it is). */
typedef struct { uint16_t art; int16_t nx, ny, nz; } VoxelBakedMat;

typedef struct { uint16_t tile; uint8_t last, kind; int16_t x, y, z; } VoxelBakedCluster;

/* The segments of one part of one kind, and its first segment's cluster less
 * that segment's own step. */
typedef struct { uint16_t segments, cluster; } VoxelBakedGroup;

typedef struct { uint16_t pageModel; uint8_t w, d; int16_t top, x, y, z; } VoxelBakedStatic;

_Static_assert(sizeof(VoxelBakedFile) == 64 && sizeof(VoxelBakedLayout) == 16
            && sizeof(VoxelBakedMap) == 16 && sizeof(VoxelBakedEntry) == 12
            && sizeof(VoxelBakedChunk) == 32 && sizeof(VoxelBakedMat) == 8
            && sizeof(VoxelBakedCluster) == 10 && sizeof(VoxelBakedStatic) == 12,
               "the baked file's layout is fixed");

#endif
