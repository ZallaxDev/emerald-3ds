/* The field's larger message box: what it shows, and its letters. See
 * 3ds_textbox.h. */
#include "global.h"
#include "window.h"
#include "text.h"
#include "palette.h"
#include <math.h>
#include <string.h>
#include "3ds_textbox.h"
#include "3ds_extras.h"
#include "3ds_video.h"

/* More than the window holds of its narrowest letters. */
#define LINE_GLYPHS 76
/* The text's room in the box, in screen pixels. */
#define ROOM 262
#define TAG_ROOM (CTR_TEXTBOX_TEX_W - CTR_TEXTBOX_TAG_U - 2)
/* The size: each of the game's pixels is SIZE_N parts of which SIZE_O make one
 * of the screen's. */
#define SIZE_N 7
#define SIZE_O 6

typedef struct
{
    uint8_t x, width, fg, shadow;
    int16_t at;         /* on the screen, from the text's origin */
    uint16_t glyph;     /* its cell in letters.png; NO_CELL: only its own pixels */
    uint16_t rows[16];  /* the game's own pixels, bit 0 the left one */
} Glyph;
#define NO_CELL 0xFFFF

typedef struct
{
    int y;              /* in the game's window */
    uint8_t count, drawn;
    bool redo;
    /* Where the last character ends, in the window and on the screen. */
    int end, screenEnd;
    Glyph glyphs[LINE_GLYPHS];
} Line;

static Line sLines[CTR_TEXTBOX_LINES], sTag;
static uint8_t sTagWindow = WINDOW_NONE;
static bool sTagPrinting;
static int sTagX;       /* where the name starts in it */
static CtrTextboxState sState;
static uint8_t sWindow = WINDOW_NONE;
static bool sKnown;
static uint32_t sVersion;
static const uint8_t *sLetters[2];
static uint16_t sColours[16];   /* the window's palette the texture was written with */
static int sDrawnStyle = -1;
static uint16_t sInkKnown; /* the indices whose colour is worked out (InkColour) */

int CtrTextbox_Style(void)
{
    int style = CtrExtras_Get("text_box");

    return style >= 0 && style < CTR_TEXTBOX_STYLES ? style : CTR_TEXTBOX_CLASSIC;
}

static int ScreenX(int x)
{
    return (x * SIZE_N + SIZE_O / 2) / SIZE_O;
}

/*
 * Each character moves on by whole pixels, 6 by 7 and 3 by 4: letters that
 * were rounded where they stand were 3 or 4 apart for the same space, and
 * words ran together.
 */
static int Advance(int width)
{
    return (width * SIZE_N + SIZE_O - 1) / SIZE_O;
}

/* Where the window's x is in a line on the screen. */
static int PlaceX(const Line *line, int x)
{
    return line->count && x >= line->end ? line->screenEnd + ScreenX(x - line->end) : ScreenX(x);
}

/* Lines 16 apart on the GBA are 19 apart here, 18 in a battle's box. */
static int ScreenY(int y)
{
    return ((y - 1) * (sState.kind == CTR_TEXTBOX_BATTLE ? 18 : 19)) >> 4;
}

static void EmptyLines(void)
{
    for (int i = 0; i < CTR_TEXTBOX_LINES; ++i)
    {
        sLines[i].count = sLines[i].drawn = 0;
        sLines[i].redo = true;
    }
    sState.arrow = false;
}

/* ------------------------------------------------------------------------ */
/* What the game writes                                                      */
/* ------------------------------------------------------------------------ */

static uint8_t KindOf(const struct WindowTemplate *w)
{
    if (w->bg != 0 || w->height != 4) return CTR_TEXTBOX_NONE;
    /* menu.c, sStandardTextBox_WindowTemplates; match_call.c, sMatchCallTextWindow. */
    if (w->width == 27 && w->tilemapLeft == 2 && w->paletteNum == 15) return CTR_TEXTBOX_MESSAGE;
    if (w->width == 28 && w->tilemapLeft == 1 && w->paletteNum == 15) return CTR_TEXTBOX_CALL;
    /* battle_bg.c, B_WIN_MSG. */
    if (w->tilemapTop == 15 && w->tilemapLeft == 2 && w->paletteNum == 0 && w->baseBlock == 0x90)
        return CTR_TEXTBOX_BATTLE;
    return CTR_TEXTBOX_NONE;
}

