/* Part of 3ds_bottom_ui.c: the Berry Blender's panel (included after 3ds_bottom_pad.inc). */

/*
 * The Berry Blender's machine made a controller: laid out as the machine on
 * the top screen -
 * the bowl in the middle, each player in their corner with their arrow, the
 * purple bar across behind it, the progress tube along the top - in the
 * machine's own colours and pictures (its white name plate, its digits, the
 * player arrows, the score symbols, the countdown).
 *
 * The bowl is the button. Round it a track where the needle turns where the
 * bowl's does (CtrBlenderView.needle), the player's own zone marked on it
 * (pink GOOD, red BEST: GetArrowProximity's ranges) and the others' in
 * lilac, so the moment to press is under the finger. A hit pops its symbol
 * on its zone and flashes its arrow, as the game does. Under the bowl the
 * revolutions, as the machine's counter. The panel is up from the berries
 * going in to the results: while the game does not take A the disc is
 * unlit, showing the countdown or that the blend is done.
 *
 * What does not change during a game (the backdrop, the bar, the plates, the
 * track and its zones, the disc) is drawn once into sBa.back; a frame copies
 * the part it redraws from there and draws the rest over it. Only the parts
 * that move are redrawn (BlenderDirty, 3ds_bottom_dirty.inc): the needle's
 * wedge, a symbol, an arrow, a count, the counter, the tube.
 */
#define BLEND_CX 160
#define BLEND_CY 124
#define BLEND_R_OUT 54
#define BLEND_R_IN 40
#define BLEND_R_DISC 37
#define BLEND_RING (2 * BLEND_R_OUT + 2)
#define BLEND_RING_X (BLEND_CX - BLEND_R_OUT - 1)
#define BLEND_RING_Y (BLEND_CY - BLEND_R_OUT - 1)
#define BLEND_CARD_W 90           /* ends left of x 93, where the arrows start */
#define BLEND_CARD_H 72
#define BLEND_SCORE_Y 31         /* the score symbols' row in a card; their counts under them */
#define BLEND_SCORE_H 32
#define BLEND_TUBE_X 112
#define BLEND_TUBE_W 96
#define BLEND_TUBE_Y 4
#define BLEND_RPM_X 112
#define BLEND_RPM_Y 184
#define BLEND_RPM_W 96
#define BLEND_RPM_H 34
#define BLEND_BAND_Y 103
#define BLEND_BAND_H 42
#define BLEND_POP 36            /* frames a symbol stays up */
#define BLEND_FLASH 15          /* frames of an arrow's flash (sAnim_PlayerArrow_*_Flash) */
#define BLEND_CLEAR 0x0020      /* a pixel of the machine's picture left out: no colour the game gives */

/* The cards, by arrow: in the screen's corners, clear of the arrows. */
static const u8 sBlendCard[CTR_BLENDER_PLAYERS][2] = {{2, 2}, {228, 2}, {2, 166}, {228, 166}};
/* Where each arrow's zone starts (sArrowHitRangeStart), its middle on the track. */
static const u8 sBlendZone[CTR_BLENDER_PLAYERS] = {32, 224, 96, 160};
/* The arrows' flips, as the game's (sAnim_PlayerArrow_*): the picture points up-left. */
static const u8 sBlendFlip[CTR_BLENDER_PLAYERS][2] = {{1, 1}, {0, 1}, {1, 0}, {0, 0}};
/* The score symbols' frames (score_symbols.4bpp) for best, good and miss. */
static const u8 sBlendSymbol[3] = {2, 0, 1};

enum { BLEND_K_NONE, BLEND_K_EDGE, BLEND_K_TRACK, BLEND_K_TRACK_IN, BLEND_K_GAP, BLEND_K_RIM, BLEND_K_DISC, BLEND_K_HI,
       BLEND_K_LO };

/* The Berry Blender's own pictures, loaded as its panel first comes up, freed after it. */
static struct
{
    bool8 tried, ok;
    u8 *tiles;              /* the machine's BG tiles (outer.4bpp) */
    u32 tileCount;
    Pal outer, arrowPal, misc;
    const u8 *arrows, *symbols, *countdown, *start;
    u16 *machine;           /* the machine's 240x160 picture, row by row, BLEND_CLEAR where it shows nothing */
    u16 *back;              /* what does not change, in the canvas's layout */
    u32 backKey;            /* the players' arrows it was drawn for */
    u8 *kind;               /* the ring, pixel by pixel: BLEND_K_*, its angle (arrowPos) and radius in quarters */
    u16 *angle;
    u8 *radius;
} sBa;

