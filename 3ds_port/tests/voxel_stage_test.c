/*
 * The 3D battle's stage search (src/voxel/voxel_stage.inc) over rooms built
 * by hand, which is all that unit needs: the cells of its grid.
 *
 * It checks the two things the search was getting wrong in a small room - a
 * battler put inside a wall, and a battler with a wall right at its back -
 * and that an open map is still framed exactly as it was. It also prints the
 * floor each shot asks for and what the search costs a spot, the numbers the
 * shots are chosen by.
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

/* ── Rooms ──────────────────────────────────────────────────────────────── */

/* Every cell plain open ground, as a route's middle is. */
static void Open(void)
{
    memset(sGrid, 0, sizeof(sGrid));
    for (int z = 0; z < GRID_H; ++z)
        for (int x = 0; x < GRID_W; ++x)
            sGrid[z][x].kind = GROUND_PLAIN;
}

/*
 * A room of floor `w` by `d` cells with its north-west corner at world
 * (x0, z0): a wall `wall` tiles high along its north side and its two sides,
 * and the black filler of an indoor map everywhere else - which is a gym's
 * room (Petalburg's are nine cells across and five or six deep, with the
 * black between them, data/layouts/PetalburgCity_Gym).
 */
static void Room(int x0, int z0, int w, int d, float wall)
{
    memset(sGrid, 0, sizeof(sGrid));
    for (int z = 0; z < GRID_H; ++z)
        for (int x = 0; x < GRID_W; ++x)
        {
            StageCell *cell = &sGrid[z][x];
            int wx = sGridX + GRID_X0 + x, wz = sGridZ + GRID_Z0 + z;

            if (wx >= x0 && wx < x0 + w && wz >= z0 && wz < z0 + d)
                continue; /* the floor */
            cell->kind = GROUND_VOID;
            cell->blocked = true;
            /* The wall the room is drawn with: its north row and its sides,
             * one cell thick, as the rooms are modelled. */
            if (wx >= x0 - 1 && wx <= x0 + w && wz >= z0 - 1 && wz <= z0 + d - 1)
            {
                cell->kind = GROUND_PLAIN;
                cell->top = wall;
            }
        }
}

/* Where the two battlers' feet fall for the best spot found, in world cells. */
static void Feet(const StageHunt *h, int side, int *x, int *z)
{
    *x = (int)floorf(h->bestX + h->search.feetX[side]);
    *z = (int)floorf(h->bestZ + h->search.feetZ[side]);
}

static const StageCell *FeetCell(const StageHunt *h, int side)
{
    int x, z;

    Feet(h, side, &x, &z);
    return CellAtCell(x, z);
}

/* The whole search in one go, from the player's tile. */
static void Hunt(StageHunt *h, float px, float pz, void (*build)(void))
{
    static const uint8_t plain[2] = {GROUND_PLAIN, GROUND_PLAIN};

    StageHunt_Begin(h, px + 0.5f, pz + 0.5f, plain);
    build();
    while (!StageHunt_Step(h, 8))
        ;
}

static void HuntRoom(StageHunt *h, float px, float pz, int x0, int z0, int w, int d, float wall)
{
    static const uint8_t plain[2] = {GROUND_PLAIN, GROUND_PLAIN};

    StageHunt_Begin(h, px + 0.5f, pz + 0.5f, plain);
    Room(x0, z0, w, d, wall);
    while (!StageHunt_Step(h, 8))
        ;
}

/* ── What each shot asks for ────────────────────────────────────────────── */

