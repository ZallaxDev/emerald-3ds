/*
 * The Pokédex on the top screen, game side (3ds_dex_top.h): which Pokémon
 * the device's window shows, and its front picture and battle terrain from
 * the game's own data.
 *
 * The Pokémon is the one on the info page (and its area, cry and size
 * pages), else the one under the list's cursor once it has been seen
 * (pokedex.c, patch 0058); or the one just caught, while its page is up
 * over the battle, on that battle's own terrain. While the list scrolls, or for a moment after the
 * Pokédex names none (a page turning), the window keeps what it shows rather
 * than blinking and decoding every Pokémon scrolled past.
 *
 * The picture moves as the Pokémon does when it comes into a battle (in the
 * Pokédex and on the page of a mon just caught; the bottom screen's picture
 * stays still, as on the GBA): the
 * game's own animation of the species (pokemon_animation.c) is played on a
 * sprite of the game's that is never on the screen (the puppet), a moment
 * after the Pokémon is shown and every few seconds after; the puppet's
 * place, matrix and blinking are handed to the native side each frame
 * (CtrDexTop_Pose), which draws the picture, or its planes, so.
 */
#include <string.h>

#include "global.h"
#include "main.h"
#include "data.h"
#include "pokemon.h"
#include "graphics.h"
#include "overworld.h"
#include "sprite.h"
#include "wild_encounter.h"
#include "constants/battle.h"
#include "constants/characters.h"
#include "constants/map_groups.h"
#include "constants/map_types.h"
#include "constants/species.h"
#include "constants/wild_encounter.h"

#include "port_platform.h"
#include "3ds_video.h"
#include "3ds_dex_top.h"

/* pokedex.c */
bool8 CtrPokedex_IsOpen(void);
u16 CtrPokedex_InfoDexNum(void);
bool8 CtrPokedex_ListScrolling(void);
bool8 CtrPokedex_IsCaughtMonPage(void);
u16 CtrPokedex_CaughtDexNum(void);
/* battle.h: the battle's terrain. */
extern u8 gBattleEnvironment;

/* Frames the window keeps its Pokémon after the Pokédex names none while it
 * is still open: a page turning, the cursor on one not yet seen. */
#define HOLD_FRAMES 60
#define FRAME_BYTES (CTR_DEX_TOP_DIM * CTR_DEX_TOP_DIM / 2)

static bool8 sOpen;
static u16 sShown;
static u8 sHold;
/* The terrain whose backdrop the native side holds whole, or -1: only nine,
 * so a new Pokémon on the same one sends nothing again. */
static s16 sBackdropTerrain = -1;

/* A species' front picture as 64x64 RGBA5551 frames (rows top to bottom,
 * 0 = transparent): the first two of its frames (Castform has four). */
static unsigned DecodePicture(u16 species, u16 *out)
{
    static u8 tiles[4 * FRAME_BYTES];
    static u16 pal[16];
    unsigned frames;
    u32 size = Port_UnlzAsset(gMonFrontPicTable[species].data, tiles, sizeof(tiles));

    if (size < FRAME_BYTES || Port_UnlzAsset(gMonPaletteTable[species].data, pal, sizeof(pal)) != sizeof(pal))
        return 0;
    frames = size >= 2 * FRAME_BYTES ? 2 : 1;
    for (unsigned f = 0; f < frames; ++f)
        for (unsigned y = 0; y < CTR_DEX_TOP_DIM; ++y)
            for (unsigned x = 0; x < CTR_DEX_TOP_DIM; ++x)
            {
                unsigned tile = (y / 8) * 8 + x / 8;
                u8 v = (tiles[f * FRAME_BYTES + tile * 32 + (y & 7) * 4 + (x & 7) / 2] >> ((x & 1) * 4)) & 15;

                out[(f * CTR_DEX_TOP_DIM + y) * CTR_DEX_TOP_DIM + x] = v ? CtrVideo_RGBA5551(pal[v]) : 0;
            }
    return frames;
}

/* A species' name in ASCII capitals, from the game's own character set
 * (the window's font has letters, digits, '.' and '-'). */
static void AsciiName(u16 species, char *out, unsigned size)
{
    const u8 *s = gSpeciesNames[species];
    unsigned n = 0;

    while (*s != EOS && n + 1 < size)
    {
        u8 c = *s++;

        if (c >= CHAR_A && c < CHAR_A + 26) out[n++] = 'A' + (c - CHAR_A);
        else if (c >= CHAR_a && c < CHAR_a + 26) out[n++] = 'A' + (c - CHAR_a);
        else if (c >= CHAR_0 && c < CHAR_0 + 10) out[n++] = '0' + (c - CHAR_0);
        else if (c == CHAR_PERIOD) out[n++] = '.';
        else if (c == CHAR_HYPHEN) out[n++] = '-';
        else if (c == CHAR_SPACE) out[n++] = ' ';
    }
    out[n] = 0;
}

