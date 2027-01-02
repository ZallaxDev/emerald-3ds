/*
 * The 3D battle's stand-in for a room no shot fits in - a gym's maze, a
 * corridor, a cabin - made of the room's own tiles: its plain floor, open to
 * both sides, and a stretch of its own wall across the back. Which tiles is
 * data, chosen by eye (assets/voxel/battle_rooms.json): no count of metatiles
 * tells a wall from a shelf, or plain floor from the shadow on it. A room that
 * is not there is fought in as it is. voxel_battle.c picks it and ctr_voxel.c
 * draws it (BattleRoomBuild).
 */
#ifndef VOXEL_ROOM_H
#define VOXEL_ROOM_H

#include <stdbool.h>
#include <stdint.h>

/* A room that is called for only when more than this is shut (hundredths) is
 * the last resort: the whole reach is searched for a real place first. */
#define BATTLE_ROOM_LAST 50

#define ROOM_WALL_ROWS 3
#define ROOM_WALL_COLUMNS 4
#define ROOM_POOL_ROWS 6

/* A square of the room's that is not its plain floor or wall: what hangs on
 * the wall, a mat, a hole. Tiles from the picture's middle and from the wall;
 * z under 0 is the wall, -1 its lowest row. */
typedef struct
{
    int8_t x, z;
    uint16_t id;
} RoomSpot;

/* A piece of its furniture, standing: the model at cell (cellX, cellY) of its
 * map, whole, with its top-left corner at x, z. With a width, the upright pieces
 * of a map modelled as a mesh that stand on those cells (VoxelMesh_EmitPieces). */
typedef struct
{
    uint8_t cellX, cellY;
    int8_t x, z;
    uint8_t w, h;
} RoomProp;

typedef struct BattleRoom
{
    uint16_t layout;
    /* How much of the ground round the battlers is to be shut for it, in
     * hundredths: a cave's walls are its scenery until they close in. */
    uint8_t crowd;
    uint16_t floor;
    /* The row of floor at the wall's foot, with its shadow - or along the
     * shore, where the wall stands behind a pool of `pools` rows, the
     * furthest first. */
    uint16_t foot;
    uint8_t pools;
    uint16_t pool[ROOM_POOL_ROWS];
    /* The wall: how many metatiles wide, 0 none (the floor goes off into the
     * dark), and which pixel rows of them, counted up from its foot. */
    uint8_t columns, bottom, top;
    uint16_t wall[ROOM_WALL_ROWS][ROOM_WALL_COLUMNS];
    /* The row of the screen the wall's foot is on; and whether the wall is
     * its rows over and over, as a cave's cliffs are, up to the top of the
     * picture, rather than one wall that tall. */
    uint8_t line;
    bool stacked;
    uint8_t spots, props;
    const RoomSpot *spot;
    const RoomProp *prop;
} BattleRoom;

#endif