static void BlenderFreeArt(void)
{
    free(sBa.tiles);
    free(sBa.machine);
    free(sBa.back);
    free(sBa.kind);
    free(sBa.angle);
    free(sBa.radius);
    memset(&sBa, 0, sizeof(sBa));
}

static void BlenderLoadArt(void)
{
    struct CtrBlenderArt art;
    u32 size = 0;
    u16 *map;

    if (sBa.tried)
        return;
    sBa.tried = TRUE;
    CtrBlender_GetArt(&art);
    PalSymbol(art.outerPal, &sBa.outer, 1);
    PalSymbol(gBerryBlenderArrowPalette, &sBa.arrowPal, 1);
    PalSymbol(gBerryBlenderMiscPalette, &sBa.misc, 1);
    sBa.arrows = Port_ResolveAssetPointer(gBerryBlenderPlayerArrow_Gfx);
    sBa.symbols = Port_ResolveAssetPointer(gBerryBlenderScoreSymbols_Gfx);
    sBa.countdown = Port_ResolveAssetPointer(gBerryBlenderCountdownNumbers_Gfx);
    sBa.start = Port_ResolveAssetPointer(gBerryBlenderStart_Gfx);
    sBa.tiles = Unlz(gBerryBlenderOuter_Gfx, &size);
    sBa.tileCount = size / 32;
    map = Unlz(gBerryBlenderOuter_Tilemap, &size);
    sBa.machine = malloc(240 * 160 * sizeof(u16));
    sBa.back = malloc(W * H * sizeof(u16));
    sBa.kind = malloc(BLEND_RING * BLEND_RING);
    sBa.angle = malloc(BLEND_RING * BLEND_RING * sizeof(u16));
    sBa.radius = malloc(BLEND_RING * BLEND_RING);
    if (sBa.tiles && map && size >= 20 * 32 * sizeof(u16) && sBa.machine && sBa.back && sBa.kind && sBa.angle
     && sBa.radius && sBa.arrows && sBa.symbols && sBa.countdown && sBa.start)
    {
        /* The machine's picture: its tilemap's 30x20 tiles, all in its one palette. */
        for (int r = 0; r < 20; ++r)
            for (int c = 0; c < 30; ++c)
            {
                u16 e = map[r * 32 + c];
                u32 t = e & 0x3FF;

                for (int py = 0; py < 8; ++py)
                    for (int px = 0; px < 8; ++px)
                    {
                        int sx = (e & 0x400) ? 7 - px : px, sy = (e & 0x800) ? 7 - py : py;
                        u8 v = t < sBa.tileCount ? (sBa.tiles[t * 32 + sy * 4 + (sx >> 1)] >> ((sx & 1) * 4)) & 15 : 0;

                        sBa.machine[(r * 8 + py) * 240 + c * 8 + px] = v ? sBa.outer.c[v] : BLEND_CLEAR;
                    }
            }
        /* The ring: for each pixel, what part of it, its angle (0 up, growing
         * anticlockwise, as arrowPos) and its distance from the middle. */
        for (int j = 0; j < BLEND_RING; ++j)
            for (int i = 0; i < BLEND_RING; ++i)
            {
                float dx = BLEND_RING_X + i + 0.5f - BLEND_CX, dy = BLEND_RING_Y + j + 0.5f - BLEND_CY;
                float r = sqrtf(dx * dx + dy * dy), a = atan2f(-dx, -dy);
                int k = j * BLEND_RING + i;
                u8 kind;

                if (a < 0)
                    a += 2.0f * (float)M_PI;
                if (r > BLEND_R_OUT) kind = BLEND_K_NONE;
                else if (r > BLEND_R_OUT - 1) kind = BLEND_K_EDGE;
                else if (r >= BLEND_R_IN + 1) kind = BLEND_K_TRACK;
                else if (r >= BLEND_R_IN) kind = BLEND_K_TRACK_IN;
                else if (r > BLEND_R_DISC) kind = BLEND_K_GAP;
                else if (r > BLEND_R_DISC - 2) kind = BLEND_K_RIM;
                else if (r > BLEND_R_DISC - 6 && dy < -r * 0.35f) kind = BLEND_K_HI;
                else if (r > BLEND_R_DISC - 5 && dy > r * 0.55f) kind = BLEND_K_LO;
                else kind = BLEND_K_DISC;
                sBa.kind[k] = kind;
                sBa.angle[k] = (u16)((u32)(a / (2.0f * (float)M_PI) * 65536.0f) & 0xFFFF);
                sBa.radius[k] = (u8)(r * 4.0f);
            }
        sBa.backKey = 0xFFFFFFFF;
        sBa.ok = TRUE;
    }
    else
        CtrLog_Write(CTR_LOG_ERROR, "bottom: Berry Blender art missing");
    free(map);
}