/*
 * The backdrop: the battle terrain the species is met in. Its first place in
 * the wild encounter tables decides - tall grass (a cave's if the map is
 * underground), water (the sea's on an ocean route, else a pond's), rock
 * smash a mountain's - and a species never met wild takes one by its type.
 * The terrain's tiles, tilemap and palettes (the game's own, as the battle
 * loads them into palettes 2..4) are decoded into 256x128 pixels, row by
 * row, for the native side.
 */
struct Terrain
{
    const u32 *tiles, *tilemap, *palette;
};

static const struct Terrain sTerrains[] =
{
    [BATTLE_ENVIRONMENT_GRASS] = {gBattleEnvironmentTiles_TallGrass, gBattleEnvironmentTilemap_TallGrass, gBattleEnvironmentPalette_TallGrass},
    [BATTLE_ENVIRONMENT_LONG_GRASS] = {gBattleEnvironmentTiles_LongGrass, gBattleEnvironmentTilemap_LongGrass, gBattleEnvironmentPalette_LongGrass},
    [BATTLE_ENVIRONMENT_SAND] = {gBattleEnvironmentTiles_Sand, gBattleEnvironmentTilemap_Sand, gBattleEnvironmentPalette_Sand},
    [BATTLE_ENVIRONMENT_UNDERWATER] = {gBattleEnvironmentTiles_Underwater, gBattleEnvironmentTilemap_Underwater, gBattleEnvironmentPalette_Underwater},
    [BATTLE_ENVIRONMENT_WATER] = {gBattleEnvironmentTiles_Water, gBattleEnvironmentTilemap_Water, gBattleEnvironmentPalette_Water},
    [BATTLE_ENVIRONMENT_POND] = {gBattleEnvironmentTiles_PondWater, gBattleEnvironmentTilemap_PondWater, gBattleEnvironmentPalette_PondWater},
    [BATTLE_ENVIRONMENT_MOUNTAIN] = {gBattleEnvironmentTiles_Rock, gBattleEnvironmentTilemap_Rock, gBattleEnvironmentPalette_Rock},
    [BATTLE_ENVIRONMENT_CAVE] = {gBattleEnvironmentTiles_Cave, gBattleEnvironmentTilemap_Cave, gBattleEnvironmentPalette_Cave},
    [BATTLE_ENVIRONMENT_BUILDING] = {gBattleEnvironmentTiles_Building, gBattleEnvironmentTilemap_Building, gBattleEnvironmentPalette_Building},
};

static bool8 InTable(const struct WildPokemonInfo *info, unsigned count, u16 species)
{
    if (info == NULL) return FALSE;
    for (unsigned i = 0; i < count; ++i)
        if (info->wildPokemon[i].species == species) return TRUE;
    return FALSE;
}

static u8 TerrainOf(u16 species)
{
    for (unsigned i = 0; gWildMonHeaders[i].mapGroup != MAP_GROUP(MAP_UNDEFINED); ++i)
    {
        const struct WildPokemonHeader *h = &gWildMonHeaders[i];
        const struct MapHeader *map = Overworld_GetMapHeaderByGroupAndId(h->mapGroup, h->mapNum);
        u8 type = map ? map->mapType : MAP_TYPE_ROUTE;

        if (InTable(h->landMonsInfo, LAND_WILD_COUNT, species))
            return type == MAP_TYPE_UNDERGROUND ? BATTLE_ENVIRONMENT_CAVE : BATTLE_ENVIRONMENT_GRASS;
        if (InTable(h->waterMonsInfo, WATER_WILD_COUNT, species) || InTable(h->fishingMonsInfo, FISH_WILD_COUNT, species))
            return type == MAP_TYPE_OCEAN_ROUTE ? BATTLE_ENVIRONMENT_WATER
                 : type == MAP_TYPE_UNDERWATER ? BATTLE_ENVIRONMENT_UNDERWATER : BATTLE_ENVIRONMENT_POND;
        if (InTable(h->rockSmashMonsInfo, ROCK_WILD_COUNT, species))
            return BATTLE_ENVIRONMENT_MOUNTAIN;
    }
    switch (gSpeciesInfo[species].types[0])
    {
    case TYPE_WATER: return BATTLE_ENVIRONMENT_WATER;
    case TYPE_ROCK: case TYPE_GROUND: case TYPE_STEEL: case TYPE_DARK: return BATTLE_ENVIRONMENT_CAVE;
    case TYPE_FIRE: case TYPE_DRAGON: return BATTLE_ENVIRONMENT_MOUNTAIN;
    case TYPE_PSYCHIC: case TYPE_GHOST: return BATTLE_ENVIRONMENT_BUILDING;
    default: return BATTLE_ENVIRONMENT_GRASS;
    }
}