void CtrTextbox_Cleared(uint8_t window, uint8_t fill)
{
    const struct WindowTemplate *w = &gWindows[window].window;
    uint8_t kind = KindOf(w);

    if (kind == CTR_TEXTBOX_NONE) return;
    ++sVersion;
    if (CtrTextbox_Style() == CTR_TEXTBOX_CLASSIC)
    {
        sKnown = false;
        return;
    }
    sWindow = window;
    sState.kind = kind;
    sState.left = w->tilemapLeft;
    sState.top = w->tilemapTop;
    sState.width = w->width;
    sState.height = w->height;
    sState.palette = w->paletteNum;
    sState.base = w->baseBlock;
    sKnown = fill == (kind == CTR_TEXTBOX_CALL ? 0x88 : kind == CTR_TEXTBOX_BATTLE ? 0xFF : 0x11);
    EmptyLines();
}

void CtrTextbox_Tag(uint8_t window, bool printing)
{
    sTagPrinting = printing;
    if (!printing) return;
    ++sVersion;
    sTagWindow = window;
    sTag.count = sTag.drawn = 0;
    sTag.redo = true;
}

void CtrTextbox_Gone(uint8_t window)
{
    if (window == sTagWindow || window == 0xFF)
    {
        sTagWindow = WINDOW_NONE;
        sTag.count = 0;
    }
    if (window == sWindow || window == 0xFF)
    {
        ++sVersion;
        sWindow = WINDOW_NONE;
        sKnown = false;
    }
}

void CtrTextbox_Foreign(uint8_t window)
{
    if (window != sWindow) return;
    sKnown = false;
    ++sVersion;
}

void CtrTextbox_Erased(uint8_t window, uint8_t fill, int x, int y, int width, int height)
{
    if (window != sWindow) return;
    if (x <= 0 && y <= 0 && width >= sState.width * 8 && height >= sState.height * 8)
    {
        CtrTextbox_Cleared(window, fill);
        return;
    }
    ++sVersion;
    sState.arrow = false;
    for (int i = 0; i < CTR_TEXTBOX_LINES; ++i)
    {
        Line *line = &sLines[i];
        int kept = 0;

        if (line->y < y || line->y >= y + height) continue;
        for (int g = 0; g < line->count; ++g)
            if (line->glyphs[g].x < x || line->glyphs[g].x >= x + width)
                line->glyphs[kept++] = line->glyphs[g];
        if (kept == line->count) continue;
        line->count = (uint8_t)kept;
        line->redo = true;
        if (!kept) continue;
        line->end = line->glyphs[kept - 1].x + line->glyphs[kept - 1].width;
        line->screenEnd = line->glyphs[kept - 1].at + Advance(line->glyphs[kept - 1].width);
    }
}

void CtrTextbox_Scrolled(uint8_t window, uint8_t direction, uint8_t distance)
{
    if (window != sWindow || direction == 2) return;
    ++sVersion;
    if (direction != 0)
    {
        sKnown = false;
        return;
    }
    for (int i = 0; i < CTR_TEXTBOX_LINES; ++i)
    {
        if (!sLines[i].count) continue;
        sLines[i].y -= distance;
        /* A line 16 up of the first one (y 1) is off the window but for its
         * last row, which no letter reaches. */
        if (sLines[i].y <= -15)
        {
            sLines[i].count = sLines[i].drawn = 0;
            sLines[i].redo = true;
        }
    }
}

void CtrTextbox_Glyph(uint8_t window, int x, int y, uint16_t glyph, uint8_t font, bool japanese, int width,
                      const uint32_t *top, const uint32_t *bottom, uint8_t fg, uint8_t shadow)
{
    Line *line = NULL;
    Glyph *g;

    if (x < 0 || (!sTagPrinting && (window != sWindow || !sKnown))) return;
    if (sTagPrinting)
    {
        line = &sTag;
        if (!line->count) sTagX = x;
        x -= sTagX;
        if (line->count == LINE_GLYPHS || PlaceX(line, x) + Advance(width) > TAG_ROOM) return;
    }
    ++sVersion;
    for (int i = 0; i < CTR_TEXTBOX_LINES && !line; ++i)
        if (sLines[i].count && sLines[i].y == y) line = &sLines[i];
    for (int i = 0; i < CTR_TEXTBOX_LINES && !line; ++i)
        if (!sLines[i].count)
        {
            line = &sLines[i];
            line->y = y;
        }
    if (!line || line->count == LINE_GLYPHS)
    {
        sKnown = false;
        return;
    }
    if (line != &sTag && PlaceX(line, x) + Advance(width) > ROOM) return; /* cut, as at the window's edge */
    /* Written over what is there. */
    for (int i = 0; i < line->count; ++i)
        if (line->glyphs[i].x == x)
        {
            sKnown = false; /* the GBA's box shows it, from the next page this one */
            return;
        }
    g = &line->glyphs[line->count];
    g->at = (int16_t)PlaceX(line, x);
    line->end = x + width;
    line->screenEnd = g->at + Advance(width);
    ++line->count;
    g->x = (uint8_t)x;
    g->width = (uint8_t)width;
    g->fg = fg & 15;
    g->shadow = shadow & 15;
    g->glyph = font == FONT_NORMAL && glyph < 256 ? glyph | (japanese ? 256 : 0) : NO_CELL;
    for (int row = 0; row < 16; ++row)
    {
        const uint32_t *tiles = row < 8 ? top : bottom;
        uint32_t left = tiles[row & 7], right = width > 8 ? tiles[(row & 7) + 8] : 0;
        uint16_t bits = 0;

        for (int i = 0; i < 8; ++i)
        {
            if (((left >> (i * 4)) & 15) == fg) bits |= 1u << i;
            if (width > 8 && ((right >> (i * 4)) & 15) == fg) bits |= 256u << i;
        }
        g->rows[row] = bits & ((1u << (width > 16 ? 16 : width)) - 1);
    }
}

