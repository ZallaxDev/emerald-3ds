/*
 * Where the 3D battle stands: the shot, the ground it is scored over and the
 * search that picks the best spot for it. Included by voxel_battle.c, which
 * reads the world's cells, and by tests/voxel_stage_test.c and
 * tests/voxel_stage_scan.c, which have cells of their own (StageRead) -
 * nothing here touches the game or the GPU.
 *
 * THE PROPORTION comes first, and it is a rule, not a penalty: the battlers
 * are pictures of one size, so the world behind them has one size too. Every
 * shot there is (StageShot) draws a tile at the near battler's feet
 * VOXEL_BATTLE_NEAR_PX wide, whatever its pitch, and the bottom of the
 * picture no more than VOXEL_BATTLE_FRONT_PX: the camera never comes closer
 * to make a small room fit. It finds room in other ways, in this order:
 * another spot near the player, a steeper shot of the same scale, and a spot
 * further off. The lowest shot is the one to have: it is the nearest to
 * the pictures' own (VOXEL_BATTLE_PITCHES).
 *
 * What is then looked for: the battlers' feet on open floor of the battle's
 * kind, all at one height; nothing - a tree, a wall, the mountain in front -
 * between the camera and their pictures; one floor from one to the other, the
 * player's own; no black in the picture; floor behind each of them before a
 * wall rises. A fault of the feet costs more
 * than everything else together (STAGE_FEET_FAULT).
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

static void ViewInit(BattleView *v, float pitch, float distance, float fov)
{
    float p = pitch * DEG_TO_RAD;

    v->sinP = sinf(p);
    v->cosP = cosf(p);
    v->eyeY = distance * tanf(p);
    v->eyeZ = distance;
    v->tanY = tanf(fov * 0.5f * DEG_TO_RAD);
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

/* What counts as standing tall on a cell: a wall, a tree, a counter - or
 * ground that much higher than the battlers'. */
#define STAGE_TALL 0.4f

/* The world's cell at x, z: the includer's. */
static void StageRead(StageCell *cell, int x, int z);

/*
 * The cells the search has read, each the first time it is asked for. The
 * grid is as far as a spot may be from the player's (STAGE_REACH_FAR) plus
 * what is looked at round one.
 */
#define STAGE_REACH 6
#define STAGE_REACH_FAR 18
#define STAGE_AROUND 32
#define GRID_SIDE (2 * (STAGE_REACH_FAR + STAGE_AROUND) + 1)

/* (a StageCell in four bytes: the heights in 64ths of a tile) */
static struct
{
    uint8_t kind : 4, blocked : 1, slope : 1, known : 1;
    uint8_t top; /* 16ths, and no more than it takes to be in every way */
    int16_t lift;
} sGrid[GRID_SIDE][GRID_SIDE];
static int sGridX, sGridZ; /* the middle one's place in the world */
static unsigned sGridRead; /* cells read so far: what a frame's slice counts */

/* The cell at world cell x, z. */
static StageCell CellAtCell(int x, int z)
{
    StageCell cell = {GROUND_VOID, true, false, 0.0f, 0.0f};
    int gx = x - sGridX + GRID_SIDE / 2, gz = z - sGridZ + GRID_SIDE / 2;

    if (gx < 0 || gx >= GRID_SIDE || gz < 0 || gz >= GRID_SIDE)
        return cell;
    if (!sGrid[gz][gx].known)
    {
        memset(&cell, 0, sizeof(cell));
        StageRead(&cell, x, z);
        sGrid[gz][gx].kind = cell.kind & 15;
        sGrid[gz][gx].blocked = cell.blocked;
        sGrid[gz][gx].slope = cell.slope;
        sGrid[gz][gx].top = (uint8_t)(fminf(fmaxf(cell.top, 0.0f), 15.9f) * 16.0f + 0.5f);
        sGrid[gz][gx].lift = (int16_t)floorf(cell.lift * 64.0f + 0.5f);
        sGrid[gz][gx].known = true;
        ++sGridRead;
    }
    cell.kind = sGrid[gz][gx].kind;
    cell.blocked = sGrid[gz][gx].blocked;
    cell.slope = sGrid[gz][gx].slope;
    cell.top = (float)sGrid[gz][gx].top / 16.0f;
    cell.lift = (float)sGrid[gz][gx].lift / 64.0f;
    return cell;
}