/* What BlenderAnimate keeps from frame to frame. */
static struct
{
    bool8 on;
    struct CtrBlenderView prev;
    BlendAnim a;
} sBan;

/* Called by the snapshot once a frame while the Blender's screen is up: a
 * score gone up pops its symbol and, a hit, flashes the arrow. */
static void BlenderAnimate(ViewState *s)
{
    BlendAnim *a = &sBan.a;

    if (!s->bl.state)
    {
        sBan.on = FALSE;
        if (sBa.tried)
            BlenderFreeArt();
        return;
    }
    BlenderLoadArt();
    if (!sBan.on)
    {
        memset(&sBan, 0, sizeof(sBan));
        sBan.on = TRUE;
        sBan.prev = s->bl;
        for (int i = 0; i < CTR_BLENDER_PLAYERS; ++i)
            a->popAge[i] = BLEND_POP;
    }
    for (int i = 0; i < CTR_BLENDER_PLAYERS; ++i)
    {
        if (a->popAge[i] < BLEND_POP) a->popAge[i]++;
        if (a->flash[i]) a->flash[i] = a->flash[i] >= BLEND_FLASH ? 0 : a->flash[i] + 1;
        for (int k = 0; k < 3; ++k)
            if (s->bl.scores[i][k] > sBan.prev.scores[i][k])
            {
                a->popKind[i] = k;
                a->popAge[i] = 0;
                if (k != 2)
                    a->flash[i] = 1;
            }
    }
    sBan.prev = s->bl;
    s->ba = *a;
}

static inline u16 BlendMix(u16 a, u16 b)
{
    return ((a & 0xF7DE) >> 1) + ((b & 0xF7DE) >> 1);
}

/* A part of the machine's picture at (x, y), as it is or, `faded`, halfway to `bg`. */
static void BlendMachine(int sx, int sy, int w, int h, int x, int y, bool8 faded, u16 bg)
{
    for (int j = 0; j < h; ++j)
        for (int i = 0; i < w; ++i)
        {
            u16 c = sBa.machine[(sy + j) * 240 + sx + i];

            if (c != BLEND_CLEAR)
                Put(x + i, y + j, faded ? BlendMix(c, bg) : c);
        }
}

/* The machine's white name plate (x 4-68, y 43-72 of its picture) as large as
 * wanted: its corners and edges as they are, its middle carried on. */
static void BlendPlate(int x, int y, int w, int h, bool8 faded, u16 bg)
{
    enum { SX = 4, SY = 43, SW = 64, SH = 29, L = 4, R = 4, T = 5, B = 9 };

    for (int j = 0; j < h; ++j)
    {
        int sy = j < T ? j : j >= h - B ? SH - (h - j) : T + (j - T) % (SH - T - B);

        for (int i = 0; i < w; ++i)
        {
            int sx = i < L ? i : i >= w - R ? SW - (w - i) : L + (i - L) % (SW - L - R);
            u16 c = sBa.machine[(SY + sy) * 240 + SX + sx];

            if (c != BLEND_CLEAR)
                Put(x + i, y + j, faded ? BlendMix(c, bg) : c);
        }
    }
}

