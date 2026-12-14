/* Part of 3ds_bottom_ui.c: the contest's move choice (included after 3ds_bottom_blender.inc). */

/*
 * While the contest waits for the move to appeal with (CtrContestView): the
 * four moves as plates - the game's icon of their category, the appeal
 * hearts and the jam hearts, the COMBO or repeated mark - the effect of the
 * one chosen, and CANCEL / USE. The stage stays on the top screen. A tap on
 * a move chooses it, USE confirms (A), CANCEL goes back (B).
 */
#define CONTEST_HEAD_Y 16
#define CONTEST_HEAD_H 34
#define CONTEST_MOVE_Y 56
#define CONTEST_MOVE_W 150
#define CONTEST_MOVE_H 44
#define CONTEST_MOVE_STEP_Y 50
#define CONTEST_DESC_Y 158
#define CONTEST_DESC_H 34
#define CONTEST_BTN_Y 198
#define CONTEST_BTN_H 24
/* On a plate (1 px outline, corners cut 5): the category's strip 4 px in from
 * its outline on the left, top and bottom; the name 4 px right of the strip,
 * a chip ending 8 px from the plate's right side, on the name's line; under
 * them the 32 px category icon (x 14 to 46) and, right of it, the hearts - 8
 * slots of 9 px - the appeal row level with the icon's middle, the jam row
 * below it. */
#define CONTEST_STRIP_X 5
#define CONTEST_STRIP_W 5
#define CONTEST_ICON_Y 17
#define CONTEST_CHIP_Y 3
#define CONTEST_HEARTS_X 52
#define CONTEST_APPEAL_Y 22
#define CONTEST_JAM_Y 31

/* A string without the plates' light shadow, on a chip. */
static void FlatStr(const u8 *str, int x, int y, const Font *font, u16 colour)
{
    if (font->glyphs && str)
        StyledPass(font, str, x, y, colour, 0, 1);
}

/* The rows a string's ink takes, from its top as drawn. FALSE for no ink. */
static bool8 StrInkRows(const Font *font, const u8 *str, int *top, int *bottom)
{
    *top = 0x7FFF;
    *bottom = -1;
    if (!font->glyphs || !str)
        return FALSE;
    for (u16 g; (g = NextGlyph(&str)) != 0xFFFF && g != 0xFFFE;)
        for (int row = 0; row < font->height && row < 16; ++row)
            if (GlyphBits(font, g, row, 0) || GlyphBits(font, g, row, 1))
            {
                if (row < *top) *top = row;
                if (row > *bottom) *bottom = row;
            }
    return *bottom >= *top;
}

/*
 * A small chip ending at `right`: its word's ink with 3 px of room each side
 * and 2 above and below - measured on the font it is printed with, so the
 * word never runs past its edge - its corners cut. Returns its left side.
 */
static int ContestChip(const u8 *str, int right, int y, u16 fill, u16 ink)
{
    int left, inkRight, top, bottom, w, h, x;
    u16 edge = PackRgb(90, 90, 100);

    if (!StrInk(&sSmall, str, &left, &inkRight) || !StrInkRows(&sSmall, str, &top, &bottom))
        return right;
    w = inkRight - left + 1 + 6;
    h = bottom - top + 1 + 4;
    x = right - w;
    FillRect(x + 1, y, w - 2, h, edge);
    FillRect(x, y + 1, w, h - 2, edge);
    FillRect(x + 1, y + 1, w - 2, h - 2, fill);
    FlatStr(str, x + 3 - left, y + 2 - top, &sSmall, ink);
    return x;
}

/* A heart, 7 x 6. */
static void ContestHeart(int x, int y, u16 c)
{
    FillRect(x + 1, y, 2, 1, c);
    FillRect(x + 4, y, 2, 1, c);
    FillRect(x, y + 1, 7, 2, c);
    FillRect(x + 1, y + 3, 5, 1, c);
    FillRect(x + 2, y + 4, 3, 1, c);
    FillRect(x + 3, y + 5, 1, 1, c);
}

static void ContestHearts(int x, int y, int full, int slots, u16 on, u16 off)
{
    if (slots > CTR_CONTEST_HEARTS)
        slots = CTR_CONTEST_HEARTS;
    for (int i = 0; i < slots; ++i)
        ContestHeart(x + i * 9, y, i < full ? on : off);
}

static int ContestLighter(int v)
{
    return v + 70 > 255 ? 255 : v + 70;
}

/*
 * The move choice's plates, each in one place, so the walk that makes them
 * ahead (3ds_bottom_warm.inc, WarmContestPlates) asks for the very ones drawn.
 */
static int ContestMoveX(int i)
{
    return 8 + (i & 1) * 154;
}

static int ContestMoveY(int i)
{
    return CONTEST_MOVE_Y + (i >> 1) * CONTEST_MOVE_STEP_Y;
}

static int ContestMovePlate(int i, u8 state)
{
    return Plate(ContestMoveX(i), ContestMoveY(i), CONTEST_MOVE_W, CONTEST_MOVE_H, sCreamPlate, state);
}

