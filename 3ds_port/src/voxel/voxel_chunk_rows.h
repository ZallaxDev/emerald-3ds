#ifndef VOXEL_CHUNK_ROWS_H
#define VOXEL_CHUNK_ROWS_H

#include <stdint.h>
#include <string.h>

#include "voxel_vertex_pack.h"

/*
 * A part of a chunk (VoxelChunkParts, ctr_voxel.c) drawn only as far north
 * and south as the picture goes. The triangles of its run are put in four
 * rows by the northernmost row they reach, z - y as the parts are told, in
 * the order they had within each: what is left of a part cut by the top or
 * the bottom of the picture is still one run, one draw. (By where they begin
 * and not by their middle: a quad's two triangles begin alike, and stay
 * together in the GPU's cache of worked out vertices.)
 */
#define VOXEL_ROWS 4u

/* Each row's least and most z - y, halved: 1/256 of a tile fits 16 bits as
 * far as a position goes. Nothing in it: least over most. */
typedef struct { int16_t lo, hi; } VoxelRowSpan;

#define VOXEL_ROW_SCALE ((float)VOXEL_POS_SCALE * 0.5f)

/* `index`: the run's `count` indices into `vertices`; `lo`, `hi`: the part's
 * least and most z - y, 1/512 tile. `rowOf` holds a third of the count, `room`
 * all of it. Where each row but the last ends, from the run's start: `end`. */
static inline void VoxelRows_Sort(uint16_t *index, unsigned count, const VoxelGpuVertex *vertices,
                                  int lo, int hi, uint8_t *rowOf, uint16_t *room,
                                  uint16_t end[VOXEL_ROWS - 1u], VoxelRowSpan span[VOXEL_ROWS])
{
    unsigned next[VOXEL_ROWS] = {0}, at = 0;
    int cut[VOXEL_ROWS - 1u];

    for (unsigned r = 0; r < VOXEL_ROWS - 1u; ++r)
        cut[r] = lo + (hi - lo) * (int)(r + 1u) / (int)VOXEL_ROWS;
    for (unsigned i = 0; i + 2u < count; i += 3)
    {
        const VoxelGpuVertex *a = &vertices[index[i]], *b = &vertices[index[i + 1u]], *c = &vertices[index[i + 2u]];
        int wa = a->z - a->y, wb = b->z - b->y, wc = c->z - c->y;
        int least = wa < wb ? wa : wb, most = wa > wb ? wa : wb;
        unsigned r = 0;

        if (wc < least) least = wc;
        if (wc > most) most = wc;
        while (r < VOXEL_ROWS - 1u && least >= cut[r])
            ++r;
        rowOf[i / 3u] = (uint8_t)r;
        next[r] += 3;
        least >>= 1;
        most = (most + 1) >> 1;
        if (least < span[r].lo) span[r].lo = (int16_t)(least < INT16_MIN ? INT16_MIN : least);
        if (most > span[r].hi) span[r].hi = (int16_t)(most > INT16_MAX ? INT16_MAX : most);
    }
    for (unsigned r = 0; r < VOXEL_ROWS; ++r)
    {
        unsigned n = next[r];

        next[r] = at;
        at += n;
        if (r < VOXEL_ROWS - 1u)
            end[r] = (uint16_t)at;
    }
    memcpy(room, index, count * sizeof(*index));
    for (unsigned i = 0; i + 2u < count; i += 3)
    {
        uint16_t *to = index + next[rowOf[i / 3u]];

        to[0] = room[i];
        to[1] = room[i + 1u];
        to[2] = room[i + 2u];
        next[rowOf[i / 3u]] += 3;
    }
}

/* The rows that reach between `least` and `most` (z - y, tiles): the first
 * and one past the last, those between them included. */
static inline void VoxelRows_Seen(const VoxelRowSpan span[VOXEL_ROWS], float least, float most,
                                  unsigned *first, unsigned *last)
{
    *first = *last = 0;
    for (unsigned r = 0; r < VOXEL_ROWS; ++r)
    {
        if (span[r].lo > span[r].hi || (float)span[r].hi < least * VOXEL_ROW_SCALE
         || (float)span[r].lo > most * VOXEL_ROW_SCALE)
            continue;
        if (*last == 0)
            *first = r;
        *last = r + 1u;
    }
}

#endif