/* A sprite in the GBA's one-dimensional layout, flipped as an OAM entry is. */
static void BlendSprite(const u8 *tiles, int wt, int ht, int x, int y, const u16 *pal, bool8 hflip, bool8 vflip)
{
    for (int ty = 0; ty < ht; ++ty)
        for (int tx = 0; tx < wt; ++tx)
            DrawTile(tiles + (ty * wt + tx) * 32, x + (hflip ? wt - 1 - tx : tx) * 8, y + (vflip ? ht - 1 - ty : ty) * 8,
                     pal, hflip, vflip);
}

/* One of the machine's counter digits (BG tile 0x72 + d), `scale` times as large. */
static void BlendDigit(int d, int x, int y, int scale)
{
    u32 t = 0x72 + d;

    if (t >= sBa.tileCount)
        return;
    for (int py = 0; py < 8; ++py)
        for (int px = 0; px < 8; ++px)
        {
            u8 v = (sBa.tiles[t * 32 + py * 4 + (px >> 1)] >> ((px & 1) * 4)) & 15;

            if (v)
                FillRect(x + px * scale, y + py * scale, scale, scale, sBa.outer.c[v]);
        }
}

/* The point of the track at angle `pos` (arrowPos) and radius r, on screen. */
static void BlendPoint(u16 pos, float r, int *x, int *y)
{
    float a = pos * (2.0f * (float)M_PI / 65536.0f);

    *x = (int)floorf(BLEND_CX - r * sinf(a) + 0.5f);
    *y = (int)floorf(BLEND_CY - r * cosf(a) + 0.5f);
}

/* Whether a track pixel at angle `angle` is in arrow a's zone, and how: 1 GOOD, 2 BEST (GetArrowProximity). */
static int BlendZone(u16 angle, int a)
{
    int p = (angle >> 8) + 24, s = sBlendZone[a];

    if (p < s || p >= s + 48)
        return 0;
    return p >= s + 20 && p < s + 28 ? 2 : 1;
}

/* The colours, the machine's. */
#define BLEND_BODY PackRgb(176, 192, 224)
#define BLEND_SHADE PackRgb(144, 168, 216)
#define BLEND_LIGHT PackRgb(208, 216, 232)
#define BLEND_PURPLE PackRgb(144, 120, 192)
#define BLEND_PURPLE_HI PackRgb(176, 160, 224)
#define BLEND_PURPLE_LO PackRgb(120, 100, 176)
#define BLEND_PRESSED PackRgb(112, 96, 168)
#define BLEND_DEEP PackRgb(72, 56, 136)
#define BLEND_BLUE PackRgb(80, 120, 192)
#define BLEND_RED PackRgb(248, 48, 0)
#define BLEND_RED_DARK PackRgb(184, 24, 24)
#define BLEND_RED_SOFT PackRgb(200, 64, 64)
#define BLEND_SALMON PackRgb(248, 112, 96)
#define BLEND_PINK PackRgb(248, 176, 200)
#define BLEND_OFF PackRgb(168, 164, 204)
#define BLEND_OFF_RIM PackRgb(120, 116, 160)

/* The ring's pixels inside the clip, each in `colour`'s colour (BLEND_CLEAR: left as it is). */
static void BlendRingPixels(u16 (*colour)(int k, const void *ctx), const void *ctx)
{
    int x0 = BLEND_RING_X, y0 = BLEND_RING_Y;
    int i0 = sClipX0 - sOX - x0, i1 = sClipX1 - sOX - x0, j0 = sClipY0 - y0, j1 = sClipY1 - y0;

    if (i0 < 0) i0 = 0;
    if (j0 < 0) j0 = 0;
    if (i1 > BLEND_RING) i1 = BLEND_RING;
    if (j1 > BLEND_RING) j1 = BLEND_RING;
    for (int i = i0; i < i1; ++i)
        for (int j = j0; j < j1; ++j)
        {
            int k = j * BLEND_RING + i;
            u16 c;

            if (sBa.kind[k] == BLEND_K_NONE)
                continue;
            c = colour(k, ctx);
            if (c != BLEND_CLEAR)
                sDst[(x0 + i + sOX) * H + (H - 1 - (y0 + j))] = c;
        }
}

/* The ring as it stays: the track with the zones of the arrows in `used`
 * (the own one, `own`, pink and red), the disc lit. */
