/*
 * Host test for ctr_move_bg.h: how a move's background is carried over the
 * 64x32 BG3 map, and which ones are drawn as one picture (BattlePicture).
 * With a directory argument it also checks the decomp's own maps
 * (the .bin maps of graphics/battle_anims/backgrounds) against what the sweep of
 * gBattleAnimBackgroundTable found.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ctr_move_bg.h"

static int sFailures;

#define CHECK(cond, ...)                                     \
    do                                                       \
    {                                                        \
        if (!(cond))                                         \
        {                                                    \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);      \
            printf(__VA_ARGS__);                             \
            printf("\n");                                    \
            ++sFailures;                                     \
        }                                                    \
    } while (0)

/* The map entry at column c, row r of the 64x32 map (two screenblocks). */
static unsigned short At(const unsigned short *map, unsigned c, unsigned r)
{
    c &= 63;
    r &= 31;
    return map[(c / 32) * 1024 + r * 32 + c % 32];
}

/* A picture of `rows` rows whose columns repeat every `period` (0: none). */
static void MakePicture(unsigned short *map, unsigned rows, unsigned period)
{
    memset(map, 0, 2048 * sizeof(*map));
    for (unsigned r = 0; r < rows; ++r)
        for (unsigned c = 0; c < 32; ++c)
            map[r * 32 + c] = (unsigned short)(0x2000 + 1 + r * 32 + (period ? c % period : c));
}

static void TestPictureWithPeriod(void)
{
    static unsigned short map[2048];
    unsigned result;

    /* Ice: 20 rows, an 8-column period, rows 20-31 empty entries. */
    MakePicture(map, 20, 8);
    result = CtrMoveBg_Extend(map, 2048);
    CHECK(result == (CTR_MOVE_BG_PICTURE | 8), "ice-like: result %#x", result);
    /* Below the picture its last row, every row on. */
    for (unsigned r = 20; r < 32; ++r)
        for (unsigned c = 0; c < 64; ++c)
            CHECK(At(map, c, r) == At(map, c, 19), "row %u col %u not the last row", r, c);
    /* Sideways by the period, in both screenblocks, so the wrap is seamless. */
    for (unsigned r = 0; r < 32; ++r)
        for (unsigned c = 0; c < 64; ++c)
            CHECK(At(map, c, r) == At(map, c % 8, r), "row %u col %u off the period", r, c);
}

static void TestPictureShortMap(void)
{
    static unsigned short map[2048];
    unsigned result;

    /* The impacts: 20 rows decompressed (1280 bytes), no period; what the
     * scenery left past them does not count. */
    MakePicture(map, 32, 0);
    MakePicture(map, 20, 0);
    for (unsigned i = 20 * 32; i < 2048; ++i)
        map[i] = 0x1234;
    result = CtrMoveBg_Extend(map, 1280);
    CHECK(result == CTR_MOVE_BG_PICTURE, "impact-like: result %#x", result);
    for (unsigned c = 0; c < 32; ++c)
        CHECK(At(map, c, 31) == At(map, c, 19), "col %u: rows past the map not the last row", c);
    /* Without a period the 32 columns wrap. */
    for (unsigned c = 32; c < 64; ++c)
        CHECK(At(map, c, 5) == At(map, c - 32, 5), "col %u not wrapped by 32", c);
}

