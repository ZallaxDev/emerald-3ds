/*
 * The 3D battle: the voxel world drawn as a battle's scenery.
 *
 * The battle's own picture - its Pokemon, the healthboxes, the text box,
 * the move animations - stays the game's, composed over the world where the
 * GBA draws its scenery on BG3 (3ds_video.c, RenderBattleWorld). This module
 * is the game's side of it: where in the map the battle stands, and where
 * the battlers' feet are on the screen.
 *
 * Like voxel_world.h it carries no game types: ctr_voxel.c and the 2D
 * compositor, which own the GPU, include it.
 */
#ifndef CTR_VOXEL_BATTLE_H
#define CTR_VOXEL_BATTLE_H

#include <stdbool.h>

/*
 * The proportion, a rule no shot may break (tests/voxel_stage_test.c): how
 * many pixels of the top screen a tile of the ground takes across, at most at
 * the near battler's feet and at the bottom of the picture, and at least at
 * the far battler's. The battlers are pictures of 64 pixels drawn at 1.4
 * (CTR_BATTLE_ZOOM): some 90 for a Pokemon or a trainer.
 */
#define VOXEL_BATTLE_NEAR_PX 46.0f
#define VOXEL_BATTLE_FRONT_PX 52.0f
#define VOXEL_BATTLE_FAR_PX 24.0f

/*
 * The shots: one family, in which only the pitch is free. The battlers' feet
 * are where the game draws them, 192 and 140 rows down the screen or so, and
 * the near one's ground is to be drawn a fifth larger than the far one's. A
 * level ground's tiles shrink evenly to nothing at the horizon, so that puts
 * the horizon at one height of the screen for good: this many pixels over its
 * middle. At a pitch the lens is then HORIZON / tan(pitch) pixels.
 *
 * The size is set at FULL_PITCH: a tile at the target MIDDLE pixels wide, some
 * 45 at the near battler's feet and 38 at the far one's. What stands on the
 * ground is drawn cos(pitch) as tall as it is wide, so a lower camera makes
 * the same trees and houses taller and the picture looks closer: it goes back
 * as much as that, and a wall is as tall on screen from any of them
 * (voxel_stage.inc, StageShot).
 */
#define VOXEL_BATTLE_HORIZON 377.6f
#define VOXEL_BATTLE_MIDDLE_PX 37.95f
#define VOXEL_BATTLE_FULL_PITCH 36.0f
/*
 * The pictures' own pitch is asin(1/4) = 14.5 degrees: the bases the GBA
 * stands its battlers on are circles drawn 128 pixels by 32. From there the
 * ground is a strip and what is on it hides it; the field is seen from far
 * higher. So the battle's own shot is between the two, and the search climbs
 * from it only as far as a place asks for.
 */
#define VOXEL_BATTLE_PITCHES {28.0f, 32.0f, 36.0f, 43.0f}

/* The game is in a battle (gMain.inBattle): from the battle's first frame
 * to its last, through the bag and the party screen it opens. */
bool VoxelBattle_GameInBattle(void);
/* A link battle, whose intro shows its VS frame on BG1 and BG2. */
bool VoxelBattle_IsLink(void);

/*
 * Chooses where the battle stands: the point of the world the battle camera
 * looks at (world tiles) and the height of the ground there. Searched near
 * the player for the spot whose ground under the two battlers is open and
 * of the kind the battle is about (the grass a wild Pokemon came out of,
 * the water of a surfing or fishing battle, the floor of a room), level,
 * with nothing tall standing in front of either battler, nothing outside
 * the map on screen, and the open floor the shot needs in front of the near
 * battler and behind each of them.
 *
 * It also chooses the shot, for VoxelCamera_Frame: the lowest of the pitches
 * above that fits. Where none fits a room, the answer is a room made of its
 * tiles (VoxelBattle_Room), and where to stand in it.
 *
 * Begin once per battle, with the instances built (VoxelWorld_BuildInstances);
 * then Step once a frame, reading that many more cells of the world and then
 * scoring that many more candidate spots, until it returns true with the
 * answer.
 */
void VoxelBattle_BeginStage(void);
bool VoxelBattle_StepStage(unsigned cells, unsigned candidates, float *targetX, float *targetZ,
                           float *ground, float *pitch, float *distance, float *fov);

/*
 * A battler's or a trainer's picture as the shadow it casts is drawn from
 * (bworld.inc, BattleWorldCasts), in GBA coordinates: its centre, the line of
 * ground its feet stand on - a floating Pokemon's is under it, and so is its
 * shadow - and the matrix from its texels to the screen, from its middle.
 */
typedef struct
{
    float x, y, ground;
    /* How far over that line its lowest point is at rest: a floating one's
     * shadow is right under it all the same. */
    float hover;
    float a, b, c, d;
    /* Where a point a pixel higher falls: this much across and down. */
    float slideX, slideY;
    float alpha;
    uint16_t tile;
    uint8_t palette;
    bool flipX, flipY;
    /* What stands on the ground further back is drawn that much higher, pixels
     * over the lowest foot, at the edges of the picture's eight columns from
     * the left: a bicycle's back wheel, a beast's hind legs. */
    int8_t rise[9];
} VoxelBattleCast;

/* The shadows the battle's sprites cast this frame, along the sun or the moon
 * as the world's own shadows fall (the hour's), or a room's lamp. */
unsigned VoxelBattle_Casts(VoxelBattleCast *out, unsigned max);

/* The room made of this one's tiles that the battle stands in instead of it
 * (voxel_room.h), once the stage is known; NULL, the world itself. */
struct BattleRoom;
const struct BattleRoom *VoxelBattle_Room(void);

/* Marks the metatiles the battle's room of that layout is made of, if it has
 * one, for the atlas to hold them wherever in the map the battle starts
 * (VoxelWorld_MarkUsedMetatiles). */
void VoxelBattle_MarkRoom(uint16_t layoutId, uint8_t *used);
/* The ground the battle's shot shows, in tiles from its target: the row a
 * `line`-th row of the screen is on, the one the last is, and half the width of
 * each; and how high what stands on the first must be to fill the picture over
 * it, in the widest shake. */
void VoxelBattle_Ground(float line, float *back, float *front, float *backHalf, float *frontHalf, float *tall);

#endif
