/*
 * Part of 3ds_video.c. A stage's picture: the scroll history, the panorama of
 * a scrolling scene, stills and what is drawn beneath it (StageUnderlay).
 */

/*
 * How a stage fills the screen around its 240x160 picture. A GBA background
 * is one picture drawn for 240x160, so outside that area there is nothing the
 * game drew for it: the port fills it from the picture itself.
 *
 * - Across a background that scrolls sideways - the scenery of the bike ride,
 *   drifting clouds - the tilemap is continuous art made to wrap around, so
 *   the margins show the wrap-around, exactly as the GBA brings those columns
 *   onto its own screen a moment later.
 * - A still picture - the leaves of the Game Freak logo, the legendaries, the
 *   title screen - is carried outwards from its own edge tiles and faded into
 *   black (DrawEdgeRegion), like the iris of a film frame. Mirroring was
 *   tried and rejected: it shows every character on an edge twice.
 *
 * Whether a background scrolls is decided from the last STILL_FRAMES frames
 * and held for SCROLL_HOLD_FRAMES after it stops, so a scene does not switch
 * filling halfway through. A new control register starts the judgement over.
 */
#define STILL_FRAMES 32
#define STILL_SPAN 4

/*
 * The intro's wide scenes (ctr_intro_scene.h) are the exception: the game
 * lays them out for the whole screen and names the scene, and each layer is
 * filled as the scene's art allows, at full light - nothing is judged from
 * how it moves, so nothing changes filling as the scenery stops, and nothing
 * fades.
 */
#include "ctr_intro_scene.h"

enum
{
    STAGE_FILL_AUTO,  /* judged as below */
    STAGE_FILL_WRAP,  /* wraps across; above and below, the picture's rows mirrored */
    STAGE_FILL_TILE,  /* a pattern: its own map carried on every way */
    STAGE_FILL_EDGES, /* a plain picture: its edge tiles carried on */
    STAGE_FILL_MAP,   /* as TILE, but mirrored above the map's own top */
    STAGE_FILL_ROWS,  /* the map's rows above and below, its edge columns at the sides */
    STAGE_FILL_NONE,  /* text: nothing outside the picture */
    STAGE_FILL_BANKS, /* Rayquaza's cloud banks, each moved to its edge of the screen */
};

static int StageScene(void)
{
    return sStage ? CtrIntro_Scene() : CTR_INTRO_NONE;
}

static unsigned StageFill(unsigned bg)
{
    switch (StageScene())
    {
    case CTR_INTRO_RIDE: return STAGE_FILL_WRAP;
    case CTR_INTRO_LEGEND: return STAGE_FILL_TILE;
    case CTR_INTRO_CLOUDS: return bg == 2 ? STAGE_FILL_EDGES : STAGE_FILL_WRAP;
    case CTR_INTRO_RAYQUAZA: return bg == 0 ? STAGE_FILL_BANKS : STAGE_FILL_EDGES;
    /* Judged by its movement, the sea and its clouds, a pixel every two
     * seconds, were a still picture among scenery that scrolls, and faded to
     * black over the sky; and the last name on a full page ran on below. */
    case CTR_INTRO_CREDITS: return bg == 0 ? STAGE_FILL_NONE : STAGE_FILL_MAP;
    case CTR_INTRO_CREDITS_MONS: return bg == 0 ? STAGE_FILL_NONE : STAGE_FILL_ROWS;
    }
    return STAGE_FILL_AUTO;
}
static uint16_t sScrollHistory[4][STILL_FRAMES];
static uint32_t sSceneKey[4];
static bool sScrolls[4];
/* The last frame each layer was seen moving. */
static uint32_t sMovedFrame[4];
/*
 * How long a layer that moved keeps being treated as scrolling: long enough
 * that a scene pausing its scenery for a moment does not switch filling, short
 * enough that the next scene on the same registers starts from what it does.
 */
#define SCROLL_HOLD_FRAMES 120
/* When each still background was last measured (MeasureStill), in game frames
 * (StillNow). */
static uint32_t sPictureFrame[4];