enum { CONTEST_PLATE_HEAD, CONTEST_PLATE_DESC, CONTEST_PLATE_CANCEL, CONTEST_PLATE_OK };

static int ContestChoicePlate(u8 which, u8 state)
{
    switch (which)
    {
    case CONTEST_PLATE_HEAD:
        return Plate(8, CONTEST_HEAD_Y, 304, CONTEST_HEAD_H, sEmerald, state);
    case CONTEST_PLATE_DESC:
        return Plate(8, CONTEST_DESC_Y, 304, CONTEST_DESC_H, sCreamPlate, state);
    case CONTEST_PLATE_CANCEL:
        return Plate(8, CONTEST_BTN_Y, 90, CONTEST_BTN_H, sCreamPlate, state);
    default:
        return Plate(104, CONTEST_BTN_Y, 208, CONTEST_BTN_H, sEmerald, state);
    }
}

static void DrawContestMove(const ViewState *s, const struct CtrContestView *v, int i)
{
    int x = ContestMoveX(i), oy, tx, nameW;
    Rgb type = sContestColour[v->category[i] % CONTEST_CATEGORIES_COUNT];
    u8 state = s->pressed == HIT_MOVE + i ? PLATE_STATE_PRESSED : v->selected == i ? PLATE_STATE_FOCUS : PLATE_STATE_NORMAL;

    oy = ContestMovePlate(i, state);
    /* The category's strip, inside the plate's face (clear of its cut corners
     * and of its outline): a light top and a dark right edge, as a bevel. */
    FillRect(x + CONTEST_STRIP_X, oy + 5, CONTEST_STRIP_W, CONTEST_MOVE_H - 10, PackRgb(type.r, type.g, type.b));
    FillRect(x + CONTEST_STRIP_X, oy + 5, CONTEST_STRIP_W, 1,
             PackRgb(ContestLighter(type.r), ContestLighter(type.g), ContestLighter(type.b)));
    FillRect(x + CONTEST_STRIP_X + CONTEST_STRIP_W - 1, oy + 6, 1, CONTEST_MOVE_H - 11,
             PackRgb(type.r * 7 / 10, type.g * 7 / 10, type.b * 7 / 10));
    tx = x + 14;
    nameW = CONTEST_MOVE_W - 14 - 6;
    if (v->flags[i])
    {
        bool8 combo = (v->flags[i] & CTR_CONTEST_COMBO) != 0;
        const u8 *word = combo ? Ascii("COMBO")
                               : Ascii(CTR_TEXT("REPEAT", "REPET.", "RÉPÉTÉ", "RIPETUTA", "REPET.", "WIEDERH.", "くりかえし"));
        int chipX = ContestChip(word, x + CONTEST_MOVE_W - 8, oy + CONTEST_CHIP_Y, PackRgb(255, 255, 255),
                                combo ? PackRgb(200, 40, 40) : PackRgb(90, 90, 100));

        /* The name has what is left of the plate, short of the chip. */
        nameW = chipX - 2 - (tx - 2);
    }
    TextIn(gMoveNames[v->moves[i]], tx - 2, oy + 1, nameW, 14, &sNormal, 'l', STYLE_INK, 2);
    /* The game's own contest category icon (the one the summary's CONTEST page draws). */
    if (sRes.typeTiles)
    {
        u8 cat = v->category[i] % CONTEST_CATEGORIES_COUNT;

        DrawSprite(sRes.typeTiles + (NUMBER_OF_MON_TYPES + cat) * 8 * 32, 4, 2, tx, oy + CONTEST_ICON_Y,
                   sRes.typePal[sContestIconPal[cat]].c);
    }
    ContestHearts(x + CONTEST_HEARTS_X, oy + CONTEST_APPEAL_Y, v->hearts[i], CTR_CONTEST_HEARTS, PackRgb(232, 72, 72),
                  PackRgb(207, 196, 180));
    if (v->jam[i])
        ContestHearts(x + CONTEST_HEARTS_X, oy + CONTEST_JAM_Y, v->jam[i], v->jam[i], PackRgb(58, 58, 138),
                      PackRgb(207, 196, 180));
    AddHit(x, ContestMoveY(i), CONTEST_MOVE_W, CONTEST_MOVE_H, HIT_MOVE + i);
}

static void DrawContestStrip(const ViewState *s);

