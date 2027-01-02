/* The 2D field at twice its size: see 3ds_field_zoom.h. */
#include "3ds_field_zoom.h"

void CtrFieldZoom_Snap(CtrFieldZoom *zoom, bool twice)
{
    zoom->frame = twice ? CTR_FIELD_ZOOM_FRAMES : 0;
}

void CtrFieldZoom_Step(CtrFieldZoom *zoom, bool twice, unsigned steps)
{
    if (twice)
        zoom->frame = steps < CTR_FIELD_ZOOM_FRAMES - zoom->frame ? zoom->frame + steps : CTR_FIELD_ZOOM_FRAMES;
    else
        zoom->frame = steps < zoom->frame ? zoom->frame - steps : 0;
}

float CtrFieldZoom_Scale(const CtrFieldZoom *zoom)
{
    float x = (float)zoom->frame / (float)CTR_FIELD_ZOOM_FRAMES;

    if (zoom->frame == 0) return 1.0f;
    if (zoom->frame >= CTR_FIELD_ZOOM_FRAMES) return 2.0f;
    /* Slow at both ends, as the swoop's camera starts and lands. */
    return 1.0f + x * x * (3.0f - 2.0f * x);
}

float CtrFieldZoom_Offset(const CtrFieldZoom *zoom, int start)
{
    /* The point of the view that does not move lies at twice the start. */
    return (float)(2 * start) * (1.0f - CtrFieldZoom_Scale(zoom));
}
