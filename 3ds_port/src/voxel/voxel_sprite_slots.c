#include <stddef.h>
/*
 * The sprite atlas's slots, without the game or the SDK. See
 * voxel_sprite_slots.h.
 */
#include "voxel_sprite_slots.h"

#define VOXEL_SLOT_REQUESTS_MAX 256u

unsigned VoxelSlots_AtlasWidth(unsigned width, unsigned slotDim)
{
    if (width == 0 || slotDim == 0)
        return 0;
    if (width <= slotDim)
        return width;
    if (width <= 2u * slotDim)
        return (width + 1u) / 2u;
    return 0;
}

bool VoxelSlots_Fits(unsigned width, unsigned height, bool color256,
                     unsigned slotDim, unsigned maxBytes)
{
    unsigned bytes;

    if (width == 0 || height == 0 || (width & 7u) != 0 || (height & 7u) != 0)
        return false;
    if (height > slotDim || VoxelSlots_AtlasWidth(width, slotDim) == 0)
        return false;
    bytes = width * height;
    if (!color256)
        bytes /= 2u;
    return bytes <= maxBytes;
}

unsigned VoxelSlots_SourceColumn(unsigned atlasX, unsigned atlasWidth, unsigned width, bool flipX)
{
    unsigned step, column;

    if (atlasWidth == 0 || atlasX >= atlasWidth)
        return 0;
    step = width > atlasWidth ? width / atlasWidth : 1u;
    if (step == 0)
        step = 1;
    column = (flipX ? atlasWidth - 1u - atlasX : atlasX) * step;
    return column < width ? column : width - 1u;
}

unsigned VoxelSlots_TilePixel(const uint8_t *tiles, unsigned width, unsigned x, unsigned y,
                              bool color256)
{
    unsigned tile = (y / 8u) * (width / 8u) + x / 8u;
    unsigned px = x & 7u, py = y & 7u;

    if (color256)
        return tiles[tile * 64u + py * 8u + px];
    return (tiles[tile * 32u + py * 4u + px / 2u] >> ((px & 1u) * 4u)) & 0xFu;
}

VoxelSpriteFilter VoxelSlots_FilterMode(int value)
{
    return value == VOXEL_SPRITE_FILTER_SHARP ? VOXEL_SPRITE_FILTER_SHARP
        : value == VOXEL_SPRITE_FILTER_SMOOTH ? VOXEL_SPRITE_FILTER_SMOOTH
        : VOXEL_SPRITE_FILTER_NEAREST;
}

unsigned VoxelSlots_FilterScale(VoxelSpriteFilter mode, unsigned width,
                                unsigned atlasWidth, unsigned height, unsigned slotDim)
{
    return mode == VOXEL_SPRITE_FILTER_SHARP && width == atlasWidth
        && width != 0 && height != 0 && width <= slotDim / 2u && height <= slotDim / 2u
        ? 2u : 1u;
}

void VoxelSlots_DecodeSharp(uint16_t *pixels, unsigned stride, const uint8_t *tiles,
                            const uint16_t *palette, unsigned width, unsigned height,
                            bool color256, bool flipX, bool flipY)
{
    /* Each original pixel is a 2x2 block: a single hardware bilinear sample
     * keeps the interior flat and narrows the transition to half a source
     * texel. No interpolated colour is baked into the artwork. */
    unsigned tilesX = width / 8u, tilesY = height / 8u;
    unsigned bytesPerTile = color256 ? 64u : 32u;
    unsigned xMask = flipX ? 7u : 0u, yMask = flipY ? 7u : 0u;

    for (unsigned ty = 0; ty < tilesY; ++ty)
        for (unsigned tx = 0; tx < tilesX; ++tx)
        {
            const uint8_t *tile = tiles + (ty * tilesX + tx) * bytesPerTile;
            unsigned ox = (flipX ? tilesX - 1u - tx : tx) * 16u;
            unsigned oy = (flipY ? tilesY - 1u - ty : ty) * 16u;
            for (unsigned y = 0; y < 8u; ++y)
            {
                uint16_t *row = pixels + (oy + 2u * (y ^ yMask)) * stride + ox;
                for (unsigned x = 0; x < 8u; ++x)
                {
                    unsigned source = y * 8u + x;
                    unsigned index = color256 ? tile[source]
                        : (tile[source / 2u] >> ((x & 1u) * 4u)) & 15u;
                    unsigned col = 2u * (x ^ xMask);
                    uint16_t texel = index ? palette[index] : 0;
                    row[col] = row[col + 1u] = texel;
                    row[stride + col] = row[stride + col + 1u] = texel;
                }
            }
        }
}

/* A row's opaque texels spread one across, either way. */
static uint64_t SpreadRow(uint64_t row)
{
    return row | (row << 1) | (row >> 1);
}