/* How high a cell stands over the battlers' ground. */
static float StageStands(StageCell cell, float ground)
{
    return cell.kind == GROUND_VOID ? -100.0f : cell.lift + cell.top - ground;
}

/* --- What a spot is worth ----------------------------------------------- */

/*
 * Where the battlers stand on the GBA picture (sBattlerCoords, the bottom of
 * their 64x64 pictures: battle_anim_mons.c), one a side or two, and the part
 * of it each side's pictures cover - each side moved as the game moves it on
 * the 3DS (ctr_battle_layout.h).
 */
#define FEET_PLAYER_X 72.0f
#define FEET_PLAYER_Y (110.0f + CTR_BATTLE_PLAYER_DROP)
#define FEET_ENEMY_X 176.0f
#define FEET_ENEMY_Y (70.0f - CTR_BATTLE_ENEMY_RISE)
static const float sFeet[2][4][2] = {
    {{FEET_PLAYER_X, FEET_PLAYER_Y}, {FEET_ENEMY_X, FEET_ENEMY_Y}},
    {{32.0f, 110.0f + CTR_BATTLE_PLAYER_DROP}, {200.0f, 70.0f - CTR_BATTLE_ENEMY_RISE},
     {90.0f, 118.0f + CTR_BATTLE_PLAYER_DROP}, {152.0f, 62.0f - CTR_BATTLE_ENEMY_RISE}},
};
static const float sSideRect[2][2][4] = { /* x0 y0 x1 y1, the player's side first */
    {{40.0f, 50.0f + CTR_BATTLE_PLAYER_DROP, 104.0f, 112.0f + CTR_BATTLE_PLAYER_DROP},
     {144.0f, 8.0f - CTR_BATTLE_ENEMY_RISE, 208.0f, 72.0f - CTR_BATTLE_ENEMY_RISE}},
    {{4.0f, 50.0f + CTR_BATTLE_PLAYER_DROP, 122.0f, 112.0f + CTR_BATTLE_PLAYER_DROP},
     {120.0f, 8.0f - CTR_BATTLE_ENEMY_RISE, 232.0f, 72.0f - CTR_BATTLE_ENEMY_RISE}},
};

/*
 * The weights, and what each can take away at most. They are bounded so that
 * they mean something against one another.
 */
#define STAGE_STEP_WEIGHT 0.5f   /* a tile away from the player's own spot */
#define STAGE_COVER_WEIGHT 70.0f /* one side's picture wholly covered */
#define STAGE_HID_WEIGHT 40.0f   /* the ground at one battler's feet out of sight: it
                                  * would stand on what hides it */
#define STAGE_VOID_WEIGHT 90.0f  /* the whole picture black */
#define STAGE_LACK_WEIGHT 4.0f   /* a tile of floor short behind a battler */
#define STAGE_LACK_MAX 4.0f
#define STAGE_LEVEL_FAULT 40.0f  /* off the level the player stands on */
#define STAGE_WAY_WEIGHT 60.0f   /* all the ground between the battlers broken */
/* What the ground at and around one battler's feet can give, and take away
 * short of the fault. */
#define STAGE_FEET_BEST 12.0f
#define STAGE_FEET_WORST 50.0f
/*
 * How high up a battler's picture the foot of what rises behind it may be
 * drawn, as a share of the picture's own height from its top down: the floor
 * behind the Pokemon has to reach at least that far up it for the Pokemon to
 * read as standing in front of a wall rather than against it.
 */
#define STAGE_BACK_SHARE 0.35f
/* A step of the ground between the battlers that still reads as one floor. */
#define STAGE_LEVEL 0.3f
/*
 * A battler standing inside what the world draws - a wall, a tree, a cliff -
 * on top of it, or at another height than the other one, whose feet are then
 * drawn where there is no ground: more than every other fault together.
 */
#define STAGE_FEET_FAULT (2.0f * STAGE_COVER_WEIGHT + STAGE_VOID_WEIGHT + STAGE_LACK_WEIGHT * STAGE_LACK_MAX \
                          + STAGE_WAY_WEIGHT + STAGE_LEVEL_FAULT + 4.0f * STAGE_HID_WEIGHT \
                          + 4.0f * STAGE_FEET_WORST + 1.0f)
/* Worse still, than every battler of a double battle in one: over the black,
 * where there is not even a surface. */
