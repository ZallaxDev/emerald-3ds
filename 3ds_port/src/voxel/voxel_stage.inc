/*
 * Where the 3D battle stands: the shot, the ground it is scored over and the
 * search that picks the best of them. Included by voxel_battle.c, which
 * reads the world into the grid below, and by tests/voxel_stage_test.c,
 * which fills that grid by hand - nothing here touches the game or the GPU.
 *
 * A shot is a camera pose (pitch and distance; the battle camera always looks
 * north, because the whole world is built sheared for that one direction,
 * voxel_relief.h) and, from it, where on the ground the two battlers' feet
 * fall and how much open floor the shot asks for around them. The search
 * scores every spot within STAGE_REACH of the player in the open shot; only
 * where no spot in reach can hold that shot does it sweep them again in a
 * closer, steeper one, which asks for about half the room
 * (VOXEL_BATTLE_CLOSE_PITCH).
 *
 * Every penalty is bounded and in the same units, so that they can be
 * compared: a battler standing inside what the world draws - a wall, a tree,
 * the black outside a room - costs more than every framing fault together
 * (STAGE_FEET_FAULT), which is what keeps a Pokemon off the gym wall the
 * search used to put it on.
 */

#define DEG_TO_RAD (3.14159265358979323846f / 180.0f)

/* --- The shot ----------------------------------------------------------- */

/*
 * The camera looks north from the south, the target at the origin and the
 * ground there at height 0. It stands `distance` tiles south of the target
 * and tan(pitch) of that above it, which is where VoxelCamera_Frame puts it
 * (voxel_camera.c, Place): a pose, not a sphere, so the eye is further out
 * than `distance` alone. Screen points are the top screen's 400x240; the
 * battle's GBA picture lies on it at CTR_BATTLE_ZOOM, its point (120, 112)
 * on (200, 192) (3ds_video.c).
 */
typedef struct
{
    float eyeY, eyeZ, sinP, cosP, tanX, tanY;
} BattleView;

static void ViewInit(BattleView *v, float pitch, float distance)
{
    float p = pitch * DEG_TO_RAD;

    v->sinP = sinf(p);
    v->cosP = cosf(p);
    v->eyeY = distance * tanf(p);
    v->eyeZ = distance;
    v->tanY = tanf(VOXEL_BATTLE_FOV * 0.5f * DEG_TO_RAD);
    v->tanX = v->tanY * (float)CTR_GAME_WIDTH / (float)CTR_GAME_HEIGHT;
}

static float GbaToScreenX(float x) { return CTR_GAME_WIDTH / 2 + (x - 120.0f) * CTR_BATTLE_ZOOM; }
static float GbaToScreenY(float y) { return CTR_GAME_HEIGHT - 48 + (y - 112.0f) * CTR_BATTLE_ZOOM; }

/* The ground under a screen point, from the target. */
static void ScreenToGround(const BattleView *v, float sx, float sy, float *x, float *z)
{
    float nx = (sx - CTR_GAME_WIDTH / 2) / (CTR_GAME_WIDTH / 2);
    float ny = (CTR_GAME_HEIGHT / 2 - sy) / (CTR_GAME_HEIGHT / 2);
    /* forward (0, -sin, -cos), right (1, 0, 0), up (0, cos, -sin) */
    float dx = nx * v->tanX;
    float dy = -v->sinP + ny * v->tanY * v->cosP;
    float dz = -v->cosP - ny * v->tanY * v->sinP;
    float t = dy < -0.01f ? v->eyeY / -dy : 100.0f;

    *x = dx * t;
    *z = v->eyeZ + dz * t;
}

/* A point (x, h, z) from the target on the screen; false behind the eye. */
static bool Project(const BattleView *v, float x, float h, float z, float *sx, float *sy)
{
    float ry = h - v->eyeY, rz = z - v->eyeZ;
    float depth = -ry * v->sinP - rz * v->cosP;
    float up = ry * v->cosP - rz * v->sinP;

    if (depth < 0.1f)
        return false;
    *sx = CTR_GAME_WIDTH / 2 + x / (depth * v->tanX) * (CTR_GAME_WIDTH / 2);
    *sy = CTR_GAME_HEIGHT / 2 - up / (depth * v->tanY) * (CTR_GAME_HEIGHT / 2);
    return true;
}

/* --- What the ground is, around the player ------------------------------ */

enum
{
    GROUND_PLAIN,
    GROUND_GRASS,
    GROUND_SAND,
    GROUND_WATER,
    GROUND_VOID, /* nothing is drawn there: black indoors, past the map */
};

