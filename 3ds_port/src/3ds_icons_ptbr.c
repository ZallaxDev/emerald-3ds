/*
 * The Portuguese build's graphics with English words, redrawn when they are
 * read from the data pack (ReadPayload, 3ds_assets.c): the player's own
 * sheet keeps its frames and colours, its English letters are cleared and
 * the Portuguese name is written in a small capital font drawn for this
 * project. No pixel of the game is kept here.
 *
 * tools/type_icons_ptbr.py draws the same thing into a PNG, as a preview.
 */
#include <stdlib.h>
#include <string.h>

/* Declared in compat/port_platform.h, which 3ds_assets.c includes. */
void Port_TransformAsset(const char *path, unsigned char *data, unsigned size);
const unsigned char *Port_LatinGlyph(unsigned font, unsigned char code, int *width);

#if CTR_LANG_PT_BR

/* 4bpp tiles, 16 to a row: graphics/interface/menu_info.4bpp is 128x128. */
#define SHEET_TILES_WIDE 16
#define INK 0xF
#define SHADOW 0xE

/* The sheet being drawn: menu_info is 16 tiles wide, a summary type icon
 * (a 32x16 sprite) 4. */
static int sTilesWide = SHEET_TILES_WIDE;

static unsigned SheetPixel(const unsigned char *tiles, int x, int y)
{
    const unsigned char *tile = tiles + ((y / 8) * sTilesWide + x / 8) * 32;
    unsigned char byte = tile[(y % 8) * 4 + (x % 8) / 2];
    return (x & 1) ? byte >> 4 : byte & 0xF;
}

static void SetSheetPixel(unsigned char *tiles, int x, int y, unsigned value)
{
    unsigned char *tile = tiles + ((y / 8) * sTilesWide + x / 8) * 32;
    unsigned char *byte = &tile[(y % 8) * 4 + (x % 8) / 2];
    *byte = (x & 1) ? (unsigned char)((*byte & 0x0F) | (value << 4)) : (unsigned char)((*byte & 0xF0) | value);
}

/*
 * A capital font 3 pixels wide (M 5, N 4) and 7 high, '#' for ink; the
 * accents sit on the row above. Drawn for this project.
 */
struct Glyph
{
    char ch;
    const char *rows[7];
};

static const struct Glyph sGlyphs[] = {
    {'A', {".#.", "#.#", "#.#", "###", "#.#", "#.#", "#.#"}},
    {'B', {"##.", "#.#", "#.#", "##.", "#.#", "#.#", "##."}},
    {'C', {".##", "#..", "#..", "#..", "#..", "#..", ".##"}},
    {'D', {"##.", "#.#", "#.#", "#.#", "#.#", "#.#", "##."}},
    {'E', {"###", "#..", "#..", "##.", "#..", "#..", "###"}},
    {'F', {"###", "#..", "#..", "##.", "#..", "#..", "#.."}},
    {'G', {".##", "#..", "#..", "#.#", "#.#", "#.#", ".##"}},
    {'H', {"#.#", "#.#", "#.#", "###", "#.#", "#.#", "#.#"}},
    {'I', {"###", ".#.", ".#.", ".#.", ".#.", ".#.", "###"}},
    {'L', {"#..", "#..", "#..", "#..", "#..", "#..", "###"}},
    {'M', {"#...#", "##.##", "#.#.#", "#.#.#", "#...#", "#...#", "#...#"}},
    {'N', {"#..#", "##.#", "##.#", "#.##", "#.##", "#..#", "#..#"}},
    {'O', {".#.", "#.#", "#.#", "#.#", "#.#", "#.#", ".#."}},
    {'P', {"##.", "#.#", "#.#", "##.", "#..", "#..", "#.."}},
    {'Q', {".#.", "#.#", "#.#", "#.#", "#.#", "##.", ".##"}},
    {'R', {"##.", "#.#", "#.#", "##.", "#.#", "#.#", "#.#"}},
    {'S', {".##", "#..", "#..", ".#.", "..#", "..#", "##."}},
    {'T', {"###", ".#.", ".#.", ".#.", ".#.", ".#.", ".#."}},
    {'U', {"#.#", "#.#", "#.#", "#.#", "#.#", "#.#", "###"}},
    {'V', {"#.#", "#.#", "#.#", "#.#", "#.#", ".#.", ".#."}},
    {'X', {"#.#", "#.#", "#.#", ".#.", "#.#", "#.#", "#.#"}},
    {'Z', {"###", "..#", "..#", ".#.", "#..", "#..", "###"}},
    {' ', {"..", "..", "..", "..", "..", "..", ".."}},
    {'.', {".", ".", ".", ".", ".", ".", "#"}},
};

/* The names as byte strings: 'a' stands for Á, 'e' for É, 'i' for Í, 'c' for
 * Ç and '~' for Ã, so the table stays ASCII. */
static const struct
{
    unsigned short tile;
    const char *name;
} sTypeNames[] = {
    {0x20, "NORMAL"}, {0x64, "LUTADOR"}, {0x60, "VOADOR"}, {0x80, "VENENO"}, {0x48, "TERRA"},
    {0x44, "PEDRA"}, {0x6C, "INSETO"}, {0x68, "FANTAS"}, {0x88, "AcO"}, {0x24, "FOGO"},
    {0x28, "aGUA"}, {0x2C, "PLANTA"}, {0x40, "ELeTR."}, {0x84, "PSiQ."}, {0x4C, "GELO"},
    {0xA0, "DRAG~O"}, {0x8C, "SOMBR."},
};

/* Ink of letter ch on row r (-1 the accent row, 0-6 the letter, 7 the
 * cedilla's tail) at column c; its width in *width. */
static int GlyphInk(char ch, int r, int c, int *width)
{
    char base = ch;
    unsigned i;

    switch (ch)
    {
    case 'a': case '~': base = 'A'; break;
    case 'e': base = 'E'; break;
    case 'i': base = 'I'; break;
    case 'c': base = 'C'; break;
    }
    for (i = 0; i < sizeof(sGlyphs) / sizeof(sGlyphs[0]); i++)
    {
        if (sGlyphs[i].ch != base)
            continue;
        *width = (int)strlen(sGlyphs[i].rows[0]);
        if (r == -1)
        {
            if (ch == 'a' || ch == 'e' || ch == 'i')
                return c == 1;
            if (ch == '~')
                return 1;
            return 0;
        }
        if (r == 7)
            return ch == 'c' && c == 1;
        return sGlyphs[i].rows[r][c] == '#';
    }
    *width = 0;
    return 0;
}

/* The icon's letters sit on rows top to top + 6 (the accents on top - 1);
 * rows first to last - 1 are cleared. */
static void DrawTypeNameAt(unsigned char *tiles, int x0, int y0, int first, int last, int top, const char *name)
{
    unsigned rowBg[16];
    int total = -1, x, y;
    const char *p;

    /* Some icons fade to a second colour at the bottom: each row is
     * cleared with its own background, read at the icon's right edge. */
    for (y = 0; y < 16; y++)
        rowBg[y] = 0;
    for (y = first; y < last; y++)
    {
        for (x = 31; x > 0; x--)
        {
            unsigned v = SheetPixel(tiles, x0 + x, y0 + y);
            if (v != INK && v != SHADOW && v != 0)
            {
                rowBg[y] = v;
                break;
            }
        }
        for (x = 0; x < 32; x++)
        {
            unsigned v = SheetPixel(tiles, x0 + x, y0 + y);
            if (v == INK || v == SHADOW)
                SetSheetPixel(tiles, x0 + x, y0 + y, rowBg[y]);
        }
    }
    for (p = name; *p; p++)
    {
        int w;
        GlyphInk(*p, 0, 0, &w);
        total += w + 1;
    }
    x = x0 + (31 - total) / 2;
    for (p = name; *p; p++)
    {
        int w, r, c;
        GlyphInk(*p, 0, 0, &w);
        for (r = -1; r <= 7; r++)
        {
            for (c = 0; c < w; c++)
            {
                int dx, dy, ink;
                int dummy;
                ink = GlyphInk(*p, r, c, &dummy);
                if (!ink)
                    continue;
                y = y0 + top + r;
                SetSheetPixel(tiles, x + c, y, INK);
                for (dy = 0; dy <= 1; dy++)
                    for (dx = 0; dx <= 1; dx++)
                    {
                        int sy = y + dy - y0;
                        if ((dx || dy) && sy < last && SheetPixel(tiles, x + c + dx, y + dy) == rowBg[sy])
                            SetSheetPixel(tiles, x + c + dx, y + dy, SHADOW);
                    }
            }
        }
        x += w + 1;
    }
}

static void DrawTypeName(unsigned char *tiles, unsigned tile, const char *name)
{
    /* Rows 0-11 cleared, the letter on rows 2-8. */
    DrawTypeNameAt(tiles, (int)(tile % SHEET_TILES_WIDE) * 8, (int)(tile / SHEET_TILES_WIDE) * 8, 0, 12, 2, name);
}

/* The summary's type icons (graphics/types/move_types.4bpp), one 32x16
 * sprite of 8 tiles (256 bytes) per type, in the order of TYPE_*, then the
 * contest categories (COOL, BEAUTY, CUTE, SMART, TOUGH); ??? stays. */
static const char *const sSummaryTypeNames[] = {
    "NORMAL", "LUTADOR", "VOADOR", "VENENO", "TERRA", "PEDRA", "INSETO", "FANTAS", "AcO", NULL,
    "FOGO", "aGUA", "PLANTA", "ELeTR.", "PSiQ.", "GELO", "DRAG~O", "SOMBR.",
    "ESTILO", "BELEZA", "FOFURA", "ESPERT.", "FORcA",
};

/* The move window's labels, 42x12: white letters outlined in the colour of
 * the bar they sit on (rows 4-8). '~' stands for Ã. */
static const struct
{
    unsigned short tile;
    const char *name;
} sLabels[] = {
    {0xA8, "TIPO"}, {0xC0, "PODER"}, {0xC8, "PRECIS~O"}, {0xE0, "PP"}, {0xE8, "EFEITO"},
};

#define LABEL_W 42
#define LABEL_H 12

static void DrawLabel(unsigned char *tiles, unsigned tile, const char *name)
{
    int x0 = (int)(tile % SHEET_TILES_WIDE) * 8, y0 = (int)(tile / SHEET_TILES_WIDE) * 8;
    unsigned char inked[LABEL_H][LABEL_W];
    int total = -1, x, y;
    const char *p;

    /* The bar back without its letters, and nothing above or below it. */
    for (y = 0; y < LABEL_H; y++)
        for (x = 0; x < LABEL_W; x++)
        {
            if (y >= 4 && y <= 8)
            {
                if (SheetPixel(tiles, x0 + x, y0 + y) != 0)
                    SetSheetPixel(tiles, x0 + x, y0 + y, SHADOW);
            }
            else
            {
                SetSheetPixel(tiles, x0 + x, y0 + y, 0);
            }
        }
    memset(inked, 0, sizeof(inked));
    for (p = name; *p; p++)
    {
        int w;
        GlyphInk(*p, 0, 0, &w);
        total += w + 1;
    }
    x = (LABEL_W - 1 - total) / 2;
    for (p = name; *p; p++)
    {
        int w, r, c, dummy;
        GlyphInk(*p, 0, 0, &w);
        for (r = -1; r <= 7; r++)
            for (c = 0; c < w; c++)
            {
                int ly = 3 + r; /* row -1 on the label's row 2, the letter on rows 3-9 */
                if (GlyphInk(*p, r, c, &dummy) && ly >= 0 && ly < LABEL_H && x + c < LABEL_W)
                    inked[ly][x + c] = 1;
            }
        x += w + 1;
    }
    for (y = 0; y < LABEL_H; y++)
        for (x = 0; x < LABEL_W; x++)
        {
            int dx, dy;
            if (!inked[y][x])
                continue;
            for (dy = -1; dy <= 1; dy++)
                for (dx = -1; dx <= 1; dx++)
                {
                    int nx = x + dx, ny = y + dy;
                    if (nx >= 0 && ny >= 0 && nx < LABEL_W && ny < LABEL_H && !inked[ny][nx])
                        SetSheetPixel(tiles, x0 + nx, y0 + ny, SHADOW);
                }
        }
    for (y = 0; y < LABEL_H; y++)
        for (x = 0; x < LABEL_W; x++)
            if (inked[y][x])
                SetSheetPixel(tiles, x0 + x, y0 + y, INK);
}

/*
 * The summary's page titles (graphics/summary_screen/tiles.4bpp, 16 tiles to
 * a row): one 8-pixel row of tiles each, the letters in colour 2 with the
 * shadow 6 below and to the right, on the strip's colour. The font loses its
 * third row there, so the accents fit on the tile's row 0 and the cedilla on
 * row 7.
 */
#define TITLE_INK 0x2
#define TITLE_SHADOW 0x6

static const struct
{
    unsigned short tile;
    unsigned char tiles;
    const char *name;
} sSummaryTitles[] = {
    {128, 8, "PERFIL"}, {144, 9, "HABILIDADE"}, {176, 9, "ESTADO"}, {224, 9, "MEMO TREINADOR"},
    {192, 8, "GOLPES"}, {202, 6, "EFEITO"}, {208, 10, "DESCRIc~O"},
    {137, 7, "ITEM"}, {153, 7, "FITAS"}, {169, 7, "ATRIBUTOS"}, {185, 7, "EXP."},
};