void CtrTextbox_Arrow(uint8_t window, int x, int y, int up)
{
    if (window != sWindow) return;
    ++sVersion;
    sState.arrow = true;
    sState.arrowX = (int16_t)ScreenX(x);
    for (int i = 0; i < CTR_TEXTBOX_LINES; ++i)
        if (sLines[i].count && sLines[i].y == y) sState.arrowX = (int16_t)PlaceX(&sLines[i], x);
    sState.arrowY = (int16_t)(ScreenY(y) - up);
}

uint32_t CtrTextbox_Version(void)
{
    return sVersion;
}

const CtrTextboxState *CtrTextbox_State(void)
{
    if (!sKnown || sWindow == WINDOW_NONE || gWindows[sWindow].tileData == NULL) return NULL;
    for (int i = 0; i < CTR_TEXTBOX_LINES; ++i)
    {
        const Line *line = &sLines[i];
        sState.line[i].used = line->count != 0;
        sState.line[i].y = (int16_t)ScreenY(line->y);
        sState.line[i].width = (int16_t)(line->screenEnd + 2);
    }
    sState.tag = (int16_t)(sTag.count ? sTag.screenEnd : 0);
    return &sState;
}

/* ------------------------------------------------------------------------ */
/* The letters' colours                                                      */
/* ------------------------------------------------------------------------ */

typedef struct { uint8_t r, g, b; } Rgb;

static Rgb FromGba(uint16_t c)
{
    return (Rgb){(c & 31) * 255 / 31, ((c >> 5) & 31) * 255 / 31, ((c >> 10) & 31) * 255 / 31};
}

static bool IsGrey(Rgb c)
{
    int most = max(c.r, max(c.g, c.b)), least = min(c.r, min(c.g, c.b));

    return most - least < 28;
}

static float Luminance(float r, float g, float b)
{
    return .2126f * powf(r / 255, 2.2f) + .7152f * powf(g / 255, 2.2f) + .0722f * powf(b / 255, 2.2f);
}

/*
 * The game's colour, darkened (on the dark box lightened) as little as makes
 * it stand out 4.6 to 1 from the box over the worst of backgrounds: black
 * showing through the light one, white through the dark one.
 */
static Rgb Readable(Rgb c, bool dark)
{
    float to = dark ? 255 : 0, ground = dark ? Luminance(69, 86, 96) : Luminance(225, 228, 227);
    float low = 0, high = 1;

    for (int step = 0; step < 8; ++step)
    {
        float t = step ? (low + high) / 2 : 0, r = c.r + (to - c.r) * t, g = c.g + (to - c.g) * t,
              b = c.b + (to - c.b) * t, own = Luminance(r, g, b);
        float contrast = dark ? (own + .05f) / (ground + .05f) : (ground + .05f) / (own + .05f);

        if (contrast >= 4.6f) high = t;
        else low = t;
        if (high == 0) return c;
    }
    return (Rgb){c.r + (to - c.r) * high, c.g + (to - c.g) * high, c.b + (to - c.b) * high};
}

/* Of an index of the window's palette, worked out once for each. */
static Rgb InkColour(unsigned index, bool dark)
{
    static Rgb known[16];

    if (!(sInkKnown & (1u << index)))
    {
        Rgb c = FromGba(sColours[index]);

        /* A battle's box is the game's: so are the colours on it. */
        if (sState.kind == CTR_TEXTBOX_BATTLE) known[index] = c;
        else known[index] = dark && IsGrey(c) ? (Rgb){232, 240, 240} : Readable(c, dark);
        sInkKnown |= 1u << index;
    }
    return known[index];
}