typedef struct
{
    uint8_t kind;
    bool blocked, slope;
    /* Height of what stands on the cell, tiles (0: nothing), and of its
     * ground in the world. */
    float top, lift;
} StageCell;

/* What counts as standing tall on a cell: a wall, a tree, a counter. */
#define STAGE_TALL 0.4f

/*
 * The cells the search reads, read once: around the player's spot, as far as
 * the target may move from it plus what a camera there shows and stands in
 * front of, and the tiles StageLack looks over past the battlers' feet. A
 * cell outside it reads as plain ground.
 */
#define STAGE_REACH 6
/* How far past a battler's feet the open floor is looked for, cells. */
#define STAGE_LOOK 6
#define GRID_X0 (-STAGE_REACH - 11)
#define GRID_X1 (STAGE_REACH + 11)
#define GRID_Z0 (-STAGE_REACH - 10)
#define GRID_Z1 (STAGE_REACH + 9)
#define GRID_W (GRID_X1 - GRID_X0 + 1)
#define GRID_H (GRID_Z1 - GRID_Z0 + 1)

static StageCell sGrid[GRID_H][GRID_W];
static int sGridX, sGridZ;

/* The cell at world cell x, z. */
static const StageCell *CellAtCell(int x, int z)
{
    static const StageCell sPlain = {GROUND_PLAIN, false, false, 0.0f, 0.0f};
    int gx = x - sGridX - GRID_X0, gz = z - sGridZ - GRID_Z0;

    if (gx < 0 || gx >= GRID_W || gz < 0 || gz >= GRID_H)
        return &sPlain;
    return &sGrid[gz][gx];
}

static const StageCell *CellAt(float x, float z)
{
    return CellAtCell((int)floorf(x), (int)floorf(z));
}

/* --- What a spot is worth ----------------------------------------------- */

/*
 * Where the battlers stand on the GBA picture (sBattlerCoords, the bottom of
 * their 64x64 pictures: battle_anim_mons.c), and the part of it each side's
 * pictures cover, singles and doubles together - each side moved as the game
 * moves it on the 3DS (ctr_battle_layout.h).
 */
#define FEET_PLAYER_X 72.0f
#define FEET_PLAYER_Y (110.0f + CTR_BATTLE_PLAYER_DROP)
#define FEET_ENEMY_X 176.0f
#define FEET_ENEMY_Y (70.0f - CTR_BATTLE_ENEMY_RISE)
static const float sSideRect[2][4] = {
    {16.0f, 40.0f + CTR_BATTLE_PLAYER_DROP, 128.0f, 112.0f + CTR_BATTLE_PLAYER_DROP}, /* the player's, x0 y0 x1 y1 */
    {128.0f, 8.0f - CTR_BATTLE_ENEMY_RISE, 224.0f, 76.0f - CTR_BATTLE_ENEMY_RISE},  /* the opponent's */
};

/*
 * The weights, and what each can take away at most. They are bounded so that
 * they mean something against one another: no shot is worse than one with
 * both pictures wholly covered, the screen black and no floor at all.
 */
#define STAGE_STEP_WEIGHT 0.5f   /* a tile away from the player's own spot */
#define STAGE_COVER_WEIGHT 24.0f /* one side's picture wholly covered */
#define STAGE_VOID_MAX 60.0f     /* the black the shot shows */
#define STAGE_LACK_WEIGHT 8.0f   /* a tile of the open floor the shot asks for */
#define STAGE_LACK_MAX 6.0f
/* What the ground at and around one side's feet can take away, short of the
 * fault: the eight cells around it (4 each) and its own kind, lie and lift. */
#define STAGE_SIDE_MAX 70.0f
/*
 * How high up a battler's picture the foot of what rises behind it may be
 * drawn, as a share of the picture's own height from its top down: the floor
 * behind the Pokemon has to reach at least that far up it for the Pokemon to
 * read as standing in front of a wall rather than against it. The whole
 * picture (0) is what a field asks for and no room in Hoenn can give; the
 * middle (0.5) leaves a gym's room framed as it was, with the wall across the
 * Pokemon's waist. A third is what the shots are chosen by.
 */
#define STAGE_BACK_SHARE 0.35f
/*
 * A battler standing inside what the world draws, a wall or a tree, or on top
 * of it: more than every framing fault together, so no shot however framed is
 * taken over one the battlers stand on open ground in. The two used to be
 * weighed against each other, and in a room too small for any shot the walls
 * won.
 */
