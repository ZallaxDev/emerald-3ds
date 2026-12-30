#ifndef VOXEL_CHUNK_INDEX_H
#define VOXEL_CHUNK_INDEX_H

#include <stdint.h>
#include <string.h>
#include "voxel_vertex_pack.h"

/*
 * A chunk's triangles as indices, made in place from its packed vertices: the
 * ones kept go to the front of `v`, and `index` gets one index a vertex, so
 * every range of the chunk keeps its first and count (now of indices). Only
 * vertices equal to the bit are joined - texture coordinates and shade too -
 * so nothing drawn changes. A direct-mapped table of the last vertex of each
 * hash: one load and at most one compare a vertex; it misses a few joins an
 * exact search would find (0.45 of the vertices kept against 0.44), never
 * makes a wrong one. Slice by slice: `first` 0 starts a chunk.
 */
#define VOXEL_INDEX_BITS 11u

static inline unsigned VoxelIndex_Build(VoxelGpuVertex *v, unsigned first, unsigned count, unsigned kept,
                                        uint16_t *index, uint16_t *table)
{
    if (first == 0)
        memset(table, 0xFF, sizeof(uint16_t) << VOXEL_INDEX_BITS);
    for (unsigned i = first; i < first + count; ++i)
    {
        uint32_t w[4], hash;
        unsigned at;

        memcpy(w, &v[i], sizeof(w));
        hash = (w[0] ^ (w[1] << 7 | w[1] >> 25) ^ (w[2] << 13 | w[2] >> 19) ^ (w[3] << 3 | w[3] >> 29))
             * 0x9E3779B1u >> (32u - VOXEL_INDEX_BITS);
        at = table[hash];
        if (at != 0xFFFFu)
        {
            uint32_t k[4];

            memcpy(k, &v[at], sizeof(k));
            if (((k[0] ^ w[0]) | (k[1] ^ w[1]) | (k[2] ^ w[2]) | (k[3] ^ w[3])) == 0)
            {
                index[i] = (uint16_t)at;
                continue;
            }
        }
        memcpy(&v[kept], w, sizeof(w));
        table[hash] = (uint16_t)kept;
        index[i] = (uint16_t)kept++;
    }
    return kept;
}

/* Undone, in place: an index never names a vertex past its own place. */
static inline void VoxelIndex_Expand(VoxelGpuVertex *v, const uint16_t *index, unsigned count)
{
    while (count-- != 0)
        v[count] = v[index[count]];
}

/* Bytes of a chunk in VRAM: its vertices, then its indices if it has them. */
static inline unsigned VoxelIndex_Bytes(unsigned count, unsigned unique)
{
    return unique == 0 ? count * (unsigned)sizeof(VoxelGpuVertex)
                       : (unique * (unsigned)sizeof(VoxelGpuVertex) + count * 2u + 15u) & ~15u;
}

#endif