#define STAGE_VOID_FAULT (5.0f * STAGE_FEET_FAULT)

/* The lines of sight a shot is judged by: to each side's pictures, and over
 * the whole picture above the text box. */
#define STAGE_RAYS_X 4
#define STAGE_RAYS_Y 4
#define STAGE_SIGHT_X 12
#define STAGE_SIGHT_Y 6
/* How high a line of sight is followed, in tiles: what it passes over further
 * south would have to be taller than anything is. */
#define STAGE_RAY_TALL 7.0f
#define STAGE_SIGHT_ROWS 3

/* A line of sight, by where it meets the ground (from the target) and how it
 * climbs from there towards the eye, a tile south at a time. */
typedef struct
{
    float x, z, dx, dy;
} StageRay;

typedef struct
{
    BattleView view;
    bool doubles;
    uint8_t want[2];
    /* Each battler's feet on the ground, from the target: even ones the
     * player's side, odd ones the opponent's. */
    unsigned feet;
    float feetX[4], feetZ[4];
    float rect[2][4];
    /* Tiles of floor a side needs north of its feet before what rises there
     * has its foot high enough up its picture (STAGE_BACK_SHARE). */
    float needBack[2];
    StageRay foot[4]; /* to each battler's feet */
    int rows; /* south of a battler, that a line of sight is followed over */
    StageRay ray[2][STAGE_RAYS_X * STAGE_RAYS_Y];
    StageRay sight[STAGE_SIGHT_X * STAGE_SIGHT_Y];
} StageSearch;

static void StageRay_Init(StageRay *r, const BattleView *v, float sx, float sy)
{
    float south;

    ScreenToGround(v, sx, sy, &r->x, &r->z);
    south = v->eyeZ - r->z;
    r->dx = -r->x / south;
    r->dy = v->eyeY / south;
}

static void StageSearch_Init(StageSearch *s, float pitch, float distance, float fov, bool doubles,
                             const uint8_t want[2])
{
    BattleView *v = &s->view;

    ViewInit(v, pitch, distance, fov);
    s->rows = (int)(STAGE_RAY_TALL * v->cosP / v->sinP) + 1;
    s->doubles = doubles;
    s->want[0] = want[0];
    s->want[1] = want[1];
    s->feet = doubles ? 4 : 2;
    for (unsigned i = 0; i < s->feet; ++i)
        ScreenToGround(v, GbaToScreenX(sFeet[doubles][i][0]), GbaToScreenY(sFeet[doubles][i][1]),
                       &s->feetX[i], &s->feetZ[i]);
    for (unsigned i = 0; i < s->feet; ++i)
        StageRay_Init(&s->foot[i], v, GbaToScreenX(sFeet[doubles][i][0]), GbaToScreenY(sFeet[doubles][i][1]));
    for (int side = 0; side < 2; ++side)
    {
        const float *from = sSideRect[doubles][side];
        float *rect = s->rect[side];
        float line, x;

        rect[0] = GbaToScreenX(from[0]);
        rect[1] = GbaToScreenY(from[1]);
        rect[2] = GbaToScreenX(from[2]);
        rect[3] = GbaToScreenY(from[3]);
        line = rect[1] + STAGE_BACK_SHARE * (GbaToScreenY(sFeet[doubles][side][1]) - rect[1]);
        ScreenToGround(v, CTR_GAME_WIDTH / 2, line, &x, &s->needBack[side]);
        s->needBack[side] = s->feetZ[side] - s->needBack[side];
        for (int i = 0; i < STAGE_RAYS_X * STAGE_RAYS_Y; ++i)
            StageRay_Init(&s->ray[side][i], v,
                          rect[0] + (rect[2] - rect[0]) * ((float)(i % STAGE_RAYS_X) + 0.5f) / STAGE_RAYS_X,
                          rect[1] + (rect[3] - rect[1]) * ((float)(i / STAGE_RAYS_X) + 0.5f) / STAGE_RAYS_Y);
    }
    for (int i = 0; i < STAGE_SIGHT_X * STAGE_SIGHT_Y; ++i)
        StageRay_Init(&s->sight[i], v, CTR_GAME_WIDTH * ((float)(i % STAGE_SIGHT_X) + 0.5f) / STAGE_SIGHT_X,
                      CTR_BATTLE_BOX_TOP * ((float)(i / STAGE_SIGHT_X) + 0.5f) / STAGE_SIGHT_Y);
}

