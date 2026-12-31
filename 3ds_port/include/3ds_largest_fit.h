#ifndef CTR_LARGEST_FIT_H
#define CTR_LARGEST_FIT_H
#include <stdbool.h>
#include <stdint.h>

/*
 * The most units of `most` that `fits` says yes to, exactly: what fits also
 * fits in fewer. Exact because the answer is compared with the very size that
 * is about to be asked for (CtrGpuMem_LargestVram); tests/largest_fit_test.c.
 */
static inline uint32_t CtrLargestFit(uint32_t most, bool (*fits)(uint32_t units))
{
    uint32_t low = 0, high = most + 1u; /* `low` fits, `high` does not */

    while (high - low > 1u)
    {
        uint32_t mid = low + (high - low) / 2u;

        if (fits(mid)) low = mid;
        else high = mid;
    }
    return low;
}

#endif