static void DrawContestMoves(const ViewState *s, const struct CtrContestView *v)
{
    int oy;
    u16 iconSpecies = GetIconSpecies(v->species, v->personality);
    static u8 label[64];

    NameBackdrop();
    /* The mon, and which appeal it is. */
    oy = ContestChoicePlate(CONTEST_PLATE_HEAD, PLATE_STATE_NORMAL);
    {
        const u8 *tiles = MonIcon(iconSpecies, FALSE);
        u8 pal = gMonIconPaletteIndices[iconSpecies];

        if (tiles && pal < ARRAY_COUNT(sRes.monIconPal))
            DrawSprite(tiles, 4, 4, 14, oy + 1, sRes.monIconPal[pal].c);
    }
    TextIn(v->nick, 48, oy + 2, 180, 14, &sNormal, 'l', STYLE_WHITE, 0);
    TextIn(Ascii(CTR_TEXT("Which move?", "¿Qué movimiento?", "Quelle capacité ?", "Quale mossa?", "Qual golpe?",
                          "Welche Attacke?", "どのわざにする?")),
           48, oy + 16, 190, 12, &sSmall, 'l', STYLE_SOFT, 0);
    ConvertIntToDecimalStringN(label, v->round, STR_CONV_MODE_LEFT_ALIGN, 1);
    StringAppend(label, Ascii("/"));
    ConvertIntToDecimalStringN(label + StringLength(label), v->rounds, STR_CONV_MODE_LEFT_ALIGN, 1);
    TextIn(label, 240, oy + 2, 64, 28, &sNormal, 'r', STYLE_WHITE, 0);

    for (int i = 0; i < v->count; ++i)
        DrawContestMove(s, v, i);

    /* What the chosen one does. */
    oy = ContestChoicePlate(CONTEST_PLATE_DESC, PLATE_STATE_NORMAL);
    TextLines(v->effect, 18, oy + 4, 284, 12, 2, &sSmall, STYLE_INK, TRUE);

    oy = ContestChoicePlate(CONTEST_PLATE_CANCEL, s->pressed == HIT_CANCEL ? PLATE_STATE_PRESSED : PLATE_STATE_NORMAL);
    TextIn(gText_Cancel2, 8, oy, 90, CONTEST_BTN_H, &sNormal, 'c', STYLE_INK, 4);
    AddHit(8, CONTEST_BTN_Y, 90, CONTEST_BTN_H, HIT_CANCEL);
    oy = ContestChoicePlate(CONTEST_PLATE_OK, s->pressed == HIT_OK ? PLATE_STATE_PRESSED : PLATE_STATE_NORMAL);
    StringCopy(label, Ascii(CTR_TEXT("USE ", "USAR ", "UTILISER ", "USA ", "USAR ", "EINSETZEN: ", "つかう: ")));
    StringAppend(label, gMoveNames[v->moves[v->selected]]);
    TextIn(label, 104, oy, 208, CONTEST_BTN_H, &sNormal, 'c', STYLE_WHITE, 4);
    AddHit(104, CONTEST_BTN_Y, 208, CONTEST_BTN_H, HIT_OK);
    /* The strip the boxes have, under the choice too. */
    if (s->cb.state)
        DrawContestStrip(s);
}

/* ------------------------------------------------------------------------ */
/* The contestants' boxes and the curtain                                   */
/* ------------------------------------------------------------------------ */

/*
 * The GBA's right-hand column (the four boxes, and the red curtain that drops
 * over them between appeals) drawn here while the appeals run, from the game's
 * own state (CtrContestBoard) and its own tiles: a plate a box, top to bottom
 * in the order the game has them, with the Pokemon's icon, its name and its
 * trainer's, the hearts of the appeal, the condition stars, the status symbol,
 * the heart sliding along the points' track and the NEXT TURN mark; under them
 * a strip with the appeals and the contest's name. The curtain covers the
 * whole screen.
 *
 * What moves here moves on its own, cheaply (ContestAnimate): a heart, star or
 * symbol pops in, NEXT TURN slides in, the box blinking for its turn lights,
 * the appealing Pokemon's icon hops, the curtain falls with weight and
 * bounces, and a wipe goes between the boxes and the move choice. Each is a
 * small part of the screen redrawn (ContestDirty); nothing is drawn while
 * nothing moves.
 */
#define CB_X 8
#define CB_W 304
#define CB_H 44
#define CB_Y0 17
#define CB_STEP 52
#define CB_CREAM 40
#define CB_SLOPE 36
/* On a box, from its top left. */
#define CB_ICON_X 5
#define CB_ICON_Y 5
#define CB_NAME_X 42
#define CB_HEARTS_X 46
#define CB_HEARTS_Y 19
#define CB_HEART_STEP 9
#define CB_STARS_RIGHT 247
#define CB_SYMBOL_X 254
#define CB_SYMBOL_Y 15
#define CB_TRACK_X0 46
#define CB_TRACK_X1 230
#define CB_TRACK_Y 33
#define CB_BADGE_X 226
#define CB_BADGE_Y 5
#define CB_BADGE_FROM 80
/* The curtain: the whole screen, strip included. Its emblem (4 x 4 tiles) in the middle. */
#define CONTEST_CURTAIN_H H
#define CB_CURTAIN_COLS (W / 8)
#define CB_CURTAIN_ROWS (CONTEST_CURTAIN_H / 8)
#define CB_EMBLEM_ROW ((CB_CURTAIN_ROWS - 2 - 4) / 2)
/* A pixel of the curtain left out (its soft edges): never an RGB565 the
 * game's colours give (Rgb565 repeats green's top bit at its bottom). */
#define CB_CLEAR 0x0020
/* The animations' lengths, in frames. */
#define CB_POP 5
#define CB_BADGE_IN 12
#define CB_BOUNCE 14
#define CB_WIPE 16

extern const u8 gText_AppealNumWhichMoveWillBePlayed[];

static const Rgb sBoardYellow = {236, 222, 92}, sBoardMint = {128, 208, 140};

