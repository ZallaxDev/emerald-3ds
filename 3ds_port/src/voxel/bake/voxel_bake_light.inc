/* Included by voxel_lighting.c with VOXEL_BAKE: see voxel_bake_light.h. */
#include <stdlib.h>
#include "voxel_bake_light.h"

uint8_t gVoxelBakeTag[VOXEL_BAKE_TAGS];
VoxelSun gVoxelBakeSuns[VOXEL_BAKED_KEYS];
unsigned gVoxelBakeSun;
VoxelBakeLight *gVoxelBakeLights;
unsigned gVoxelBakeLightCount;

#define BAKE_LIGHT_BITS 18u
#define BAKE_NORMALS (1u << 18)
static int32_t sBakeLightHash[1u << BAKE_LIGHT_BITS];
static unsigned sBakeLightRoom;
static float sBakeNormals[BAKE_NORMALS][3];
static int32_t sBakeNormalHash[BAKE_NORMALS * 2u];
static unsigned sBakeNormalCount;
/* Whether a cell of nine points, told by its middle one's light, is cut in
 * four at any hour (0 not asked yet, 1 no, 2 yes). */
static uint8_t sBakeCutEver[1u << BAKE_LIGHT_BITS];
/* Where ModelTri has ModelShade leave the normal it found. */
static float *sBakeNormalOut;

static uint32_t BakeHash(const void *data, unsigned words)
{
    uint32_t h = 2166136261u, w;

    for (unsigned i = 0; i < words; ++i)
    {
        memcpy(&w, (const uint8_t *)data + 4u * i, 4);
        h = (h ^ w) * 16777619u;
        h ^= h >> 15;
    }
    return h;
}

float VoxelBake_Normal(float x, float y, float z)
{
    float length = sqrtf(x * x + y * y + z * z), n[3] = {0.0f, 1.0f, 0.0f};
    uint32_t h;

    if (length > 0.0f)
    {
        n[0] = x / length;
        n[1] = y / length;
        n[2] = z / length;
    }
    for (int i = 0; i < 3; ++i) /* (+ 0: never a negative zero) */
        n[i] = floorf(n[i] * 65536.0f + 0.5f) / 65536.0f + 0.0f;
    for (h = BakeHash(n, 3) & (BAKE_NORMALS * 2u - 1u); sBakeNormalHash[h] != 0;
         h = (h + 1u) & (BAKE_NORMALS * 2u - 1u))
        if (memcmp(sBakeNormals[sBakeNormalHash[h] - 1], n, sizeof(n)) == 0)
            return (float)(sBakeNormalHash[h] + 1);
    if (sBakeNormalCount == BAKE_NORMALS)
        abort();
    memcpy(sBakeNormals[sBakeNormalCount++], n, sizeof(n));
    sBakeNormalHash[h] = (int32_t)sBakeNormalCount;
    return (float)(sBakeNormalCount + 1u);
}

static const float *BakeNormalOf(float number)
{
    return sBakeNormals[(unsigned)number - 2u];
}

float VoxelBake_MixShade(float p, float q, float t)
{
    if (p >= 2.0f && q >= 2.0f)
    {
        const float *a = BakeNormalOf(p), *b = BakeNormalOf(q);

        return VoxelBake_Normal(a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t,
                                a[2] + (b[2] - a[2]) * t);
    }
    return p + (q - p) * t;
}

void VoxelBake_Clear(void)
{
    memset(sBakeLightHash, 0, sizeof(sBakeLightHash));
    memset(sBakeCutEver, 0, sizeof(sBakeCutEver));
    if (sBakeLightRoom == 0)
    {
        sBakeLightRoom = 65536u;
        gVoxelBakeLights = malloc(sBakeLightRoom * sizeof(*gVoxelBakeLights));
        if (gVoxelBakeLights == NULL)
            abort();
    }
    memset(gVoxelBakeLights, 0, 2u * sizeof(*gVoxelBakeLights));
    gVoxelBakeLightCount = 2;
}

/* The number of a light: of a face lit from (x, y, z), or, without `ray`,
 * one nothing casts a shadow on. */
static float BakeLight(float art, float nx, float ny, float nz, bool ray, float x, float y, float z)
{
    VoxelBakeLight light;
    float key[8];
    uint32_t h;

    memset(&light, 0, sizeof(light));
    light.art = art;
    memcpy(light.n, BakeNormalOf(VoxelBake_Normal(nx, ny, nz)), sizeof(light.n));
    light.ray = ray;
    if (ray)
    {
        light.x = x + 0.0f;
        light.y = y + 0.0f;
        light.z = z + 0.0f;
    }
    memcpy(key, &light, 7u * sizeof(float));
    key[7] = ray ? 1.0f : 0.0f;
    for (h = BakeHash(key, 8) >> (32u - BAKE_LIGHT_BITS); sBakeLightHash[h] != 0;
         h = (h + 1u) & ((1u << BAKE_LIGHT_BITS) - 1u))
    {
        const VoxelBakeLight *o = &gVoxelBakeLights[sBakeLightHash[h]];

        if (memcmp(o, &light, 7u * sizeof(float)) == 0 && o->ray == ray)
            return (float)sBakeLightHash[h];
    }
    if (gVoxelBakeLightCount == (1u << BAKE_LIGHT_BITS) / 2u)
        abort();
    if (gVoxelBakeLightCount == sBakeLightRoom)
    {
        sBakeLightRoom *= 2u;
        gVoxelBakeLights = realloc(gVoxelBakeLights, sBakeLightRoom * sizeof(*gVoxelBakeLights));
        if (gVoxelBakeLights == NULL)
            abort();
    }
    light.contact = ray ? CachedContact(x, y, z) : 1.0f;
    gVoxelBakeLights[gVoxelBakeLightCount] = light;
    sBakeLightHash[h] = (int32_t)gVoxelBakeLightCount;
    return (float)gVoxelBakeLightCount++;
}