/* Whether something stands in the way of a line of sight to (tx, tz)'s shot,
 * in the rows of cells from `row` south. */
static bool RayBlocked(const StageRay *r, float tx, float tz, float ground, int row, int rows)
{
    for (int z = row; z < row + rows; ++z)
    {
        /* The line climbs southwards: where it enters the row is where it
         * is lowest over it. */
        float south = (float)z - tz - r->z;
        StageCell cell;

        if (south < 0.0f)
            south = 0.0f;
        cell = CellAtCell((int)floorf(tx + r->x + r->dx * (south + 0.5f)), z);
        if (StageStands(cell, ground) > fmaxf(r->dy * south, STAGE_TALL))
            return true;
    }
    return false;
}

static float FeetScore(const StageSearch *s, unsigned battler, float tx, float tz, float ground)
{
    int x = (int)floorf(tx + s->feetX[battler]), z = (int)floorf(tz + s->feetZ[battler]);
    StageCell cell = CellAtCell(x, z);
    uint8_t want = s->want[battler & 1];
    float score = 0.0f;

    if (cell.kind == GROUND_VOID)
        return -STAGE_VOID_FAULT;
    if (cell.top > STAGE_TALL || fabsf(cell.lift - ground) > STAGE_LEVEL)
        return -STAGE_FEET_FAULT;
    if (want == GROUND_WATER)
        score += cell.kind == GROUND_WATER ? 8.0f : -24.0f;
    else if (cell.kind == GROUND_WATER)
        score -= 24.0f;
    else if (cell.blocked)
        score -= 20.0f;
    else if (cell.kind == want)
        score += 4.0f;
    if (cell.slope)
        score -= 4.0f;
    /* The ground around the feet: the same kind, open. */
    for (int dz = -1; dz <= 1; ++dz)
        for (int dx = -1; dx <= 1; ++dx)
        {
            StageCell near;

            if (dx == 0 && dz == 0)
                continue;
            near = CellAtCell(x + dx, z + dz);
            if (near.kind == GROUND_VOID)
                score -= 1.5f;
            else if (StageStands(near, ground) > STAGE_TALL)
                score -= 1.0f;
            if (near.kind == want)
                score += 0.5f;
            else if ((near.kind == GROUND_WATER) != (want == GROUND_WATER))
                score -= 0.8f;
            if (near.slope)
                score -= 0.4f;
        }
    return score;
}

/* The floor short behind the battlers, in tiles (0 where it is there): what
 * rises north of one has its foot too low across its picture. */
static float StageLack(const StageSearch *s, float tx, float tz, float ground)
{
    float lack = 0.0f;

    for (unsigned i = 0; i < s->feet; ++i)
    {
        float feet = tz + s->feetZ[i], need = s->needBack[i & 1];
        int x = (int)floorf(tx + s->feetX[i]), row = (int)floorf(feet);

        for (int z = row - 1; feet - ((float)z + 1.0f) < need; --z)
        {
            float gap = feet - ((float)z + 1.0f);
            bool wall = false;

            for (int dx = -1; dx <= 1 && !wall; ++dx)
                wall = StageStands(CellAtCell(x + dx, z), ground) > STAGE_TALL;
            if (!wall)
                continue;
            if (need - gap > lack)
                lack = need - gap;
            break;
        }
    }
    return lack > STAGE_LACK_MAX ? STAGE_LACK_MAX : lack;
}

/* Round the battlers, in tiles: to either side of the target, and past the
 * far one's feet and the near one's. */
#define STAGE_ROUND_SIDE 3.5f
#define STAGE_ROUND_BACK 1.5f
#define STAGE_ROUND_FRONT 1.0f

/* How much of the ground round the battlers is not open floor at their
 * height: what stands on it, and the black. */
static float StageCrowd(const StageSearch *s, float tx, float tz)
{
    float ground = CellAtCell((int)floorf(tx + s->feetX[0]), (int)floorf(tz + s->feetZ[0])).lift;
    unsigned cells = 0, shut = 0;

    for (int z = (int)floorf(tz + s->feetZ[1] - STAGE_ROUND_BACK); z <= (int)floorf(tz + s->feetZ[0] + STAGE_ROUND_FRONT); ++z)
        for (int x = (int)floorf(tx - STAGE_ROUND_SIDE); x <= (int)floorf(tx + STAGE_ROUND_SIDE); ++x)
        {
            StageCell cell = CellAtCell(x, z);

            ++cells;
            shut += cell.kind == GROUND_VOID || fabsf(StageStands(cell, ground)) > STAGE_TALL;
        }
    return (float)shut / (float)cells;
}