static void ReportShots(void)
{
    static const uint8_t plain[2] = {GROUND_PLAIN, GROUND_PLAIN};

    printf("shot      eye            feet (player)   feet (enemy)   span  floor needed\n");
    for (unsigned v = 0; v < STAGE_VIEWS; ++v)
    {
        StageSearch s;
        float south, north;

        StageSearch_Init(&s, sStageViews[v].pitch, sStageViews[v].distance, plain);
        /* A wall two tiles high in front, and the near one's own back. */
        south = s.feetZ[0] + 2.0f * s.frontPerHeight;
        north = s.feetZ[1] - s.needBack[1];
        printf("%2.0f deg %.1f  (%.2f, %.2f)  (%+.2f, %+.2f)  (%+.2f, %+.2f)  %.2f  %.2f tiles "
               "(%+.2f south, %+.2f north)\n",
               (double)sStageViews[v].pitch, (double)sStageViews[v].distance,
               (double)s.view.eyeY, (double)s.view.eyeZ,
               (double)s.feetX[0], (double)s.feetZ[0], (double)s.feetX[1], (double)s.feetZ[1],
               (double)(s.feetX[1] - s.feetX[0]), (double)(south - north),
               (double)south, (double)north);
        /* The eye is where VoxelCamera_Frame puts it: `distance` south of the
         * target and tan(pitch) of that above it. */
        assert(fabsf(s.view.eyeZ - sStageViews[v].distance) < 0.001f);
        assert(fabsf(s.view.eyeY - sStageViews[v].distance
                     * tanf(sStageViews[v].pitch * DEG_TO_RAD)) < 0.001f);
        /* The bottom of the shot is the near battler's own feet. */
        {
            float x, z;

            ScreenToGround(&s.view, GbaToScreenX(120.0f), (float)(CTR_GAME_HEIGHT - 48), &x, &z);
            assert(fabsf(z - s.feetZ[0]) < 0.01f);
        }
        /* A wall as far behind as the shot asks has its foot exactly on the
         * line of the battler's picture the shots are chosen by, and no
         * lower (STAGE_BACK_SHARE). */
        for (int side = 0; side < 2; ++side)
        {
            float sx = 0.0f, sy = 0.0f, feet, line;
            bool seen;

            feet = GbaToScreenY(side == 0 ? FEET_PLAYER_Y : FEET_ENEMY_Y);
            line = s.rect[side][1] + STAGE_BACK_SHARE * (feet - s.rect[side][1]);
            seen = Project(&s.view, 0.0f, 0.0f, s.feetZ[side] - s.needBack[side], &sx, &sy);
            assert(seen && fabsf(sy - line) < 0.5f);
        }
    }
    /*
     * Every shot after the first asks for less of a room than the one before
     * it: a whole tile less of floor north to south, so that trying it can
     * win a room the one before lost and the ladder is worth climbing, and
     * less of each single thing the search measures - the floor in front of
     * the near battler, the clearance behind each of them, and the span their
     * feet stand apart across a corridor.
     */
    for (unsigned v = 1; v < STAGE_VIEWS; ++v)
    {
        StageSearch wide, tight;
        float needWide, needTight;

        StageSearch_Init(&wide, sStageViews[v - 1].pitch, sStageViews[v - 1].distance, plain);
        StageSearch_Init(&tight, sStageViews[v].pitch, sStageViews[v].distance, plain);
        needWide = wide.feetZ[0] + 2.0f * wide.frontPerHeight
                 - (wide.feetZ[1] - wide.needBack[1]);
        needTight = tight.feetZ[0] + 2.0f * tight.frontPerHeight
                  - (tight.feetZ[1] - tight.needBack[1]);
        assert(needTight < needWide - 1.0f);
        assert(tight.frontPerHeight < wide.frontPerHeight);
        assert(tight.needBack[0] < wide.needBack[0]);
        assert(tight.needBack[1] < wide.needBack[1]);
        assert(tight.feetX[1] - tight.feetX[0] < wide.feetX[1] - wide.feetX[0]);
    }
}

/* ── The searches ───────────────────────────────────────────────────────── */

static void TestOpenGround(void)
{
    StageHunt h;

    Hunt(&h, 0.0f, 0.0f, Open);
    /* Nothing to avoid: the spot is the player's own, in the open shot, and
     * the shot asks for nothing it has not got. */
    assert(h.bestView == 0);
    assert(h.bestLack == 0.0f);
    assert(fabsf(h.bestX - h.baseX) < 0.001f && fabsf(h.bestZ - h.baseZ) < 0.001f);
    printf("open ground: the player's own spot, shot 0, score %.1f\n", (double)h.bestScore);
}