/* The contest's own pictures, loaded as its boxes first come up, freed after it. */
static struct
{
    bool8 tried;
    u8 *tiles;              /* the interface's BG tiles: hearts, stars, symbols, the curtain's */
    u32 tileCount;
    Pal pal[16];
    u16 *curtain;           /* W x H in the canvas's layout, CONTEST_CURTAIN_H rows of it used */
    bool8 *solid;           /* a column of the curtain with no pixel left out */
    u8 *nextTurn;           /* NEXT TURN, 8 tiles, the 7th the number's */
    const u8 *numbers, *random;
    Pal ntPal;
    const u8 *sliderHeart;
    Pal symPal, white;
} sCr;

static void ContestFreeArt(void)
{
    free(sCr.tiles);
    free(sCr.curtain);
    free(sCr.solid);
    free(sCr.nextTurn);
    memset(&sCr, 0, sizeof(sCr));
}

/*
 * The curtain as big as the screen: the GBA's (BG1 over the boxes' column,
 * 12 tiles) carried on by its plain middle, its emblem in the middle, its
 * fringe along the bottom, its left edge's fold on both sides. Drawn
 * once, into the canvas's layout, so a frame of it is a copy per column.
 */
static void ContestBuildCurtain(const u16 *map)
{
    u16 *savedDst = sDst;
    int savedOX = sOX, saved[4];

    sCr.curtain = malloc(W * H * sizeof(u16));
    sCr.solid = malloc(W * sizeof(bool8));
    if (!sCr.curtain || !sCr.solid)
    {
        free(sCr.curtain);
        free(sCr.solid);
        sCr.curtain = NULL;
        sCr.solid = NULL;
        return;
    }
    for (int i = 0; i < W * H; ++i)
        sCr.curtain[i] = CB_CLEAR;
    sDst = sCr.curtain;
    sOX = 0;
    ClipPush(saved, 0, 0, W, CONTEST_CURTAIN_H);
    sClipX0 = sClipY0 = 0;
    sClipX1 = W;
    sClipY1 = CONTEST_CURTAIN_H;
    for (int r = 0; r < CB_CURTAIN_ROWS; ++r)
    {
        int mr = r == CB_CURTAIN_ROWS - 1 ? 19 : r == CB_CURTAIN_ROWS - 2 ? 18 : 0;

        for (int c = 0; c < CB_CURTAIN_COLS; ++c)
        {
            int er = r - CB_EMBLEM_ROW, ec = c - (CB_CURTAIN_COLS - 4) / 2;
            u16 e;

            e = map[mr * 32 + 18 + 1];
            if (mr == 0 && er >= 0 && er < 4 && ec >= 0 && ec < 4)
                e = map[(7 + er) * 32 + 18 + 4 + ec];
            DrawMapEntry(sCr.tiles, sCr.tileCount, e, c * 8, r * 8, sCr.pal);
        }
        /* Its edge: the GBA's left one has its outer half see-through (the
         * stage shows there); here its fold sits against the screen's sides,
         * mirrored on the right, so the curtain covers the screen whole. */
        DrawMapEntry(sCr.tiles, sCr.tileCount, map[mr * 32 + 18], -4, r * 8, sCr.pal);
        DrawMapEntry(sCr.tiles, sCr.tileCount, map[mr * 32 + 18] ^ 0x400, W - 4, r * 8, sCr.pal);
    }
    ClipPop(saved);
    sDst = savedDst;
    sOX = savedOX;
    for (int x = 0; x < W; ++x)
    {
        const u16 *col = sCr.curtain + x * H + (H - CONTEST_CURTAIN_H);

        sCr.solid[x] = TRUE;
        for (int y = 0; y < CONTEST_CURTAIN_H; ++y)
            if (col[y] == CB_CLEAR)
                sCr.solid[x] = FALSE;
    }
}

static void ContestLoadArt(void)
{
    u32 size = 0;
    u16 *data;

    if (sCr.tried)
        return;
    sCr.tried = TRUE;
    sCr.tiles = Unlz(gContestInterfaceGfx, &size);
    sCr.tileCount = size / 32;
    data = Unlz(gContestInterfaceAudiencePalette, &size);
    if (data)
        ToPals(sCr.pal, data, size / 32 < 16 ? size / 32 : 16);
    free(data);
    sCr.nextTurn = Unlz(gContestNextTurnGfx, &size);
    if (sCr.nextTurn && size < 8 * 32)
    {
        free(sCr.nextTurn);
        sCr.nextTurn = NULL;
    }
    sCr.numbers = Port_ResolveAssetPointer(gContestNextTurnNumbersGfx);
    sCr.random = Port_ResolveAssetPointer(gContestNextTurnRandomGfx);
    PalSymbol(gContestPal, &sCr.ntPal, 1);
    sCr.sliderHeart = Port_ResolveAssetPointer(gContestSliderHeart_Gfx);
    data = Unlz(gContestJudgeSymbolsPal, &size);
    if (data && size >= 32)
        ToPals(&sCr.symPal, data, 1);
    free(data);
    for (int i = 0; i < 16; ++i)
        sCr.white.c[i] = PackRgb(255, 255, 255);
    data = Unlz(gContestCurtainTilemap, &size);
    if (data && sCr.tiles && size >= 20 * 32 * sizeof(u16))
        ContestBuildCurtain(data);
    free(data);
    if (!sCr.tiles || !sCr.curtain)
        CtrLog_Write(CTR_LOG_ERROR, "bottom: contest art missing (tiles %d, curtain %d)", sCr.tiles != NULL,
                     sCr.curtain != NULL);
}