/*
 * The ground between the two sides, from the near one's feet to the far one's
 * and a tile to either side of that line: the share of it that is not one open
 * floor - a wall or a rock on it, a step up or down, water where they stand on
 * land. The lower the camera the more of it there is.
 */
static float StageWay(const StageSearch *s, float tx, float tz, float ground)
{
    float dx = s->feetX[1] - s->feetX[0], dz = s->feetZ[1] - s->feetZ[0];
    int steps = (int)(fabsf(dz) + 0.5f);
    bool water = CellAtCell((int)floorf(tx + s->feetX[0]), (int)floorf(tz + s->feetZ[0])).kind == GROUND_WATER;
    unsigned cells = 0, broken = 0;

    for (int i = 0; i <= steps; ++i)
        for (int side = -1; side <= 1; ++side)
        {
            StageCell cell = CellAtCell((int)floorf(tx + s->feetX[0] + dx * (float)i / (float)steps) + side,
                                               (int)floorf(tz + s->feetZ[0] + dz * (float)i / (float)steps));

            ++cells;
            broken += fabsf(StageStands(cell, ground)) > STAGE_LEVEL || (cell.kind == GROUND_WATER) != water;
        }
    return (float)broken / (float)cells;
}

/* What is wrong with a spot, for the search to tell a good shot from the
 * best of a bad lot. */
typedef struct
{
    bool feet;       /* a battler on no floor, or not on the other's */
    bool level;      /* not the player's own floor */
    bool hid;        /* the ground at a battler's feet, by what is before it */
    float cover;     /* the more covered side's share */
    float black;     /* the picture's share */
    float way;       /* of the ground between them: broken */
    float crowd;     /* of the cells round the battlers: no open floor */
} StageFaults;

/*
 * What a spot is worth in this shot, `away` tiles from the player's own. Only
 * the feet can give: every other term takes away, so a spot already worse
 * than `best` cannot win and the rest is left for it (the score is then an
 * upper bound of it, and `whole` comes back false).
 */
static float StageScore(const StageSearch *s, float tx, float tz, float away, float best, StageFaults *faults,
                        bool *whole)
{
    /* The battlers' ground: the near one's. */
    float ground = CellAtCell((int)floorf(tx + s->feetX[0]), (int)floorf(tz + s->feetZ[0])).lift;
    float score = -STAGE_STEP_WEIGHT * away;
    unsigned black = 0;

    *whole = false;
    memset(faults, 0, sizeof(*faults));
    for (unsigned i = 0; i < s->feet; ++i)
    {
        float feet = FeetScore(s, i, tx, tz, ground);

        if (feet <= -STAGE_FEET_FAULT)
            faults->feet = true;
        score += feet;
    }
    if (score <= best)
        return score;
    faults->way = StageWay(s, tx, tz, ground);
    score -= STAGE_WAY_WEIGHT * faults->way;
    faults->level = fabsf(ground - CellAtCell(sGridX, sGridZ).lift) > STAGE_LEVEL;
    if (faults->level)
        score -= STAGE_LEVEL_FAULT;
    if (score <= best)
        return score;
    for (int side = 0; side < 2; ++side)
    {
        unsigned covered = 0;
        int row = (int)floorf(tz + s->feetZ[side]);
        float share;

        for (int i = 0; i < STAGE_RAYS_X * STAGE_RAYS_Y; ++i)
        {
            /* (the picture stands on its feet's row: what is south of it) */
            covered += RayBlocked(&s->ray[side][i], tx, tz, ground, row, s->rows);
        }
        share = (float)covered / (float)(STAGE_RAYS_X * STAGE_RAYS_Y);
        if (share > faults->cover)
            faults->cover = share;
        score -= STAGE_COVER_WEIGHT * share;
        if (score <= best)
            return score;
    }
    for (unsigned i = 0; i < s->feet; ++i)
        if (RayBlocked(&s->foot[i], tx, tz, ground, (int)floorf(tz + s->feetZ[i]), s->rows))
        {
            faults->hid = true;
            score -= STAGE_HID_WEIGHT;
        }
    if (score <= best)
        return score;
    score -= STAGE_LACK_WEIGHT * StageLack(s, tx, tz, ground);
    if (score <= best)
        return score;
    for (int i = 0; i < STAGE_SIGHT_X * STAGE_SIGHT_Y; ++i)
    {
        const StageRay *r = &s->sight[i];
        int x = (int)floorf(tx + r->x), z = (int)floorf(tz + r->z);

        if (CellAtCell(x, z).kind == GROUND_VOID && !RayBlocked(r, tx, tz, ground, z + 1, STAGE_SIGHT_ROWS))
            ++black;
    }
    faults->black = (float)black / (float)(STAGE_SIGHT_X * STAGE_SIGHT_Y);
    *whole = true;
    return score - STAGE_VOID_WEIGHT * faults->black;
}