static void DrawSummaryTitle(unsigned char *tiles, unsigned tile, int width, const char *name)
{
    int x0 = (int)(tile % SHEET_TILES_WIDE) * 8, y0 = (int)(tile / SHEET_TILES_WIDE) * 8;
    unsigned char inked[8][80];
    int x, y;
    const char *p;

    for (y = 0; y < 8; y++)
    {
        /* The strip's colour: the commonest one besides the letters' (the
         * right end may have a border). */
        unsigned count[16] = {0}, bg = 0;
        for (x = 0; x < width; x++)
            count[SheetPixel(tiles, x0 + x, y0 + y)]++;
        count[TITLE_INK] = count[TITLE_SHADOW] = 0;
        for (x = 1; x < 16; x++)
            if (count[x] > count[bg])
                bg = (unsigned)x;
        for (x = 0; x < width; x++)
        {
            unsigned v = SheetPixel(tiles, x0 + x, y0 + y);
            if (v == TITLE_INK || v == TITLE_SHADOW)
                SetSheetPixel(tiles, x0 + x, y0 + y, bg);
        }
    }
    memset(inked, 0, sizeof(inked));
    x = 2;
    for (p = name; *p; p++)
    {
        int w, t, c, dummy;
        GlyphInk(*p, 0, 0, &w);
        for (t = 0; t < 8; t++)
        {
            /* Tile row 0 the accent, 1-6 the letter without its row 2, 7 the cedilla. */
            int r = t == 0 ? -1 : t == 7 ? 7 : t < 3 ? t - 1 : t;
            for (c = 0; c < w; c++)
                if (x + c < width - 1 && GlyphInk(*p, r, c, &dummy))
                    inked[t][x + c] = 1;
        }
        x += w + 1;
    }
    for (y = 0; y < 8; y++)
        for (x = 0; x < width; x++)
        {
            int dx, dy;
            if (!inked[y][x])
                continue;
            for (dy = 0; dy <= 1; dy++)
                for (dx = 0; dx <= 1; dx++)
                    if ((dx || dy) && y + dy < 8 && x + dx < width && !inked[y + dy][x + dx])
                        SetSheetPixel(tiles, x0 + x + dx, y0 + y + dy, TITLE_SHADOW);
            SetSheetPixel(tiles, x0 + x, y0 + y, TITLE_INK);
        }
}

/*
 * PRESS START on the title screen (graphics/title_screen/press_start.4bpp,
 * 16 tiles to a row): five 32x8 sprites from tile 1, 160 pixels in a line.
 * APERTE START is put together from the sheet's own letters, each cut from
 * its left outline to its right one (the next letter shares that column).
 */
static const struct
{
    char ch;
    unsigned char from, to;
} sStartCells[] = {
    {'P', 35, 43}, {'R', 43, 51}, {'E', 51, 59}, {'T', 91, 100}, {'A', 100, 107}, {'*', 83, 124}, /* '*' the word START */
};

static int StartLinear(int l, int y, int *sx, int *sy)
{
    int tile = 1 + l / 8;
    *sx = (tile % SHEET_TILES_WIDE) * 8 + l % 8;
    *sy = (tile / SHEET_TILES_WIDE) * 8 + y;
    return tile <= 20;
}

static void DrawPressStart(unsigned char *tiles)
{
    static const char sText[] = "APERTE *";
    unsigned char source[8][128], line[8][160];
    int l = 23, x, y, sx, sy;
    const char *p;
    unsigned i;

    for (y = 0; y < 8; y++)
        for (x = 0; x < 128; x++)
            source[y][x] = (unsigned char)SheetPixel(tiles, x, y);
    memset(line, 0, sizeof(line));
    for (p = sText; *p; p++)
    {
        if (*p == ' ')
        {
            l += 7;
            continue;
        }
        for (i = 0; i < sizeof(sStartCells) / sizeof(sStartCells[0]); i++)
        {
            if (sStartCells[i].ch != *p)
                continue;
            for (x = sStartCells[i].from; x <= sStartCells[i].to; x++)
                for (y = 0; y < 8; y++)
                {
                    unsigned v = source[y][x];
                    int at = l + x - sStartCells[i].from;
                    /* The A's column 100 above its apex is the T's bar. */
                    if (*p == 'A' && x == 100 && y <= 3)
                        v = 0;
                    /* An outline (1) gives way to a letter's colours. */
                    if (v != 0 && at < 160 && (line[y][at] == 0 || line[y][at] == 1))
                        line[y][at] = (unsigned char)v;
                }
            l += sStartCells[i].to - sStartCells[i].from;
            break;
        }
    }
    for (l = 0; l < 160; l++)
        for (y = 0; y < 8; y++)
            if (StartLinear(l, y, &sx, &sy))
                SetSheetPixel(tiles, sx, sy, line[y][l]);
}

/*
 * The status icons (graphics/interface/status_icons.4bpp, 4 tiles to a row):
 * one 32x8 icon per row in the order of the summary (PSN, PAR, SLP, FRZ,
 * BRN, PKRS, FNT), the letters in colour 2 on rows 1-6, no shadow. The font
 * loses its third row, as in the summary's titles; PKRS stays.
 */
static const char *const sStatusNames[] = {"ENV", "PAR", "DOR", "CON", "QUE", NULL, "DES"};

/* The letters of an icon `width` wide, their ground read at column bgX. */
static void DrawStatusIconIn(unsigned char *tiles, int y0, int width, int bgX, const char *name)
{
    int total = -1, x, y;
    const char *p;

    for (y = 1; y <= 6; y++)
    {
        unsigned bg = SheetPixel(tiles, bgX, y0 + y); /* left of the letters */
        for (x = 0; x < width; x++)
            if (SheetPixel(tiles, x, y0 + y) == TITLE_INK)
                SetSheetPixel(tiles, x, y0 + y, bg);
    }
    for (p = name; *p; p++)
    {
        int w;
        GlyphInk(*p, 0, 0, &w);
        total += w + 1;
    }
    x = (width - total) / 2;
    for (p = name; *p; p++)
    {
        int w, t, c, dummy;
        GlyphInk(*p, 0, 0, &w);
        for (t = 1; t <= 6; t++)
        {
            int r = t < 3 ? t - 1 : t;
            for (c = 0; c < w; c++)
                if (GlyphInk(*p, r, c, &dummy))
                    SetSheetPixel(tiles, x + c, y0 + t, TITLE_INK);
        }
        x += w + 1;
    }
}

static void DrawStatusIcon(unsigned char *tiles, int y0, const char *name)
{
    DrawStatusIconIn(tiles, y0, 32, 8, name);
}

/*
 * The battle's info boxes (graphics/battle_interface/hpbar.4bpp and
 * status.4bpp, in the table gHealthboxElementsGfxTable concatenates): the
 * HP bar's "HP" label, tiles 1-2 of the bar's twelve, becomes PS, in the
 * label's own colours - 7 on its top two rows, 8 and 9 on the next, the
 * holes 6; and the status pills (element 21 on, three tiles each, 24x8, the
 * letters in colour 2 in their first 20 columns) take the names of the
 * party's icons. The 2D battle's HD boxes trace both from here
 * (3ds_battle_hud.c, MakeLabels).
 */
#define HPBAR_TILES 12
#define HEALTHBOX_PILLS_TILE 21

static void DrawHpLabel(unsigned char *tiles)
{
    /* The label's 4x5 letters, x 11-15 and 17-21, rows 2-5: P as the
     * English one, S drawn the same way. */
    static const char *const sLetters[2][4] = {
        {"#####", "###.#", "#####", "###.."},
        {"#####", "###..", "#####", "..###"},
    };
    static const unsigned char sRowColour[4] = {7, 7, 8, 9};
    int x, y, l;

    for (y = 0; y < 4; y++)
        for (x = 11; x <= 21; x++)
            SetSheetPixel(tiles, x, 2 + y, 6);
    for (l = 0; l < 2; l++)
        for (y = 0; y < 4; y++)
            for (x = 0; x < 5; x++)
                if (sLetters[l][y][x] == '#')
                    SetSheetPixel(tiles, 11 + l * 6 + x, 2 + y, sRowColour[y]);
}

/*
 * A word in letters drawn by hand for a graphic whose own are not a font's:
 * one string a row, '#' the ink, at (x0, y0) of the sheet, each row's ink
 * its own colour (rowInk). With an outline colour (not 0), the pixels round
 * the letters, diagonals too, take it; with a shadow colour (not 0), those
 * right of, below and right-below the ink that are `ground`. The caller
 * clears the English letters first.
 */
static void DrawPixelWord(unsigned char *tiles, int x0, int y0, const char *const *art, int rows,
                          const unsigned char *rowInk, unsigned ground, unsigned outline, unsigned shadow)
{
    int x, y, dx, dy, w = (int)strlen(art[0]);

#define PW_INK(c, r) ((r) >= 0 && (r) < rows && (c) >= 0 && (c) < w && art[r][c] == '#')
    for (y = -1; y <= rows; y++)
        for (x = -1; x <= w; x++)
        {
            if (PW_INK(x, y))
            {
                SetSheetPixel(tiles, x0 + x, y0 + y, rowInk[y]);
                continue;
            }
            if (outline != 0)
            {
                int near = 0;
                for (dy = -1; dy <= 1; dy++)
                    for (dx = -1; dx <= 1; dx++)
                        near |= PW_INK(x + dx, y + dy);
                if (near)
                    SetSheetPixel(tiles, x0 + x, y0 + y, outline);
            }
            else if (shadow != 0 && (PW_INK(x - 1, y) || PW_INK(x, y - 1) || PW_INK(x - 1, y - 1))
                  && SheetPixel(tiles, x0 + x, y0 + y) == ground)
                SetSheetPixel(tiles, x0 + x, y0 + y, shadow);
        }
#undef PW_INK
}

/* Every pixel of a box of the sheet in one colour. */
static void FillSheetBox(unsigned char *tiles, int x0, int y0, int x1, int y1, unsigned value)
{
    int x, y;

    for (y = y0; y <= y1; y++)
        for (x = x0; x <= x1; x++)
            SetSheetPixel(tiles, x, y, value);
}

/*
 * graphics/bag/hm.4bpp (16x16): the HM tag of the bag's HMs, letters 5x5 in
 * colour F with a shadow of B on 1, x 2-6 and 9-13, rows 5-9. MO, the
 * Portuguese HM (MAQUINA OCULTA).
 */
static void DrawBagHmTag(unsigned char *tiles)
{
    static const char *const sMo[] = {
        "#...#...###.", "##.##..#...#", "#.#.#..#...#", "#...#..#...#", "#...#...###.",
    };
    static const unsigned char sInk[] = {0xF, 0xF, 0xF, 0xF, 0xF};

    FillSheetBox(tiles, 2, 5, 14, 10, 0x1);
    DrawPixelWord(tiles, 2, 5, sMo, 5, sInk, 0x1, 0, 0xB);
}

/*
 * graphics/shop/money.4bpp (32x16): the money box's MONEY, yellow letters
 * five rows high (E, E, C, C, D from the top) outlined in 6, on clear 0,
 * rows 3-9. DINHEIRO, its letters three pixels wide (I one, N four), fills
 * x 3-30 as MONEY did.
 */
static void DrawMoneyLabel(unsigned char *tiles)
{
    static const char *const sDinheiro[] = {
        "##..#.#..#.#.#.###.#.##..###",
        "#.#.#.##.#.#.#.#...#.#.#.#.#",
        "#.#.#.#.##.###.##..#.##..#.#",
        "#.#.#.#..#.#.#.#...#.#.#.#.#",
        "##..#.#..#.#.#.###.#.#.#.###",
    };
    static const unsigned char sInk[] = {0xE, 0xE, 0xC, 0xC, 0xD};

    FillSheetBox(tiles, 2, 3, 31, 9, 0x0);
    DrawPixelWord(tiles, 3, 4, sDinheiro, 5, sInk, 0x0, 0x6, 0);
}

/*
 * graphics/bag/check_berry.4bpp: the berry tag's flavours, SPICY, DRY, SWEET,
 * BITTER and SOUR, one row of 25 tiles from 0x27 on (tiles 4-28 of the
 * screen's row 12), ink B seven rows high with a shadow of 8 on 3. Each is
 * centred in the ring drawn over it, 40 pixels apart, 32 clear inside:
 * PICANTE is 30 wide.
 */
#define FLAVOURS_TILE 0x27
#define FLAVOURS_TILES 25

static void DrawBerryFlavours(unsigned char *strip)
{
    static const char *const sNames[][7] = {
        {
            "###..#..##...##..#..#.###.####",
            "#..#.#.#..#.#..#.##.#..#..#...",
            "#..#.#.#....#..#.##.#..#..#...",
            "###..#.#....####.#.##..#..###.",
            "#....#.#....#..#.#.##..#..#...",
            "#....#.#..#.#..#.#..#..#..#...",
            "#....#..##..#..#.#..#..#..####",
        },
        {
            ".###.####..##...##.",
            "#....#....#..#.#..#",
            "#....#....#....#..#",
            ".##..###..#....#..#",
            "...#.#....#....#..#",
            "...#.#....#..#.#..#",
            "###..####..##...##.",
        },
        {
            "###...##...##..####",
            "#..#.#..#.#..#.#...",
            "#..#.#..#.#....#...",
            "#..#.#..#.#....###.",
            "#..#.#..#.#....#...",
            "#..#.#..#.#..#.#...",
            "###...##...##..####",
        },
        {
            ".##..#...#..##..###...##...##.",
            "#..#.##.##.#..#.#..#.#..#.#..#",
            "#..#.#.#.#.#..#.#..#.#....#..#",
            "####.#.#.#.####.###..#.##.#..#",
            "#..#.#...#.#..#.#.#..#..#.#..#",
            "#..#.#...#.#..#.#..#.#..#.#..#",
            "#..#.#...#.#..#.#..#..###..##.",
        },
        {
            ".##..####.####.###...##.",
            "#..#....#.#....#..#.#..#",
            "#..#...#..#....#..#.#..#",
            "####...#..###..#..#.#..#",
            "#..#..#...#....#..#.#..#",
            "#..#.#....#....#..#.#..#",
            "#..#.####.####.###...##.",
        },
    };
    static const unsigned char sInk[] = {0xB, 0xB, 0xB, 0xB, 0xB, 0xB, 0xB};
    int i;

    FillSheetBox(strip, 0, 0, FLAVOURS_TILES * 8 - 1, 7, 0x3);
    for (i = 0; i < 5; i++)
        DrawPixelWord(strip, 20 + 40 * i - (int)strlen(sNames[i][0]) / 2, 0, sNames[i], 7, sInk, 0x3, 0, 0x8);
}