static void RecordScroll(void)
{
    for (unsigned bg = 0; bg < 4; ++bg)
    {
        uint32_t key = Reg(8 + bg * 2) | ((Reg(0) & 7) << 16) | ((Reg(0) >> (8 + bg) & 1) << 20);
        /* A horizontal scroll driven line by line is a wave, not a pan: the
         * register only holds the first line of it. */
        unsigned scroll = (sLineMask & (1u << (bg * 2))) ? 0 : Reg(0x10 + bg * 4) & 511;
        int low = 0, high = 0;

        if (key != sSceneKey[bg])
        {
            sSceneKey[bg] = key;
            sScrolls[bg] = false;
            sPictureFrame[bg] = 0;
            for (unsigned i = 0; i < STILL_FRAMES; ++i) sScrollHistory[bg][i] = scroll;
        }
        sScrollHistory[bg][sStats.frames % STILL_FRAMES] = scroll;
        for (unsigned i = 0; i < STILL_FRAMES; ++i)
        {
            /* Unwrapped against the current value, so 511 -> 0 is one step. */
            int delta = (((int)sScrollHistory[bg][i] - (int)scroll + 256) & 511) - 256;

            if (delta < low) low = delta;
            if (delta > high) high = delta;
        }
        /* A shake of a few pixels is not scrolling; a pan is. */
        if (high - low > STILL_SPAN)
        {
            sScrolls[bg] = true;
            sMovedFrame[bg] = sStats.frames;
        }
        else if (sScrolls[bg] && sStats.frames - sMovedFrame[bg] > SCROLL_HOLD_FRAMES)
        {
            sScrolls[bg] = false;
        }
    }
}

/* Clamps a cell to the clip rectangle; false when nothing of it is left. */
static bool ClipCell(int *x0, int *x1, int *y0, int *y1)
{
    if (*x0 < sClipX0) *x0 = sClipX0;
    if (*x1 > sClipX1) *x1 = sClipX1;
    if (*y0 < sClipY0) *y0 = sClipY0;
    if (*y1 > sClipY1) *y1 = sClipY1;
    return *x0 < *x1 && *y0 < *y1;
}

/*
 * The rows a background's picture really covers. The intro's cinematic scenes
 * are drawn only between their letterbox bars - the clouds and Rayquaza have
 * nothing above line 32 or below 128 - so when window 0 is a full-width band
 * that hides this layer outside it, the band is the picture, and the space
 * the stage opens above and below it is filled from the band's own edges.
 */
static void PictureRows(unsigned bg, int *top, int *bottom)
{
    unsigned display = Reg(0), across = Reg(0x40), rows = Reg(0x44);

    *top = 0;
    *bottom = 160;
    if (!(display & 0x2000) || (Reg(0x4a) & (1u << bg)) || !(Reg(0x48) & (1u << bg))) return;
    if ((across >> 8) != 0 || ((across & 255) < 240 && (across & 255) != 0)) return;
    if ((rows >> 8) >= (rows & 255) || (rows & 255) > 160) return;
    *top = (int)(rows >> 8);
    *bottom = (int)(rows & 255);
}

/*
 * One cell of the 3x3 partition of a stage around its picture: the part of
 * the current clip rectangle inside [x0, x1) x [y0, y1), drawn from the source
 * the cell calls for. A mirror axis is given doubled; -1 means drawn directly.
 * A mirrored cell only ever takes from the picture [0, 240) x [top, bottom).
 */
static void DrawStageCell(unsigned bg, int x0, int x1, int y0, int y1,
                          int mirrorX2, int mirrorY2, int top, int bottom)
{
    int sx0, sx1, sy0, sy1;

    if (!ClipCell(&x0, &x1, &y0, &y1)) return;
    sx0 = mirrorX2 < 0 ? x0 : mirrorX2 - x1;
    sx1 = mirrorX2 < 0 ? x1 : mirrorX2 - x0;
    sy0 = mirrorY2 < 0 ? y0 : mirrorY2 - y1;
    sy1 = mirrorY2 < 0 ? y1 : mirrorY2 - y0;
    if (mirrorX2 >= 0) { if (sx0 < 0) sx0 = 0; if (sx1 > 240) sx1 = 240; }
    if (mirrorY2 >= 0) { if (sy0 < top) sy0 = top; if (sy1 > bottom) sy1 = bottom; }
    if (sx0 >= sx1 || sy0 >= sy1) return;
    /* Whole tiles overhang a cell; the scissor keeps each cell to itself. */
    C2D_Flush();
    Scissor(x0, y0, x1, y1);
    DrawTextSpanAt(bg, sx0, sx1, sy0, sy1, mirrorX2, mirrorY2);
    C2D_Flush();
    RestoreScissor();
}

/*
 * Rayquaza's cloud banks (STAGE_FILL_BANKS). The map holds both, placed for
 * the GBA's screen: one from its left edge, one to its right, Rayquaza
 * between. Each is drawn moved to the same edge of this screen, so they frame
 * the scene as they do there instead of standing in the middle of it. Under
 * the picture's last row the banks go on as its mirror, as a wrapping layer's
 * do: clouds cut by a line make whole clouds of it. Not above its first: the
 * banks do not reach it, and their tops would hang there upside down.
 */