#define STAGE_FEET_FAULT (2.0f * (STAGE_COVER_WEIGHT + STAGE_SIDE_MAX) + STAGE_VOID_MAX \
                          + STAGE_LACK_WEIGHT * STAGE_LACK_MAX + 1.0f)
/*
 * Worse still, and for the same reason: where nothing is drawn at all the
 * battler floats over the black outside the room, while the top of a wall is
 * at least a surface to stand on. A corridor one or two cells wide has no
 * spot for two battlers a couple of tiles apart, whatever the shot, and this
 * is what the search falls back on there.
 */
#define STAGE_VOID_FAULT (2.0f * STAGE_FEET_FAULT)

typedef struct
{
    BattleView view;
    /* Each side's feet on the ground, from the target, and its pictures'
     * rectangle on the screen. */
    float feetX[2], feetZ[2];
    float rect[2][4];
    uint8_t want[2];
    /*
     * The open floor this shot asks for. In front: the bottom of the shot is
     * the near battler's own feet (FEET_PLAYER_Y lands on CTR_GAME_HEIGHT -
     * 48), and the sight line to them falls eyeY over the tiles between, so
     * anything a tile high standing less than `frontPerHeight` tiles south of
     * them cuts the bottom of the picture off. Behind: the tiles of floor a
     * side needs north of its feet before what rises there has its foot high
     * enough up its picture (STAGE_BACK_SHARE) - nearer than that, the wall's
     * foot crosses the Pokemon low down and it looks stuck to the wall
     * instead of standing on a floor in front of it.
     */
    float frontPerHeight, needBack[2];
} StageSearch;

static void StageSearch_Init(StageSearch *s, float pitch, float distance, const uint8_t want[2])
{
    BattleView *v = &s->view;

    ViewInit(v, pitch, distance);
    s->want[0] = want[0];
    s->want[1] = want[1];
    for (int side = 0; side < 2; ++side)
    {
        float gx = side == 0 ? FEET_PLAYER_X : FEET_ENEMY_X;
        float gy = side == 0 ? FEET_PLAYER_Y : FEET_ENEMY_Y;
        float line, m, den;

        ScreenToGround(v, GbaToScreenX(gx), GbaToScreenY(gy), &s->feetX[side], &s->feetZ[side]);
        s->rect[side][0] = GbaToScreenX(sSideRect[side][0]);
        s->rect[side][1] = GbaToScreenY(sSideRect[side][1]);
        s->rect[side][2] = GbaToScreenX(sSideRect[side][2]);
        s->rect[side][3] = GbaToScreenY(sSideRect[side][3]);
        /*
         * The depth whose ground falls on that line of this side's picture,
         * from Project solved for z: with m the line as a share of the half
         * screen, eyeY (cos p + m tanY sin p) over (sin p - m tanY cos p) is
         * how far ahead of the eye the ground there lies.
         */
        line = s->rect[side][1] + STAGE_BACK_SHARE * (GbaToScreenY(gy) - s->rect[side][1]);
        m = (CTR_GAME_HEIGHT / 2 - line) / (CTR_GAME_HEIGHT / 2);
        den = v->sinP - m * v->tanY * v->cosP;
        s->needBack[side] = den > 0.01f
            ? v->eyeY * (v->cosP + m * v->tanY * v->sinP) / den - v->eyeZ + s->feetZ[side]
            : 0.0f;
        if (s->needBack[side] < 0.0f)
            s->needBack[side] = 0.0f;
    }
    s->frontPerHeight = (v->eyeZ - s->feetZ[0]) / v->eyeY;
}

static float Overlap(const float a[4], float x0, float y0, float x1, float y1)
{
    float w = fminf(a[2], x1) - fmaxf(a[0], x0), h = fminf(a[3], y1) - fmaxf(a[1], y0);

    return w > 0.0f && h > 0.0f ? w * h / ((a[2] - a[0]) * (a[3] - a[1])) : 0.0f;
}

