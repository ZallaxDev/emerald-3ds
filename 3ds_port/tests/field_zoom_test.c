/*
 * The 2D field at twice its size (src/3ds_field_zoom.c): whole pixels at both
 * ends, the whole window of the view on the screen at 2, and a move between
 * them that never jumps, leaves the view or stops short, at any game speed and
 * turned back halfway.
 */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include "3ds_field_zoom.h"

static void Inside(const CtrFieldZoom *zoom, int left, int top)
{
    float scale = CtrFieldZoom_Scale(zoom);
    float x = CtrFieldZoom_Offset(zoom, left), y = CtrFieldZoom_Offset(zoom, top);

    assert(scale >= 1.0f && scale <= 2.0f);
    /* No screen pixel looks past the 400x240 view. */
    assert(x <= 0.001f && y <= 0.001f);
    assert(400 * scale + x >= 399.999f && 240 * scale + y >= 239.999f);
}

int main(void)
{
    CtrFieldZoom zoom = {0};

    for (int left = 0; left <= 200; left += 25)
        for (int top = 0; top <= 120; top += 12)
        {
            CtrFieldZoom_Snap(&zoom, false);
            assert(CtrFieldZoom_Scale(&zoom) == 1.0f);
            assert(CtrFieldZoom_Offset(&zoom, left) == 0.0f);
            CtrFieldZoom_Snap(&zoom, true);
            assert(CtrFieldZoom_Scale(&zoom) == 2.0f);
            /* The window's first pixel is the screen's, on whole pixels. */
            assert(left * 2.0f + CtrFieldZoom_Offset(&zoom, left) == 0.0f);
            for (unsigned i = 0; i <= CTR_FIELD_ZOOM_FRAMES; ++i, CtrFieldZoom_Step(&zoom, false, 1))
                Inside(&zoom, left, top);
        }
    /* The player's drawing, columns 192 to 207 and rows 98 to 119, in the
     * middle of the screen. */
    CtrFieldZoom_Snap(&zoom, true);
    assert(200 * 2 + CtrFieldZoom_Offset(&zoom, CTR_FIELD_ZOOM_LEFT) == 200.0f);
    assert(109 * 2 + CtrFieldZoom_Offset(&zoom, CTR_FIELD_ZOOM_TOP) == 120.0f);

    for (unsigned steps = 1; steps <= 60; ++steps)
    {
        float last = 1.0f;
        unsigned pictures = 0;

        CtrFieldZoom_Snap(&zoom, false);
        for (; zoom.frame != CTR_FIELD_ZOOM_FRAMES; ++pictures)
        {
            float scale;

            CtrFieldZoom_Step(&zoom, true, steps);
            scale = CtrFieldZoom_Scale(&zoom);
            assert(scale > last);
            assert(steps != 1 || scale - last < 0.07f);
            last = scale;
        }
        assert(last == 2.0f && pictures == (CTR_FIELD_ZOOM_FRAMES + steps - 1) / steps);
        /* Turned back from anywhere: no jump, and it arrives. */
        for (unsigned at = 0; at <= CTR_FIELD_ZOOM_FRAMES; ++at)
        {
            float from;

            CtrFieldZoom_Snap(&zoom, false);
            CtrFieldZoom_Step(&zoom, true, at);
            from = CtrFieldZoom_Scale(&zoom);
            CtrFieldZoom_Step(&zoom, false, 0);
            assert(CtrFieldZoom_Scale(&zoom) == from);
            for (pictures = 0; pictures < CTR_FIELD_ZOOM_FRAMES; ++pictures) CtrFieldZoom_Step(&zoom, false, steps);
            assert(CtrFieldZoom_Scale(&zoom) == 1.0f);
        }
    }
    puts("PASS field zoom: whole pixels at 1 and 2, inside the view and smooth between");
    return 0;
}
