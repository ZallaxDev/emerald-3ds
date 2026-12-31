/*
 * The search for the largest free block (3ds_largest_fit.h) against every
 * size there can be. A gap of exactly the size asked for has to read as that
 * size: read a little short, an atlas page lent by the building pages' arena
 * never went back to VRAM and the Battle Frontier's buildings were not drawn.
 */
#include <stdio.h>

#include "3ds_largest_fit.h"

static uint32_t sGap;
static bool Fits(uint32_t units) { return units <= sGap; }

int main(void)
{
    const uint32_t half = 3u * 1024u * 1024u / 0x80u; /* a VRAM bank */
    const uint32_t atlas = 512u * 256u * 2u / 0x80u;

    for (sGap = 0; sGap <= half; ++sGap)
        if (CtrLargestFit(half, Fits) != sGap)
        {
            printf("FAIL a gap of %u units reads as %u\n", (unsigned)sGap, (unsigned)CtrLargestFit(half, Fits));
            return 1;
        }
    /* The gap an atlas page leaves, whatever else is free. */
    sGap = atlas;
    for (uint32_t most = atlas; most <= 2u * half; ++most)
        if (CtrLargestFit(most, Fits) < atlas)
        {
            printf("FAIL an atlas page's gap is missed with %u units free\n", (unsigned)most);
            return 1;
        }
    /* No more than is free, though a larger block would fit. */
    sGap = half;
    if (CtrLargestFit(100u, Fits) != 100u || CtrLargestFit(0u, Fits) != 0u)
    {
        printf("FAIL the free total is not the limit\n");
        return 1;
    }
    printf("largest fit: ok\n");
    return 0;
}