static Rgb ShadowColour(unsigned index, bool dark)
{
    Rgb c = FromGba(sColours[index]);

    if (sState.kind == CTR_TEXTBOX_BATTLE) return c;
    if (dark) return (Rgb){8, 18, 24};
    if (IsGrey(c)) return (Rgb){196, 206, 204};
    return (Rgb){c.r / 2 + 127, c.g / 2 + 127, c.b / 2 + 127};
}

/* ------------------------------------------------------------------------ */
/* The letters                                                               */
/* ------------------------------------------------------------------------ */

#define CELL_MAX 19  /* 16 * 7/6, rounded up */
typedef struct
{
    int width, height;
    uint8_t at[CELL_MAX][CELL_MAX]; /* 0..255 */
} Cell;

void CtrTextbox_SetLetters(const uint8_t *latin, const uint8_t *japanese)
{
    sLetters[0] = latin;
    sLetters[1] = japanese;
}

static bool FromSheet(const Glyph *g, Cell *cell)
{
    const uint8_t *from;
    uint8_t any = 0;

    if (g->glyph == NO_CELL || !sLetters[g->glyph >> 8]) return false;
    from = sLetters[g->glyph >> 8] + (g->glyph & 255) * CTR_TEXTBOX_CELL_BYTES;
    cell->width = CTR_TEXTBOX_CELL_W;
    cell->height = CTR_TEXTBOX_CELL_H;
    for (int y = 0; y < CTR_TEXTBOX_CELL_H; ++y)
        for (int x = 0; x < CTR_TEXTBOX_CELL_W; x += 2)
        {
            uint8_t two = *from++;

            any |= two;
            cell->at[y][x] = (two & 15) * 17;
            cell->at[y][x + 1] = (two >> 4) * 17;
        }
    return any != 0;
}

/*
 * The game's own letter with its edges smooth: each of its pixels SIZE_N a
 * side, blurred (.36 of a pixel wide), cut at .42, and averaged SIZE_O a side.
 * A pixel's neighbours are as far as the blur reaches: three weights a side.
 */
static void FromGame(const Glyph *g, Cell *cell)
{
    static uint16_t weights[SIZE_N][3];
    static uint8_t count[CELL_MAX][CELL_MAX];
    int width = g->width > 16 ? 16 : g->width;

    if (!weights[0][1])
        for (int i = 0; i < SIZE_N; ++i)
        {
            float w[3], sum = 0;

            for (int d = 0; d < 3; ++d)
            {
                w[d] = 0;
                for (int j = 0; j < SIZE_N; ++j)
                {
                    float away = (float)((d - 1) * SIZE_N + j - i) / (.36f * SIZE_N);

                    w[d] += expf(-away * away / 2);
                }
                sum += w[d];
            }
            for (int d = 0; d < 3; ++d) weights[i][d] = (uint16_t)(w[d] * 256 / sum + .5f);
        }
    memset(count, 0, sizeof(count));
    cell->width = Advance(width);
    cell->height = CELL_MAX;
    for (int row = 0, out = 0, part = 0; row < 16; ++row)
    {
        uint32_t above = row ? g->rows[row - 1] : 0, here = g->rows[row], below = row < 15 ? g->rows[row + 1] : 0;

        for (int i = 0; i < SIZE_N; ++i)
        {
            const uint16_t *wy = weights[i];

            if (above | here | below)
            {
                int column[18];

                column[0] = column[17] = 0;
                for (int x = 0; x < 16; ++x)
                    column[x + 1] = ((above >> x) & 1) * wy[0] + ((here >> x) & 1) * wy[1] + ((below >> x) & 1) * wy[2];
                for (int x = 0, to = 0, sub = 0; x < width; ++x)
                    for (int j = 0; j < SIZE_N; ++j)
                    {
                        const uint16_t *wx = weights[j];

                        if (column[x] * wx[0] + column[x + 1] * wx[1] + column[x + 2] * wx[2] > 27525) ++count[out][to];
                        if (++sub == SIZE_O) { sub = 0; ++to; }
                    }
            }
            if (++part == SIZE_O) { part = 0; ++out; }
        }
    }
    for (int y = 0; y < CELL_MAX; ++y)
        for (int x = 0; x < CELL_MAX; ++x)
            cell->at[y][x] = (uint8_t)(count[y][x] * 255 / (SIZE_O * SIZE_O));
}

