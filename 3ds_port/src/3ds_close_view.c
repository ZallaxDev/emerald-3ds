/*
 * The areas that want a close view (3ds_close_view.h). To add one, add its
 * maps here, all the floors and rooms the player goes back and forth between,
 * so that the view does not change within it. They are Gyms and other built
 * places whose puzzle or maze counts on what the GBA's screen hid: a large
 * room alone is no reason, and caves are left as they are, by choice.
 * tests/close_view_test.py checks the table.
 */
#include "global.h"
#include "constants/maps.h"
#include "3ds_close_view.h"

static const u16 sCloseMaps[] =
{
    /* Holes that drop or throw the player to the other floor: which one
     * leads on is for trying, and trainers lie buried on the way. */
    MAP_LAVARIDGE_TOWN_GYM_1F,
    MAP_LAVARIDGE_TOWN_GYM_B1F,
    /* Warp panels between rooms set apart in the dark, further than the
     * GBA's screen reached. */
    MAP_MOSSDEEP_CITY_GYM,
    /* Warp panels from room to room, and the room of twelve of them. (1F has
     * none; its stairs go up and down to the rooms that do.) */
    MAP_AQUA_HIDEOUT_1F,
    MAP_AQUA_HIDEOUT_B1F,
    MAP_AQUA_HIDEOUT_B2F,
    /* Mazes, one a visit, with a scroll to find in each. */
    MAP_ROUTE110_TRICK_HOUSE_PUZZLE1,
    MAP_ROUTE110_TRICK_HOUSE_PUZZLE2,
    MAP_ROUTE110_TRICK_HOUSE_PUZZLE3,
    MAP_ROUTE110_TRICK_HOUSE_PUZZLE4,
    MAP_ROUTE110_TRICK_HOUSE_PUZZLE5,
    MAP_ROUTE110_TRICK_HOUSE_PUZZLE6,
    MAP_ROUTE110_TRICK_HOUSE_PUZZLE7,
    MAP_ROUTE110_TRICK_HOUSE_PUZZLE8,
    /* Gyms that are mazes: of rock, of dark (its circle of light hides less
     * of it on a taller screen), of electric barriers, of rooms chosen by
     * their doors and set apart as Mossdeep's, and of turning gates. */
    MAP_RUSTBORO_CITY_GYM,
    MAP_DEWFORD_TOWN_GYM,
    MAP_MAUVILLE_CITY_GYM,
    MAP_PETALBURG_CITY_GYM,
    MAP_FORTREE_CITY_GYM,
    /* Rooms and corridors behind doors that switches open and close. */
    MAP_NEW_MAUVILLE_INSIDE,
    /* A maze in the dark, built anew on every floor. */
    MAP_BATTLE_FRONTIER_BATTLE_PYRAMID_FLOOR,
};

bool CtrCloseView_Map(int mapGroup, int mapNum)
{
    for (unsigned i = 0; i < ARRAY_COUNT(sCloseMaps); ++i)
        if (MAP_GROUP(sCloseMaps[i]) == mapGroup && MAP_NUM(sCloseMaps[i]) == mapNum)
            return true;
    return false;
}

bool CtrCloseView_Wanted(void)
{
    /* Asked several times a frame, of a map that seldom changes. */
    static int sGroup = -1, sNum = -1;
    static bool sWanted;

    if (gSaveBlock1Ptr == NULL)
        return false;
    if (gSaveBlock1Ptr->location.mapGroup != sGroup || gSaveBlock1Ptr->location.mapNum != sNum)
    {
        sGroup = gSaveBlock1Ptr->location.mapGroup;
        sNum = gSaveBlock1Ptr->location.mapNum;
        sWanted = CtrCloseView_Map(sGroup, sNum);
    }
    return sWanted;
}
