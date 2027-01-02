/*
 * The 3D battle's stage search (src/voxel/voxel_stage.inc) over places built
 * by hand, which is all that unit needs: the cells it asks for (StageRead).
 *
 * The proportion first: every shot the search may take draws the world one
 * size beside the battlers' pictures, and never larger. Then what it looks
 * for in a place: the battlers on one floor, the line of sight to them clear
 * of trees, walls and mountains, no black, and a spot further off before
 * anything else gives.
 */
#include <assert.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "3ds_video.h"
#include "ctr_battle_layout.h"
#include "voxel_battle.h"

#include "voxel_stage.inc"

/* --- Places ------------------------------------------------------------- */

/* The place a test is in: its cells by where they are in the world. */
static void (*sPlace)(StageCell *cell, int x, int z);

static void StageRead(StageCell *cell, int x, int z)
{
    memset(cell, 0, sizeof(*cell));
    sPlace(cell, x, z);
}

static void Open(StageCell *cell, int x, int z)
{
    (void)cell; (void)x; (void)z; /* plain open ground, as a route's middle */
}

/* A floor of `w` by `d` from the origin, its north and side walls two tiles
 * high and the black of an indoor map round them. */
static void Room(StageCell *cell, int x, int z, int w, int d)
{
    if (x >= 0 && x < w && z >= 0 && z < d)
        return;
    cell->blocked = true;
    if (x >= -1 && x <= w && z >= -1 && z < d)
        cell->top = 2.0f;
    else
        cell->kind = GROUND_VOID;
}

static void Hall(StageCell *cell, int x, int z) { Room(cell, x, z, 20, 16); }
static void Gym(StageCell *cell, int x, int z) { Room(cell, x, z, 9, 7); }
static void Corridor(StageCell *cell, int x, int z) { Room(cell, x, z, 2, 14); }

/* Trees, all along, two rows south of the player's spot. */
static void TreesInFront(StageCell *cell, int x, int z)
{
    (void)x;
    if (z == 2 || z == 3) { cell->top = 2.4f; cell->blocked = true; }
}

/* A mountain four tiles high from the third row south: ground, no object. */
static void MountainInFront(StageCell *cell, int x, int z)
{
    (void)x;
    if (z >= 3) cell->lift = 4.0f;
}

/* A terrace a tile higher from two columns east of the player on. */
static void Terrace(StageCell *cell, int x, int z)
{
    (void)z;
    if (x >= 2) cell->lift = 1.0f;
}

/* A clearing of open ground ten tiles east, in a wood. */
static void Clearing(StageCell *cell, int x, int z)
{
    if (x < 5 && !(x == 0 && z == 0)) { cell->top = 2.4f; cell->blocked = true; }
}

static void Shore(StageCell *cell, int x, int z)
{
    (void)x;
    if (z < 2) cell->kind = GROUND_WATER;
}

/* A low mound just south of where the far battler would stand: it hides the
 * ground at its feet, not the battler. */
static void Mound(StageCell *cell, int x, int z)
{
    if (x >= 3 && x <= 5 && z >= -2 && z <= -1) cell->lift = 1.0f;
}

/* A bridge's deck, five columns by nine rows, three tiles over the sea and
 * railed all round. */
static void Deck(StageCell *cell, int x, int z)
{
    if (x < -3 || x > 3 || z < -5 || z > 5)
    {
        cell->kind = GROUND_WATER;
        return;
    }
    cell->lift = 3.0f;
    if (x == -3 || x == 3 || z == -5 || z == 5) { cell->top = 0.8f; cell->blocked = true; }
}

/* A shelf two tiles up, its foot open ground: who is on it stays on it. */
static void Shelf(StageCell *cell, int x, int z)
{
    (void)x;
    if (z >= -8 && z < 4) cell->lift = 2.0f;
}

static StageHunt Hunt(const char *name, void (*place)(StageCell *, int, int), int x, int z, bool doubles,
                      uint8_t ground)
{
    const uint8_t want[2] = {ground, ground};
    StageHunt h;

    sPlace = place;
    StageHunt_Begin(&h, x + 0.5f, z + 0.5f, doubles, want, false);
    while (!StageHunt_Step(&h, 96, 8))
        ;
    printf("%-18s shot %u, spot %+.1f,%+.1f, covered %.2f, black %.2f, feet %s; %u spots, %u cells\n", name,
           h.bestShot, (double)(h.bestX + h.nearX - h.playerX), (double)(h.bestZ + h.nearZ - h.playerZ),
           (double)h.faults.cover, (double)h.faults.black, h.faults.feet ? "BAD" : "good", h.scored, sGridRead);
    return h;
}

/* --- Where no shot fits --------------------------------------------------- */

/* A maze: corridors three cells wide between walls two cells tall, black
 * round it. */
static void Maze(StageCell *cell, int x, int z)
{
    if (x < 0 || x >= 10 || z < 0 || z >= 15)
        cell->kind = GROUND_VOID;
    else if (z % 5 >= 2)
        return;
    cell->blocked = true;
    cell->top = cell->kind == GROUND_VOID ? 0.0f : 1.5f;
}

static void TestCrowded(void)
{
    StageHunt h = Hunt("maze", Maze, 4, 8, false, GROUND_PLAIN);

    assert(StageCrowded(&h.faults, STAGE_CROWDED));
    /* an open place keeps the world */
    h = Hunt("hall again", Hall, 9, 8, false, GROUND_PLAIN);
    assert(!StageCrowded(&h.faults, STAGE_CROWDED));
}

/* --- The proportion ----------------------------------------------------- */