/*
 * graphics/roulette/credit.4bpp (64x32): the CREDIT over the player's coins,
 * 2-pixel strokes on rows 8-14 (D, D, F, F, F, F, E from the top) with a
 * shadow of 1 on 0. FICHAS, the coins' name in the rest of the game.
 */
static void DrawRouletteCredit(unsigned char *tiles)
{
    static const char *const sFichas[] = {
        "######..######..#####..##..##..####...#####",
        "##........##...##...##.##..##.##..##.##....",
        "##........##...##......##..##.##..##.##....",
        "#####.....##...##......######.######..####.",
        "##........##...##......##..##.##..##.....##",
        "##........##...##...##.##..##.##..##.....##",
        "##......######..#####..##..##.##..##.#####.",
    };
    static const unsigned char sInk[] = {0xD, 0xD, 0xF, 0xF, 0xF, 0xF, 0xE};

    FillSheetBox(tiles, 8, 8, 55, 15, 0x0);
    DrawPixelWord(tiles, 32 - (int)strlen(sFichas[0]) / 2, 8, sFichas, 7, sInk, 0x0, 0, 0x1);
}

/*
 * graphics/pokeblock/use_screen/updown.4bpp (32x16 twice): what a POKéBLOCK
 * did to a condition, UP outlined in 2 and DOWN in 3, ink 1 on clear 0.
 * SUBIU and CAIU, 2-pixel strokes nine rows high as UP's.
 */
static void DrawPokeblockUpDown(unsigned char *tiles)
{
    static const char *const sSubiu[] = {
        ".####.##..##.#####..##.##..##",
        "##....##..##.##..##.##.##..##",
        "##....##..##.##..##.##.##..##",
        "##....##..##.##..##.##.##..##",
        ".###..##..##.#####..##.##..##",
        "...##.##..##.##..##.##.##..##",
        "...##.##..##.##..##.##.##..##",
        "...##.######.##..##.##.######",
        "####...####..#####..##..####.",
    };
    static const char *const sCaiu[] = {
        ".####...####..##.##..##",
        "##..##.##..##.##.##..##",
        "##.....##..##.##.##..##",
        "##.....##..##.##.##..##",
        "##.....######.##.##..##",
        "##.....##..##.##.##..##",
        "##.....##..##.##.##..##",
        "##..##.##..##.##.######",
        ".####..##..##.##..####.",
    };
    static const unsigned char sInk[] = {1, 1, 1, 1, 1, 1, 1, 1, 1};

    FillSheetBox(tiles, 0, 0, 31, 31, 0x0);
    DrawPixelWord(tiles, 1, 3, sSubiu, 9, sInk, 0x0, 0x2, 0);
    DrawPixelWord(tiles, 4, 19, sCaiu, 9, sInk, 0x0, 0x3, 0);
}

/*
 * graphics/berry_blender/start.4bpp (64x32): START, after the blender's
 * 3, 2, 1: ink C, a line of 1 round it and one of F round that, on clear 0.
 */
static void DrawBlenderStart(unsigned char *tiles)
{
    static const char *const sJa[] = {
        "..........................####.............",
        ".........................#####.............",
        "........................#####.........#####",
        ".......................#####..........#####",
        "......................#####...........#####",
        "......................................#####",
        "......................................#####",
        "......................................#####",
        "........#####..........#####..........#####",
        "........#####..........#####..........#####",
        "........#####.........#######.........#####",
        "........#####.........#######..........###.",
        "........#####........#########.........###.",
        "........#####........####.####.........###.",
        "........#####........####.####.........###.",
        "........#####.......####...####........###.",
        "........#####.......###########........###.",
        "........#####......#############.......###.",
        "#####...#####......#############...........",
        "#####...#####......####.....####...........",
        "############......####.......####.....#####",
        ".###########......####.......####.....#####",
        "..#########......#####.......#####....#####",
        "...#######.......####.........####....#####",
    };
    unsigned char ink[sizeof(sJa) / sizeof(sJa[0])];
    int x, y;

    memset(ink, 0xC, sizeof(ink));
    FillSheetBox(tiles, 0, 0, 63, 31, 0x0);
    DrawPixelWord(tiles, 32 - (int)strlen(sJa[0]) / 2, 4, sJa, (int)sizeof(ink), ink, 0x0, 0x1, 0);
    for (y = 1; y < 31; y++)
        for (x = 1; x < 63; x++)
            if (SheetPixel(tiles, x, y) == 0
             && (SheetPixel(tiles, x - 1, y) == 1 || SheetPixel(tiles, x + 1, y) == 1
              || SheetPixel(tiles, x, y - 1) == 1 || SheetPixel(tiles, x, y + 1) == 1))
                SetSheetPixel(tiles, x, y, 0xF);
}

/*
 * Letters drawn by hand for the graphics whose own are smaller, bolder or
 * taller than the game's fonts: a glyph is its rows from the top, '#' the
 * ink, with a '/' between them. In the six-row font the small letters are
 * narrow capitals (e, v, a, r), and x, y, z the page key's a, b, c.
 */
struct HandGlyph
{
    char ch;
    const char *rows;
};

struct HandFont
{
    const struct HandGlyph *glyphs;
    int count, height, gap;
};

static const struct HandGlyph sHand5Glyphs[] = {
    {' ', "../../../../.."},
    {'-', "../../##/../.."},
    {'.', "././././#"},
    {'A', ".##./#..#/#..#/####/#..#"},
    {'C', ".###/#.../#.../#.../.###"},
    {'D', "###./#..#/#..#/#..#/###."},
    {'E', "####/#.../###./#.../####"},
    {'G', ".###/#.../#.##/#..#/.###"},
    {'I', "#/#/#/#/#"},
    {'L', "#../#../#../#../###"},
    {'M', "#...#/##.##/#.#.#/#...#/#...#"},
    {'N', "#..#/##.#/#.##/#..#/#..#"},
    {'O', ".##./#..#/#..#/#..#/.##."},
    {'P', "###./#..#/###./#.../#..."},
    {'R', "###./#..#/###./#.#./#..#"},
    {'T', "###/.#./.#./.#./.#."},
    {'U', "#..#/#..#/#..#/#..#/.##."},
    {'V', "#..#/#..#/#..#/#.#./.#.."},
    {'X', "#..#/#..#/.##./#..#/#..#"},
    {'Z', "####/..#./.#../#.../####"},
};
static const struct HandFont sHand5 = {sHand5Glyphs, sizeof(sHand5Glyphs) / sizeof(sHand5Glyphs[0]), 5, 1};

static const struct HandGlyph sHand6Glyphs[] = {
    {'!', "#/#/#/#/./#"},
    {'1', ".#./##./.#./.#./.#./###"},
    {'2', "###./...#/..#./.#../#.../####"},
    {'3', "###./...#/.##./...#/...#/###."},
    {'?', "##./..#/.#./.#./.../.#."},
    {'A', ".##./#..#/#..#/#..#/####/#..#"},
    {'B', "###./#..#/###./#..#/#..#/###."},
    {'C', ".###/#.../#.../#.../#.../.###"},
    {'D', "###./#..#/#..#/#..#/#..#/###."},
    {'E', "####/#.../#.../###./#.../####"},
    {'I', "#/#/#/#/#/#"},
    {'L', "#../#../#../#../#../###"},
    {'M', "#...#/##.##/##.##/#.#.#/#...#/#...#"},
    {'N', "#..#/##.#/##.#/#.##/#..#/#..#"},
    {'O', ".##./#..#/#..#/#..#/#..#/.##."},
    {'R', "###./#..#/#..#/###./#.#./#..#"},
    {'T', "###/.#./.#./.#./.#./.#."},
    {'V', "#..#/#..#/#..#/#..#/#.#./.#.."},
    {'a', ".#./#.#/#.#/###/#.#/#.#"},
    {'e', "###/#../#../##./#../###"},
    {'r', "##./#.#/#.#/##./#.#/#.#"},
    {'v', "#.#/#.#/#.#/#.#/#.#/.#."},
    {'x', "..../..../.###/#..#/#..#/.###"},
    {'y', "#.../#.../###./#..#/#..#/###."},
    {'z', "..../..../.###/#.../#.../.###"},
};
static const struct HandFont sHand6 = {sHand6Glyphs, sizeof(sHand6Glyphs) / sizeof(sHand6Glyphs[0]), 6, 1};

static const struct HandGlyph sHand7Glyphs[] = {
    {'A', ".##./#..#/#..#/####/#..#/#..#/#..#"},
    {'I', "###/.#./.#./.#./.#./.#./###"},
    {'L', "#.../#.../#.../#.../#.../#.../####"},
    {'O', ".##./#..#/#..#/#..#/#..#/#..#/.##."},
    {'P', "###./#..#/#..#/###./#.../#.../#..."},
    {'R', "###./#..#/#..#/###./#.#./#..#/#..#"},
    {'S', ".###/#.../#.../.##./...#/...#/###."},
    {'T', "###/.#./.#./.#./.#./.#./.#."},
    {'U', "#..#/#..#/#..#/#..#/#..#/#..#/.##."},
    {'V', "#..#/#..#/#..#/#..#/#..#/.##./.##."},
};
static const struct HandFont sHand7 = {sHand7Glyphs, sizeof(sHand7Glyphs) / sizeof(sHand7Glyphs[0]), 7, 1};

static const struct HandGlyph sHand7NarrowGlyphs[] = {
    {'A', ".#./#.#/#.#/###/#.#/#.#/#.#"},
    {'E', "###/#../#../##./#../#../###"},
    {'G', ".##/#../#../#.#/#.#/#.#/.##"},
    {'I', "#/#/#/#/#/#/#"},
    {'L', "#../#../#../#../#../#../###"},
    {'O', "###/#.#/#.#/#.#/#.#/#.#/###"},
    {'R', "##./#.#/#.#/##./#.#/#.#/#.#"},
    {'S', ".##/#../#../.#./..#/..#/##."},
    {'T', "###/.#./.#./.#./.#./.#./.#."},
    {'V', "#.#/#.#/#.#/#.#/#.#/#.#/.#."},
};
static const struct HandFont sHand7Narrow = {sHand7NarrowGlyphs, sizeof(sHand7NarrowGlyphs) / sizeof(sHand7NarrowGlyphs[0]), 7, 1};

static const struct HandGlyph sHand9Glyphs[] = {
    {'.', "../../../../../../../##/##"},
    {'A', ".###./##.##/##.##/##.##/#####/##.##/##.##/##.##/##.##"},
    {'B', "####./##.##/##.##/##.##/####./##.##/##.##/##.##/####."},
    {'C', ".###./##.##/##.../##.../##.../##.../##.../##.##/.###."},
    {'E', "####/##../##../##../###./##../##../##../####"},
    {'F', "####/##../##../##../###./##../##../##../##.."},
    {'I', "##/##/##/##/##/##/##/##/##"},
    {'L', "##../##../##../##../##../##../##../##../####"},
    {'O', ".###./##.##/##.##/##.##/##.##/##.##/##.##/##.##/.###."},
    {'P', "####./##.##/##.##/##.##/####./##.../##.../##.../##..."},
    {'R', "####./##.##/##.##/##.##/####./##.##/##.##/##.##/##.##"},
    {'S', ".###./##.##/##.../##.../.###./...##/...##/##.##/.###."},
    {'T', "####/.##./.##./.##./.##./.##./.##./.##./.##."},
    {'U', "##.##/##.##/##.##/##.##/##.##/##.##/##.##/##.##/.###."},
    {'V', "##.##/##.##/##.##/##.##/##.##/##.##/.###./.###./..#.."},
    {'Z', "#####/...##/...##/..##./..##./.##../##.../##.../#####"},
};
static const struct HandFont sHand9 = {sHand9Glyphs, sizeof(sHand9Glyphs) / sizeof(sHand9Glyphs[0]), 9, 1};

static const struct HandGlyph sHand13Glyphs[] = {
    {' ', "././././././././././././."},
    {'A', ".###./#####/##.##/##.##/##.##/##.##/##.##/#####/#####/##.##/##.##/##.##/##.##"},
    {'B', "####./#####/##.##/##.##/##.##/#####/####./#####/##.##/##.##/##.##/#####/####."},
    {'D', "####./#####/##.##/##.##/##.##/##.##/##.##/##.##/##.##/##.##/##.##/#####/####."},
    {'E', "#####/#####/##.../##.../##.../##.../####./####./##.../##.../##.../#####/#####"},
    {'F', "#####/#####/##.../##.../##.../##.../####./####./##.../##.../##.../##.../##..."},
    {'H', "##.##/##.##/##.##/##.##/##.##/#####/#####/##.##/##.##/##.##/##.##/##.##/##.##"},
    {'I', "##/##/##/##/##/##/##/##/##/##/##/##/##"},
    {'L', "##.../##.../##.../##.../##.../##.../##.../##.../##.../##.../##.../#####/#####"},
    {'N', "##..##/##..##/##..##/###.##/###.##/###.##/######/######/##.###/##.###/##..##/##..##/##..##"},
    {'O', ".###./#####/##.##/##.##/##.##/##.##/##.##/##.##/##.##/##.##/##.##/#####/.###."},
    {'P', "####./#####/##.##/##.##/##.##/##.##/#####/####./##.../##.../##.../##.../##..."},
    {'R', "####./#####/##.##/##.##/##.##/##.##/#####/####./##.##/##.##/##.##/##.##/##.##"},
    {'S', ".####/#####/##.../##.../##.../####./#####/.####/...##/...##/...##/#####/####."},
    {'T', "######/######/..##../..##../..##../..##../..##../..##../..##../..##../..##../..##../..##.."},
};
static const struct HandFont sHand13 = {sHand13Glyphs, sizeof(sHand13Glyphs) / sizeof(sHand13Glyphs[0]), 13, 2};

/* The title font set closer, for a longer title. */
static const struct HandFont sHand13Tight = {sHand13Glyphs, sizeof(sHand13Glyphs) / sizeof(sHand13Glyphs[0]), 13, 1};

