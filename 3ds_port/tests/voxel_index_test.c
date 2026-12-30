/* A chunk's triangles as indices (src/voxel/voxel_chunk_index.h): every
 * vertex told by its index is the one there was, bit for bit, however the
 * chunk is sliced, and undoing it gives the same buffer back. */
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include "voxel_chunk_index.h"

#define MOST 9344u

static VoxelGpuVertex was[MOST], v[MOST];
static uint16_t index_[MOST], table[1u << VOXEL_INDEX_BITS];
static uint32_t seed = 1;

static uint32_t Random(void)
{
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return seed;
}

static VoxelGpuVertex Vertex(unsigned spread)
{
    VoxelGpuVertex r = {(float)(Random() % spread) / 512.0f, -(float)(Random() % 2u) * 0.0f,
                        (int16_t)(Random() % spread), (int16_t)Random() % 2, 0, (int16_t)(Random() % 3u)};
    return r;
}

/* Quads as the builder makes them: two triangles, four different corners. */
static void Fill(unsigned count, unsigned spread)
{
    static const unsigned corner[6] = {0, 1, 2, 0, 2, 3};

    for (unsigned i = 0; i < count; i += 6)
    {
        VoxelGpuVertex q[4];

        for (unsigned k = 0; k < 4; ++k)
            q[k] = Vertex(spread);
        for (unsigned k = 0; k < 6 && i + k < count; ++k)
            was[i + k] = q[corner[k]];
    }
}

static unsigned Check(unsigned count, unsigned slice)
{
    unsigned kept = 0;

    memcpy(v, was, sizeof(v));
    for (unsigned at = 0; at < count; at += slice)
        kept = VoxelIndex_Build(v, at, count - at < slice ? count - at : slice, kept, index_, table);
    assert(kept <= count);
    for (unsigned i = 0; i < count; ++i)
    {
        assert(index_[i] < kept && index_[i] <= i);
        assert(memcmp(&v[index_[i]], &was[i], sizeof(was[i])) == 0);
    }
    assert(VoxelIndex_Bytes(count, kept) % 16u == 0);
    assert(kept == 0 || VoxelIndex_Bytes(count, kept) >= kept * sizeof(VoxelGpuVertex) + count * 2u);
    VoxelIndex_Expand(v, index_, count);
    assert(memcmp(v, was, count * sizeof(was[0])) == 0);
    return kept;
}

int main(void)
{
    static const unsigned counts[] = {0, 3, 6, 1023, 6000, MOST};

    for (unsigned c = 0; c < sizeof(counts) / sizeof(counts[0]); ++c)
        for (unsigned spread = 1; spread <= 4096; spread *= 16)
        {
            unsigned kept;

            Fill(counts[c], spread);
            kept = Check(counts[c], counts[c] + 1u);
            assert(Check(counts[c], 256) == kept && Check(counts[c], 7) == kept);
            /* a quad's own two shared corners at the least, but for the few
             * the table forgot */
            assert(kept * 10u <= counts[c] * 7u + 10u);
        }
    assert(VoxelIndex_Bytes(9, 0) == 9 * sizeof(VoxelGpuVertex));
    puts("voxel index: PASS");
    return 0;
}
