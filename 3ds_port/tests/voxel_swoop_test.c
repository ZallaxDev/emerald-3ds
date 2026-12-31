/*
 * The swoop between the voxel world and the 2D field (voxel_swoop.c), played
 * as 3ds_video.c plays it (FrameField's choice of renderer, FrameOverlays'
 * steps) with one to eight game frames a shown picture: it must end, once, on
 * the renderer the option asks for, at every game speed.
 */
#include <assert.h>
#include <stdio.h>
#include "voxel_swoop.h"

enum { PIXEL, VOXEL };

/* The pictures from the option's change till the swoop is over. */
static unsigned Play(unsigned from, bool wantVoxel, unsigned first, unsigned steps)
{
    VoxelSwoop swoop = {VOXEL_SWOOP_IDLE, 0};
    unsigned mode = from, begun = 0, pictures = 0;

    for (; pictures < 400; ++pictures)
    {
        if (!VoxelSwoop_Active(&swoop))
        {
            if (mode == VOXEL && !wantVoxel) VoxelSwoop_Begin(&swoop, false, true), ++begun;
            else if (mode == PIXEL && wantVoxel) VoxelSwoop_Begin(&swoop, true, true), ++begun;
            else break;
        }
        mode = wantVoxel || VoxelSwoop_ShowsVoxel(&swoop) ? VOXEL : PIXEL;
        VoxelSwoop_Advance(&swoop, pictures == 0 ? first : steps);
    }
    assert(begun == 1);
    assert(mode == (wantVoxel ? VOXEL : PIXEL));
    return pictures;
}

int main(void)
{
    for (unsigned steps = 1; steps <= 8; ++steps)
        for (unsigned first = 1; first <= 8; ++first)
        {
            unsigned out = Play(VOXEL, false, first, steps), in = Play(PIXEL, true, first, steps);

            assert(out <= 72u / steps + 3u && in <= 62u / steps + 3u);
        }
    puts("PASS voxel swoop: ends once, on the renderer asked for, at any game speed");
    return 0;
}