static uint16_t Pack(int r, int g, int b, int a)
{
    return (uint16_t)((r * 15 + 127) / 255 << 12 | (g * 15 + 127) / 255 << 8 | (b * 15 + 127) / 255 << 4
                      | (a * 15 + 127) / 255);
}

static void DrawGlyph(uint16_t *texels, int u, int slot, const Glyph *g, bool gba, Rgb ink, Rgb under)
{
    static Cell cell;
    int left = u + g->at, top = slot * CTR_TEXTBOX_SLOT_H + 1;

    if (gba || !FromSheet(g, &cell)) FromGame(g, &cell);
    for (int y = 0; y <= cell.height; ++y)
        for (int x = 0; x <= cell.width; ++x)
        {
            int f = y < cell.height && x < cell.width ? cell.at[y][x] : 0, s = y && x ? cell.at[y - 1][x - 1] : 0;
            uint16_t *texel;
            int r, gr, b, a;

            if (!(f | s)) continue;
            s = s * (255 - f) / 255;
            a = f + s;
            r = (ink.r * f + under.r * s) / a;
            gr = (ink.g * f + under.g * s) / a;
            b = (ink.b * f + under.b * s) / a;
            texel = &texels[CtrVideo_Texel(left + x, top + y, CTR_TEXTBOX_TEX_W)];
            if (*texel)
            {
                /* The letter before it reaches here: its ink over this one's
                 * shadow, this one's ink over it. */
                int was = (*texel & 15) * 17, rest = was * (255 - a) / 255, all;

                if (!f && was >= s) continue;
                all = a + rest;
                r = (r * a + (*texel >> 12) * 17 * rest) / all;
                gr = (gr * a + ((*texel >> 8) & 15) * 17 * rest) / all;
                b = (b * a + ((*texel >> 4) & 15) * 17 * rest) / all;
                a = all;
            }
            *texel = Pack(r, gr, b, a);
        }
}

/* The columns [u0, u1) of a slot emptied; eight rows of a texture are together
 * in memory, in squares of 64 texels. */
static void EmptySlot(uint16_t *texels, int slot, int u0, int u1)
{
    for (int row = 0; row < CTR_TEXTBOX_SLOT_H; row += 8)
        memset(&texels[(slot * CTR_TEXTBOX_SLOT_H + row) * CTR_TEXTBOX_TEX_W + u0 * 8], 0,
               (size_t)(u1 - u0) * 8 * sizeof(*texels));
}

unsigned CtrTextbox_Raster(uint16_t *texels, int style)
{
    const uint16_t *palette = &gPlttBufferUnfaded[sState.palette * 16];
    int drawn = style | (sState.kind == CTR_TEXTBOX_BATTLE) << 8;
    bool again = drawn != sDrawnStyle || memcmp(sColours, palette, sizeof(sColours)) != 0;
    bool gba = style >= CTR_TEXTBOX_LIGHT_GBA, dark = CTR_TEXTBOX_IS_DARK(style);
    /* The name is white on both tags. */
    const Rgb tagInk = {255, 255, 255}, tagShadow = dark ? (Rgb){4, 20, 28} : (Rgb){4, 70, 72};
    unsigned written = 0;

    if (again)
    {
        memcpy(sColours, palette, sizeof(sColours));
        sDrawnStyle = drawn;
        sInkKnown = 0;
    }
    for (int i = 0; i < CTR_TEXTBOX_LINES; ++i)
    {
        Line *line = &sLines[i];

        if (again || line->redo)
        {
            EmptySlot(texels, i, 0, CTR_TEXTBOX_TAG_U);
            line->drawn = 0;
            line->redo = false;
            written |= 1u << i;
        }
        for (; line->drawn < line->count; ++line->drawn)
        {
            const Glyph *g = &line->glyphs[line->drawn];

            DrawGlyph(texels, 0, i, g, gba, InkColour(g->fg, dark), ShadowColour(g->shadow, dark));
            written |= 1u << i;
        }
    }
    if (again || sTag.redo)
    {
        EmptySlot(texels, 0, CTR_TEXTBOX_TAG_U, CTR_TEXTBOX_TEX_W);
        sTag.drawn = 0;
        sTag.redo = false;
        written |= 1;
    }
    for (; sTag.drawn < sTag.count; ++sTag.drawn)
    {
        DrawGlyph(texels, CTR_TEXTBOX_TAG_U, 0, &sTag.glyphs[sTag.drawn], gba, tagInk, tagShadow);
        written |= 1;
    }
    return written;
}