static void DrawStageBanks(unsigned bg, int top, int bottom)
{
    const int banks[2][3] = {{0, CTR_INTRO_BANKS_SPLIT, CTR_INTRO_BANK_LEFT_SHIFT},
                             {CTR_INTRO_BANKS_SPLIT, CTR_INTRO_BANKS_END, CTR_INTRO_BANK_RIGHT_SHIFT}};
    const int rows[2][3] = {{top, bottom, -1}, {bottom, 512, 2 * bottom}};

    for (unsigned bank = 0; bank < 2; ++bank)
        for (unsigned r = 0; r < 2; ++r)
        {
            int shift = banks[bank][2], mirrorY2 = rows[r][2];
            int x0 = banks[bank][0] + shift, x1 = banks[bank][1] + shift, y0 = rows[r][0], y1 = rows[r][1];
            int sy0, sy1;

            if (!ClipCell(&x0, &x1, &y0, &y1)) continue;
            sy0 = mirrorY2 < 0 ? y0 : mirrorY2 - y1;
            sy1 = mirrorY2 < 0 ? y1 : mirrorY2 - y0;
            if (mirrorY2 >= 0) { if (sy0 < top) sy0 = top; if (sy1 > bottom) sy1 = bottom; }
            if (sy0 >= sy1) continue;
            C2D_Flush();
            Scissor(x0, y0, x1, y1);
            sSpanShiftX = shift;
            DrawTextSpanAt(bg, x0 - shift, x1 - shift, sy0, sy1, -1, mirrorY2);
            sSpanShiftX = 0;
            C2D_Flush();
            RestoreScissor();
        }
}

/*
 * Whether a still layer is a panorama: art in the columns the GBA screen never
 * reaches (30 and 31 of a 32-column map), as dense as just inside the edge,
 * means a picture made to wrap - the sky of the bike ride, which holds still
 * while the scenery in front of it scrolls. Measured every few frames, which
 * is plenty for art that does not move.
 */
static bool sPanorama[4];
/* The layers MeasureStill was asked about since the last compose began. */
static unsigned sStillAsked;

/*
 * The measure's clock: the game's frames, hidden ones included, not the
 * pictures presented. On a scrolling layer the verdict depends on the frame
 * the measure falls on, and that is then the game's own: two runs of the same
 * game whose boots presented a picture more or less (pacing) wrapped a battle
 * intro's margins on other frames (2026-11-01).
 */
static uint32_t StillNow(void)
{
    return (uint32_t)CtrPlatform_FrameCount();
}

/* Whether layer bg is measured again when asked now. Signed: on an even
 * frame the stamp (frame | 1) is one ahead, and the unsigned difference
 * wrapped, measuring again on every call. */
static bool StillDue(unsigned bg)
{
    return !sPictureFrame[bg] || (int32_t)(StillNow() - sPictureFrame[bg]) >= 8;
}

/* The measure itself, of the layer as the registers and VRAM hold it now. */
static bool StillPanorama(unsigned bg)
{
    unsigned control = Reg(8 + bg * 2), size = control >> 14;
    unsigned map = ((control >> 8) & 31) * 0x800;
    unsigned chars = ((control >> 2) & 3) * 0x4000;
    bool color256 = (control & 128) != 0;
    unsigned scrollX = Reg(0x10 + bg * 4) & 511, scrollY = Reg(0x12 + bg * 4) & 511;
    unsigned beyond = 0, inside = 0;

    for (unsigned y = 0; y < 20 && !(size & 1); ++y)
    {
        unsigned rowBase = map + CtrVideo_TextMapOffset(0, y + scrollY / 8, size);

        for (unsigned x = 28; x < 32; ++x)
        {
            unsigned entry = Read16(rowBase + ((x + scrollX / 8) & 31) * 2);
            unsigned address = chars + (entry & 1023) * (color256 ? 64 : 32);

            if (address < 0x10000 && GetTileSlot(address, entry >> 12, color256) >= 0)
                ++*(x < 30 ? &inside : &beyond);
        }
    }
    return beyond && beyond * 4 >= inside * 3;
}

static void MeasureStill(unsigned bg)
{
    sStillAsked |= 1u << bg;
    if (!StillDue(bg)) return;
    sPictureFrame[bg] = StillNow() | 1;
    sPanorama[bg] = StillPanorama(bg);
}

/*
 * What a kept scene's 32-column layers were drawn with: the layers its
 * compose asked MeasureStill about, and the verdicts then. A frame that keeps
 * the scene must show what the compose would show there, and the compose
 * measures those layers alone, on the frames they are due. Measured anywhere
 * else - a layer the compose does not walk (one the windows hide), a frame
 * that is composed after all - the 8-frame turn moved, and a layer scrolling
 * under it wrapped into the margins on other frames than in the whole compose
 * (a 3D battle's intro, 2026-11-01).
 */
typedef struct
{
    uint8_t asked, wraps;
} StillRecord;