/* What ContestAnimate keeps from frame to frame. */
static struct
{
    bool8 on, moves;
    s8 dir;                 /* the curtain: 1 coming down, -1 going up */
    u8 bounce;              /* frames since it landed */
    u8 lastCurtain;
    struct CtrContestBoard prev;
    struct CtrContestView co;
    ContestAnim a;
} sCa;

/* The curtain's top on screen, from how far down the game has its own. */
static s16 ContestCurtainY(u8 down, s8 dir, u8 bounce)
{
    static const u8 lift[CB_BOUNCE] = {0, 5, 8, 11, 12, 11, 8, 5, 0, 2, 3, 4, 3, 2};
    const int n = CTR_CONTEST_CURTAIN;

    if (down == 0)
        return -CONTEST_CURTAIN_H;
    if (down >= n)
        return bounce < CB_BOUNCE ? -lift[bounce] : 0;
    if (dir >= 0)   /* falling: gathering speed */
        return -CONTEST_CURTAIN_H + CONTEST_CURTAIN_H * down * down / (n * n);
    {
        int q = n - down, e = 2 * q < n ? 2 * q * q / n : n - 2 * (n - q) * (n - q) / n;   /* rising: eased both ends */

        return -CONTEST_CURTAIN_H * e / n;
    }
}

/* Called by the snapshot once a frame while the contest's screen is up. */
static void ContestAnimate(ViewState *s)
{
    ContestAnim *a = &sCa.a;
    bool8 moves = s->co.state != 0;

    if (!s->cb.state && !moves)
    {
        sCa.on = FALSE;
        if (sCr.tried)
            ContestFreeArt();
        return;
    }
    if (s->cb.state)
        ContestLoadArt();
    if (!sCa.on)
    {
        memset(&sCa, 0, sizeof(sCa));
        sCa.on = TRUE;
        sCa.prev = s->cb;
        sCa.moves = moves;
        sCa.lastCurtain = s->cb.curtain;
        sCa.bounce = CB_BOUNCE;
        for (int i = 0; i < CTR_CONTEST_BOXES; ++i)
        {
            a->heartAge[i] = a->starAge[i] = a->symbolAge[i] = CB_POP;
            a->badgeAge[i] = CB_BADGE_IN;
        }
    }
    for (int i = 0; i < CTR_CONTEST_BOXES; ++i)
    {
        const struct CtrContestBox *b = &s->cb.box[i], *p = &sCa.prev.box[i];

        if (a->heartAge[i] < CB_POP) a->heartAge[i]++;
        if (a->starAge[i] < CB_POP) a->starAge[i]++;
        if (a->symbolAge[i] < CB_POP) a->symbolAge[i]++;
        if (a->badgeAge[i] < CB_BADGE_IN) a->badgeAge[i]++;
        /* The same contestant in the row: what it gained pops in. Rows
         * reordered between appeals come up as they are. */
        if (b->species == p->species && b->personality == p->personality && s->cb.state && sCa.prev.state)
        {
            for (int k = 0; k < CTR_CONTEST_BOX_HEARTS; ++k)
                if (b->hearts[k] != p->hearts[k])
                {
                    if (b->hearts[k] != CTR_CONTEST_HEART_NONE)
                    {
                        a->popFrom[i] = k;
                        a->heartAge[i] = 0;
                    }
                    break;
                }
            if (b->stars > p->stars)
                a->starAge[i] = 0;
            if (b->symbol != p->symbol && b->symbol != CTR_CONTEST_SYMBOL_NONE)
                a->symbolAge[i] = 0;
            if (b->nextTurn && !p->nextTurn)
                a->badgeAge[i] = 0;
        }
        else
        {
            a->heartAge[i] = a->starAge[i] = a->symbolAge[i] = CB_POP;
            a->badgeAge[i] = CB_BADGE_IN;
        }
        a->lit[i] = b->blinking ? (sFrames >> 3) & 1 : 0;
        a->iconFrame[i] = b->performing ? (sFrames >> 4) & 1 : 0;
    }
    /* The curtain: the game's own drop and rise, given weight, and a bounce
     * as it lands. */
    if (s->cb.state)
    {
        u8 down = s->cb.curtain;

        if (down > sCa.lastCurtain)
        {
            sCa.dir = 1;
            a->dropped = TRUE;
            if (down >= CTR_CONTEST_CURTAIN)
                sCa.bounce = 0;
        }
        else if (down < sCa.lastCurtain)
            sCa.dir = -1;
        else if (sCa.bounce < CB_BOUNCE)
            sCa.bounce++;
        sCa.lastCurtain = down;
        a->curtainY = ContestCurtainY(down, sCa.dir, sCa.bounce);
    }
    /* The wipe between the boxes and the move choice. */
    if (moves != sCa.moves)
    {
        a->wipe = 1;
        a->wipeToMoves = moves;
        sCa.moves = moves;
    }
    else if (a->wipe)
        a->wipe = a->wipe >= CB_WIPE ? 0 : a->wipe + 1;
    s->ca = *a;
    if (a->wipe && !a->wipeToMoves)
        s->coOut = sCa.co;
    if (moves)
        sCa.co = s->co;
    if (s->cb.state)
        sCa.prev = s->cb;
}

