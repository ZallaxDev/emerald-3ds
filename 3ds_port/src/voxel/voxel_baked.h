/*
 * The outdoor chunks built ahead of time (voxel_baked_format.h): 20 ms of
 * relief, rays and models on an Old 3DS, read back instead. The file holds
 * every map as the game enters it; whatever a script, a flag or a neighbour
 * has changed since is found out by each chunk's guard, and that chunk is
 * built by the builder as ever. So is everything the file leaves out: rooms,
 * the belt round the world, and SHADOW QUALITY HIGH.
 */
#ifndef VOXEL_BAKED_H
#define VOXEL_BAKED_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "voxel_atlas.h"
#include "voxel_baked_format.h"
#include "voxel_mesh_builder.h"
#include "voxel_vertex_pack.h"
#include "voxel_world.h"

/* The ground's pages, the trees and the models; the four parts of each. */
#define VOXEL_BAKED_RANGES (VOXEL_ATLAS_PAGES + 2u)
#define VOXEL_BAKED_PARTS 4u

/* Reads the file's tables. False - and nothing is baked - without the file,
 * or with one made from other relief, models, regions or signs than these. */
bool VoxelBaked_Init(void);
void VoxelBaked_Shutdown(void);

/*
 * The layouts' blocks. The render thread asks (Want), once a frame for each
 * map it may draw; the stream's thread reads (ReadStep, true while there is
 * more); the render thread finds (Find). Only the render thread takes or
 * gives back memory, and never the block last found with `pin`: a job may
 * still be reading it on the worker.
 */
void VoxelBaked_Want(int layoutId, uint32_t frame);
bool VoxelBaked_Waiting(void);
bool VoxelBaked_ReadStep(void);
const uint8_t *VoxelBaked_Find(int layoutId, bool pin);
/* Is its block here, on its way, or in no file: nothing to make room for? */
bool VoxelBaked_Held(int layoutId);
/* Is its block on its way? */
bool VoxelBaked_Coming(int layoutId);
/* Gives back every block but the pinned one and those being read; the bytes
 * given back. */
size_t VoxelBaked_Yield(void);
size_t VoxelBaked_Bytes(void);

/* Everything a baked chunk is good for: the blocks, collisions and maps
 * round it, as far as any hour's sun casts. */
uint32_t VoxelBaked_Guard(const VoxelBakedFile *file, const VoxelMapInstance *inst,
                          int x0, int y0, int x1, int y1);

/* The key of a sun, or -1 if none was baked for it. */
int VoxelBaked_SunKey(float dx, float dz);

/* The chunk (cx, cy) of a map in the world as it stands under the sun
 * gVoxelSun: its entry in `block` (VoxelBaked_Find), or NULL if it has none
 * or the world is not the one it was built in. */
const VoxelBakedEntry *VoxelBaked_Entry(const uint8_t *block, const VoxelMapInstance *inst, int cx, int cy);

typedef struct
{
    /* in: where to put it. `work`: the chunk unpacked (raw + 16 bytes). */
    VoxelGpuVertex *vertices;
    uint16_t *index;
    unsigned vertexRoom, indexRoom;
    VoxelStaticDraw *statics;
    unsigned staticRoom;
    uint8_t *work;
    size_t workRoom;
    uint32_t *readIds;      /* as VoxelBuilder's (NULL: not wanted) */
    uint16_t *readSlots;
    /* out */
    unsigned unique, count; /* vertices, indices */
    unsigned end[VOXEL_BAKED_RANGES][VOXEL_BAKED_PARTS]; /* where each part ends, in indices */
    unsigned uncovered, staticCount;
    int32_t lo[3], hi[3];   /* 1/512 tile */
    float box[VOXEL_BAKED_KINDS][VOXEL_BAKED_PARTS][6];
    bool boxed[VOXEL_BAKED_KINDS][VOXEL_BAKED_PARTS];
} VoxelBakedMesh;

/* The chunk's mesh for the sun of key `sun`, its light as strong as the
 * ambient `ambient` (VoxelLighting_Ambient) says. False with a damaged chunk
 * or one with no room: the builder's then. */
bool VoxelBaked_Decode(const uint8_t *block, const VoxelBakedEntry *entry, const VoxelMapInstance *inst,
                       int cx, int cy, const VoxelAtlasMap *atlas, unsigned sun, float ambient,
                       VoxelBakedMesh *out);

/* An LZ4 block's bytes, exactly `raw` of them, or false. */
bool VoxelBaked_Unpack(const uint8_t *src, size_t packed, uint8_t *dst, size_t raw);
uint32_t VoxelBaked_Crc(uint32_t crc, const uint8_t *data, size_t bytes);
/* The open file's header, or NULL. */
const VoxelBakedFile *VoxelBaked_File(void);

#endif