typedef struct { u32 used; int own; } BlendRingBase;

static u16 BlendBaseColour(int k, const void *ctx)
{
    const BlendRingBase *b = ctx;

    switch (sBa.kind[k])
    {
    case BLEND_K_EDGE: return BLEND_DEEP;
    case BLEND_K_TRACK:
    {
        u16 c = BLEND_LIGHT;

        for (int a = 0; a < CTR_BLENDER_PLAYERS; ++a)
        {
            int z;

            if (!(b->used & (1u << a)) || !(z = BlendZone(sBa.angle[k], a)))
                continue;
            c = a == b->own ? (z == 2 ? BLEND_RED : BLEND_PINK) : BLEND_SHADE;
        }
        return c;
    }
    case BLEND_K_TRACK_IN: return BLEND_BLUE;
    case BLEND_K_GAP: return BLEND_BODY;
    case BLEND_K_RIM: return BLEND_DEEP;
    case BLEND_K_HI: return BLEND_PURPLE_HI;
    case BLEND_K_LO: return BLEND_PURPLE_LO;
    default: return BLEND_PURPLE;
    }
}

/* The disc pressed, or unlit; BLEND_CLEAR keeps what is there. */
static u16 BlendDiscColour(int k, const void *ctx)
{
    bool8 pressed = *(const bool8 *)ctx;

    switch (sBa.kind[k])
    {
    case BLEND_K_RIM: return pressed ? BLEND_DEEP : BLEND_OFF_RIM;
    case BLEND_K_DISC: case BLEND_K_HI: case BLEND_K_LO: return pressed ? BLEND_PRESSED : BLEND_OFF;
    default: return BLEND_CLEAR;
    }
}

/* The needle, a drop on the track, wide at the outside, pointing in. */
static u16 BlendNeedleColour(int k, const void *ctx)
{
    u16 needle = *(const u16 *)ctx;
    float r, d, w, hw;

    if (sBa.kind[k] != BLEND_K_TRACK)
        return BLEND_CLEAR;
    r = sBa.radius[k] / 4.0f;
    if (r >= BLEND_R_OUT - 1)
        return BLEND_CLEAR;
    d = (s16)(u16)(sBa.angle[k] - needle) * (2.0f * (float)M_PI / 65536.0f);
    w = fabsf(d) * r;
    hw = (r - BLEND_R_IN) * 0.42f + 1.0f;
    if (w >= hw)
        return BLEND_CLEAR;
    if (w < hw - 1.2f)
        return w < 1.0f && r > BLEND_R_IN + 3 ? BLEND_SALMON : BLEND_RED;
    return BLEND_RED_DARK;
}

/* The tube's frame, with its red caps, as the machine's. */
static void BlendTubeFrame(void)
{
    int x = BLEND_TUBE_X, w = BLEND_TUBE_W, y = BLEND_TUBE_Y;

    FillRect(x - 1, y, w + 2, 12, BLEND_DEEP);
    FillRect(x, y + 1, w, 10, BLEND_PURPLE);
    FillRect(x, y + 2, w, 1, BLEND_PURPLE_HI);
    FillRect(x - 4, y - 1, 4, 14, BLEND_RED_SOFT);
    FillRect(x + w, y - 1, 4, 14, BLEND_RED_SOFT);
    FillRect(x - 4, y - 1, 4, 1, BLEND_SALMON);
    FillRect(x + w, y - 1, 4, 1, BLEND_SALMON);
}