/* A box's plate, and its room on screen with its ring and shadow. */
static int ContestBoxY(int row)
{
    return CB_Y0 + row * CB_STEP;
}

/* A box's plate: the player's mint, the others' yellow; lit for its turn. */
static int ContestBoxPlate(int row, bool8 player, bool8 lit)
{
    return PlateEx(CB_X, ContestBoxY(row), CB_W, CB_H, player ? sBoardMint : sBoardYellow,
                   lit ? PLATE_STATE_FOCUS : PLATE_STATE_NORMAL, CB_CREAM, CB_SLOPE, PlateCut(CB_H), 0);
}

static void ContestBoxBounds(int row, int *x0, int *y0, int *x1, int *y1)
{
    PlateBounds(CB_X, ContestBoxY(row), CB_W, CB_H, x0, y0, x1, y1);
}

/* An 8x8 tile of the interface's, popping in for `age` frames: white and
 * lifted at first, four sparks flying off its corners. */
static void ContestPopTile(u16 tile, const Pal *pal, int x, int y, int age)
{
    const u16 *colours = age < 2 ? sCr.white.c : pal->c;
    int lift = age < 2 ? 2 : age < 4 ? 1 : 0;

    if (!sCr.tiles || tile >= sCr.tileCount)
        return;
    DrawTile(sCr.tiles + tile * 32, x, y - lift, colours, FALSE, FALSE);
    if (age < CB_POP)
    {
        int d = age + 3;
        u16 w = PackRgb(255, 255, 255);

        FillRect(x - d, y - d, 1, 1, w);
        FillRect(x + 7 + d, y - d, 1, 1, w);
        FillRect(x - d, y + 7 + d, 1, 1, w);
        FillRect(x + 7 + d, y + 7 + d, 1, 1, w);
    }
}