/* How much of the sun of key `key` a face so turned gets (VoxelLighting_Face). */
static float BakeFacing(const VoxelBakeLight *light, unsigned key)
{
    float f = light->n[1] - gVoxelBakeSuns[key].dx * light->n[0] - gVoxelBakeSuns[key].dz * light->n[2];

    return f <= 0.0f ? 0.0f : f >= 1.0f ? 1.0f : f;
}

/* past any VoxelLighting_SetSun reaches here */
#define BAKE_SUN_GENERATION 0x8000u

void VoxelBake_Visible(VoxelBakeLight *light)
{
    VoxelSun keep = gVoxelSun;
    const unsigned generation = sSunGeneration;

    if (light->known)
        return;
    for (unsigned k = 0; k < VOXEL_BAKED_KEYS; ++k)
    {
        const VoxelSun *sun = &gVoxelBakeSuns[k];
        bool lit = true;

        /* (a face turned from the sun casts no ray: nothing asks) */
        if (light->ray && BakeFacing(light, k) > 0.0f)
        {
            gVoxelSun = *sun;
            /* (what is kept of a sun's rays - RayBounds: the maps on their
             * way - is that sun's alone) */
            sSunGeneration = BAKE_SUN_GENERATION + k;
            sStepInverseX = fabsf(sun->dx) > 0.0001f ? 4.0f / sun->dx : 0.0f;
            sStepInverseZ = fabsf(sun->dz) > 0.0001f ? 4.0f / sun->dz : 0.0f;
            lit = Lit(light->x, light->y, light->z);
        }
        if (lit)
            light->lit[k >> 5] |= 1u << (k & 31u);
    }
    light->known = true;
    gVoxelSun = keep;
    sSunGeneration = generation;
    sStepInverseX = fabsf(keep.dx) > 0.0001f ? 4.0f / keep.dx : 0.0f;
    sStepInverseZ = fabsf(keep.dz) > 0.0001f ? 4.0f / keep.dz : 0.0f;
}

float VoxelBake_Shade(unsigned number, unsigned key)
{
    VoxelBakeLight *light = &gVoxelBakeLights[number];
    float ambient = AmbientOf(gVoxelBakeSuns[key].strength);

    VoxelBake_Visible(light);
    return light->art * light->contact
         * (light->lit[key >> 5] >> (key & 31u) & 1u ? ambient + (1.0f - ambient) * BakeFacing(light, key)
                                                     : ambient);
}

/* LightFace's rule for a cell's nine points, at one hour... */
static bool BakeCutAt(const VoxelVertex *grid, unsigned key)
{
    float lo = 1.0f, hi = 0.0f;

    for (int i = 0; i < 9; ++i)
    {
        unsigned light = (unsigned)grid[i].shade;
        float v = VoxelBake_Shade(light, key) / gVoxelBakeLights[light].art;

        if (v < lo) lo = v;
        if (v > hi) hi = v;
    }
    return hi - lo > 0.02f;
}

/* ... and at any: such a cell goes out with its nine points and the console
 * says each hour whether it is one quad or four. */
static bool BakeCutEver(const VoxelVertex *grid)
{
    uint8_t *known = &sBakeCutEver[(unsigned)grid[4].shade];

    for (unsigned k = 0; k < VOXEL_BAKED_KEYS && *known == 0; ++k)
        if (BakeCutAt(grid, k))
            *known = 2;
    if (*known == 0)
        *known = 1;
    return *known == 2;
}

/* SpanLinear's rule (voxel_mesh_builder.c), at the hour being baked. */
bool VoxelBake_SpanLinear(const float *shade, int a0, int c0, int wa, int wc)
{
    const int k0 = c0 * VOXEL_RELIEF_SIDE + a0;
    const unsigned key = gVoxelBakeSun;
    const float v0 = VoxelBake_Shade((unsigned)shade[k0], key);
    const float du = VoxelBake_Shade((unsigned)shade[k0 + wa], key) - v0;
    const float dv = VoxelBake_Shade((unsigned)shade[k0 + wc * VOXEL_RELIEF_SIDE], key) - v0;

    for (int c = 0; c <= wc; ++c)
        for (int a = 0; a <= wa; ++a)
            if (fabsf(VoxelBake_Shade((unsigned)shade[k0 + c * VOXEL_RELIEF_SIDE + a], key)
                      - (v0 + du * a / wa + dv * c / wc)) >= 0.5f / 255.0f)
                return false;
    return true;
}