/* --- The search --------------------------------------------------------- */

/* The shots, all of one scale (see the head of this file). */
static const float sStagePitch[] = VOXEL_BATTLE_PITCHES;
#define STAGE_SHOTS (sizeof(sStagePitch) / sizeof(sStagePitch[0]))

/* The shot at a pitch: all of them put the horizon at one height of the
 * screen, and what stands at the target is as tall in every one. */
static void StageShot(float pitch, float *distance, float *fov)
{
    float lens = VOXEL_BATTLE_HORIZON / tanf(pitch * DEG_TO_RAD); /* pixels */

    *fov = 2.0f * atanf(CTR_GAME_HEIGHT / 2 / lens) / DEG_TO_RAD;
    float size = fminf(1.0f, cosf(VOXEL_BATTLE_FULL_PITCH * DEG_TO_RAD) / cosf(pitch * DEG_TO_RAD));

    *distance = lens / (VOXEL_BATTLE_MIDDLE_PX * size) * cosf(pitch * DEG_TO_RAD);
}

/*
 * The sweeps, one after another until a spot with nothing wrong is found:
 * every pitch near the player's spot, lowest first, then further off; and what
 * each has to win by.
 */
static const struct
{
    float reach, cost;
} sStageSweeps[] = {{STAGE_REACH, 0.0f}, {12, 5.0f}, {STAGE_REACH_FAR, 12.0f}};
/* The sweep's number is its reach, then its pitch. */
#define STAGE_SWEEPS (STAGE_SHOTS * 3)
/* No more spots than these: the entrance waits for the search. */
#define STAGE_SPOTS_MOST 400u
/* A steeper pitch has to be worth this much more. */
#define STAGE_PITCH_COST 2.0f
/* The steepest is for the tightest places: looked at by half tiles. */
#define STAGE_STEP(shot) ((shot) + 1 >= STAGE_SHOTS ? 0.5f : 1.0f)

/* What still counts as nothing wrong. */
#define STAGE_GOOD_COVER 0.07f
#define STAGE_GOOD_BLACK 0.10f
#define STAGE_GOOD_WAY 0.10f
/* A room is given up for one made of its own tiles (voxel_room.h) past this
 * share of the picture black or a battler covered, of the ground between them
 * broken, or the room's own of the ground round them shut; and where the
 * only spot is not on the player's floor. */
#define STAGE_CROWDED 0.15f
#define STAGE_BROKEN 0.25f

typedef struct
{
    StageSearch search;
    uint8_t want[2];
    bool doubles;
    unsigned sweep, sweeps;
    /* The spot looked at next: the rings round the middle one, outwards. */
    int ring, spot;
    float playerX, playerZ;
    /* The best spot over every sweep so far, and its shot. */
    float bestX, bestZ, bestScore;
    float nearX, nearZ; /* the near battler's feet from there */
    unsigned bestShot, scored;
    StageFaults faults;
} StageHunt;

static bool StageGood(const StageFaults *f)
{
    return !f->feet && !f->level && !f->hid && f->cover <= STAGE_GOOD_COVER && f->black <= STAGE_GOOD_BLACK && f->way <= STAGE_GOOD_WAY;
}

static bool StageCrowded(const StageFaults *f, float crowd)
{
    return f->feet || f->level || f->hid || f->crowd >= crowd || f->black > STAGE_CROWDED || f->way > STAGE_BROKEN
        || f->cover > STAGE_CROWDED;
}