static void TestGymRoom(void)
{
    StageHunt h;
    int px, pz, ex, ez;

    /* A gym's room: nine cells across, five deep, walls two tiles high, the
     * player in the middle of it. */
    HuntRoom(&h, 4.0f, 2.0f, 0, 0, 9, 5, 2.0f);
    Feet(&h, 0, &px, &pz);
    Feet(&h, 1, &ex, &ez);
    printf("gym room 9x5: shot %u, spot %+.1f,%+.1f from the player, lacks %.2f, score %.1f\n"
           "              player's feet (%d, %d) %s, enemy's (%d, %d) %s\n",
           h.bestView, (double)(h.bestX - h.baseX), (double)(h.bestZ - h.baseZ),
           (double)h.bestLack, (double)h.bestScore,
           px, pz, FeetCell(&h, 0)->top > STAGE_TALL ? "IN THE WALL" : "on the floor",
           ex, ez, FeetCell(&h, 1)->top > STAGE_TALL ? "IN THE WALL" : "on the floor");
    /* Neither battler stands inside the walls or in the black outside. */
    for (int side = 0; side < 2; ++side)
    {
        const StageCell *cell = FeetCell(&h, side);

        assert(cell->kind != GROUND_VOID);
        assert(cell->top <= STAGE_TALL);
    }
    /* The open shot does not fit in five tiles of floor - it asks for 6.8 -
     * so the closer one is taken, and in it the room has the floor it asks
     * for. */
    assert(h.bestView == 1);
    assert(h.bestLack == 0.0f);
    /* The enemy's back is clear of the north wall by what the shot asks. */
    {
        int x, z;
        float gap;

        Feet(&h, 1, &x, &z);
        gap = h.bestZ + h.search.feetZ[1];
        for (z = (int)floorf(gap) - 1; z >= (int)floorf(gap) - STAGE_LOOK; --z)
            if (CellAtCell(x, z)->top > STAGE_TALL)
                break;
        assert(gap - ((float)z + 1.0f) >= h.search.needBack[1] - 0.001f);
    }
}

static void TestRoomThatFitsTheOpenShot(void)
{
    StageHunt h;

    /* A hall: nine across and twelve deep holds the open shot, so nothing
     * about the framing changes. */
    HuntRoom(&h, 4.0f, 6.0f, 0, 0, 9, 12, 2.0f);
    printf("hall 9x12: shot %u, spot %+.1f,%+.1f, lacks %.2f, score %.1f\n",
           h.bestView, (double)(h.bestX - h.baseX), (double)(h.bestZ - h.baseZ),
           (double)h.bestLack, (double)h.bestScore);
    assert(h.bestView == 0);
    assert(h.bestLack == 0.0f);
}

static void TestCorridor(void)
{
    StageHunt h;
    bool inside = false;

    /*
     * The worst a room can be: a corridor two cells wide between blocks, as
     * Mauville's gym is. The battlers' feet stand 2.7 tiles apart in the open
     * shot and 2.2 in the closer one, so neither of those fits them on two
     * cells of floor at all; the tight shot's 1.7 does, but only laid about
     * the cell grid itself (StageHunt_Sweep). The blocks stay nearer their
     * backs than any shot asks - nothing can be done about that in a corridor
     * - but both of them stand on its floor.
     */
    HuntRoom(&h, 4.0f, 6.0f, 4, 0, 2, 14, 2.0f);
    for (int side = 0; side < 2; ++side)
    {
        const StageCell *cell = FeetCell(&h, side);

        if (cell->kind == GROUND_VOID || cell->top > STAGE_TALL)
            inside = true;
    }
    printf("corridor 2x14: shot %u, spot %+.1f,%+.1f, lacks %.2f, score %.1f, %s\n",
           h.bestView, (double)(h.bestX - h.baseX), (double)(h.bestZ - h.baseZ),
           (double)h.bestLack, (double)h.bestScore,
           inside ? "A BATTLER IN A BLOCK OR THE BLACK" : "both battlers on its floor");
    assert(!inside);
    assert(h.bestView == STAGE_VIEWS - 1);
    assert(h.bestLack > 0.0f);
}