static void TestWrapMade(void)
{
    static unsigned short map[2048];
    unsigned result;

    /* Psychic: 20 rows, repeating every 4 rows and 4 columns: made to wrap. */
    memset(map, 0, sizeof(map));
    for (unsigned r = 0; r < 20; ++r)
        for (unsigned c = 0; c < 32; ++c)
            map[r * 32 + c] = (unsigned short)(0x2000 + 1 + (r % 4) * 4 + c % 4);
    result = CtrMoveBg_Extend(map, 1280);
    CHECK(result == 0, "psychic-like: result %#x", result);
    for (unsigned r = 20; r < 32; ++r)
        CHECK(At(map, 0, r) == At(map, 0, r % 4), "row %u not by the vertical period", r);

    /* A full 32-row map (Ghost, Drill, Cosmic): nothing empty, no picture. */
    MakePicture(map, 32, 16);
    CHECK(CtrMoveBg_Extend(map, 2048) == 0, "full map taken for a picture");

    /* A 64x32 map (Fissure) is left as it is. */
    MakePicture(map, 20, 0);
    CHECK(CtrMoveBg_Extend(map, 4096) == 0, "4096-byte map changed");
    CHECK(map[25 * 32] == 0, "4096-byte map changed");
}

static void TestArtPastTheScreen(void)
{
    static unsigned short map[2048];
    unsigned result;

    /* Aurora: art in row 20 too, then empty rows: the row is kept and the
     * rows after it carry it on. */
    MakePicture(map, 21, 16);
    result = CtrMoveBg_Extend(map, 2048);
    CHECK(result == (CTR_MOVE_BG_PICTURE | 16), "aurora-like: result %#x", result);
    CHECK(At(map, 3, 20) == 0x2000 + 1 + 20 * 32 + 3, "row 20 not kept");
    CHECK(At(map, 3, 31) == At(map, 3, 20), "row 31 not row 20");
}

/* The decomp's maps, by what the sweep found (ctr_move_bg.h). */
static void TestDecompMaps(const char *dir)
{
    static const struct
    {
        const char *name;
        unsigned expect;
    } kMaps[] = {
        {"ice", CTR_MOVE_BG_PICTURE | 8},
        {"thunder", CTR_MOVE_BG_PICTURE | 16},
        {"aurora", CTR_MOVE_BG_PICTURE | 16},
        {"guillotine_opponent", CTR_MOVE_BG_PICTURE},
        {"guillotine_player", CTR_MOVE_BG_PICTURE},
        {"guillotine_contests", CTR_MOVE_BG_PICTURE},
        {"impact_opponent", CTR_MOVE_BG_PICTURE},
        {"impact_player", CTR_MOVE_BG_PICTURE},
        {"impact_contests", CTR_MOVE_BG_PICTURE},
        /* Made to wrap, or filling the whole map. */
        {"psychic", 0},
        {"ghost", 0},
        {"highspeed_opponent", 0},
        {"highspeed_player", 0},
        {"drill", 0},
        {"drill_contests", 0},
        {"cosmic", 0},
        {"in_air", 0},
        {"fissure", 0},
        /* Its rows below are blank tiles, not empty entries: found from the
         * tiles by the renderer. */
        {"dark", 0},
    };

    for (unsigned i = 0; i < sizeof(kMaps) / sizeof(kMaps[0]); ++i)
    {
        static unsigned short map[2048];
        char path[1024];
        FILE *f;
        size_t bytes;
        unsigned result;

        snprintf(path, sizeof(path), "%s/%s.bin", dir, kMaps[i].name);
        f = fopen(path, "rb");
        CHECK(f != NULL, "cannot open %s", path);
        if (!f) continue;
        memset(map, 0, sizeof(map));
        bytes = fread(map, 1, sizeof(map), f);
        fclose(f);
        result = CtrMoveBg_Extend(map, (unsigned)bytes);
        CHECK(result == kMaps[i].expect, "%s: result %#x, expected %#x", kMaps[i].name, result, kMaps[i].expect);
    }
}

int main(int argc, char **argv)
{
    TestPictureWithPeriod();
    TestPictureShortMap();
    TestWrapMade();
    TestArtPastTheScreen();
    if (argc > 1) TestDecompMaps(argv[1]);
    if (sFailures)
    {
        printf("move_bg_test: %d failure(s)\n", sFailures);
        return 1;
    }
    printf("move_bg_test: ok%s\n", argc > 1 ? " (with the decomp's maps)" : "");
    return 0;
}