/* What stays during a game, for the arrows in `used`, into sBa.back. */
static void BlenderBuildBack(u32 used, int own)
{
    u16 *savedDst = sDst;
    int savedOX = sOX, saved[4];
    BlendRingBase base = {used, own};

    sDst = sBa.back;
    sOX = 0;
    ClipPush(saved, 0, 0, W, H);
    sClipX0 = sClipY0 = 0;
    sClipX1 = W;
    sClipY1 = H;
    FillRect(0, 0, W, H, BLEND_BODY);
    /* The purple bar across, as the machine's. */
    FillRect(0, BLEND_BAND_Y, W, 1, BLEND_LIGHT);
    FillRect(0, BLEND_BAND_Y + 1, W, 1, BLEND_DEEP);
    FillRect(0, BLEND_BAND_Y + 2, W, BLEND_BAND_H - 4, BLEND_PURPLE);
    FillRect(0, BLEND_BAND_Y + 2, W, 1, BLEND_PURPLE_HI);
    FillRect(0, BLEND_BAND_Y + BLEND_BAND_H - 2, W, 1, BLEND_DEEP);
    FillRect(0, BLEND_BAND_Y + BLEND_BAND_H - 1, W, 1, BLEND_BLUE);
    /* The machine's stripes (x 0-30, y 8-24 of its picture) by the bar's ends. */
    for (int k = 0; k < 4; ++k)
    {
        int x = k & 1 ? W - 32 : 2, y = k & 2 ? BLEND_BAND_Y + BLEND_BAND_H + 2 : BLEND_BAND_Y - 19;

        for (int j = 0; j < 16; ++j)
            for (int i = 0; i < 30; ++i)
            {
                u16 c = sBa.machine[(8 + j) * 240 + (k & 1 ? 29 - i : i)];

                if (c != BLEND_CLEAR)
                    Put(x + i, y + j, c);
            }
    }
    BlendTubeFrame();
    for (int a = 0; a < CTR_BLENDER_PLAYERS; ++a)
        BlendPlate(sBlendCard[a][0], sBlendCard[a][1], BLEND_CARD_W, BLEND_CARD_H, !(used & (1u << a)), BLEND_BODY);
    BlendPlate(BLEND_RPM_X, BLEND_RPM_Y, BLEND_RPM_W, BLEND_RPM_H, FALSE, 0);
    BlendRingPixels(BlendBaseColour, &base);
    ClipPop(saved);
    sDst = savedDst;
    sOX = savedOX;
    sBa.backKey = used | (u32)own << 8;
}

/* The stayers' part of the clip, from sBa.back. */
static void BlenderCopyBack(void)
{
    for (int x = sClipX0; x < sClipX1; ++x)
        memcpy(sDst + x * H + (H - sClipY1), sBa.back + x * H + (H - sClipY1), (size_t)(sClipY1 - sClipY0) * sizeof(u16));
}

/* Arrow a's picture: its top left, the tip touching the track's outside at its zone's middle. */
static void BlendArrowPlace(int a, int *x, int *y)
{
    int px, py;

    BlendPoint(sBlendZone[a] << 8, BLEND_R_OUT + 1, &px, &py);
    *x = px - (sBlendFlip[a][0] ? 29 : 2);
    *y = py - (sBlendFlip[a][1] ? 29 : 2);
}

/* A symbol popped on arrow a's zone, `age` frames old: its top left. */
static void BlendPopPlace(int a, int age, int *x, int *y)
{
    BlendPoint(sBlendZone[a] << 8, (BLEND_R_OUT + BLEND_R_IN) / 2.0f, x, y);
    *x -= 8;
    *y -= 8 + age / 6;
}

/* The arrow's frame through its flash: 48 x2, 32 x5, 48 x3, then 16 (lit). */
static int BlendArrowFrame(u8 flash)
{
    if (!flash)
        return 1;
    return flash <= 2 ? 3 : flash <= 7 ? 2 : flash <= 10 ? 3 : 1;
}

/* A count in the small font, centred on x. */
static void BlendCount(u16 value, int x, int y)
{
    static u8 text[8];

    ConvertIntToDecimalStringN(text, value, STR_CONV_MODE_LEFT_ALIGN, 3);
    DrawStr(&sSmall, text, x - StrWidth(&sSmall, text) / 2, y, PackRgb(72, 72, 72), PackRgb(208, 208, 200));
}

/* Whether [x0, x1) x [y0, y1) reaches into the part being drawn. */
static bool8 BlendInClip(int x0, int y0, int x1, int y1)
{
    return x0 + sOX < sClipX1 && x1 + sOX > sClipX0 && y0 < sClipY1 && y1 > sClipY0;
}