static void StageHunt_Sweep(StageHunt *h)
{
    unsigned shot = h->sweep % STAGE_SHOTS;
    float distance, fov;

    h->ring = h->spot = 0;
    StageShot(sStagePitch[shot], &distance, &fov);
    StageSearch_Init(&h->search, sStagePitch[shot], distance, fov, h->doubles, h->want);
}

/* The spots around (playerX, playerZ), the player's own tile: the middle one
 * has the player's Pokemon standing on it. `near`: the search stays near the
 * player, as a battle where the place has a room of its own (voxel_room.h). */
static void StageHunt_Begin(StageHunt *h, float playerX, float playerZ, bool doubles, const uint8_t want[2],
                            bool near)
{
    memset(h, 0, sizeof(*h));
    memset(sGrid, 0, sizeof(sGrid));
    sGridRead = 0;
    h->want[0] = want[0];
    h->want[1] = want[1];
    h->doubles = doubles;
    h->sweeps = near ? STAGE_SHOTS : STAGE_SWEEPS;
    h->playerX = playerX;
    h->playerZ = playerZ;
    StageHunt_Sweep(h);
    h->bestX = playerX - h->search.feetX[0];
    h->bestZ = playerZ - h->search.feetZ[0];
    h->nearX = h->search.feetX[0];
    h->nearZ = h->search.feetZ[0];
    h->bestScore = -1.0e9f;
    h->faults.feet = true;
    sGridX = (int)floorf(playerX);
    sGridZ = (int)floorf(playerZ);
}

/*
 * Goes on with the search until it has read `cells` more cells of the world
 * or scored `spots` more spots whole. True when it is over.
 */
static bool StageHunt_Step(StageHunt *h, unsigned cells, unsigned spots)
{
    unsigned read = sGridRead + cells, looked = spots * 24u;
    float distance, fov;

    while (h->sweep < h->sweeps && h->scored < STAGE_SPOTS_MOST)
    {
        unsigned shot = h->sweep % STAGE_SHOTS;
        float reach = sStageSweeps[h->sweep / STAGE_SHOTS].reach, step = STAGE_STEP(shot);
        float cost = sStageSweeps[h->sweep / STAGE_SHOTS].cost + STAGE_PITCH_COST * (float)shot;
        const StageSearch *s = &h->search;
        int rings = (int)(reach / step + 0.5f);

        for (; h->ring <= rings; ++h->ring, h->spot = 0)
        {
            int ring = h->ring, around = ring == 0 ? 1 : 8 * ring;

            /* Nothing further out can beat the best any more. */
            if ((float)s->feet * STAGE_FEET_BEST - cost - STAGE_STEP_WEIGHT * (float)ring * step <= h->bestScore)
                break;
            for (; h->spot < around && h->scored < STAGE_SPOTS_MOST; ++h->spot)
            {
                int side = ring == 0 ? 0 : h->spot / (2 * ring), along = ring == 0 ? 0 : h->spot % (2 * ring) - ring;
                float dx = step * (float)(side == 0 ? along : side == 1 ? ring : side == 2 ? -along : -ring);
                float dz = step * (float)(side == 0 ? -ring : side == 1 ? along : side == 2 ? ring : -along);
                float tx = h->playerX + dx - s->feetX[0], tz = h->playerZ + dz - s->feetZ[0], score;
                StageFaults faults;
                bool whole;

                if (sGridRead >= read || spots == 0 || looked-- == 0)
                    return false;
                score = StageScore(s, tx, tz, sqrtf(dx * dx + dz * dz), h->bestScore + cost, &faults, &whole) - cost;
                if (!whole)
                    continue;
                --spots;
                ++h->scored;
                if (score > h->bestScore)
                {
                    h->bestScore = score;
                    h->bestX = tx;
                    h->bestZ = tz;
                    h->nearX = s->feetX[0];
                    h->nearZ = s->feetZ[0];
                    h->bestShot = shot;
                    h->faults = faults;
                }
            }
        }
        if (StageGood(&h->faults) || ++h->sweep == h->sweeps)
            break;
        StageHunt_Sweep(h);
    }
    h->sweep = h->sweeps;
    StageShot(sStagePitch[h->bestShot], &distance, &fov);
    StageSearch_Init(&h->search, sStagePitch[h->bestShot], distance, fov, h->doubles, h->want);
    h->faults.crowd = StageCrowd(&h->search, h->bestX, h->bestZ);
    return true;
}
