#ifndef CTR_MOVE_BG_H
#define CTR_MOVE_BG_H

/*
 * A move's background (gBattleAnimBackgroundTable, battle_anim.c LoadMoveBg)
 * carried over the whole BG3 map the 3DS shows (3DS only).
 *
 * The 3DS shows BG3 past the GBA's 240x160: the whole 64x32 map the battle
 * gives it, as it wraps. A move's background fills only part of that map -
 * 32 columns, and 20 rows for the psychic, Solar Beam and impact ones - so
 * the rest still held the battle scenery's entries, drawn with the move's
 * tiles and palette (#51). CtrMoveBg_Extend carries the move's own art over
 * that rest, on the map as the game decompressed it:
 * - sideways, a pattern by its period (the smallest column period that holds
 *   over all the rows the GBA shows, dividing the map's 64 columns), any
 *   other picture by the 32 columns it wraps in;
 * - downwards, a background made to wrap (Psychic, Ghost, the speed lines)
 *   by its vertical period; a picture - no vertical period, and rows below
 *   the GBA's screen left empty (Ice, Thunder, Aurora, Guillotine, the
 *   impacts) - by its last row carried on, so a gradient or dither at its
 *   foot goes on below it.
 * It returns what the renderer needs to draw such a picture
 * (3ds_video.c, BattlePicture): 0 for a background that is not one, else
 * CTR_MOVE_BG_PICTURE with its column period in tiles (0: none). A picture
 * with a period is drawn 1:1 with its top on the screen's top edge and the
 * map carrying it on round it; one without is magnified to the screen.
 *
 * Shared by battle_anim.c (patches/pokeemerald), the renderer and the host
 * test (tests/move_bg_test.c), so the three agree.
 */
#define CTR_MOVE_BG_PICTURE 0x100u
#define CTR_MOVE_BG_PERIOD_MASK 0xffu

/* Whether the map's first `rows` rows repeat after dx columns and dy rows,
 * judged over the 30 columns the GBA shows (columns 30 and 31 are often
 * empty). */
static inline int CtrMoveBg_Repeats(const unsigned short *map, unsigned rows, unsigned dx, unsigned dy)
{
    unsigned x, y;

    for (y = dy; y < rows; y++)
        for (x = dx; x < 30; x++)
            if (map[y * 32 + x] != map[(y - dy) * 32 + x - dx])
                return 0;
    return 1;
}

/* Row y of a map with `rows` rows decompressed: empty past them or all 0. */
static inline int CtrMoveBg_RowEmpty(const unsigned short *map, unsigned rows, unsigned y)
{
    unsigned x;

    if (y >= rows) return 1;
    for (x = 0; x < 32; x++)
        if (map[y * 32 + x] != 0)
            return 0;
    return 1;
}

/* The map at BG3's screenblock, `size` bytes of it decompressed (32
 * columns a row; 4096 bytes is a 64x32 map, which fills BG3 already). */
static inline unsigned CtrMoveBg_Extend(unsigned short *map, unsigned size)
{
    unsigned rows = size / 64, shown = rows < 20 ? rows : 20;
    unsigned periodX = 0, periodY = 0, p, x, y;
    int picture = 0;

    if (rows == 0 || rows > 32)
        return 0;
    for (p = 1; p < 30 && periodX == 0; p++)
        if (64 % p == 0 && CtrMoveBg_Repeats(map, shown, p, 0))
            periodX = p;
    for (p = 1; p < shown && periodY == 0; p++)
        if (32 % p == 0 && CtrMoveBg_Repeats(map, shown, 0, p))
            periodY = p;
    for (y = shown; y < 32; y++)
    {
        unsigned from;

        if (!CtrMoveBg_RowEmpty(map, rows, y))
            continue;
        if (periodY != 0)
            from = y % periodY;
        else
        {
            /* The row above, itself carried on already: the picture's last. */
            from = y - 1;
            picture = 1;
        }
        for (x = 0; x < 32; x++)
            map[y * 32 + x] = map[from * 32 + x];
    }
    for (y = 0; y < 32; y++)
        for (x = periodX != 0 ? 30 : 32; x < 64; x++)
            map[(x / 32) * 1024 + y * 32 + x % 32] = map[y * 32 + (periodX != 0 ? x % periodX : x % 32)];
    return picture ? CTR_MOVE_BG_PICTURE | periodX : 0;
}

#endif