static void DrawBlenderCard(const struct CtrBlenderView *v, int player)
{
    int a = v->arrow[player], x = sBlendCard[a][0], y = sBlendCard[a][1];
    bool8 own = player == v->own;
    u8 berry = ItemIdToBerryType(v->items[player]);

    if (!BlendInClip(x, y, x + BLEND_CARD_W, y + BLEND_CARD_H))
        return;
    DrawItemIcon(v->items[player], x + 5, y + 5);
    /* The name as the machine prints it: the player's own red. */
    DrawStr(&sNormal, v->names[player], x + 31, y + 5, own ? PackRgb(232, 32, 24) : PackRgb(72, 72, 72),
            own ? PackRgb(248, 176, 168) : PackRgb(208, 208, 200));
    if (v->items[player] >= FIRST_BERRY_INDEX && v->items[player] <= LAST_BERRY_INDEX)
        DrawStr(&sSmall, GetBerryInfo(berry)->name, x + 31, y + 18, PackRgb(112, 112, 120), PackRgb(216, 216, 208));
    /* Three columns, each symbol with its count centred under it. */
    for (int k = 0; k < 3; ++k)
    {
        int cx = x + 19 + k * 26;

        DrawSprite(sBa.symbols + sBlendSymbol[k] * 4 * 32, 2, 2, cx - 8, y + BLEND_SCORE_Y, sBa.misc.c);
        BlendCount(v->scores[player][k] > 999 ? 999 : v->scores[player][k], cx, y + BLEND_SCORE_Y + 17);
    }
}

/* The disc's word or picture: BLEND, the countdown, or that the blend is done. */
static void DrawBlenderLabel(const struct CtrBlenderView *v, bool8 play, bool8 pressed)
{
    if (!BlendInClip(BLEND_CX - 32, BLEND_CY - 16, BLEND_CX + 32, BLEND_CY + 16))
        return;
    if (play)
    {
        const u8 *word = Ascii(CTR_TEXT("BLEND", "MEZCLAR", "MIXER", "MESCOLA", "MISTURAR", "MIXEN", "まぜる"));

        DrawStr(&sNormal, word, BLEND_CX - StrWidth(&sNormal, word) / 2, BLEND_CY - 8 + pressed, PackRgb(248, 248, 248),
                BLEND_DEEP);
    }
    else if (v->label >= CTR_BLENDER_LABEL_3 && v->label <= CTR_BLENDER_LABEL_1)
        DrawSprite(sBa.countdown + (CTR_BLENDER_LABEL_1 - v->label) * 16 * 32, 4, 4, BLEND_CX - 16, BLEND_CY - 16,
                   sBa.misc.c);
    else if (v->label == CTR_BLENDER_LABEL_START)
        DrawSprite(sBa.start, 8, 4, BLEND_CX - 32, BLEND_CY - 16, sBa.misc.c);
    else if (v->label == CTR_BLENDER_LABEL_DONE)
    {
        const u8 *word = Ascii(CTR_TEXT("DONE!", "¡LISTO!", "FINI !", "FATTO!", "PRONTO!", "FERTIG!", "できた!"));

        DrawStr(&sNormal, word, BLEND_CX - StrWidth(&sNormal, word) / 2, BLEND_CY - 8, PackRgb(248, 248, 248),
                BLEND_OFF_RIM);
    }
}