/* A word in one of them, as DrawPixelWord, in one colour. */
static void DrawHandWord(unsigned char *tiles, int x0, int y0, const struct HandFont *font, const char *text,
                         unsigned ink, unsigned ground, unsigned outline, unsigned shadow)
{
    char art[13][132];
    const char *rows[13];
    unsigned char rowInk[13];
    int i, y, w, x = 0;

    for (; *text != 0; text++)
    {
        for (i = 0; i < font->count && font->glyphs[i].ch != *text; i++)
            ;
        if (i == font->count)
            continue;
        w = (int)strcspn(font->glyphs[i].rows, "/");
        if (x + w + font->gap >= (int)sizeof(art[0]))
            break;
        for (y = 0; y < font->height; y++)
        {
            memcpy(&art[y][x], &font->glyphs[i].rows[y * (w + 1)], w);
            memset(&art[y][x + w], '.', font->gap);
        }
        x += w + font->gap;
    }
    if (x == 0)
        return;
    for (y = 0; y < font->height; y++)
    {
        art[y][x - font->gap] = 0;
        rows[y] = art[y];
        rowInk[y] = (unsigned char)ink;
    }
    DrawPixelWord(tiles, x0, y0, rows, font->height, rowInk, ground, outline, shadow);
}

/*
 * The words of these sheets, each a box cleared to its ground and the word
 * in it (none: only cleared):
 * - naming_screen: the page key's UPPER, lower and others, as the bottom
 *   screen's own keyboard names them.
 * - contest/interface: APPEAL and JAM (as gText_Appeal and gText_Jam), the
 *   five categories (40x16 each; FORCA's cedilla is drawn after) and
 *   APPLAUSE, also on its meter; nextturn: NEXT TURN, left of its number.
 * - easy_chat: the mode signs, MODE over the mode's name, and the window's
 *   MODE, DELETE and CANCEL; its BUTTON goes, the B stays.
 * - union_room_chat: REGISTER. - battle_frontier: CANCEL and EXIT, lit and
 *   not.
 */
static const struct HandLabel
{
    const char *file;
    unsigned char tilesWide, x0, y0, x1, y1, ground, x, y, ink, outline, shadow;
    const struct HandFont *font;
    const char *text;
} sHandLabels[] = {
    {"naming_screen/page_swap_upper.4bpp", 5, 0, 0, 23, 7, 0x7, 5, 1, 0x1, 0x6, 0x0, &sHand6, "ABC"},
    {"naming_screen/page_swap_lower.4bpp", 5, 0, 0, 23, 7, 0x9, 5, 1, 0x1, 0x8, 0x0, &sHand6, "xyz"},
    {"naming_screen/page_swap_others.4bpp", 5, 0, 0, 23, 7, 0xb, 2, 1, 0x1, 0xa, 0x0, &sHand6, "123!?"},
    {"contest/interface.4bpp", 16, 72, 8, 103, 15, 0x1, 74, 10, 0xa, 0x0, 0x0, &sHand5, "APELO"},
    {"contest/interface.4bpp", 16, 72, 16, 103, 23, 0xc, 74, 18, 0xa, 0x0, 0x0, &sHand5, "ATRAP."},
    {"contest/interface.4bpp", 16, 1, 33, 38, 46, 0x1, 5, 35, 0xd, 0x0, 0x2, &sHand9, "ESTILO"},
    {"contest/interface.4bpp", 16, 41, 33, 78, 46, 0x4, 43, 35, 0xd, 0x0, 0x5, &sHand9, "BELEZA"},
    {"contest/interface.4bpp", 16, 81, 33, 118, 46, 0x7, 83, 35, 0xd, 0x0, 0x8, &sHand9, "FOFURA"},
    {"contest/interface.4bpp", 16, 81, 49, 118, 62, 0x9, 82, 51, 0xd, 0x0, 0xa, &sHand9, "ESPERT."},
    {"contest/interface.4bpp", 16, 81, 65, 118, 78, 0xb, 85, 67, 0xd, 0x0, 0xc, &sHand9, "FORCA"},
    {"contest/interface.4bpp", 16, 56, 80, 95, 86, 0x1, 56, 80, 0x6, 0x0, 0x0, &sHand7, "APLAUSOS"},
    {"contest/applause.4bpp", 8, 8, 7, 47, 13, 0x4, 9, 7, 0x5, 0x0, 0x0, &sHand7, "APLAUSOS"},
    {"contest/nextturn.4bpp", 8, 0, 1, 57, 6, 0x8, 2, 2, 0xf, 0x0, 0x0, &sHand5, "PROX. VEZ"},
    {"easy_chat/mode.4bpp", 8, 31, 14, 52, 21, 0xe, 31, 15, 0xf, 0xc, 0x0, &sHand6, "MODO"},
    {"easy_chat/mode.4bpp", 8, 35, 22, 44, 28, 0xe, 0, 0, 0x0, 0x0, 0x0, &sHand5, ""},
    {"easy_chat/mode.4bpp", 8, 43, 22, 56, 28, 0xf, 44, 23, 0xc, 0x0, 0x0, &sHand5, "A-Z"},
    {"easy_chat/mode.4bpp", 8, 29, 46, 54, 53, 0xe, 31, 47, 0xf, 0xc, 0x0, &sHand6, "MODO"},
    {"easy_chat/mode.4bpp", 8, 31, 54, 56, 60, 0xf, 32, 55, 0xc, 0x0, 0x0, &sHand5, "GRUPO"},
    {"easy_chat/button_window.4bpp", 8, 34, 16, 55, 21, 0x5, 35, 16, 0xf, 0xc, 0x0, &sHand5, "MODO"},
    {"easy_chat/button_window.4bpp", 8, 24, 29, 55, 35, 0x5, 26, 30, 0xf, 0xc, 0x0, &sHand5, "APAGAR"},
    {"easy_chat/button_window.4bpp", 8, 32, 41, 55, 45, 0x5, 0, 0, 0x0, 0x0, 0x0, &sHand5, ""},
    {"easy_chat/button_window.4bpp", 8, 25, 47, 55, 53, 0x5, 28, 48, 0xf, 0xc, 0x0, &sHand5, "VOLTAR"},
    {"union_room_chat/r_button_labels.4bpp", 4, 0, 52, 31, 59, 0xf, 1, 52, 0xe, 0x0, 0x0, &sHand7Narrow, "REGISTRO"},
    {"battle_frontier/tourney_buttons.4bpp", 4, 4, 5, 27, 11, 0x6, 5, 5, 0x4, 0x0, 0x9, &sHand7Narrow, "VOLTAR"},
    {"battle_frontier/tourney_buttons.4bpp", 4, 4, 21, 27, 27, 0x2, 5, 21, 0x4, 0x0, 0x8, &sHand7Narrow, "VOLTAR"},
    {"battle_frontier/tourney_buttons.4bpp", 4, 4, 69, 27, 75, 0x6, 7, 69, 0x4, 0x0, 0x9, &sHand7, "SAIR"},
    {"battle_frontier/tourney_buttons.4bpp", 4, 4, 85, 27, 91, 0x2, 7, 85, 0x4, 0x0, 0x8, &sHand7, "SAIR"},
};

/* graphics/naming_screen/back_button.4bpp (40x24): BACK, in C and 1 on D,
 * over B BUTTON; VOLTAR over the B and an arrow, as START and SELECT have. */
static void DrawNamingBackButton(unsigned char *tiles)
{
    static const char *const sKey[] = {"##....##..", "#.#...###.", "##....####", "#.#...###.", "##....##.."};
    static const unsigned char sInk[] = {1, 1, 1, 1, 1};

    FillSheetBox(tiles, 7, 4, 32, 12, 0xD);
    FillSheetBox(tiles, 6, 5, 33, 11, 0xD);
    DrawHandWord(tiles, 7, 5, &sHand7Narrow, "V", 0x1, 0xD, 0xC, 0);
    DrawHandWord(tiles, 11, 5, &sHand7, "O", 0x1, 0xD, 0xC, 0);
    DrawHandWord(tiles, 16, 5, &sHand7Narrow, "L", 0x1, 0xD, 0xC, 0);
    DrawHandWord(tiles, 20, 5, &sHand7, "TAR", 0x1, 0xD, 0xC, 0);
    FillSheetBox(tiles, 5, 4, 5, 12, 0x1);
    FillSheetBox(tiles, 34, 4, 34, 12, 0x1);
    FillSheetBox(tiles, 3, 16, 35, 22, 0x4);
    DrawPixelWord(tiles, 15, 17, sKey, 5, sInk, 0x4, 0xF, 0);
}

/* Tiles scattered in a sheet, to a grid of their own and back. */
static void TilesToGrid(unsigned char *grid, unsigned char *sheet, const unsigned char *tiles, int count, int toGrid)
{
    int i;

    for (i = 0; i < count; i++)
        memcpy(toGrid ? grid + i * 32 : sheet + tiles[i] * 32, toGrid ? sheet + tiles[i] * 32 : grid + i * 32, 32);
}

/* graphics/frontier_pass/bg.4bpp: FRONTIER PASS, ink 1 on E on rows 10-22,
 * and CANCEL, 4 on 1 and lit D on 1, seven tiles by two each. */
static void DrawFrontierPassWords(unsigned char *tiles)
{
    static const unsigned char sCancel[2][14] = {
        {0x8C, 0x8D, 0x8E, 0x8F, 0xAC, 0xAD, 0xAE, 0x9C, 0x9D, 0x9E, 0x9F, 0xBC, 0xBD, 0xBE},
        {0xCC, 0xCD, 0xCE, 0xCF, 0xEC, 0xED, 0xEE, 0xDC, 0xDD, 0xDE, 0xDF, 0xFC, 0xFD, 0xFE},
    };
    unsigned char grid[14 * 32];
    int i;

    FillSheetBox(tiles, 0, 8, 119, 23, 0xE);
    DrawHandWord(tiles, 4, 10, &sHand13, "PASSE DA FRONTEIRA", 0x1, 0xE, 0, 0);
    for (i = 0; i < 2; i++)
    {
        TilesToGrid(grid, tiles, sCancel[i], 14, 1);
        sTilesWide = 7;
        FillSheetBox(grid, 0, 3, 55, 11, 0x1);
        DrawHandWord(grid, 4, 3, &sHand9, "VOLTAR", i ? 0xD : 0x4, 0x1, 0, 0);
        sTilesWide = SHEET_TILES_WIDE;
        TilesToGrid(grid, tiles, sCancel[i], 14, 0);
    }
}

/* graphics/frontier_pass/map_screen.4bpp: BATTLE FRONTIER, as the pass's
 * title, sixteen tiles by two. */
static void DrawFrontierMapTitle(unsigned char *tiles)
{
    static const unsigned char sTitle[] = {
        0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0x30, 0x31,
        0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1A, 0x1B, 0x1C, 0x1D, 0x1E, 0x1F, 0x40, 0x41,
    };
    unsigned char grid[sizeof(sTitle) * 32];

    TilesToGrid(grid, tiles, sTitle, sizeof(sTitle), 1);
    FillSheetBox(grid, 0, 0, 127, 15, 0xE);
    DrawHandWord(grid, 2, 2, &sHand13Tight, "FRONTEIRA DE BATALHA", 0x1, 0xE, 0, 0);
    TilesToGrid(grid, tiles, sTitle, sizeof(sTitle), 0);
}

/* graphics/union_room_chat/background.4bpp: the buttons along the chat's
 * top, 23 tiles in a row: BACK, SWITCH and SEND, ink E on boxes of F. */
static void DrawChatButtons(unsigned char *tiles)
{
    static const unsigned char sStrip[] = {
        0x0F, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1A,
        0x1B, 0x1C, 0x1D, 0x1E, 0x25, 0x1F, 0x20, 0x21, 0x22, 0x23, 0x24,
    };
    static const struct { unsigned char x0, x1, end; const char *text; } sWords[] = {
        {38, 58, 66, "VOLTAR"}, {93, 124, 122, "TROCAR"}, {159, 178, 182, "eNvIar"},
    };
    unsigned char grid[sizeof(sStrip) * 32];
    unsigned i;

    TilesToGrid(grid, tiles, sStrip, sizeof(sStrip), 1);
    sTilesWide = sizeof(sStrip);
    for (i = 0; i < sizeof(sWords) / sizeof(sWords[0]); i++)
    {
        FillSheetBox(grid, sWords[i].x0, 0, sWords[i].x1, 6, 0x1);
        FillSheetBox(grid, sWords[i].x0, 7, sWords[i].x1, 7, 0xD);
        FillSheetBox(grid, sWords[i].x0, 0, sWords[i].end, 7, 0xF);
        DrawHandWord(grid, sWords[i].x0 + 1, 1, &sHand6, sWords[i].text, 0xE, 0xF, 0, 0);
    }
    sTilesWide = SHEET_TILES_WIDE;
    TilesToGrid(grid, tiles, sStrip, sizeof(sStrip), 0);
}

/* The labels of the table that the sheet has. */
static void DrawHandLabels(const char *path, unsigned char *data, unsigned size)
{
    unsigned i;

    for (i = 0; i < sizeof(sHandLabels) / sizeof(sHandLabels[0]); i++)
    {
        const struct HandLabel *label = &sHandLabels[i];
        size_t n = strlen(path), m = strlen(label->file);

        if (n < m || strcmp(path + n - m, label->file) != 0
         || size < (label->y1 / 8 * label->tilesWide + label->x1 / 8 + 1u) * 32)
            continue;
        sTilesWide = label->tilesWide;
        FillSheetBox(data, label->x0, label->y0, label->x1, label->y1, label->ground);
        DrawHandWord(data, label->x, label->y, label->font, label->text, label->ink, label->ground, label->outline,
                     label->shadow);
        sTilesWide = SHEET_TILES_WIDE;
    }
}

/*
 * graphics/party_menu/bg.4bpp (8 tiles to a row): the HP labels of the
 * party's slots, two of them, 2-pixel strokes five rows high on D, E on
 * their top two rows and F below; PS in their place.
 */