static float FeetScore(const StageSearch *s, int side, float tx, float tz, float groundT)
{
    float fx = tx + s->feetX[side], fz = tz + s->feetZ[side];
    const StageCell *cell = CellAt(fx, fz);
    uint8_t want = s->want[side];
    float score = 0.0f;

    /* Nothing is drawn there, or something stands there: the battler would be
     * inside it, and no framing makes up for that. */
    if (cell->kind == GROUND_VOID)
        return -STAGE_VOID_FAULT;
    if (cell->top > STAGE_TALL)
        return -STAGE_FEET_FAULT;
    if (want == GROUND_WATER)
        score += cell->kind == GROUND_WATER ? 8.0f : -8.0f;
    else
    {
        if (cell->kind == GROUND_WATER)
            score -= 12.0f;
        else if (cell->blocked)
            score -= 6.0f;
        if (cell->kind == want)
            score += 4.0f;
    }
    if (cell->slope)
        score -= 4.0f;
    score -= 3.0f * fminf(fabsf(cell->lift - groundT), 4.0f);
    /* The ground around the feet: the same kind, open. */
    for (int dz = -1; dz <= 1; ++dz)
        for (int dx = -1; dx <= 1; ++dx)
        {
            const StageCell *near = CellAt(fx + dx, fz + dz);

            if (dx == 0 && dz == 0)
                continue;
            if (near->kind == GROUND_VOID)
                score -= 3.0f;
            else if (near->top > STAGE_TALL)
                score -= 1.0f;
            if (near->kind == want)
                score += 0.5f;
            else if ((near->kind == GROUND_WATER) != (want == GROUND_WATER))
                score -= 0.8f;
            if (near->slope)
                score -= 0.4f;
        }
    return score;
}

/*
 * The open floor the shot asks for, in tiles short of it (0 where the room is
 * there). South of the near battler, what stands in the way cuts the bottom
 * of the shot off; north of a battler, what rises there has its foot too low
 * across its picture. Both measures come from the shot itself, so a closer
 * and steeper camera asks for less of a room and the same rule picks it.
 */
static float StageLack(const StageSearch *s, float tx, float tz)
{
    float lack, worst = 0.0f;
    float fz = tz + s->feetZ[0];
    int x0 = (int)floorf(tx + fminf(s->feetX[0], s->feetX[1])) - 1;
    int x1 = (int)floorf(tx + fmaxf(s->feetX[0], s->feetX[1])) + 1;
    int iz = (int)floorf(fz);

    for (int x = x0; x <= x1; ++x)
        for (int z = iz + 1; z <= iz + STAGE_LOOK; ++z)
        {
            const StageCell *cell = CellAtCell(x, z);
            /* Its north face is at z, and a tile of its height needs
             * frontPerHeight tiles of floor before the sight line clears it. */
            float asks = cell->top * s->frontPerHeight - ((float)z - fz);

            if (cell->top > STAGE_TALL && asks > worst)
                worst = asks;
        }
    lack = worst;
    for (int side = 0; side < 2; ++side)
    {
        float sz = tz + s->feetZ[side];
        int cx = (int)floorf(tx + s->feetX[side]), cz = (int)floorf(sz);

        worst = 0.0f;
        for (int z = cz - 1; z >= cz - STAGE_LOOK; --z)
        {
            /* The nearest one is the one in the picture: its south face is at
             * z + 1, and only where its foot stands matters, not its height. */
            float gap = sz - ((float)z + 1.0f);

            if (gap >= s->needBack[side])
                break;
            for (int x = cx - 1; x <= cx + 1; ++x)
                if (CellAtCell(x, z)->top > STAGE_TALL)
                {
                    worst = s->needBack[side] - (gap > 0.0f ? gap : 0.0f);
                    break;
                }
            if (worst > 0.0f)
                break;
        }
        lack += worst;
    }
    return lack > STAGE_LACK_MAX ? STAGE_LACK_MAX : lack;
}

/*
 * What a spot is worth in this shot, `away` tiles from the player's own spot,
 * and in `lack` the open floor it was short of. Only the feet are always
 * scored: every other term takes away, so a spot already worse than `best`
 * cannot win and the two sweeps of cells - all the search really costs - are
 * skipped for it. The score returned for such a spot is an upper bound on
 * it, no greater than `best`, and `lack` comes back as -1 to say that this
 * spot cost next to nothing.
 */