static void DrawContestBox(const ViewState *s, int row)
{
    const struct CtrContestBox *b = &s->cb.box[row];
    const ContestAnim *a = &s->ca;
    int x0 = CB_X, y0 = ContestBoxY(row), end;
    u16 icon = GetIconSpecies(b->species, b->personality);
    u8 label[CTR_CONTEST_TRAINER + 2];

    if (!b->species)
        return;
    y0 = ContestBoxPlate(row, b->player, a->lit[row]);
    {
        const u8 *tiles = MonIconFrame(icon, FALSE, a->iconFrame[row]);
        u8 pal = gMonIconPaletteIndices[icon];

        if (!tiles)
            tiles = MonIcon(icon, FALSE);
        if (tiles && pal < ARRAY_COUNT(sRes.monIconPal))
            DrawSprite(tiles, 4, 4, x0 + CB_ICON_X, y0 + CB_ICON_Y, sRes.monIconPal[pal].c);
    }
    end = TextIn(b->nick, x0 + CB_NAME_X, y0 + 1, 120, 16, &sNormal, 'l', STYLE_INK, 2);
    label[0] = CHAR_SLASH;
    StringCopy(label + 1, b->trainer);
    TextIn(label, end, y0 + 3, 90, 14, &sSmall, 'l', STYLE_GRAY, 0);
    /* The appeal's hearts, the game's own tiles (palette of the first box,
     * as the game's are), the newest popping in. */
    for (int k = 0; k < CTR_CONTEST_BOX_HEARTS; ++k)
        if (b->hearts[k] != CTR_CONTEST_HEART_NONE)
            ContestPopTile(b->hearts[k] == CTR_CONTEST_HEART_RED ? 0x12 : 0x14, &sCr.pal[5],
                           x0 + CB_HEARTS_X + k * CB_HEART_STEP, y0 + CB_HEARTS_Y,
                           k >= a->popFrom[row] ? a->heartAge[row] : CB_POP);
    /* The condition stars, right to left from their place. */
    for (int k = 0; k < b->stars && k < 3; ++k)
        ContestPopTile(0x34, &sCr.pal[2], x0 + CB_STARS_RIGHT - 8 - k * CB_HEART_STEP, y0 + CB_HEARTS_Y,
                       k == b->stars - 1 ? a->starAge[row] : CB_POP);
    /* The status symbol (2 x 2 tiles), or its empty frame. */
    if (b->symbol != CTR_CONTEST_SYMBOL_NONE && sCr.tiles)
    {
        static const u8 first[] = {0, 0x80, 0x84, 0x86, 0x88, 0x82};
        u16 t = first[b->symbol % ARRAY_COUNT(first)];
        int age = a->symbolAge[row], lift = age < 2 ? 2 : age < 4 ? 1 : 0;
        const u16 *pal = age < 2 ? sCr.white.c : sCr.pal[9].c;

        for (int k = 0; k < 4; ++k)
            if ((u32)(t + (k >> 1) * 16 + (k & 1)) < sCr.tileCount)
                DrawTile(sCr.tiles + (t + (k >> 1) * 16 + (k & 1)) * 32, x0 + CB_SYMBOL_X + (k & 1) * 8,
                         y0 + CB_SYMBOL_Y + (k >> 1) * 8 - lift, pal, FALSE, FALSE);
    }
    else
    {
        u16 e = b->player ? PackRgb(104, 176, 112) : PackRgb(196, 182, 64);

        FillRect(x0 + CB_SYMBOL_X + 1, y0 + CB_SYMBOL_Y, 14, 1, e);
        FillRect(x0 + CB_SYMBOL_X + 1, y0 + CB_SYMBOL_Y + 15, 14, 1, e);
        FillRect(x0 + CB_SYMBOL_X, y0 + CB_SYMBOL_Y + 1, 1, 14, e);
        FillRect(x0 + CB_SYMBOL_X + 15, y0 + CB_SYMBOL_Y + 1, 1, 14, e);
    }
    /* The points' track, and the game's slider heart along it. */
    FillRect(x0 + CB_TRACK_X0, y0 + CB_TRACK_Y + 1, CB_TRACK_X1 - CB_TRACK_X0, 1,
             b->player ? PackRgb(72, 140, 88) : PackRgb(150, 128, 60));
    if (b->slider != CTR_CONTEST_NO_SLIDER)
    {
        int hx = x0 + CB_TRACK_X0 + b->slider * (CB_TRACK_X1 - CB_TRACK_X0) / CTR_CONTEST_SLIDER_MAX;

        FillRect(x0 + CB_TRACK_X0, y0 + CB_TRACK_Y, hx - x0 - CB_TRACK_X0, 2, PackRgb(248, 120, 120));
        FillRect(x0 + CB_TRACK_X0, y0 + CB_TRACK_Y, hx - x0 - CB_TRACK_X0, 1, PackRgb(255, 176, 168));
        if (sCr.sliderHeart)
            DrawTile(sCr.sliderHeart, hx - 4, y0 + CB_TRACK_Y - 3, sCr.symPal.c, FALSE, FALSE);
    }
    /* NEXT TURN and its number, the game's sprite, sliding in from the right
     * inside the plate. */
    if (b->nextTurn && sCr.nextTurn)
    {
        int t = a->badgeAge[row], k = CB_BADGE_IN - t;
        int bx = x0 + CB_BADGE_X + CB_BADGE_FROM * k * k / (CB_BADGE_IN * CB_BADGE_IN), saved[4];
        const u8 *number = b->nextTurn == CTR_CONTEST_NEXT_RANDOM ? sCr.random
                         : sCr.numbers ? sCr.numbers + (b->nextTurn - 1) * 32 : NULL;

        ClipPush(saved, x0 + 3, y0 + 2, x0 + CB_W - 3, y0 + CB_H - 2);
        for (int i = 0; i < 8; ++i)
        {
            const u8 *tile = i == 6 ? number : sCr.nextTurn + i * 32;

            if (tile)
                DrawTile(tile, bx + i * 8, y0 + CB_BADGE_Y, sCr.ntPal.c, FALSE, FALSE);
        }
        ClipPop(saved);
    }
}

static const u8 *const sContestNames[CONTEST_CATEGORIES_COUNT] = {
    gText_CoolnessContest, gText_BeautyContest, gText_CutenessContest, gText_SmartnessContest, gText_ToughnessContest,
};

/* The strip under the boxes: the appeals as pips, the contest's name and rank. */
static void DrawContestStrip(const ViewState *s)
{
    static const u8 *const ranks[] = {gText_NormalRank, gText_SuperRank, gText_HyperRank, gText_MasterRank,
                                      gText_LinkContest};
    static u8 text[64];

    for (int i = 0; i < s->cb.rounds && i < 8; ++i)
    {
        bool8 on = i < s->cb.round;

        FillRect(6 + i * 8, H - 10, 5, 5, on ? PackRgb(248, 216, 96) : PackRgb(40, 96, 72));
        FillRect(7 + i * 8, H - 9, 3, 3, on ? PackRgb(255, 244, 176) : PackRgb(24, 70, 52));
    }
    StringCopy(text, sContestNames[s->cb.category % CONTEST_CATEGORIES_COUNT]);
    StringAppend(text, Ascii(" - "));
    StringAppend(text, ranks[s->cb.rank % ARRAY_COUNT(ranks)]);
    TextIn(text, 60, H - 15, W - 66, 15, &sSmall, 'r', STYLE_STRIP, 0);
}

/* The curtain's label: the appeal coming (the first line of the game's own
 * "Appeal no. 3!") once it has come down between two, else the contest's name. */