static void DrawPartyHpLabels(unsigned char *tiles)
{
    static const char *const sPs[] = {
        "#####.#####", "##..#.##...", "#####.#####", "##.......##", "##....#####",
    };
    static const unsigned char sInk[] = {0xE, 0xE, 0xF, 0xF, 0xF};
    static const unsigned char sAt[2][2] = {{35, 49}, {27, 58}};
    int i;

    for (i = 0; i < 2; i++)
    {
        FillSheetBox(tiles, sAt[i][0], sAt[i][1], sAt[i][0] + 10, sAt[i][1] + 4, 0xD);
        DrawPixelWord(tiles, sAt[i][0], sAt[i][1], sPs, 5, sInk, 0xD, 0, 0);
    }
}

/*
 * Words written with the game's own fonts (Port_LatinGlyph, 3ds_compat.c),
 * for the graphics whose letters are as big as the text's: each label is a
 * box of the sheet, the English ink and shadow in it cleared to the row's
 * background, the Portuguese in the same colours. A text wider than the box
 * in the normal font is written in the narrow one.
 */
enum { FONT_SMALL = 1, FONT_NARROW = 2, FONT_SHORT = 3, FONT_NORMAL = 4 };
#define NO_SHADOW 0x10

/* The game's character code of the UTF-8 letter at *s (the few the labels
 * use), advancing *s; -1 for one it does not know. */
static int NextGameChar(const char **s)
{
    static const struct { const char *utf8; unsigned char code; } sAccents[] = {
        {"À", 0x01}, {"Á", 0x02}, {"Â", 0x03}, {"Ç", 0x04}, {"É", 0x06}, {"Ê", 0x07}, {"Í", 0x5A},
        {"Ó", 0x0E}, {"Ô", 0x0F}, {"Ú", 0x12}, {"Ã", 0x2F}, {"Õ", 0x30}, {"é", 0x1B},
    };
    unsigned char c = (unsigned char)**s;
    unsigned i;

    if (c >= 'A' && c <= 'Z') { (*s)++; return 0xBB + (c - 'A'); }
    if (c >= 'a' && c <= 'z') { (*s)++; return 0xD5 + (c - 'a'); }
    if (c >= '0' && c <= '9') { (*s)++; return 0xA1 + (c - '0'); }
    if (c == ' ') { (*s)++; return 0x00; }
    if (c == '.') { (*s)++; return 0xAD; }
    for (i = 0; i < sizeof(sAccents) / sizeof(sAccents[0]); i++)
    {
        size_t n = strlen(sAccents[i].utf8);
        if (strncmp(*s, sAccents[i].utf8, n) == 0)
        {
            *s += n;
            return sAccents[i].code;
        }
    }
    (*s)++;
    return -1;
}

static unsigned GlyphValue(const unsigned char *glyph, int x, int y)
{
    unsigned char byte = glyph[((y / 8) * 2 + x / 8) * 16 + (y % 8) * 2 + ((x % 8) < 4)];
    return (byte >> (6 - 2 * (x % 4))) & 3;
}

static int GameTextWidth(unsigned font, const char *text)
{
    int total = 0, w, code;

    while (*text)
        if ((code = NextGameChar(&text)) >= 0 && Port_LatinGlyph(font, (unsigned char)code, &w) != NULL)
            total += w;
    return total;
}

/* The first row of B that the font inks: the top of its capitals. */
static int CapitalTop(unsigned font)
{
    int w, x, y;
    const unsigned char *glyph = Port_LatinGlyph(font, 0xBB + 1, &w);

    for (y = 0; glyph != NULL && y < 16; y++)
        for (x = 0; x < 16; x++)
            if (GlyphValue(glyph, x, y) == 1 || GlyphValue(glyph, x, y) == 2)
                return y;
    return 0;
}

struct GameLabel
{
    unsigned char x, y, width, height; /* the box in the sheet */
    unsigned char capitals;            /* the row the capitals start on */
    unsigned char ink, shadow; /* shadow NO_SHADOW for text without one */
    unsigned char centred;
    const char *text;
    unsigned char font; /* 0 for the normal font */
};

static void DrawGameLabel(unsigned char *tiles, const struct GameLabel *label)
{
    unsigned font = label->font ? label->font : FONT_NORMAL;
    int x, y, top, width, code, w, tight = 0, pass;
    const char *p;

    for (y = label->y; y < label->y + label->height; y++)
    {
        /* Each pixel of the English text takes the colour of the nearest
         * pixel of the same row that is not text, left first: the
         * button's own background, even next to its border. */
        unsigned char row[256];
        for (x = 0; x < label->width; x++)
            row[x] = (unsigned char)SheetPixel(tiles, label->x + x, y);
        for (x = 0; x < label->width; x++)
        {
            int d;
            if (row[x] != label->ink && row[x] != label->shadow)
                continue;
            for (d = 1; d < label->width; d++)
            {
                if (x - d >= 0 && row[x - d] != label->ink && row[x - d] != label->shadow)
                {
                    SetSheetPixel(tiles, label->x + x, y, row[x - d]);
                    break;
                }
                if (x + d < label->width && row[x + d] != label->ink && row[x + d] != label->shadow)
                {
                    SetSheetPixel(tiles, label->x + x, y, row[x + d]);
                    break;
                }
            }
        }
    }
    /* Narrow when it would not leave a few pixels to the box's edges. */
    if (font != FONT_NARROW && font != FONT_SMALL
     && GameTextWidth(font, label->text) > label->width - (label->centred && label->width >= 40 ? 6 : 0))
        font = FONT_NARROW;
    width = GameTextWidth(font, label->text);
    /* Still too wide: the letters a pixel closer together. */
    if (width > label->width)
    {
        int letters = 0;
        for (p = label->text; *p;)
            if (NextGameChar(&p) >= 0)
                letters++;
        if (width - (letters - 1) <= label->width)
        {
            tight = 1;
            width -= letters - 1;
        }
    }
    top = label->capitals - CapitalTop(font);
    /* The shadows first and the ink over them, so that letters a pixel
     * closer together keep their ink. */
    for (pass = 2; pass >= 1; pass--)
    {
        x = label->x + (label->centred ? (label->width - width) / 2 : 0);
        for (p = label->text; *p;)
        {
            const unsigned char *glyph;
            int gx, gy;

            if ((code = NextGameChar(&p)) < 0 || (glyph = Port_LatinGlyph(font, (unsigned char)code, &w)) == NULL)
                continue;
            for (gy = 0; gy < 16; gy++)
                for (gx = 0; gx < w; gx++)
                {
                    int px = x + gx, py = top + gy;
                    /* An accent above a box too short for it: on its top row. */
                    if (py < label->y && py >= label->y - 3)
                        py = label->y;
                    if (GlyphValue(glyph, gx, gy) == (unsigned)pass && (pass == 1 || label->shadow != NO_SHADOW)
                     && px >= label->x && px < label->x + label->width
                     && py >= label->y && py < label->y + label->height)
                        SetSheetPixel(tiles, px, py, pass == 1 ? label->ink : label->shadow);
                }
            x += w - tight;
        }
    }
}

/* graphics/pokedex/area_unknown.4bpp: AREA UNKNOWN, on the habitat map of a
 * species seen nowhere, three 32x32 sprites side by side (a grid 12 tiles
 * wide), the normal font's ink 1 and shadow 2 on A. AREA DESCONHECIDA does
 * not fit in its 76 pixels but squeezed: DESCONHECIDA, under the page's
 * own AREA tab. */
static const struct GameLabel sAreaUnknownLabel = {6, 6, 76, 20, 11, 0x1, 0x2, 1, "DESCONHECIDA", 0};

/* graphics/trainer_card/tiles.4bpp (16 tiles to a row): the Hoenn card's
 * title, TRAINER CARD in bold letters of colour F on D (x 2-85, rows 69-74,
 * the strip D from row 67 to 76 and x 0 to 91), and the back's BADGES (1 on
 * A, x 49-89, rows 1-6). The card's tilemap ends the strip with its tile
 * 139 (x 88-95) and starts it with the same tile mirrored: the words keep
 * to x 0-87, or their end shows backwards at the start. CARTAO DE
 * TREINADOR fits there only in the small font, its 88 pixels exactly;
 * INSIGNIAS its box in the small one. */
static const struct GameLabel sTrainerCardLabels[] = {
    {0, 67, 88, 10, 69, 0xF, NO_SHADOW, 1, "CARTÃO DE TREINADOR", FONT_SMALL},
    {48, 0, 43, 7, 1, 0x1, NO_SHADOW, 1, "INSÍGNIAS", FONT_SMALL},
};

/*
 * graphics/pokemon_storage/menu.4bpp (16 tiles to a row): the PC's buttons,
 * each two rows of tiles that its tilemap puts side by side (StripToGrid):
 * CLOSE BOX lit and dimmed (close_box_button.bin), the party's CANCEL and
 * PARTY POKEMON (party_menu.bin), and the PKMN DATA panel's title
 * (display_menu.bin; its tile 9, at both ends, mirrored at the left, keeps
 * no letter).
 */
static const struct
{
    unsigned char count, top[9], bottom[9];
} sStorageStrips[] = {
    {9, {76, 77, 78, 79, 112, 113, 114, 115, 116}, {92, 93, 94, 95, 128, 129, 130, 131, 132}},
    {9, {117, 118, 119, 120, 121, 122, 123, 124, 125}, {133, 134, 135, 136, 137, 138, 139, 140, 141}},
    {4, {73, 74, 75, 105}, {89, 90, 91, 106}},
    {9, {40, 41, 42, 43, 44, 45, 46, 47, 102}, {56, 57, 58, 59, 60, 61, 62, 63, 103}},
    {9, {1, 2, 3, 4, 5, 6, 7, 8, 9}, {17, 18, 19, 20, 21, 22, 23, 24, 25}},
};

/* The strips' words: CLOSE BOX's in the small font, E with a shadow of 9 on
 * 8 lit, 9 alone dimmed; CANCEL's 8 and 7 on 6 (VOLTAR: CANCELAR does not
 * fit); PARTY POKEMON's 8 and 7 on E. */
static const struct GameLabel sStorageLabels[] = {
    {4, 4, 64, 9, 5, 0xE, 0x9, 1, "FECHAR CAIXA", FONT_SMALL},
    {4, 4, 64, 9, 5, 0x9, NO_SHADOW, 1, "FECHAR CAIXA", FONT_SMALL},
    {1, 4, 30, 8, 4, 0x8, 0x7, 1, "VOLTAR", FONT_SMALL},
    {4, 3, 64, 10, 4, 0x8, 0x7, 1, "EQUIPE", 0},
};

/* A strip's two rows of tiles to a grid `count` tiles wide, and back. */
static void StripToGrid(unsigned char *grid, unsigned char *sheet, int strip, int toGrid)
{
    int c, r;

    for (r = 0; r < 2; r++)
        for (c = 0; c < sStorageStrips[strip].count; c++)
        {
            unsigned char *t = sheet + (r ? sStorageStrips[strip].bottom : sStorageStrips[strip].top)[c] * 32;
            unsigned char *g = grid + (r * sStorageStrips[strip].count + c) * 32;
            if (toGrid)
                memcpy(g, t, 32);
            else
                memcpy(t, g, 32);
        }
}

/* PKMN DATA's letters: six rows (E, E, E, A, A, 5) of 2-pixel strokes
 * outlined in 3, on 2, x 6-58 and rows 4-13 of the strip. DADOS, centred. */
static void DrawStorageDataTitle(unsigned char *grid)
{
    static const char *const sDados[] = {
        "####...###...####...###...####",
        "##.##.##.##..##.##.##.##.##...",
        "##.##.##.##..##.##.##.##..###.",
        "##.##.#####..##.##.##.##....##",
        "##.##.##.##..##.##.##.##....##",
        "####..##.##..####...###..####.",
    };
    static const unsigned char sInk[] = {0xE, 0xE, 0xE, 0xA, 0xA, 0x5};

    FillSheetBox(grid, 5, 4, 61, 13, 0x2);
    DrawPixelWord(grid, 18, 5, sDados, 6, sInk, 0x2, 0x3, 0);
}

/* graphics/pokedex/menu.4bpp, 16 tiles to a row: the tabs of a species'
 * page, the B button's and the submenu's CANCEL, and the START menu. */
static const struct GameLabel sPokedexMenuLabels[] = {
    {16, 17, 24, 14, 20, 0xF, 0xD, 1, "ÁREA", 0},
    {48, 17, 40, 14, 20, 0xF, 0xD, 1, "GRITO", 0},
    {88, 17, 40, 14, 20, 0xF, 0xD, 1, "TAMANHO", 0},
    {18, 34, 38, 13, 36, 0x9, 0x5, 0, "VOLTAR", 0},
    {64, 34, 40, 13, 36, 0xF, 0x2, 1, "VOLTAR", 0},
    {0, 48, 72, 16, 51, 0x9, 0x5, 0, "VOLTAR À LISTA", 0},
    {0, 64, 72, 16, 67, 0x9, 0x5, 0, "TOPO DA LISTA", 0},
    {0, 80, 72, 16, 83, 0x9, 0x5, 0, "FIM DA LISTA", 0},
    {0, 96, 88, 16, 99, 0x9, 0x5, 0, "VOLTAR À POKéDEX", 0},
    {0, 112, 88, 16, 115, 0x9, 0x5, 0, "FECHAR POKéDEX", 0},
};

/* graphics/pokedex/search_menu.4bpp: the search's buttons, 40x16 each, in
 * the short font. */
static const struct GameLabel sPokedexSearchLabels[] = {
    {0, 16, 40, 16, 20, 0x4, 0xB, 1, "MODO", FONT_SHORT},
    {40, 16, 40, 16, 20, 0x4, 0xB, 1, "ORDEM", FONT_SHORT},
    {80, 16, 40, 16, 20, 0x4, 0xB, 1, "NOME", FONT_SHORT},
    {0, 32, 40, 16, 36, 0x4, 0xB, 1, "COR", FONT_SHORT},
    {40, 32, 40, 16, 36, 0x4, 0xB, 1, "TIPO", FONT_SHORT},
    {80, 32, 40, 16, 36, 0x4, 0x9, 1, "VOLTAR", FONT_SHORT},
    {0, 48, 40, 16, 52, 0x4, 0x9, 1, "OK", FONT_SHORT},
    {40, 48, 40, 16, 52, 0x4, 0x9, 1, "TROCAR", FONT_SHORT},
    {80, 48, 40, 16, 52, 0x4, 0x9, 1, "BUSCAR", FONT_SHORT},
};