static void TestBackAgainstAWall(void)
{
    StageHunt h;
    float gap;
    int x, z;

    /*
     * Open ground with one wall running east to west, and the player two
     * tiles south of it: the far battler would stand with its back a quarter
     * of a tile off the wall, so the spot has to move south until there is
     * the floor behind it the shot asks for. It is the gym room's fault in
     * the open, where there is somewhere to move to.
     */
    StageHunt_Begin(&h, 6.5f, 6.5f, (const uint8_t[2]){GROUND_PLAIN, GROUND_PLAIN});
    Open();
    for (int gz = 0; gz < GRID_H; ++gz)
        for (int gx = 0; gx < GRID_W; ++gx)
        {
            int wz = sGridZ + GRID_Z0 + gz;

            if (wz == 3)
                sGrid[gz][gx].top = 2.0f; /* the wall */
            else if (wz < 3)
                sGrid[gz][gx].kind = GROUND_VOID; /* behind it, out of the world */
        }
    while (!StageHunt_Step(&h, 8))
        ;
    gap = h.bestZ + h.search.feetZ[1];
    x = (int)floorf(h.bestX + h.search.feetX[1]);
    for (z = (int)floorf(gap) - 1; z >= (int)floorf(gap) - STAGE_LOOK; --z)
        if (CellAtCell(x, z)->top > STAGE_TALL)
            break;
    printf("wall at z=3, player at z=6: shot %u, spot %+.1f,%+.1f, the enemy's back %.2f tiles "
           "clear of it (asks %.2f)\n",
           h.bestView, (double)(h.bestX - h.baseX), (double)(h.bestZ - h.baseZ),
           (double)(gap - ((float)z + 1.0f)), (double)h.search.needBack[1]);
    /* There is open ground to move to, so the open shot is kept and the
     * battler is clear of the wall. */
    assert(h.bestView == 0);
    assert(h.bestLack == 0.0f);
    assert(gap - ((float)z + 1.0f) >= h.search.needBack[1] - 0.001f);
}

/* ── What it costs ────────────────────────────────────────────── */

/*
 * The search runs a slice a frame while the battle loads, so what it costs is
 * the frames it takes at the budget ctr_voxel.c gives it, eight spots scored
 * whole a frame (VOXEL_BATTLE_STAGE_SPOTS): an open map's spots are mostly
 * scored whole, and the tighter sweeps, four times as many spots, throw
 * almost every one away on the feet alone (StageScore's bound).
 */
static void ReportCost(void)
{
    static const uint8_t plain[2] = {GROUND_PLAIN, GROUND_PLAIN};
    static const struct
    {
        const char *name;
        float px, pz;
        int x0, z0, w, d;
    } cases[] = {
        {"open ground", 0.0f, 0.0f, 0, 0, 0, 0},
        {"hall 9x12", 4.0f, 6.0f, 0, 0, 9, 12},
        {"gym room 9x5", 4.0f, 2.0f, 0, 0, 9, 5},
        {"corridor 2x14", 4.0f, 6.0f, 4, 0, 2, 14},
    };

    for (unsigned c = 0; c < sizeof(cases) / sizeof(cases[0]); ++c)
    {
        const unsigned rounds = 100, budget = 8;
        unsigned frames = 0, sweeps = 1;
        clock_t t0;
        double ms;

        t0 = clock();
        for (unsigned i = 0; i < rounds; ++i)
        {
            StageHunt h;

            StageHunt_Begin(&h, cases[c].px + 0.5f, cases[c].pz + 0.5f, plain);
            if (cases[c].w > 0)
                Room(cases[c].x0, cases[c].z0, cases[c].w, cases[c].d, 2.0f);
            else
                Open();
            frames = 0;
            while (!StageHunt_Step(&h, budget))
                ++frames;
            ++frames;
            sweeps = h.view + 1u;
        }
        ms = 1000.0 * (double)(clock() - t0) / (double)CLOCKS_PER_SEC / (double)rounds;
        printf("cost: %-14s %u sweeps, %u frames at %u spots a frame, %.2f ms a search here\n",
               cases[c].name, sweeps, frames, budget, ms);
    }
}

int main(void)
{
    ReportShots();
    TestOpenGround();
    TestRoomThatFitsTheOpenShot();
    TestGymRoom();
    TestCorridor();
    TestBackAgainstAWall();
    ReportCost();
    printf("voxel stage: all good\n");
    return 0;
}