static void Backdrop(u16 species, bool8 battle)
{
    static u8 tiles[8192];
    /* The battle background is 512 pixels wide: two screen blocks side by
     * side, the left one first; its left 256 columns are the picture. */
    static u16 map[2 * 32 * 32];
    static u16 pal[3 * 16];
    static u16 row[CTR_DEX_TOP_BACKDROP_W];
    /* The battle the mon was just caught in: its own terrain, where the
     * dex has one of them. */
    u8 terrain = battle && gBattleEnvironment < ARRAY_COUNT(sTerrains) && sTerrains[gBattleEnvironment].tiles
               ? gBattleEnvironment : TerrainOf(species);
    const struct Terrain *t = &sTerrains[terrain];

    if (terrain == sBackdropTerrain && CtrDexTop_BackdropComplete())
        return;
    sBackdropTerrain = -1;
    CtrDexTop_BackdropBegin();
    if (Port_UnlzAsset(t->tiles, tiles, sizeof(tiles)) == 0 || Port_UnlzAsset(t->tilemap, map, sizeof(map)) == 0
        || Port_UnlzAsset(t->palette, pal, sizeof(pal)) < sizeof(pal))
        return;
    for (unsigned y = 0; y < CTR_DEX_TOP_BACKDROP_H; ++y)
    {
        for (unsigned x = 0; x < CTR_DEX_TOP_BACKDROP_W; ++x)
        {
            u16 entry = map[(y / 8) * 32 + x / 8];
            unsigned tile = entry & 0x3ff, palette = entry >> 12;
            unsigned tx = (entry & 0x400) ? 7 - (x & 7) : (x & 7), ty = (entry & 0x800) ? 7 - (y & 7) : (y & 7);
            u8 v = tile < 256 ? (tiles[tile * 32 + ty * 4 + tx / 2] >> ((tx & 1) * 4)) & 15 : 0;
            u16 colour = palette >= 2 && palette < 5 ? pal[(palette - 2) * 16 + v] : pal[0];

            row[x] = CtrVideo_RGBA5551(colour);
        }
        CtrDexTop_BackdropRow(y, row);
    }
    sBackdropTerrain = terrain;
}

/* ── The puppet ────────────────────────────────────────────────────── */

/* Where the puppet stands: past the GBA screen's right edge, double-size
 * box and all, so that nothing of it is ever drawn. */
#define PUPPET_X 400
#define PUPPET_Y 80
/* Frames a Pokémon is shown before it first moves, between two movements,
 * and that a movement shows the second frame of the picture for. */
#define MOVE_FIRST 40
#define MOVE_PERIOD 300
#define MOVE_SECOND_FRAMES 20

static u8 sPuppet = MAX_SPRITES;
static u16 sMoveRest, sMoveSince = 0xffff;

/* The puppet is the game's to take away (every screen resets the sprites):
 * it is ours only while it still stands where it was put. */
static struct Sprite *Puppet(void)
{
    struct Sprite *sprite;

    if (sPuppet >= MAX_SPRITES) return NULL;
    sprite = &gSprites[sPuppet];
    if (!sprite->inUse || sprite->template != &gDummySpriteTemplate || sprite->x != PUPPET_X || sprite->y != PUPPET_Y)
    {
        sPuppet = MAX_SPRITES;
        return NULL;
    }
    return sprite;
}

static void PuppetRest(struct Sprite *sprite)
{
    /* A movement cut short: its task ends when it finds the sprite idle. */
    sprite->callback = SpriteCallbackDummy;
    sprite->x2 = sprite->y2 = 0;
    sprite->invisible = FALSE;
    sprite->oam.affineMode = ST_OAM_AFFINE_NORMAL;
    gOamMatrices[sprite->oam.matrixNum].a = gOamMatrices[sprite->oam.matrixNum].d = 0x100;
    gOamMatrices[sprite->oam.matrixNum].b = gOamMatrices[sprite->oam.matrixNum].c = 0;
}

static struct Sprite *PuppetMake(void)
{
    struct Sprite *sprite = Puppet();
    u8 id, matrix;

    if (sprite != NULL) return sprite;
    id = CreateInvisibleSprite(SpriteCallbackDummy);
    if (id >= MAX_SPRITES) return NULL;
    matrix = AllocOamMatrix();
    if (matrix == 0xFF)
    {
        DestroySprite(&gSprites[id]);
        return NULL;
    }
    sprite = &gSprites[id];
    sprite->x = PUPPET_X;
    sprite->y = PUPPET_Y;
    sprite->oam.shape = SPRITE_SHAPE(64x64);
    sprite->oam.size = SPRITE_SIZE(64x64);
    sprite->oam.paletteNum = 15;
    sprite->oam.matrixNum = matrix;
    sprite->animEnded = sprite->animPaused = TRUE;
    sPuppet = id;
    PuppetRest(sprite);
    return sprite;
}