void VoxelSlots_Bleed(uint16_t *pixels, unsigned stride, unsigned width, unsigned height)
{
    /* Opaque texels a row (bit x), with an empty row over and under. */
    uint64_t opaque[64u + 2u];
    uint64_t inside;

    if (width == 0 || width > 64u || height == 0 || height > 64u)
        return;
    inside = width == 64u ? ~(uint64_t)0 : ((uint64_t)1 << width) - 1u;
    opaque[0] = opaque[height + 1u] = 0;
    for (unsigned y = 0; y < height; ++y)
    {
        const uint16_t *row = pixels + y * stride;
        uint64_t bits = 0;

        for (unsigned x = 0; x < width; ++x)
            if (row[x] & 1u)
                bits |= (uint64_t)1 << x;
        opaque[y + 1u] = bits;
    }
    for (unsigned y = 0; y < height; ++y)
    {
        const uint64_t *near = opaque + y;   /* near[0] above, near[1] the row, near[2] below */
        uint64_t todo = (SpreadRow(near[0]) | SpreadRow(near[1]) | SpreadRow(near[2]))
                      & ~near[1] & inside;
        uint16_t *row = pixels + y * stride;

        while (todo != 0)
        {
            /* Its side, then above and below, then the corners. */
            static const int8_t order[8][2] = {{-1,0},{1,0},{0,-1},{0,1},{-1,-1},{1,-1},{-1,1},{1,1}};
            unsigned x = (unsigned)__builtin_ctzll(todo);

            todo &= todo - 1u;
            for (unsigned k = 0; k < 8u; ++k)
            {
                int nx = (int)x + order[k][0], dy = order[k][1];

                if (nx < 0 || nx >= (int)width || !(near[1 + dy] & ((uint64_t)1 << nx)))
                    continue;
                row[x] = (uint16_t)(pixels[(unsigned)((int)y + dy) * stride + (unsigned)nx] & ~1u);
                break;
            }
        }
    }
}

unsigned VoxelSlots_DoorPixel(const uint8_t *tiles, const uint8_t *palettes,
                              unsigned x, unsigned y, unsigned *palette)
{
    unsigned column = x / 16u;
    unsigned tile = (y / 16u) * 4u + ((y / 8u) & 1u) * 2u + ((x / 8u) & 1u);
    unsigned px = x & 7u, py = y & 7u;
    const uint8_t *data = tiles + (column * 8u + tile) * 32u;

    *palette = palettes[tile];
    return (data[py * 4u + px / 2u] >> ((px & 1u) * 4u)) & 0xFu;
}

void VoxelSlots_DoorRow(float v, float wall, float *height, float *depth)
{
    if (v >= wall)
    {
        *height = 0.0f;
        *depth = v;
    }
    else
    {
        *height = wall - v;
        *depth = wall;
    }
}

/* Float slack on the face's bound: a face computed on the cell's edge is not
 * rejected for an ulp (1/256 tile, far below a pixel's 1/16). */
#define VOXEL_FACE_SLACK (1.0f / 256.0f)

bool VoxelSlots_ModelFacePush(float front, float cz, float clear, float maxFace, float *push)
{
    float ahead = front - cz;

    if (front + clear <= cz)
        return false;                       /* already in front of it */
    if (ahead > maxFace + VOXEL_FACE_SLACK)
        return false;                       /* past the walker's own cell */
    if (push != NULL)
        *push = ahead + clear;
    return true;
}

unsigned VoxelSlots_Assign(VoxelSlotRequest *requests, unsigned count, uint8_t *owner,
                           bool *claimed, bool *reset, unsigned slots, unsigned firstShared)
{
    /* Static: voxel_entities.c calls this from the VBlank handler. */
    static uint16_t order[VOXEL_SLOT_REQUESTS_MAX];
    static bool selected[VOXEL_SLOT_REQUESTS_MAX];
    static bool used[256];
    unsigned available = 0, taken = 0, dropped = 0, n = 0;

    if (count > VOXEL_SLOT_REQUESTS_MAX)
        count = VOXEL_SLOT_REQUESTS_MAX;
    if (slots > 256u)
        slots = 256u;
    for (unsigned s = 0; s < slots; ++s)
    {
        used[s] = false;
        if (!claimed[s])
            ++available;
    }

    /* In range only, by priority, stable: an insertion sort of at most a
     * screenful of sprites. */
    for (unsigned k = 0; k < count; ++k)
    {
        requests[k].slot = -1;
        selected[k] = false;
        if (!requests[k].inRange)
            continue;
        {
            unsigned j = n;

            while (j > 0 && requests[order[j - 1]].priority > requests[k].priority)
            {
                order[j] = order[j - 1];
                --j;
            }
            order[j] = (uint16_t)k;
            ++n;
        }
    }
    for (unsigned i = 0; i < n; ++i)
    {
        if (taken < available)
        {
            selected[order[i]] = true;
            ++taken;
        }
        else
        {
            ++dropped;
        }
    }

    /* Still wanted: the slot it had. */
    for (unsigned k = 0; k < count; ++k)
    {
        if (!selected[k])
            continue;
        for (unsigned s = 0; s < slots; ++s)
        {
            if (!claimed[s] && !used[s] && owner[s] == (unsigned)requests[k].id + 1u)
            {
                requests[k].slot = (int)s;
                used[s] = true;
                break;
            }
        }
    }
    /* No longer wanted (gone, out of sight, or given way): let go. */
    for (unsigned s = 0; s < slots; ++s)
    {
        if (!claimed[s] && !used[s] && owner[s] != 0)
        {
            owner[s] = 0;
            reset[s] = true;
        }
    }
    /* New: a free slot, past the objects' own first. */
    for (unsigned k = 0; k < count; ++k)
    {
        int found = -1;

        if (!selected[k] || requests[k].slot >= 0)
            continue;
        for (unsigned s = firstShared; s < slots && found < 0; ++s)
            if (!claimed[s] && !used[s])
                found = (int)s;
        for (unsigned s = 0; s < firstShared && s < slots && found < 0; ++s)
            if (!claimed[s] && !used[s])
                found = (int)s;
        if (found < 0)
        {
            ++dropped;   /* not reached: as many were selected as are free */
            continue;
        }
        requests[k].slot = found;
        used[found] = true;
        owner[found] = (uint8_t)(requests[k].id + 1u);
        reset[found] = true;
    }
    for (unsigned k = 0; k < count; ++k)
        if (requests[k].slot >= 0)
            claimed[requests[k].slot] = true;
    return dropped;
}