static float StageScore(const StageSearch *s, float tx, float tz, float away, float best,
                        float *lack)
{
    const BattleView *v = &s->view;
    float groundT = CellAt(tx, tz)->lift;
    float score = -STAGE_STEP_WEIGHT * away;
    float cover[2] = {0.0f, 0.0f}, black = 0.0f;
    /* The target's cell, floored once: the cells around it are whole steps
     * from it, the same cells floorf found for each of them. */
    int ix = (int)floorf(tx), iz = (int)floorf(tz);

    for (int side = 0; side < 2; ++side)
        score += FeetScore(s, side, tx, tz, groundT);
    if (score <= best)
    {
        *lack = -1.0f;
        return score;
    }
    *lack = StageLack(s, tx, tz);
    score -= STAGE_LACK_WEIGHT * *lack;
    if (score <= best)
        return score;

    /*
     * Anything standing tall where a side's pictures are, at or in front of
     * its feet: the Pokemon would be drawn over a tree or a wall it should
     * stand before. What rises behind them is scenery, and how far behind it
     * must be is StageLack's business.
     */
    for (int dz = -3; dz <= 7; ++dz)
        for (int dx = -6; dx <= 6; ++dx)
        {
            float cx = (float)(ix + dx), cz = (float)(iz + dz);
            const StageCell *cell = CellAtCell(ix + dx, iz + dz);
            float x0, y0, x1, y1, h;

            if (cell->top <= STAGE_TALL)
                continue;
            h = cell->lift - groundT;
            if (!Project(v, cx - tx, h + cell->top, cz + 0.5f - tz, &x0, &y0)
             || !Project(v, cx + 1.0f - tx, h, cz + 1.0f - tz, &x1, &y1))
                continue;
            for (int side = 0; side < 2; ++side)
                if (cz + 1.0f - tz > s->feetZ[side] - 0.5f)
                    cover[side] += Overlap(s->rect[side], x0, y0, x1, y1);
        }
    for (int side = 0; side < 2; ++side)
        score -= STAGE_COVER_WEIGHT * (cover[side] > 1.0f ? 1.0f : cover[side]);

    /* Nothing drawn on screen: black where the room or the world ends. */
    for (int dz = -10; dz <= 4; ++dz)
        for (int dx = -10; dx <= 10; ++dx)
        {
            float cx = (float)(ix + dx) + 0.5f, cz = (float)(iz + dz) + 0.5f, sx, sy;

            if (CellAtCell(ix + dx, iz + dz)->kind != GROUND_VOID)
                continue;
            if (!Project(v, cx - tx, 0.0f, cz - tz, &sx, &sy) || sx < 0.0f || sx > CTR_GAME_WIDTH
             || sy < 0.0f || sy > CTR_GAME_HEIGHT - 48)
                continue;
            black += sy > 90.0f ? 1.2f : 0.5f;
        }
    score -= black > STAGE_VOID_MAX ? STAGE_VOID_MAX : black;
    return score;
}

/* --- The search --------------------------------------------------------- */

/*
 * The shots the stage may be framed in, each asking for less of a room than
 * the one before (tests/voxel_stage_test.c prints what each asks for): the
 * battle's own open shot, 6.8 tiles of floor north to south and 2.7 across
 * between the battlers' feet; a closer and steeper one, 3.9 by 2.2, which is
 * what a gym's room holds; and a tight one, 3.0 by 1.7, for a corridor two
 * cells wide. They are tried in this order and the first that fits is taken.
 */
static const struct
{
    float pitch, distance;
} sStageViews[] = {
    {VOXEL_BATTLE_PITCH, VOXEL_BATTLE_DISTANCE},
    {VOXEL_BATTLE_CLOSE_PITCH, VOXEL_BATTLE_CLOSE_DISTANCE},
    {VOXEL_BATTLE_TIGHT_PITCH, VOXEL_BATTLE_TIGHT_DISTANCE},
};
#define STAGE_VIEWS (sizeof(sStageViews) / sizeof(sStageViews[0]))
/*
 * How far apart the spots of a sweep lie, and so how many of them there are.
 * The open shot keeps the grid the search has always had: a tile apart, from
 * the spot with the player's Pokemon on the player's own tile. The tighter
 * shots are swept half a tile apart, and about the cell grid itself - the two
 * battlers symmetric around a cell's middle or around the line between two
 * cells - because in a corridor two cells wide that is the only way both of
 * them stand on its floor at all: their feet are 1.7 tiles apart and the
 * floor is 2.0 wide, so there is a third of a tile to aim at.
 */
static const float sStageStep[] = {1.0f, 0.5f, 0.5f};
/* A shot left without a step of its own would divide by zero below. */
typedef char StageEveryShotHasAStep[sizeof(sStageStep) / sizeof(sStageStep[0]) == STAGE_VIEWS
                                    ? 1 : -1];
#define STAGE_SIDE(step) ((unsigned)(2.0f * (float)STAGE_REACH / (step)) + 1u)
/*
 * How many spots thrown away on their feet alone a frame may look at for each
 * one it scores whole. One of those costs a small fraction of a scored spot
 * (StageScore), but not nothing, and a sweep of a cramped room throws away
 * almost every spot it has: this keeps the work of a frame bounded whatever
 * the room, rather than letting one frame sweep six hundred of them.
 */