/* Taken right after a compose (which begins with sStillAsked cleared). */
static StillRecord StillTake(void)
{
    StillRecord record = {(uint8_t)sStillAsked, 0};

    for (unsigned bg = 0; bg < 4; ++bg)
        if ((record.asked & (1u << bg)) && sPanorama[bg]) record.wraps |= 1u << bg;
    return record;
}

/* Whether the compose would draw those layers as it did, this frame. */
static bool StillHolds(StillRecord record)
{
    for (unsigned bg = 0; bg < 4; ++bg)
        if ((record.asked & (1u << bg))
            && (StillDue(bg) ? StillPanorama(bg) : sPanorama[bg]) != ((record.wraps >> bg) & 1))
            return false;
    return true;
}

/* A frame that keeps the scene takes the measures its compose would have:
 * right after StillHolds said they come out as the record. */
static void StillKeep(StillRecord record)
{
    for (unsigned bg = 0; bg < 4; ++bg)
    {
        if (!(record.asked & (1u << bg))) continue;
        sStillAsked |= 1u << bg;
        if (!StillDue(bg)) continue;
        sPictureFrame[bg] = StillNow() | 1;
        sPanorama[bg] = (record.wraps >> bg) & 1;
    }
}

/*
 * The margins of a still scene: the picture's own edge carried outwards and
 * faded into black, like the iris of a film frame. Each margin tile repeats
 * the tile at the edge of the picture in its row (or column, or corner), and
 * its four corners are tinted towards black by their distance from the
 * picture, so the fade is a smooth gradient, not steps of eight pixels.
 * Nothing is mirrored or duplicated, so a character on the edge of the art is
 * never seen twice.
 */
#define FADE_ACROSS 56.0f
#define FADE_DOWN 28.0f
static bool StageUnfaded(void);

static float EdgeFade(int x, int y, int top, int bottom)
{
    float across = x < 0 ? -x / FADE_ACROSS : x > 240 ? (x - 240) / FADE_ACROSS : 0.0f;
    float down = y < top ? (top - y) / FADE_DOWN : y > bottom ? (y - bottom) / FADE_DOWN : 0.0f;

    if (StageUnfaded()) return 0.0f;
    float fade = across > down ? across : down;

    return fade > 1.0f ? 1.0f : fade;
}

/*
 * The zones past the fade are black whatever the still layers hold there, so
 * those layers skip them and the frame starts with them black instead: a
 * rectangle each rather than a column of fully faded tiles per layer. Layers
 * that wrap and sprites still draw over them.
 */
static bool sUnderlaid;

/*
 * Rayquaza on the title screen stands on the bottom edge of the screen, as it
 * does on the GBA's, rather than 40 lines above it: its layer is drawn that
 * much lower, so nothing has to be made up under its coils, and the room it
 * leaves above is its sky, carried up from its top row. Nothing on this
 * screen fades: its margins are its edge tiles repeated at full light, and
 * no black is laid under them.
 */
#define TITLE_RAYQUAZA_DROP (CTR_GAME_HEIGHT - 160 - CTR_STAGE_Y)
int CtrTitleScreen_RayquazaBg(void);

static int StageLayerDrop(unsigned bg)
{
    return sStage && CtrTitleScreen_RayquazaBg() == (int)bg ? TITLE_RAYQUAZA_DROP : 0;
}

static bool StageUnfaded(void)
{
    return sStage && (CtrTitleScreen_RayquazaBg() >= 0 || StageScene() != CTR_INTRO_NONE);
}

static void StageUnderlay(void)
{
    unsigned display = Reg(0), mode = display & 7;
    bool still = false;
    u32 black = C2D_Color32(0, 0, 0, 255);

    sUnderlaid = false;
    /* Under windows the margins may be the backdrop on purpose (the
     * letterbox, which flashes with it), so nothing is assumed there. */
    if (!sStage || StageUnfaded() || (display & 128) || (display & 0x6000)) return;
    for (unsigned bg = 0; bg < 4; ++bg)
        if ((display & (0x100u << bg)) && !sScrolls[bg] && mode != 2 && !(mode == 1 && bg == 2))
            still = true;
    if (!still) return;
    ViewBase();
    C2D_DrawRectSolid(0, 0, 0, CTR_VIEW_X - FADE_ACROSS, CTR_GAME_HEIGHT, black);
    C2D_DrawRectSolid(CTR_VIEW_X + 240 + FADE_ACROSS, 0, 0, CTR_VIEW_X - FADE_ACROSS, CTR_GAME_HEIGHT, black);
    C2D_DrawRectSolid(0, 0, 0, CTR_GAME_WIDTH, CTR_VIEW_Y - FADE_DOWN, black);
    C2D_DrawRectSolid(0, CTR_VIEW_Y + 160 + FADE_DOWN, 0, CTR_GAME_WIDTH, CTR_VIEW_Y - FADE_DOWN, black);
    sUnderlaid = true;
}
