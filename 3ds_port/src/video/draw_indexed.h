/*
 * Every draw told by indices, none by DrawArrays (video/gpu.inc).
 *
 * An Old 3DS stopped for good, every few thousand frames, where a draw of
 * plain vertices was followed by one of indices. The two images there are of
 * a stopped list (gpu_hang_view.bin, 2026-12-30: one drawn in the GPU's
 * shadow mode, one in plain depth) show it at the same place: the last plain
 * draw cut short - its triangles still on their way - and the indexed one
 * after it missing. Citro3D sets the triangle assembly to another mode for
 * indexed triangles (GPUREG_GEOSTAGE_CONFIG, _CONFIG2), without waiting for
 * what is in it; between two indexed draws it does the same and none was seen
 * to stop there. So no draw is plain: a table of indices that name each its
 * own vertex, 0, 1, 2..., serves any of them from any first vertex.
 *
 * A strip of four corners, the only strip drawn, is its two triangles: a
 * second table, six indices a quad. Host tested (tests/draw_indexed_test.c).
 */
#ifndef DRAW_INDEXED_H
#define DRAW_INDEXED_H

#include <stdbool.h>
#include <stdint.h>

#define DRAW_INDEXED_PLAIN 65536u /* all a 16-bit index names */
#define DRAW_INDEXED_QUADS 64u
#define DRAW_INDEXED_COUNT (DRAW_INDEXED_PLAIN + DRAW_INDEXED_QUADS * 6u)

static inline void DrawIndexed_Fill(uint16_t *table)
{
    static const uint8_t corner[6] = {0, 1, 2, 2, 1, 3};

    for (uint32_t i = 0; i < DRAW_INDEXED_PLAIN; ++i)
        table[i] = (uint16_t)i;
    for (uint32_t i = 0; i < DRAW_INDEXED_QUADS * 6u; ++i)
        table[DRAW_INDEXED_PLAIN + i] = (uint16_t)(i / 6u * 4u + corner[i % 6u]);
}

/* Where in the table the indices of vertices [first, first + size) start, and
 * how many of them the draw takes; false where the table has none for it. */
static inline bool DrawIndexed_Find(bool triangles, bool strip, int first, int size, uint32_t *at, int *count)
{
    if (first < 0 || size <= 0 || (uint32_t)first + (uint32_t)size > DRAW_INDEXED_PLAIN)
        return false;
    if (triangles)
    {
        *at = (uint32_t)first;
        *count = size;
        return true;
    }
    if (!strip || size != 4 || first % 4 != 0 || (uint32_t)first / 4u >= DRAW_INDEXED_QUADS)
        return false;
    *at = DRAW_INDEXED_PLAIN + (uint32_t)first / 4u * 6u;
    *count = 6;
    return true;
}

#endif