/* graphics/pokedex/interface.4bpp, the list's sprites: 32x16 ones (4 tiles
 * wide) and the 64x32 SEEN and OWN (8 tiles wide), on a clear background:
 * SEARCH in the narrow font, the rest in the small one. NATIONAL becomes
 * NACIONAL by its T (columns 9-12) redrawn as a C: its letters are kerned
 * by hand, and the font's are too wide to fit at that spacing. */
static void NationalToNacional(unsigned char *sprite)
{
    static const char *const sC[] = {".##", "#..", "#..", "#..", "#..", "#..", ".##"};
    int x, y;

    for (y = 4; y <= 11; y++)
        for (x = 9; x <= 12; x++)
            SetSheetPixel(sprite, x, y, 0);
    for (y = 0; y < 7; y++)
        for (x = 0; x < 3; x++)
            if (sC[y][x] == '#')
            {
                int dx, dy;
                for (dy = 0; dy <= 1; dy++)
                    for (dx = 0; dx <= 1; dx++)
                        if ((dx || dy) && SheetPixel(sprite, 9 + x + dx, 4 + y + dy) == 0)
                            SetSheetPixel(sprite, 9 + x + dx, 4 + y + dy, 0xF);
            }
    for (y = 0; y < 7; y++)
        for (x = 0; x < 3; x++)
            if (sC[y][x] == '#')
                SetSheetPixel(sprite, 9 + x, 4 + y, 0x1);
}

/* MENU, HOENN, SELECT and START stay. */
static const struct
{
    unsigned short tile;
    unsigned char tilesWide;
    struct GameLabel label;
} sPokedexListSprites[] = {
    {40, 4, {0, 0, 32, 16, 3, 0x1, 0xF, 0, "BUSCAR", FONT_NARROW}},
    {64, 8, {6, 6, 52, 8, 6, 0x1, 0xF, 1, "VISTOS", FONT_SMALL}},
    {96, 8, {5, 6, 53, 8, 6, 0x1, 0xF, 1, "CAPTURADOS", FONT_SMALL}},
};

/* graphics/pokenav/options/options.4bpp: each option a 128x16 strip of four
 * 32x16 sprites (32 tiles), in the normal font after the strip's square.
 * PARTY's PKMN glyph goes with it. */
static const struct GameLabel sPokenavOptionLabels[] = {
    {16, 2, 112, 14, 4, 0x1, 0x2, 0, "MAPA DE HOENN", 0},
    {16, 2, 112, 14, 4, 0x1, 0x2, 0, "CONDIÇÃO", 0},
    {16, 2, 112, 14, 4, 0x1, 0x2, 0, "CHAMADAS", 0},
    {16, 2, 112, 14, 4, 0x1, 0x2, 0, "FITAS", 0},
    {16, 2, 112, 14, 4, 0x1, 0x2, 0, "DESLIGAR", 0},
    {16, 0, 112, 16, 4, 0x1, 0x2, 0, "EQUIPE", 0},
    {16, 2, 112, 14, 4, 0x1, 0x2, 0, "BUSCAR", 0},
    {8, 2, 120, 14, 4, 0x1, 0x2, 0, "ESTILO", 0},
    {8, 2, 120, 14, 4, 0x1, 0x2, 0, "BELEZA", 0},
    {8, 2, 120, 14, 4, 0x1, 0x2, 0, "FOFURA", 0},
    {8, 2, 120, 14, 4, 0x1, 0x2, 0, "ESPERTEZA", 0},
    {8, 2, 120, 14, 4, 0x1, 0x2, 0, "FORÇA", 0},
    {16, 2, 112, 14, 4, 0x1, 0x2, 0, "VOLTAR", 0},
};

/* A row of sprites (each spriteW x spriteH tiles, one after another in the
 * sheet) to a grid of tiles side by side, and back. */
static void SpritesToGrid(unsigned char *grid, const unsigned char *sprites, int spriteW, int spriteH, int count,
                          int toGrid)
{
    int r, c;

    for (r = 0; r < spriteH; r++)
        for (c = 0; c < spriteW * count; c++)
        {
            unsigned char *g = grid + (r * spriteW * count + c) * 32;
            unsigned char *t = (unsigned char *)sprites
                             + ((c / spriteW) * spriteW * spriteH + r * spriteW + c % spriteW) * 32;
            if (toGrid)
                memcpy(g, t, 32);
            else
                memcpy(t, g, 32);
        }
}

/* graphics/pokenav/left_headers: the main menus' headers, two 64x32 sprites
 * (a 128x32 grid), and the submenus', four 32x16 ones (a 128x16 grid), both
 * centred in the normal font; HOENN MAP and its FULL VIEW and ZOOM VIEW are
 * three separate 64x32 sprites, 56 pixels wide (MAPA: MAPA DE HOENN does not
 * fit, and the menu's option already says it). */
static const struct
{
    const char *file;
    struct GameLabel label;
} sPokenavHeaders[] = {
    {"left_headers/main_menu.4bpp", {0, 5, 86, 13, 7, 0x1, 0x2, 1, "MENU PRINCIPAL", 0}},
    {"left_headers/condition.4bpp", {0, 5, 86, 13, 7, 0x1, 0x2, 1, "CONDIÇÃO", 0}},
    {"left_headers/match_call.4bpp", {0, 5, 86, 13, 7, 0x1, 0x2, 1, "CHAMADAS", 0}},
    {"left_headers/ribbons.4bpp", {0, 5, 86, 13, 7, 0x1, 0x2, 1, "FITAS", 0}},
    {"left_headers/beauty.4bpp", {0, 2, 62, 12, 4, 0x1, 0x2, 1, "BELEZA", 0}},
    {"left_headers/cool.4bpp", {0, 2, 62, 12, 4, 0x1, 0x2, 1, "ESTILO", 0}},
    {"left_headers/cute.4bpp", {0, 2, 62, 12, 4, 0x1, 0x2, 1, "FOFURA", 0}},
    {"left_headers/smart.4bpp", {0, 2, 62, 12, 4, 0x1, 0x2, 1, "ESPERTEZA", 0}},
    {"left_headers/tough.4bpp", {0, 2, 62, 12, 4, 0x1, 0x2, 1, "FORÇA", 0}},
    {"left_headers/party.4bpp", {0, 0, 62, 16, 4, 0x1, 0x2, 1, "EQUIPE", 0}},
    {"left_headers/search.4bpp", {0, 2, 62, 12, 4, 0x1, 0x2, 1, "BUSCAR", 0}},
};

/* graphics/pokenav/region_map/city_zoom_text.4bpp: the zoomed map's key,
 * five strips of 96x8 (12 tiles each) that three 32x8 sprites slide
 * through, each a coloured square and the name in the small font, one
 * colour and no shadow. */
static const struct GameLabel sCityZoomKey[] = {
    {14, 0, 82, 8, 1, 0x3, NO_SHADOW, 0, "CENTRO POKéMON", FONT_SMALL},
    {14, 0, 82, 8, 1, 0x5, NO_SHADOW, 0, "POKé MART", FONT_SMALL},
    {14, 0, 82, 8, 1, 0xF, NO_SHADOW, 0, "GINÁSIO POKéMON", FONT_SMALL},
    {14, 0, 82, 8, 1, 0x2, NO_SHADOW, 0, "TENDA DE BATALHA", FONT_SMALL},
    {14, 0, 82, 8, 1, 0x4, NO_SHADOW, 0, "CONCURSO POKéMON", FONT_SMALL},
};

/* graphics/pokenav/condition/cancel.4bpp (32x16, 4 tiles wide): CANCEL in
 * letters 5 pixels high that no font of the game matches, in colour F on 2
 * (x 4-22, rows 5-9). VOLTAR does not fit in 18 pixels: SAIR, drawn here. */
static void DrawConditionCancel(unsigned char *tiles)
{
    static const char *const sSair[] = {
        "##.###.#.##.", "#..#.#.#.#.#", "##.###.#.##.", ".#.#.#.#.#.#", "##.#.#.#.#.#",
    };
    int x, y;

    for (y = 5; y <= 9; y++)
        for (x = 4; x <= 22; x++)
            SetSheetPixel(tiles, x, y, 0x2);
    for (y = 0; y < 5; y++)
        for (x = 0; x < 12; x++)
            if (sSair[y][x] == '#')
                SetSheetPixel(tiles, 7 + x, 5 + y, 0xF);
}

/*
 * graphics/pokenav/condition/graph.4bpp (16 tiles to a row): the condition
 * graph's five names, letters seven rows high in colour 1 with an outline of
 * 4 (F at its outer corners), over the panel (3), the coloured circles, 24
 * pixels wide, and the pentagon's edge. The English ones go first, what is
 * under them drawn again; ESTILO, BELEZA, FOFURA, ESPERTEZA and FORCA take
 * their places. The screen that gives a POKeBLOCK has a copy of the sheet
 * (graphics/pokeblock/use_screen/graph.4bpp), with the same graph.
 */
static void DrawConditionGraphNames(unsigned char *tiles)
{
    /* The English names with their outlines, and the circle each touches:
     * its first column, first row and colour. */
    static const struct
    {
        unsigned char x0, y0, x1, y1, circleX, circleY, colour;
    } sEnglish[] = {
        {55, 1, 81, 9, 56, 4, 0x6},      /* COOL */
        {89, 24, 122, 32, 88, 30, 0xE},  /* BEAUTY */
        {83, 84, 109, 92, 76, 69, 0xC},  /* CUTE */
        {19, 84, 51, 92, 35, 69, 0xA},   /* SMART */
        {12, 24, 43, 32, 23, 31, 0x8},   /* TOUGH */
    };
    /* The circles' inset, a row each, from the top or the bottom to the middle. */
    static const unsigned char sInset[12] = {9, 7, 5, 4, 3, 2, 2, 1, 1, 0, 0, 0};
    /* The pentagon's edge under BEAUTY's and TOUGH's ends. */
    static const unsigned char sEdge[][3] = {
        {90, 31, 0x5}, {91, 31, 0x2}, {90, 32, 0x5}, {91, 32, 0x5}, {92, 32, 0x2},
        {43, 31, 0x2}, {43, 32, 0x5}, {42, 32, 0x2},
    };
    static const struct
    {
        unsigned char x, y, rows;
        const char *art[9];
    } sNames[] = {
        {53, 2, 7, {  /* ESTILO */
            "####..###..#####.###.#.....###.",
            "#....#...#...#....#..#....#...#",
            "#....#.......#....#..#....#...#",
            "###...###....#....#..#....#...#",
            "#........#...#....#..#....#...#",
            "#....#...#...#....#..#....#...#",
            "####..###....#...###.####..###.",
        }},
        {91, 25, 7, {  /* BELEZA */
            "####..####.#....####.####..###.",
            "#...#.#....#....#.......#.#...#",
            "#...#.#....#....#......#..#...#",
            "####..###..#....###...#...#####",
            "#...#.#....#....#....#....#...#",
            "#...#.#....#....#....#....#...#",
            "####..####.####.####.####.#...#",
        }},
        {80, 85, 7, {  /* FOFURA */
            "####..###..####.#...#.####...###.",
            "#....#...#.#....#...#.#...#.#...#",
            "#....#...#.#....#...#.#...#.#...#",
            "###..#...#.###..#...#.####..#####",
            "#....#...#.#....#...#.#...#.#...#",
            "#....#...#.#....#...#.#...#.#...#",
            "#.....###..#.....###..#...#.#...#",
        }},
        {14, 85, 7, {  /* ESPERTEZA */
            "####..###..####..####.####..#####.####.####..###.",
            "#....#...#.#...#.#....#...#...#...#.......#.#...#",
            "#....#.....#...#.#....#...#...#...#......#..#...#",
            "###...###..####..###..####....#...###...#...#####",
            "#........#.#.....#....#...#...#...#....#....#...#",
            "#....#...#.#.....#....#...#...#...#....#....#...#",
            "####..###..#.....####.#...#...#...####.####.#...#",
        }},
        {15, 25, 9, {  /* FORÇA */
            "####..###..####...###...###.",
            "#....#...#.#...#.#...#.#...#",
            "#....#...#.#...#.#.....#...#",
            "###..#...#.####..#.....#####",
            "#....#...#.#...#.#.....#...#",
            "#....#...#.#...#.#...#.#...#",
            "#.....###..#...#..###..#...#",
            "...................#........",
            "..................##........",
        }},
    };
    unsigned i;
    int x, y, dx, dy;

    for (i = 0; i < sizeof(sEnglish) / sizeof(sEnglish[0]); i++)
        for (y = sEnglish[i].y0; y <= sEnglish[i].y1; y++)
            for (x = sEnglish[i].x0; x <= sEnglish[i].x1; x++)
            {
                unsigned v = SheetPixel(tiles, x, y);
                int row = y - sEnglish[i].circleY, column = x - sEnglish[i].circleX;

                if (v != 0x1 && v != 0x4 && v != 0xF)
                    continue;
                if (row > 11)
                    row = 23 - row;
                SetSheetPixel(tiles, x, y, row >= 0 && column >= sInset[row] && column <= 23 - sInset[row]
                                               ? sEnglish[i].colour : 0x3);
            }
    for (i = 0; i < sizeof(sEdge) / sizeof(sEdge[0]); i++)
        SetSheetPixel(tiles, sEdge[i][0], sEdge[i][1], sEdge[i][2]);
    for (i = 0; i < sizeof(sNames) / sizeof(sNames[0]); i++)
    {
        int rows = sNames[i].rows, w = (int)strlen(sNames[i].art[0]);

#define CN_INK(c, r) ((r) >= 0 && (r) < rows && (c) >= 0 && (c) < w && sNames[i].art[r][c] == '#')
        for (y = -1; y <= rows; y++)
            for (x = -1; x <= w; x++)
            {
                int beside = CN_INK(x - 1, y) || CN_INK(x + 1, y) || CN_INK(x, y - 1) || CN_INK(x, y + 1);
                int corner = 0;

                for (dy = -1; dy <= 1; dy += 2)
                    for (dx = -1; dx <= 1; dx += 2)
                        corner |= CN_INK(x + dx, y + dy);
                if (CN_INK(x, y) || beside || corner)
                    SetSheetPixel(tiles, sNames[i].x + x, sNames[i].y + y,
                                  CN_INK(x, y) ? 0x1 : beside ? 0x4 : 0xF);
            }
#undef CN_INK
    }
}