static const u8 *ContestCurtainLabel(const ViewState *s)
{
    static u8 label[48];
    const u8 *src = gText_AppealNumWhichMoveWillBePlayed;
    int n = 0;

    if (!s->ca.dropped || s->cb.round >= s->cb.rounds)
        return sContestNames[s->cb.category % CONTEST_CATEGORIES_COUNT];
    while (*src != EOS && *src != CHAR_NEWLINE && n < (int)sizeof(label) - 2)
    {
        if (*src == PLACEHOLDER_BEGIN && src[1] == PLACEHOLDER_ID_STRING_VAR_1)
        {
            label[n++] = CHAR_0 + (s->cb.round + 1) % 10;
            src += 2;
            continue;
        }
        label[n++] = *src++;
    }
    label[n] = EOS;
    return label;
}

/* The curtain from `top` down, over what is drawn: a copy a column (its soft
 * edge pixel by pixel), two rows of shadow under it, its label. */
static void DrawContestCurtain(const ViewState *s)
{
    int top = s->ca.curtainY, y0 = top > sClipY0 ? top : sClipY0;
    int y1 = top + CONTEST_CURTAIN_H < sClipY1 ? top + CONTEST_CURTAIN_H : sClipY1;

    if (top <= -CONTEST_CURTAIN_H || !sCr.curtain)
        return;
    if (y0 < y1)
        for (int x = sClipX0; x < sClipX1; ++x)
        {
            u16 *dst = sDst + x * H + (H - y1);
            const u16 *src = sCr.curtain + x * H + (H - CONTEST_CURTAIN_H) + (top + CONTEST_CURTAIN_H - y1);

            if (sCr.solid[x])
                memcpy(dst, src, (size_t)(y1 - y0) * sizeof(u16));
            else
                for (int n = y1 - y0; n > 0; --n, ++dst, ++src)
                    if (*src != CB_CLEAR)
                        *dst = *src;
        }
    /* Its shadow: half, then three quarters, of what is under it. */
    {
        int sy = top + CONTEST_CURTAIN_H;

        if (sy < CONTEST_CURTAIN_H)
        {
            ShadeRect(0, sy, W, 1);
            if (sy + 1 < CONTEST_CURTAIN_H && sy + 1 >= sClipY0 && sy + 1 < sClipY1)
                for (int x = sClipX0; x < sClipX1; ++x)
                {
                    u16 *p = sDst + x * H + (H - 1 - (sy + 1));

                    *p -= (*p >> 2) & 0x39E7;
                }
        }
    }
    TextIn(ContestCurtainLabel(s), 0, top + CB_EMBLEM_ROW * 8 + 36, W, 16, &sNormal, 'c', STYLE_GOLD, 0);
}

static void DrawContestBoard(const ViewState *s)
{
    int curtainBottom = s->ca.curtainY + CONTEST_CURTAIN_H;

    NameBackdrop();
    /* A box all under the curtain is not drawn. */
    for (int row = 0; row < CTR_CONTEST_BOXES; ++row)
    {
        int x0, y0, x1, y1;

        ContestBoxBounds(row, &x0, &y0, &x1, &y1);
        if (y1 > curtainBottom || !sCr.curtain)
            DrawContestBox(s, row);
    }
    DrawContestStrip(s);
    DrawContestCurtain(s);
}

/* The wipe's column: eased both ends over CB_WIPE frames. */
static int ContestWipeX(int frame)
{
    int t = frame * 256 / CB_WIPE, e = t < 128 ? 2 * t * t / 256 : 256 - 2 * (256 - t) * (256 - t) / 256;

    return W * e / 256;
}

/* The contest's screen here: its move choice, or its boxes and curtain, or a
 * wipe from one to the other (the new one from the left; no taps meanwhile). */
static void DrawContestHall(const ViewState *s)
{
    if (s->ca.wipe)
    {
        int wx = ContestWipeX(s->ca.wipe), saved[4];
        u8 hits = sHitCount;

        ClipPush(saved, 0, 0, wx, H);
        if (sClipX0 < sClipX1)
        {
            if (s->ca.wipeToMoves)
                DrawContestMoves(s, &s->co);
            else
                DrawContestBoard(s);
        }
        ClipPop(saved);
        ClipPush(saved, wx, 0, W, H);
        if (sClipX0 < sClipX1)
        {
            if (s->ca.wipeToMoves)
                DrawContestBoard(s);
            else if (s->coOut.state)
                DrawContestMoves(s, &s->coOut);
            else
                NameBackdrop();
        }
        ClipPop(saved);
        sHitCount = hits;
        if (wx > 0 && wx < W)
        {
            FillRect(wx - 1, 0, 2, H - 16, PackRgb(200, 248, 220));
            FillRect(wx + 1, 0, 1, H - 16, PackRgb(72, 160, 112));
        }
        return;
    }
    if (s->co.state)
        DrawContestMoves(s, &s->co);
    else
        DrawContestBoard(s);
}

static void ContestTap(u8 id)
{
    if (id >= HIT_MOVE && id < HIT_MOVE + CTR_CONTEST_MOVES)
        CtrContest_Act(CTR_CONTEST_SELECT, id - HIT_MOVE);
    else if (id == HIT_OK)
        CtrContest_Act(CTR_CONTEST_CONFIRM, 0);
    else if (id == HIT_CANCEL)
        CtrContest_Act(CTR_CONTEST_CANCEL, 0);
}
