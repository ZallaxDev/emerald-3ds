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
 * The battle camera: lower and closer than the field's, so that the ground
 * the battlers stand on fills the scene, but never so low that the view
 * reaches the horizon (at 30 degrees the top of the screen meets the ground
 * some 16 tiles away, inside what the world builds anyway). The field of
 * view is the field camera's (voxel_camera.c).
 */
#define VOXEL_BATTLE_PITCH 30.0f
#define VOXEL_BATTLE_DISTANCE 7.0f
#define VOXEL_BATTLE_FOV 35.0f

/*
 * The shot for a room that has no space for that one: a little steeper and
 * closer, so that the floor it needs in front of the near battler and behind
 * the far one comes down to 4.9 tiles north to south from 7.7
 * (tests/voxel_stage_test.c). A gym's room is five or six tiles of floor
 * deep, which is why the battlers used to end up against its walls. It is
 * taken only where the open shot fits nowhere within reach of the player.
 *
 * The pitch is one of the five the field camera itself is used at (34, 37,
 * 40, 43, 46 - 3ds_settings.c), so a battle never draws the world from an
 * angle the player does not see every day, and it is the gentlest of them
 * that buys a whole tile of floor: the steeper the shot, the more the
 * battlers' own flat sprites read as stickers laid on the ground, and the
 * fewer tiles of the 16-pixel ground are left to fill the screen.
 */
#define VOXEL_BATTLE_CLOSE_PITCH 37.0f
#define VOXEL_BATTLE_CLOSE_DISTANCE 4.5f

/*
 * And the shot for a corridor: a gym's corridor is two cells wide, and the
 * two battlers' feet stand 2.7 tiles apart in the open shot and 2.0 in the
 * closer one, so in neither can both of them be on its floor. This one puts
 * them 1.7 tiles apart and asks for 3.8 tiles of floor north to south. Its
 * pitch is the last rung of the field camera's own ladder but one, and 3.6
 * tiles is as close as the 16-pixel ground is worth drawing from - a tile
 * fills a fifth of the screen there - which is why there is no shot after
 * it: where even this one does not fit, the search keeps the battlers on
 * whatever is drawn rather than over the black.
 */
#define VOXEL_BATTLE_TIGHT_PITCH 43.0f
#define VOXEL_BATTLE_TIGHT_DISTANCE 3.6f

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
 * It also chooses the shot: `pitch` and `distance` for VoxelCamera_Frame.
 * That is the battle's own pose above, unless no spot within reach of the
 * player leaves the room it needs, when the closer one is taken instead
 * (VOXEL_BATTLE_CLOSE_PITCH) - a gym's room, a cave's gallery.
 *
 * Begin once per battle, with the instances built (VoxelWorld_BuildInstances);
 * then Step once a frame, reading that many more cells of the world and then
 * scoring that many more candidate spots, until it returns true with the
 * answer.
 */
void VoxelBattle_BeginStage(void);
bool VoxelBattle_StepStage(unsigned cells, unsigned candidates, float *targetX, float *targetZ,
                           float *ground, float *pitch, float *distance);

/* A contact shadow under a battler or a trainer, in GBA coordinates: its
 * centre and its radii. */
typedef struct
{
    float x, y, rx, ry;
} VoxelBattleShadow;

/* The battlers on screen whose feet touch the ground and that the game gives
 * no shadow of its own (a floating Pokemon has one). Returns how many. */
unsigned VoxelBattle_Shadows(VoxelBattleShadow *out, unsigned max);

#endif