/* Pixels a tile across takes at a point of the ground. */
static float TilePixels(const BattleView *v, float x, float z)
{
    float ax, ay, bx, by;
    bool seen = Project(v, x - 0.5f, 0.0f, z, &ax, &ay) && Project(v, x + 0.5f, 0.0f, z, &bx, &by);

    assert(seen);
    return bx - ax;
}

static void TestProportion(void)
{
    const uint8_t plain[2] = {GROUND_PLAIN, GROUND_PLAIN};
    float first = 0.0f;

    for (unsigned i = 0; i < STAGE_SHOTS; ++i)
        for (int doubles = 0; doubles < 2; ++doubles)
        {
            StageSearch s;
            float x, z, near, far, front, distance, fov;

            StageShot(sStagePitch[i], &distance, &fov);
            StageSearch_Init(&s, sStagePitch[i], distance, fov, doubles, plain);
            near = TilePixels(&s.view, s.feetX[0], s.feetZ[0]);
            far = TilePixels(&s.view, s.feetX[1], s.feetZ[1]);
            ScreenToGround(&s.view, CTR_GAME_WIDTH / 2, CTR_GAME_HEIGHT, &x, &z);
            front = TilePixels(&s.view, x, z);
            printf("shot %u%s: a tile is %.1f px at the near battler, %.1f at the far one, %.1f at the front\n",
                   i, doubles ? " doubles" : "", (double)near, (double)far, (double)front);
            assert(near <= VOXEL_BATTLE_NEAR_PX && front <= VOXEL_BATTLE_FRONT_PX && far >= VOXEL_BATTLE_FAR_PX);
            if (i == 0 && !doubles) first = near * cosf(sStagePitch[i] * DEG_TO_RAD);
            /* what stands there is as tall in every shot (and no wider in the steepest) */
            if (!doubles && sStagePitch[i] <= VOXEL_BATTLE_FULL_PITCH)
                assert(fabsf(near * cosf(sStagePitch[i] * DEG_TO_RAD) - first) < 0.5f);
            /* the eye where VoxelCamera_Frame puts it */
            assert(fabsf(s.view.eyeZ - distance) < 0.001f);
            assert(fabsf(s.view.eyeY - distance * tanf(sStagePitch[i] * DEG_TO_RAD)) < 0.001f);
        }
}

/* The cell under a battler's feet in the shot taken. */
static StageCell FeetCell(const StageHunt *h, int battler)
{
    StageSearch s;
    float distance, fov;

    StageShot(sStagePitch[h->bestShot], &distance, &fov);
    StageSearch_Init(&s, sStagePitch[h->bestShot], distance, fov, h->doubles, h->want);
    return CellAtCell((int)floorf(h->bestX + s.feetX[battler]), (int)floorf(h->bestZ + s.feetZ[battler]));
}

/* --- The places --------------------------------------------------------- */

static void TestPlaces(void)
{
    StageHunt h;

    h = Hunt("open ground", Open, 0, 0, false, GROUND_PLAIN);
    assert(h.bestShot == 0 && StageGood(&h.faults));
    assert(fabsf(h.bestX + h.nearX - h.playerX) < 0.001f && fabsf(h.bestZ + h.nearZ - h.playerZ) < 0.001f);
    h = Hunt("open, doubles", Open, 0, 0, true, GROUND_PLAIN);
    assert(h.bestShot == 0 && StageGood(&h.faults));
    h = Hunt("hall 20x16", Hall, 9, 8, false, GROUND_PLAIN);
    assert(StageGood(&h.faults));
    h = Hunt("gym room 9x7", Gym, 4, 4, false, GROUND_PLAIN);
    assert(!h.faults.feet && h.faults.cover == 0.0f);
    /* too narrow for both: over no black, whatever else */
    h = Hunt("corridor 2x14", Corridor, 0, 6, false, GROUND_PLAIN);
    for (int i = 0; i < 2; ++i)
        assert(FeetCell(&h, i).kind != GROUND_VOID);
    h = Hunt("trees in front", TreesInFront, 0, 0, false, GROUND_PLAIN);
    assert(StageGood(&h.faults));
    h = Hunt("mountain in front", MountainInFront, 0, 1, false, GROUND_PLAIN);
    assert(StageGood(&h.faults));
    h = Hunt("terrace", Terrace, 0, 0, false, GROUND_PLAIN);
    assert(StageGood(&h.faults)); /* both on one level */
    h = Hunt("clearing far off", Clearing, 0, 0, false, GROUND_PLAIN);
    assert(StageGood(&h.faults));
    h = Hunt("mound", Mound, 0, 1, false, GROUND_PLAIN);
    assert(StageGood(&h.faults) && !h.faults.hid);
    h = Hunt("deck", Deck, 0, 2, false, GROUND_PLAIN);
    assert(!h.faults.feet && !h.faults.level);
    for (int i = 0; i < 2; ++i)
        assert(FeetCell(&h, i).lift == 3.0f && !FeetCell(&h, i).blocked);
    h = Hunt("shelf", Shelf, 0, 2, false, GROUND_PLAIN);
    for (int i = 0; i < 2; ++i)
        assert(!h.faults.level && FeetCell(&h, i).lift == 2.0f);
    h = Hunt("shore, surfing", Shore, 0, 1, false, GROUND_WATER);
    for (int i = 0; i < 2; ++i)
        assert(FeetCell(&h, i).kind == GROUND_WATER);
}

int main(void)
{
    clock_t start = clock();

    setvbuf(stdout, NULL, _IOLBF, 0);

    TestProportion();
    TestPlaces();
    TestCrowded();
    printf("voxel stage: all good (%.1f ms)\n", 1000.0 * (double)(clock() - start) / CLOCKS_PER_SEC);
    return 0;
}