/* graphics/pokeblock/use_screen/condition.4bpp: the tab of the screen that
 * gives a POKeBLOCK, CONDITION on two 64x32 sprites side by side (a grid 16
 * tiles wide), ink 1 and shadow 2 on 8, x 16-69, rows 7-16. */
static const struct GameLabel sPokeblockConditionLabel = {12, 3, 62, 16, 7, 0x1, 0x2, 1, "CONDIÇÃO", 0};

/* graphics/pokeblock/menu.4bpp (8 tiles to a row): the POKéBLOCK case's FEEL,
 * ink 9 and shadow B on 3, in the 5 tiles left of the number. */
static const struct GameLabel sPokeblockFeelLabel = {15, 27, 33, 12, 28, 0x9, 0xB, 0, "MACIEZ", 0};

static const struct GameLabel sHoennMapHeaders[] = {
    {1, 5, 54, 13, 7, 0x1, 0x2, 1, "MAPA", 0},
    {1, 5, 54, 13, 7, 0x1, 0x2, 1, "VISÃO GERAL", 0},
    {1, 5, 54, 13, 7, 0x1, 0x2, 1, "AMPLIADO", 0},
};

/*
 * The title screen's logo (graphics/title_screen/emerald_version.8bpp, two
 * 64x32 sprites of 8bpp tiles, one byte a pixel), whole: one hex digit a
 * pixel, an index into the English logo's palette (0 is clear). ESMERALDA is
 * the Spanish game's EDICIÓN ESMERALDA logo's, as it draws it; VERSÃO stands
 * where EDICIÓN does, in its style (E and O are EDICIÓN's, R and A
 * ESMERALDA's at its size, V and S the English logo's), with a tilde in its
 * accent's place. Unlike the rest of this file, these are a game's pixels.
 * tools/logo_ptbr.py writes this table into a PNG, as a preview.
 */
#define LOGO_W 128
#define LOGO_H 32

static const char sLogo[LOGO_H][LOGO_W + 1] = {
    "00000000000000000000000000000000000000000000000000000000000000444444400000000000000000000000000000000000000000000000000000000000",
    "000000000000000000000000000000000000000000000000000000000000044ff44f400000000000000000000000000000000000000000000000000000000000",
    "00000000000000000000000000000000000000000000000000000000000004f44ff4400000000000000000000000000000000000000000000000000000000000",
    "00000000000000000000000000000074444444444444444444444444444444444444444444444000000000000000000000000000000000000000000000000000",
    "0000000000000000000000000000007d74443d444dd44433333d4444daaa4444a1d44443ff344400000000000000000000000000000000044400000000000000",
    "000000000000000000000000000000743a4df343fffa44ffffffd441f3334444fff4443ff3ff4400000000000000000000000000000000000044040000000000",
    "00000000000000000000000000000004af4dfa4ff31444ff3d3fa44ffa44444afff144f344af1400000000000000000000000000000000000000400000000000",
    "000000000000000000000000000000041fa1f443ff3a44fff3f3d443ff33444ffdf344f3441f1400000000000000000000000000000000000000000000000000",
    "0000000000000000000000000000000473ff344aff31443ffff14444d1ff34af31f3443f3aff4400000000000000000000000000000000000000000000000000",
    "0000000000000000000000000000000074ff3441ff1a443f31ffd44a11ffa4ffffffd44ffff14400000000000000000000000000000000000000000000000000",
    "0000000000000000000000000000000074afa441ffffd433a4a334d3fffa44ffd43fa444dd444400000000000000000000000000000000000000000000000000",
    "0000000000000000000000000000000004441d4444444444444444444444444444444444444dd400000000000000000000000000000000000000000000000000",
    "000000000000000000000000000000004444444e4eedd1aae4a33333a1440004d1dde40044444440000000000000000000000000000000000000000000000000",
    "000000000000000000000000044444444ed13deeefffffffd4ffffffff3e404efffffe404eadde40004444000000000000000000000000000000000000000000",
    "00000000000000000000000047edd1e443fff344efffff3fd4ffff3ffff1404afffff1404dfff3400777e7444000000000000000000000000000000000000000",
    "0000000000000000044444474effffa44fffffe4effffdee443fff4dfffa44effffff34441fff1400eaffa1d7440000000000000000000000000000000000000",
    "000000000000000444d1a3144efffffeefffff144ffff3ffd4ffffa3fff144afff1fffee4afffd400effffff3d44000000000000000000000000000000000000",
    "0000000000444444eaffff344efffff1dffffff443ffffffd43fffffff144efffaefff1443fffd4047ffffffffa4400044444000000000000000000000000000",
    "000000044447deee3fff33144effffffaff3fffd43fffadde43ffffff3e441fffadfffa44ffffe4041fff3affff1400471de4440000000000000000000000000",
    "00000444ed3ff14dfff1eee44efffafffffdfffa4afffa11143fff1fff34effffffffffeefff34744afff14dfff344441fffad44000000000000000000000000",
    "00004edafffffa41fffffffa4efff1affff4afffeafffffffe3fffeafffaaffffffffffdeffff1dee3fffe44ffff47e1fffffa44000000000000000000000000",
    "0000443ffffade4dffffffffaefff1efff341fffd1ffffff3ea3334e33a333ffd441fffa1fffffffdffff44dfff344dffffff344000000000000000000000000",
    "0000441fff3d1fe413f33fff3efff14aff14ef3adedde777774447777744444e4444d1a1affffff31ffff33ffffa4effffaff344000000000000000000000000",
    "000004efffffff144ee4dfffaefffa4e3ae44444444444444444444444444444400444444eed1a3aaffffffffffe43fff11ff374000000000000000000000000",
    "00000443fffffae4ef33ffffee3ade44444444444400000000000000000000000000000444444744ed1afffff3e43ffffe1fff74000000000000000000000000",
    "0000004dffffeea1efffff3e4444444444000000000000000000000000000000000000000000044444444edde44affffffffff74000000000000000000000000",
    "0000004effffffffd33a1d444440000000000000000000000000000000000000000000000000000000044444e4eafff33fffffe4000000000000000000000000",
    "00000044affffff3e4444444000000000000000000000000000000000000000000000000000000000000000044444d144d3fffe4000000000000000000000000",
    "00000004dfff31e444440000000000000000000000000000000000000000000000000000000000000000000000044444741fffd4000000000000000000000000",
    "00000004e31e444400000000000000000000000000000000000000000000000000000000000000000000000000000000444e13d4000000000000000000000000",
    "00000004444440000000000000000000000000000000000000000000000000000000000000000000000000000000000000444444000000000000000000000000",
    "00000000774000000000000000000000000000000000000000000000000000000000000000000000000000000000000000004470000000000000000000000000",
};

static void DrawLogo(unsigned char *data)
{
    int x, y;

    for (y = 0; y < LOGO_H; y++)
        for (x = 0; x < LOGO_W; x++)
        {
            char c = sLogo[y][x];
            data[((x / 64) * 32 + (y / 8) * 8 + (x % 64) / 8) * 64 + (y % 8) * 8 + x % 8]
                = (unsigned char)(c <= '9' ? c - '0' : c - 'a' + 10);
        }
}

/*
 * The contest results' title (graphics/contest/results_screen/tiles.4bpp,
 * 16 tiles to a row): the rank and the category, each 40x16, and CONTEST,
 * 48x16, put first by the game's code (LoadContestResultsTitleBarTilemaps):
 * CONCURSO, the category, the rank. In a tall
 * narrow font of 2-pixel strokes that no font of the game matches, drawn
 * here: ink 1, its shadow 9 to the right and below, on 8. The four ranks
 * share the tiles of RANK, after the rank's own: those become NÍVEL and the
 * rank tilemaps put them first (TransformContestRankTilemap). 'i' stands
 * for Í and 'c' for Ç.
 */
static const struct
{
    char ch;
    const char *rows[11];
} sTitleGlyphs[] = {
    {'A', {".###.", "##.##", "##.##", "##.##", "##.##", "#####", "#####", "##.##", "##.##", "##.##", "##.##"}},
    {'B', {"####.", "##.##", "##.##", "##.##", "####.", "####.", "##.##", "##.##", "##.##", "##.##", "####."}},
    {'C', {".####", "##...", "##...", "##...", "##...", "##...", "##...", "##...", "##...", "##...", ".####"}},
    {'E', {"#####", "##...", "##...", "##...", "####.", "####.", "##...", "##...", "##...", "##...", "#####"}},
    {'F', {"#####", "##...", "##...", "##...", "####.", "####.", "##...", "##...", "##...", "##...", "##..."}},
    {'H', {"##.##", "##.##", "##.##", "##.##", "##.##", "#####", "#####", "##.##", "##.##", "##.##", "##.##"}},
    {'I', {"##", "##", "##", "##", "##", "##", "##", "##", "##", "##", "##"}},
    {'L', {"##..", "##..", "##..", "##..", "##..", "##..", "##..", "##..", "##..", "##..", "####"}},
    {'M', {"##...##", "###.###", "#######", "##.#.##", "##.#.##", "##.#.##", "##...##", "##...##", "##...##", "##...##", "##...##"}},
    {'N', {"##..##", "###.##", "###.##", "######", "######", "##.###", "##.###", "##..##", "##..##", "##..##", "##..##"}},
    {'O', {".###.", "##.##", "##.##", "##.##", "##.##", "##.##", "##.##", "##.##", "##.##", "##.##", ".###."}},
    {'P', {"####.", "##.##", "##.##", "##.##", "##.##", "####.", "##...", "##...", "##...", "##...", "##..."}},
    {'R', {"####.", "##.##", "##.##", "##.##", "####.", "####.", "##.##", "##.##", "##.##", "##.##", "##.##"}},
    {'S', {".####", "##...", "##...", "##...", ".###.", "...##", "...##", "...##", "...##", "...##", "####."}},
    {'T', {"######", "..##..", "..##..", "..##..", "..##..", "..##..", "..##..", "..##..", "..##..", "..##..", "..##.."}},
    {'U', {"##.##", "##.##", "##.##", "##.##", "##.##", "##.##", "##.##", "##.##", "##.##", "##.##", ".###."}},
    {'V', {"##.##", "##.##", "##.##", "##.##", "##.##", "##.##", "##.##", "##.##", ".###.", ".###.", "..#.."}},
    {'Z', {"#####", "...##", "...##", "..##.", "..##.", ".##..", ".##..", "##...", "##...", "##...", "#####"}},
    {'.', {"..", "..", "..", "..", "..", "..", "..", "..", "..", "##", "##"}},
};

static const char *TitleGlyph(char ch, int row, int *width)
{
    char base = ch == 'i' ? 'I' : ch == 'c' ? 'C' : ch;
    unsigned i;

    for (i = 0; i < sizeof(sTitleGlyphs) / sizeof(sTitleGlyphs[0]); i++)
        if (sTitleGlyphs[i].ch == base)
        {
            *width = (int)strlen(sTitleGlyphs[i].rows[0]);
            return sTitleGlyphs[i].rows[row];
        }
    *width = 0;
    return NULL;
}

static void DrawContestTitle(unsigned char *tiles, int x0, int y0, int room, const char *text)
{
    unsigned char ink[16][48];
    int width = -1, x, y, w;
    const char *p;

    for (p = text; *p; p++)
    {
        TitleGlyph(*p, 0, &w);
        width += w + 1;
    }
    memset(ink, 0, sizeof(ink));
    x = (room - width) / 2;
    for (p = text; *p; p++)
    {
        int r, c;
        for (r = 0; r < 11; r++)
        {
            const char *row = TitleGlyph(*p, r, &w);
            for (c = 0; row != NULL && c < w; c++)
                if (row[c] == '#' && x + c >= 0 && x + c < room)
                    ink[r + 2][x + c] = 1;
        }
        if (*p == 'i') /* the acute, two rows above */
        {
            if (x + 2 < room) ink[0][x + 2] = 1;
            if (x + 1 < room) ink[1][x + 1] = 1;
        }
        if (*p == 'c' && x + 2 < room) /* the cedilla, below */
            ink[13][x + 2] = 1;
        x += w + 1;
    }
    for (y = 0; y < 16; y++)
        for (x = 0; x < room; x++)
            SetSheetPixel(tiles, x0 + x, y0 + y, ink[y][x] ? 0x1 : 0x8);
    for (y = 0; y < 16; y++)
        for (x = 0; x < room; x++)
        {
            int dx, dy;
            if (!ink[y][x])
                continue;
            for (dy = 0; dy <= 1; dy++)
                for (dx = 0; dx <= 1; dx++)
                    if ((dx || dy) && x + dx < room && y + dy < 16 && SheetPixel(tiles, x0 + x + dx, y0 + y + dy) == 0x8)
                        SetSheetPixel(tiles, x0 + x + dx, y0 + y + dy, 0x9);
        }
}

static const struct
{
    unsigned char x, y;
    const char *text;
} sContestTitles[] = {
    {88, 48, "NiVEL"},  /* RANK, tiles 107-111 */
    {0, 16, "NORMAL"},  /* tiles 32-36 */
    {40, 16, "SUPER"},  /* 37-41 */
    {80, 16, "HIPER"},  /* 42-46 */
    {80, 0, "MESTRE"},  /* 10-14 */
    {0, 96, "ESTILO"},  /* COOL, 192-196 */
    {40, 96, "BELEZA"}, /* 197-201 */
    {80, 96, "FOFURA"}, /* 202-206 */
    {0, 112, "ESPERT."}, /* SMART, 224-228 */
    {40, 112, "FORcA"}, /* TOUGH, 229-233 */
    {80, 112, "CONCURSO"}, /* CONTEST, 234-239, 48 wide */
};

