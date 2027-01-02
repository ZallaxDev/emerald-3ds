#ifndef CTR_FIELD_ZOOM_H
#define CTR_FIELD_ZOOM_H

#include <stdbool.h>

/*
 * The 2D field magnified twice (OPTIONS > GENERAL > SYSTEM > 2D ZOOM,
 * settings.txt field_zoom=1): every pixel of the world a 2x2 block of the
 * screen's, its windows, prompts and banners as they are. It rests at 1 or at
 * 2, whole pixels both; the sizes between are only crossed, in the move from one to the other
 * (pure state here, no SDK: video/present.inc steps and reads it).
 */

/* The part of the 400x240 view a screen at 2 shows, where it stands with
 * nothing in its way: the player's drawing in the middle of the screen. Its
 * sprite is 16x32 from 192, 88, but the drawing fills only the lower 22 rows,
 * 98 to 119: their middle, and not the sprite's, is what is centred.
 * field_camera.c moves it at the edges of a map. */
#define CTR_FIELD_ZOOM_LEFT 100
#define CTR_FIELD_ZOOM_TOP 49
#define CTR_FIELD_ZOOM_WIDTH 200
#define CTR_FIELD_ZOOM_HEIGHT 120

/* The move's length in the game's frames. */
#define CTR_FIELD_ZOOM_FRAMES 24u

typedef struct
{
    unsigned frame; /* 0 at 1:1, CTR_FIELD_ZOOM_FRAMES at 2 */
} CtrFieldZoom;

/* At the size asked for at once: nothing of the move is to be seen. */
void CtrFieldZoom_Snap(CtrFieldZoom *zoom, bool twice);
/* `steps` frames nearer to the size asked for, from wherever it is. */
void CtrFieldZoom_Step(CtrFieldZoom *zoom, bool twice, unsigned steps);
/* The size now: exactly 1 and exactly 2 at the ends. */
float CtrFieldZoom_Scale(const CtrFieldZoom *zoom);
/*
 * Where the view goes on the screen at that size, one axis: screen = view *
 * scale + the value returned, for the window that starts at `start` at 2. A
 * whole number at both ends, none at 1.
 */
float CtrFieldZoom_Offset(const CtrFieldZoom *zoom, int start);

/* Game side (field_camera.c): that window's start in the view now, held back
 * at the edges of the map the camera stops at. */
void FieldCamera_ZoomWindow(int *left, int *top);

#endif
