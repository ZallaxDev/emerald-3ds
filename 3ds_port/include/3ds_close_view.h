#ifndef CTR_CLOSE_VIEW_H
#define CTR_CLOSE_VIEW_H

#include <stdbool.h>

/*
 * The areas that want a close view: puzzles that count on the player not
 * seeing the whole of them. The GBA showed 15x10 metatiles round the player;
 * the 3DS shows 25x15 in 2D and, in the voxel world, up to eighteen rows
 * north, which gives away where a warp panel leads or the way through a
 * maze.
 *
 * Which areas they are is one table of maps, sCloseMaps (3ds_close_view.c),
 * and both renderers ask the one question below: the voxel camera comes
 * closer (voxel_camera.c), the 2D field is at twice its size (2D ZOOM's x2,
 * FieldZoomFrame in video/present.inc), which shows 12x7. The player's own options are neither changed nor saved.
 */

/* Whether that map is in the table. */
bool CtrCloseView_Map(int mapGroup, int mapNum);
/* Whether the map the player is on is: it changes as the map does, with the
 * screen black in a warp. (None of them joins another map on foot.) */
bool CtrCloseView_Wanted(void);

/*
 * The voxel camera there: no flatter than this pitch and no further than this
 * distance (voxel_camera.h's: along the ground, in tiles), whatever the PITCH
 * and ZOOM options say; a camera already nearer stays there. Together they
 * see 7 rows north, 4 south and 6 columns either side of the player, about
 * the area of the GBA's screen. The distance alone would not do: at the
 * flattest pitch it still sees 10 rows north. The pitch is the steepest the
 * option has.
 */
#define CTR_CLOSE_VIEW_PITCH 46.0f
#define CTR_CLOSE_VIEW_DISTANCE 7.7f

static inline void CtrCloseView_Limit(bool close, float *pitch, float *distance)
{
    if (!close)
        return;
    if (*pitch < CTR_CLOSE_VIEW_PITCH)
        *pitch = CTR_CLOSE_VIEW_PITCH;
    if (*distance > CTR_CLOSE_VIEW_DISTANCE)
        *distance = CTR_CLOSE_VIEW_DISTANCE;
}

#endif
