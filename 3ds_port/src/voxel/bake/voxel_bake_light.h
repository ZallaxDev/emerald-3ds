/*
 * The builder's light taken apart, for the baker (voxel_bake.c). Host only.
 *
 * With VOXEL_BAKE a vertex leaves the builder with a light's number for its
 * shade instead of a shade: how light its drawing is there, its normal, its
 * contact and the point its ray starts from. From that the shade at every
 * hour follows without building again - whether the ray gets through under
 * each sun is a bit - and the console works it out for the hour it is
 * (voxel_baked.c). The rules that shape the mesh by its light (a cell cut in
 * four, relief merged where its light runs straight) ask about the sun
 * gVoxelBakeSun alone.
 */
#ifndef VOXEL_BAKE_LIGHT_H
#define VOXEL_BAKE_LIGHT_H

#include "voxel_lighting.h"
#include "voxel_baked_format.h"

typedef struct
{
    float art, n[3], x, y, z, contact;
    bool ray;           /* lit from a point: a shadow can fall on it */
    bool known;         /* `lit` worked out (VoxelBake_Visible) */
    uint32_t lit[3];    /* bit k: the sun of key k reaches it */
} VoxelBakeLight;

/* What the last quads were, by their first triangle's place in the builder:
 * the console cuts those itself, by the light of the hour. */
enum { VOXEL_BAKE_TRIANGLE, VOXEL_BAKE_FIXED, VOXEL_BAKE_FREE, VOXEL_BAKE_NINE };
#define VOXEL_BAKE_TAGS 65536u
extern uint8_t gVoxelBakeTag[VOXEL_BAKE_TAGS];

extern VoxelSun gVoxelBakeSuns[VOXEL_BAKED_KEYS];
extern unsigned gVoxelBakeSun;
extern VoxelBakeLight *gVoxelBakeLights;
extern unsigned gVoxelBakeLightCount;

/* Forgets the lights: a new chunk. Numbers 0 and 1 are never given, so a
 * shade up to 1 is one that was never lit. */
void VoxelBake_Clear(void);
void VoxelBake_Visible(VoxelBakeLight *light);
/* A light's shade under the sun of key `key`. */
float VoxelBake_Shade(unsigned light, unsigned key);

/* The builder's side (voxel_mesh_builder.c, ReliefFace and the cut's points
 * and the merging of a lattice): a normal's number, for the face term. */
float VoxelBake_Normal(float x, float y, float z);
float VoxelBake_MixShade(float p, float q, float t);
bool VoxelBake_SpanLinear(const float *shade, int a0, int c0, int wa, int wc);

#endif