/* Once a frame with a Pokémon in the window: its movement started when it
 * is due, and the puppet's pose handed over. */
static void Move(u16 national)
{
    struct Sprite *sprite = Puppet();
    u16 species = NationalPokedexNumToSpecies(national);

    if (sMoveRest < 0xffff) ++sMoveRest;
    if (sMoveSince < 0xffff) ++sMoveSince;
    /* The puppet has no picture to animate: the movements that end by
     * waiting for the picture's own frames (WaitAnimEnd) find them done. */
    if (sprite != NULL) sprite->animEnded = sprite->animPaused = TRUE;
    if (species != SPECIES_NONE && species < NUM_SPECIES
     && (sMoveRest == MOVE_FIRST || (sMoveRest > MOVE_FIRST && (sMoveRest - MOVE_FIRST) % MOVE_PERIOD == 0))
     && (sprite == NULL || sprite->callback == SpriteCallbackDummy) && (sprite = PuppetMake()) != NULL)
    {
        /* The entrance without its cry (the cry page has that). */
        DoMonFrontSpriteAnimation(sprite, species, TRUE, 0);
        sMoveSince = 0;
    }
    if (sprite == NULL)
    {
        CtrDexTop_Pose(0, 0, 1.0f, 0.0f, 0.0f, 1.0f, FALSE, FALSE);
        return;
    }
    {
        const struct OamMatrix *m = &gOamMatrices[sprite->oam.matrixNum];
        bool8 affine = sprite->oam.affineMode != ST_OAM_AFFINE_OFF;

        CtrDexTop_Pose(sprite->x2, sprite->y2, affine ? m->a / 256.0f : 1.0f, affine ? m->b / 256.0f : 0.0f,
                       affine ? m->c / 256.0f : 0.0f, affine ? m->d / 256.0f : 1.0f, sprite->invisible,
                       sMoveSince < MOVE_SECOND_FRAMES);
    }
}

static void Show(u16 national, bool8 battle)
{
    struct Sprite *puppet = Puppet();

    /* Another Pokémon: at rest until its own first movement. */
    if (puppet != NULL) PuppetRest(puppet);
    sMoveRest = 0;
    sMoveSince = 0xffff;

    static u16 picture[CTR_DEX_TOP_FRAMES][CTR_DEX_TOP_DIM * CTR_DEX_TOP_DIM];
    char name[CTR_DEX_TOP_NAME];
    u16 species = national ? NationalPokedexNumToSpecies(national) : SPECIES_NONE;
    unsigned frames = species != SPECIES_NONE ? DecodePicture(species, picture[0]) : 0;

    if (frames == 0)
    {
        CtrDexTop_Show(0, NULL, 0, NULL);
        return;
    }
    AsciiName(species, name, sizeof(name));
    CtrDexTop_Show(national, picture[0], frames, name);
    Backdrop(species, battle);
}

void CtrDexTopGame_Frame(void)
{
    u16 national;
    bool8 caught = CtrPokedex_IsCaughtMonPage();

    if (!CtrPokedex_IsOpen() && !caught)
    {
        if (sOpen)
        {
            struct Sprite *puppet = Puppet();

            if (puppet != NULL)
            {
                PuppetRest(puppet);
                FreeOamMatrix(puppet->oam.matrixNum);
                DestroySprite(puppet);
            }
            sPuppet = MAX_SPRITES;
            CtrDexTop_Hide();
        }
        sOpen = FALSE;
        sShown = sHold = 0;
        sBackdropTerrain = -1;
        return;
    }
    /* The page of a mon just caught: that mon, nothing to hold. */
    if (caught)
    {
        national = CtrPokedex_CaughtDexNum();
        if (!sOpen || national != sShown)
        {
            sOpen = TRUE;
            sShown = national;
            sHold = 0;
            Show(national, TRUE);
        }
        if (sShown != 0) Move(sShown);
        return;
    }
    national = CtrPokedex_InfoDexNum();
    if (sOpen && sShown != 0)
    {
        /* Scrolling: what is shown waits for the list to settle. A page
         * turning: it stays a moment rather than blinking off. */
        if (CtrPokedex_ListScrolling())
            national = sShown;
        else if (national == 0 && sHold < HOLD_FRAMES)
        {
            national = sShown;
            ++sHold;
        }
        else if (national != 0)
            sHold = 0;
    }
    if (!sOpen || national != sShown)
    {
        sOpen = TRUE;
        sShown = national;
        Show(national, FALSE);
    }
    if (sShown != 0) Move(sShown);
}