static void DrawBlender(const ViewState *s)
{
    const struct CtrBlenderView *v = &s->bl;
    const BlendAnim *an = &s->ba;
    u32 used = 0;
    int own = v->arrow[v->own % CTR_BLENDER_PLAYERS];
    bool8 play = v->state == CTR_BLENDER_PLAY, pressed = play && s->pressed == HIT_PAD_A;

    if (!sBa.ok)
    {
        IdleBackdrop();
        return;
    }
    for (int i = 0; i < v->numPlayers; ++i)
        used |= 1u << v->arrow[i];
    if (sBa.backKey != (used | (u32)own << 8))
        BlenderBuildBack(used, own);
    BlenderCopyBack();
    /* The disc: lit while the game takes A, pressed under the finger. */
    if ((!play || pressed) && BlendInClip(BLEND_RING_X, BLEND_RING_Y, BLEND_RING_X + BLEND_RING, BLEND_RING_Y + BLEND_RING))
    {
        bool8 p = pressed;

        BlendRingPixels(BlendDiscColour, &p);
    }
    if (v->bowl)
    {
        u16 needle = v->needle << 8 | 0x80;

        BlendRingPixels(BlendNeedleColour, &needle);
    }
    /* The progress, in the tube. */
    if (v->progressMax && BlendInClip(BLEND_TUBE_X, BLEND_TUBE_Y, BLEND_TUBE_X + BLEND_TUBE_W, BLEND_TUBE_Y + 12))
    {
        int w = (BLEND_TUBE_W - 2) * (v->progress > v->progressMax ? v->progressMax : v->progress) / v->progressMax;

        if (w > 0)
        {
            FillRect(BLEND_TUBE_X + 1, BLEND_TUBE_Y + 3, w, 7, BLEND_RED);
            FillRect(BLEND_TUBE_X + 1, BLEND_TUBE_Y + 3, w, 1, BLEND_SALMON);
            FillRect(BLEND_TUBE_X + 1, BLEND_TUBE_Y + 9, w, 1, BLEND_RED_SOFT);
        }
    }
    for (int i = 0; i < v->numPlayers; ++i)
        DrawBlenderCard(v, i);
    /* The arrows: unlit in an empty corner, flashing on a hit. */
    for (int a = 0; a < CTR_BLENDER_PLAYERS; ++a)
    {
        int x, y, frame = 0;

        for (int i = 0; i < v->numPlayers; ++i)
            if (v->arrow[i] == a)
                frame = BlendArrowFrame(an->flash[i]);
        BlendArrowPlace(a, &x, &y);
        BlendSprite(sBa.arrows + frame * 16 * 32, 4, 4, x, y, sBa.arrowPal.c, sBlendFlip[a][0], sBlendFlip[a][1]);
    }
    for (int i = 0; i < v->numPlayers; ++i)
        if (an->popAge[i] < BLEND_POP)
        {
            int x, y;

            BlendPopPlace(v->arrow[i], an->popAge[i], &x, &y);
            DrawSprite(sBa.symbols + sBlendSymbol[an->popKind[i] % 3] * 4 * 32, 2, 2, x, y, sBa.misc.c);
        }
    /* The disc is the button while the game takes A. */
    if (play)
        AddHit(BLEND_RING_X, BLEND_RING_Y, BLEND_RING, BLEND_RING, HIT_PAD_A);
    DrawBlenderLabel(v, play, pressed);
    /* The revolutions, as the machine's counter: now large, the best small. */
    if (BlendInClip(BLEND_RPM_X, BLEND_RPM_Y, BLEND_RPM_X + BLEND_RPM_W, BLEND_RPM_Y + BLEND_RPM_H))
    {
        int bx = BLEND_RPM_X, by = BLEND_RPM_Y, x;
        u16 rpm = v->rpm, best = v->maxRpm;
        int whole = rpm / 100, n = whole >= 100 ? 3 : whole >= 10 ? 2 : 1;
        u16 ink = BLEND_DEEP, shadow = BLEND_BODY;

        DrawStr(&sSmall, Ascii("RPM"), bx + 5, by + 4, ink, shadow);
        DrawStr(&sSmall, Ascii("MAX"), bx + 5, by + 18, ink, shadow);
        x = bx + BLEND_RPM_W - 6 - 3 * 8 - n * 16;
        for (int k = n - 1; k >= 0; --k, x += 16)
        {
            int p = k == 2 ? 100 : k == 1 ? 10 : 1;

            BlendDigit(whole / p % 10, x, by + 4, 2);
        }
        BlendMachine(120, 136, 8, 8, x, by + 12, FALSE, 0);   /* the machine's own point */
        BlendDigit(rpm / 10 % 10, x + 8, by + 12, 1);
        BlendDigit(rpm % 10, x + 16, by + 12, 1);
        x = bx + BLEND_RPM_W - 6 - 6 * 8;
        BlendDigit(best / 10000 % 10, x, by + 22, 1);
        BlendDigit(best / 1000 % 10, x + 8, by + 22, 1);
        BlendDigit(best / 100 % 10, x + 16, by + 22, 1);
        BlendMachine(120, 136, 8, 8, x + 24, by + 22, FALSE, 0);
        BlendDigit(best / 10 % 10, x + 32, by + 22, 1);
        BlendDigit(best % 10, x + 40, by + 22, 1);
    }
}