#define STAGE_THROWN_PER_SPOT 16u

typedef struct
{
    StageSearch search;
    uint8_t want[2];
    unsigned view, spot;
    float baseX, baseZ;
    /* Where this sweep's spots start, and how far apart they are. */
    float originX, originZ, step;
    /* The best spot over every sweep so far, and which shot found it. */
    float bestX, bestZ, bestScore, bestLack;
    unsigned bestView;
} StageHunt;

/* `v` rounded to the nearest multiple of `step`. */
static float StageSnap(float v, float step)
{
    return floorf(v / step + 0.5f) * step;
}

/* The sweep of the shot the hunt has reached: its shot and its spots. */
static void StageHunt_Sweep(StageHunt *h)
{
    StageSearch *s = &h->search;

    h->spot = 0;
    h->step = sStageStep[h->view];
    StageSearch_Init(s, sStageViews[h->view].pitch, sStageViews[h->view].distance, h->want);
    if (h->view == 0)
    {
        h->originX = h->baseX;
        h->originZ = h->baseZ;
        return;
    }
    /* The middle of the two battlers on the cell grid, half a tile at a time. */
    h->originX = StageSnap(h->baseX + 0.5f * (s->feetX[0] + s->feetX[1]), h->step)
               - 0.5f * (s->feetX[0] + s->feetX[1]);
    h->originZ = StageSnap(h->baseZ + 0.5f * (s->feetZ[0] + s->feetZ[1]), h->step)
               - 0.5f * (s->feetZ[0] + s->feetZ[1]);
}

/*
 * The spots around (playerX, playerZ), the player's own tile: the middle one
 * of the open shot's sweep is the spot with the player's Pokemon standing on
 * it. Places the grid of cells the caller then fills (sGrid).
 */
static void StageHunt_Begin(StageHunt *h, float playerX, float playerZ, const uint8_t want[2])
{
    memset(h, 0, sizeof(*h));
    h->want[0] = want[0];
    h->want[1] = want[1];
    /* The open shot's own feet place the base spot, and so the grid. */
    StageSearch_Init(&h->search, sStageViews[0].pitch, sStageViews[0].distance, h->want);
    h->baseX = playerX - h->search.feetX[0];
    h->baseZ = playerZ - h->search.feetZ[0];
    StageHunt_Sweep(h);
    h->bestX = h->baseX;
    h->bestZ = h->baseZ;
    h->bestScore = -1.0e9f;
    /* Nothing scored yet: the closer shot is worth its sweep. */
    h->bestLack = STAGE_LACK_MAX;
    sGridX = (int)floorf(h->baseX);
    sGridZ = (int)floorf(h->baseZ);
}

/*
 * Scores more of them, `spots` being the ones it has to score whole; the ones
 * it throws away on their feet alone do not count against that, up to
 * STAGE_THROWN_PER_SPOT of them each. True when the search is over.
 */
static bool StageHunt_Step(StageHunt *h, unsigned spots)
{
    unsigned side = STAGE_SIDE(h->step), count = side * side;
    unsigned visits = spots * STAGE_THROWN_PER_SPOT;

    for (; spots != 0 && visits != 0 && h->spot < count; ++h->spot, --visits)
    {
        float dx = ((float)(h->spot % side) - (float)STAGE_REACH / h->step) * h->step;
        float dz = ((float)(h->spot / side) - (float)STAGE_REACH / h->step) * h->step;
        float tx = h->originX + dx, tz = h->originZ + dz, lack;
        float score = StageScore(&h->search, tx, tz, sqrtf(dx * dx + dz * dz), h->bestScore,
                                 &lack);

        if (lack >= 0.0f)
            --spots;
        if (score > h->bestScore)
        {
            h->bestScore = score;
            h->bestX = tx;
            h->bestZ = tz;
            h->bestLack = lack > 0.0f ? lack : 0.0f;
            h->bestView = h->view;
        }
    }
    if (h->spot < count)
        return false;
    /*
     * The open shot is the one to have. Only when no spot in reach gives it
     * the floor it asks for are the spots swept again in the closer one,
     * which wins only if it scores better on the same scale - so a map with
     * the room for the open shot is framed exactly as it was before.
     */
    if (h->bestLack > 0.0f && h->view + 1 < STAGE_VIEWS)
    {
        ++h->view;
        StageHunt_Sweep(h);
        return false;
    }
    return true;
}