/* A rank's title tilemap, 10x2: its own five tiles, then RANK's. */
static void TransformContestRankTilemap(unsigned char *map)
{
    int r, c;

    for (r = 0; r < 2; r++)
        for (c = 0; c < 5; c++)
        {
            unsigned char *a = map + (r * 10 + c) * 2, *b = map + (r * 10 + c + 5) * 2, t0 = a[0], t1 = a[1];
            a[0] = b[0];
            a[1] = b[1];
            b[0] = t0;
            b[1] = t1;
        }
}

static int EndsWith(const char *path, const char *suffix)
{
    size_t n = strlen(path), m = strlen(suffix);
    return n >= m && strcmp(path + n - m, suffix) == 0;
}

void Port_TransformAsset(const char *path, unsigned char *data, unsigned size)
{
    unsigned i;

    /* The two contest sheets come below, for what follows their labels. */
    if (!EndsWith(path, "contest/interface.4bpp") && !EndsWith(path, "contest/nextturn.4bpp"))
        DrawHandLabels(path, data, size);
    if (EndsWith(path, "interface/menu_info.4bpp") && size >= 128 * 128 / 2)
    {
        for (i = 0; i < sizeof(sTypeNames) / sizeof(sTypeNames[0]); i++)
            DrawTypeName(data, sTypeNames[i].tile, sTypeNames[i].name);
        for (i = 0; i < sizeof(sLabels) / sizeof(sLabels[0]); i++)
            DrawLabel(data, sLabels[i].tile, sLabels[i].name);
    }
    else if (EndsWith(path, "summary_screen/tiles.4bpp") && size >= 128 * 120 / 2)
    {
        for (i = 0; i < sizeof(sSummaryTitles) / sizeof(sSummaryTitles[0]); i++)
            DrawSummaryTitle(data, sSummaryTitles[i].tile, sSummaryTitles[i].tiles * 8, sSummaryTitles[i].name);
    }
    else if (EndsWith(path, "title_screen/press_start.4bpp") && size >= 21 * 32)
    {
        DrawPressStart(data);
    }
    else if (EndsWith(path, "title_screen/emerald_version.8bpp") && size >= LOGO_W * LOGO_H)
    {
        DrawLogo(data);
    }
    else if (EndsWith(path, "contest/results_screen/tiles.4bpp") && size >= 256 * 32)
    {
        for (i = 0; i < sizeof(sContestTitles) / sizeof(sContestTitles[0]); i++)
            DrawContestTitle(data, sContestTitles[i].x, sContestTitles[i].y,
                             sContestTitles[i].x == 80 && sContestTitles[i].y == 112 ? 48 : 40, sContestTitles[i].text);
    }
    else if ((EndsWith(path, "results_screen/title_normal.bin") || EndsWith(path, "results_screen/title_super.bin")
           || EndsWith(path, "results_screen/title_hyper.bin") || EndsWith(path, "results_screen/title_master.bin"))
          && size >= 10 * 2 * 2)
    {
        TransformContestRankTilemap(data);
    }
    else if (EndsWith(path, "pokedex/menu.4bpp") && size >= 128 * 128 / 2)
    {
        for (i = 0; i < sizeof(sPokedexMenuLabels) / sizeof(sPokedexMenuLabels[0]); i++)
            DrawGameLabel(data, &sPokedexMenuLabels[i]);
    }
    else if (EndsWith(path, "pokedex/search_menu.4bpp") && size >= 128 * 64 / 2)
    {
        for (i = 0; i < sizeof(sPokedexSearchLabels) / sizeof(sPokedexSearchLabels[0]); i++)
            DrawGameLabel(data, &sPokedexSearchLabels[i]);
    }
    else if (EndsWith(path, "pokedex/interface.4bpp") && size >= 200 * 32)
    {
        for (i = 0; i < sizeof(sPokedexListSprites) / sizeof(sPokedexListSprites[0]); i++)
        {
            sTilesWide = sPokedexListSprites[i].tilesWide;
            DrawGameLabel(data + sPokedexListSprites[i].tile * 32, &sPokedexListSprites[i].label);
        }
        sTilesWide = 4;
        NationalToNacional(data + 168 * 32);
        sTilesWide = SHEET_TILES_WIDE;
    }
    else if (EndsWith(path, "pokenav/options/options.4bpp")
          && size >= sizeof(sPokenavOptionLabels) / sizeof(sPokenavOptionLabels[0]) * 32 * 32)
    {
        unsigned char grid[32 * 32];
        for (i = 0; i < sizeof(sPokenavOptionLabels) / sizeof(sPokenavOptionLabels[0]); i++)
        {
            SpritesToGrid(grid, data + i * 32 * 32, 4, 2, 4, 1);
            DrawGameLabel(grid, &sPokenavOptionLabels[i]);
            SpritesToGrid(grid, data + i * 32 * 32, 4, 2, 4, 0);
        }
    }
    else if (EndsWith(path, "pokenav/condition/cancel.4bpp") && size >= 8 * 32)
    {
        sTilesWide = 4;
        DrawConditionCancel(data);
        sTilesWide = SHEET_TILES_WIDE;
    }
    else if ((EndsWith(path, "pokenav/condition/graph.4bpp") || EndsWith(path, "use_screen/graph.4bpp"))
          && size >= 192 * 32)
    {
        DrawConditionGraphNames(data);
    }
    else if (EndsWith(path, "use_screen/condition.4bpp") && size >= 2 * 32 * 32)
    {
        unsigned char grid[64 * 32];
        SpritesToGrid(grid, data, 8, 4, 2, 1);
        DrawGameLabel(grid, &sPokeblockConditionLabel);
        SpritesToGrid(grid, data, 8, 4, 2, 0);
    }
    else if (EndsWith(path, "region_map/city_zoom_text.4bpp") && size >= 5 * 12 * 32)
    {
        sTilesWide = 12;
        for (i = 0; i < 5; i++)
            DrawGameLabel(data + i * 12 * 32, &sCityZoomKey[i]);
        sTilesWide = SHEET_TILES_WIDE;
    }
    else if (EndsWith(path, "left_headers/hoenn_map.4bpp") && size >= 3 * 32 * 32)
    {
        sTilesWide = 8;
        for (i = 0; i < 3; i++)
            DrawGameLabel(data + i * 32 * 32, &sHoennMapHeaders[i]);
        sTilesWide = SHEET_TILES_WIDE;
    }
    else if (strstr(path, "pokenav/left_headers/") != NULL)
    {
        unsigned char grid[64 * 32];
        for (i = 0; i < sizeof(sPokenavHeaders) / sizeof(sPokenavHeaders[0]); i++)
        {
            int main = sPokenavHeaders[i].label.capitals == 7;
            if (!EndsWith(path, sPokenavHeaders[i].file) || size < (main ? 64u : 32u) * 32)
                continue;
            /* Two 64x32 sprites, or four 32x16 ones: either way a grid 16 tiles wide. */
            SpritesToGrid(grid, data, main ? 8 : 4, main ? 4 : 2, main ? 2 : 4, 1);
            DrawGameLabel(grid, &sPokenavHeaders[i].label);
            SpritesToGrid(grid, data, main ? 8 : 4, main ? 4 : 2, main ? 2 : 4, 0);
        }
    }
    else if (EndsWith(path, "__gHealthboxElementsGfxTable.bin") && size >= (HEALTHBOX_PILLS_TILE + 15) * 32)
    {
        sTilesWide = HPBAR_TILES;
        DrawHpLabel(data);
        sTilesWide = 3;
        for (i = 0; i < 5; i++)
            DrawStatusIconIn(data + HEALTHBOX_PILLS_TILE * 32, (int)i * 8, 20, 2, sStatusNames[i]);
        sTilesWide = SHEET_TILES_WIDE;
    }
    else if (EndsWith(path, "bag/hm.4bpp") && size >= 4 * 32)
    {
        sTilesWide = 2;
        DrawBagHmTag(data);
        sTilesWide = SHEET_TILES_WIDE;
    }
    else if (EndsWith(path, "bag/check_berry.4bpp") && size >= (FLAVOURS_TILE + FLAVOURS_TILES) * 32)
    {
        sTilesWide = FLAVOURS_TILES;
        DrawBerryFlavours(data + FLAVOURS_TILE * 32);
        sTilesWide = SHEET_TILES_WIDE;
    }
    else if (EndsWith(path, "roulette/credit.4bpp") && size >= 32 * 32)
    {
        sTilesWide = 8;
        DrawRouletteCredit(data);
        sTilesWide = SHEET_TILES_WIDE;
    }
    else if (EndsWith(path, "pokeblock/menu.4bpp") && size >= 40 * 32)
    {
        sTilesWide = 8;
        DrawGameLabel(data, &sPokeblockFeelLabel);
        sTilesWide = SHEET_TILES_WIDE;
    }
    else if (EndsWith(path, "use_screen/updown.4bpp") && size >= 16 * 32)
    {
        sTilesWide = 4;
        DrawPokeblockUpDown(data);
        sTilesWide = SHEET_TILES_WIDE;
    }
    else if (EndsWith(path, "berry_blender/start.4bpp") && size >= 32 * 32)
    {
        sTilesWide = 8;
        DrawBlenderStart(data);
        sTilesWide = SHEET_TILES_WIDE;
    }
    else if (EndsWith(path, "naming_screen/back_button.4bpp") && size >= 15 * 32)
    {
        sTilesWide = 5;
        DrawNamingBackButton(data);
        sTilesWide = SHEET_TILES_WIDE;
    }
    else if (EndsWith(path, "frontier_pass/bg.4bpp") && size >= 0xFF * 32)
        DrawFrontierPassWords(data);
    else if (EndsWith(path, "frontier_pass/map_screen.4bpp") && size >= 0x42 * 32)
        DrawFrontierMapTitle(data);
    else if (EndsWith(path, "union_room_chat/background.4bpp") && size >= 0x26 * 32)
        DrawChatButtons(data);
    else if (EndsWith(path, "contest/interface.4bpp") && strstr(path, "japanese") == NULL && size >= 96 * 32)
    {
        /* FORCA's cedilla, over the category's shadow. */
        DrawHandLabels(path, data, size);
        FillSheetBox(data, 104, 76, 105, 76, 0xD);
        SetSheetPixel(data, 104, 77, 0xD);
    }
    else if (EndsWith(path, "contest/nextturn.4bpp") && size >= 8 * 32)
    {
        sTilesWide = 8;
        DrawHandLabels(path, data, size);
        sTilesWide = 8;
        SetSheetPixel(data, 14, 1, 0xF); /* the O's accent */
        sTilesWide = SHEET_TILES_WIDE;
    }
    else if (EndsWith(path, "shop/money.4bpp") && size >= 8 * 32)
    {
        sTilesWide = 4;
        DrawMoneyLabel(data);
        sTilesWide = SHEET_TILES_WIDE;
    }
    else if (EndsWith(path, "party_menu/bg.4bpp") && size >= 62 * 32)
    {
        sTilesWide = 8;
        DrawPartyHpLabels(data);
        sTilesWide = SHEET_TILES_WIDE;
    }
    else if (EndsWith(path, "trainer_card/tiles.4bpp") && strstr(path, "frlg") == NULL && size >= 160 * 32)
    {
        /* The title's letters have pixels of 8 at their corners: the strip all D. */
        FillSheetBox(data, 0, 67, 87, 76, 0xD);
        for (i = 0; i < sizeof(sTrainerCardLabels) / sizeof(sTrainerCardLabels[0]); i++)
            DrawGameLabel(data, &sTrainerCardLabels[i]);
    }
    else if (EndsWith(path, "pokemon_storage/menu.4bpp") && size >= 142 * 32)
    {
        unsigned char grid[2 * 9 * 32];
        for (i = 0; i < sizeof(sStorageStrips) / sizeof(sStorageStrips[0]); i++)
        {
            StripToGrid(grid, data, (int)i, 1);
            sTilesWide = sStorageStrips[i].count;
            if (i < sizeof(sStorageLabels) / sizeof(sStorageLabels[0]))
                DrawGameLabel(grid, &sStorageLabels[i]);
            else
                DrawStorageDataTitle(grid);
            sTilesWide = SHEET_TILES_WIDE;
            StripToGrid(grid, data, (int)i, 0);
        }
    }
    else if (EndsWith(path, "pokedex/area_unknown.4bpp") && size >= 3 * 16 * 32)
    {
        unsigned char grid[3 * 16 * 32];
        SpritesToGrid(grid, data, 4, 4, 3, 1);
        sTilesWide = 12;
        DrawGameLabel(grid, &sAreaUnknownLabel);
        sTilesWide = SHEET_TILES_WIDE;
        SpritesToGrid(grid, data, 4, 4, 3, 0);
    }
    else if (EndsWith(path, "interface/status_icons.4bpp") && size >= 7 * 4 * 32)
    {
        sTilesWide = 4;
        for (i = 0; i < sizeof(sStatusNames) / sizeof(sStatusNames[0]); i++)
            if (sStatusNames[i] != NULL)
                DrawStatusIcon(data, (int)i * 8, sStatusNames[i]);
        sTilesWide = SHEET_TILES_WIDE;
    }
    else if (EndsWith(path, "types/move_types.4bpp") && size >= sizeof(sSummaryTypeNames) / sizeof(sSummaryTypeNames[0]) * 256)
    {
        sTilesWide = 4;
        for (i = 0; i < sizeof(sSummaryTypeNames) / sizeof(sSummaryTypeNames[0]); i++)
            if (sSummaryTypeNames[i] != NULL)
                /* Rows 3-12 cleared, the letter on rows 4-10. */
                DrawTypeNameAt(data + i * 256, 0, 0, 3, 13, 4, sSummaryTypeNames[i]);
        sTilesWide = SHEET_TILES_WIDE;
    }
}

#else

void Port_TransformAsset(const char *path, unsigned char *data, unsigned size)
{
    (void)path;
    (void)data;
    (void)size;
}

#endif
