#ifndef VOXEL_BAKE_GAME_H
#define VOXEL_BAKE_GAME_H

#include <stdbool.h>

void VoxelBakeGame_Load(const char *path);
/* The game stood in a map, as it is on being entered, with this layout. */
bool VoxelBakeGame_Enter(int group, int num, int layoutId);
/* ... and a script's setmetatile there. */
void VoxelBakeGame_SetBlock(int x, int y, unsigned block);
unsigned VoxelBakeGame_Block(int x, int y);
/* The maps with their own layouts, then with those scripts put in their place. */
unsigned VoxelBakeGame_Maps(void);
void VoxelBakeGame_Map(unsigned i, int *group, int *num, int *layoutId);

#endif
