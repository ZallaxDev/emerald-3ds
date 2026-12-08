/* Cosmetic exchanges at the idle action menu. Use a private random
 * sequence so the timing never consumes the battle RNG. */
#include "global.h"
#include "main.h"
#include "pokemon.h"
#include "battle.h"
#include "battle_anim.h"
#include "sound.h"
#include "sprite.h"
#include "util.h"
#include "constants/battle.h"
#include "constants/species.h"
#include "3ds_platform.h"
#include "3ds_log.h"
#include "3ds_battle_taunt.h"

#ifdef CTR_BATTLE_TAUNT

enum { TAUNT_OFF, TAUNT_FOE, TAUNT_YOURS, TAUNT_BOTH };

static u32 sSeed = 0x3d5u;

static u32 Next(void)
{
    sSeed = sSeed * 1103515245u + 12345u + (u32)CtrPlatform_FrameCount();
    return sSeed >> 16;
}

/* Whether a battler stands there as itself, doing nothing. */
static bool8 CanTaunt(u8 battler)
{
    const struct Sprite *sprite;
    u16 species = gBattleMons[battler].species;


    if (gAbsentBattlerFlags & gBitTable[battler]) return FALSE;
    if (gBattleMons[battler].hp == 0 || species == SPECIES_NONE || species >= NUM_SPECIES) return FALSE;
    if (gStatuses3[battler] & STATUS3_SEMI_INVULNERABLE) return FALSE;
    if (gBattleSpritesDataPtr == NULL) return FALSE;
    /* A Substitute's doll or another species' picture is not its own. */
    if (gBattleSpritesDataPtr->battlerData[battler].behindSubstitute
     || gBattleSpritesDataPtr->battlerData[battler].transformSpecies != SPECIES_NONE)
        return FALSE;
    if (gBattlerSpriteIds[battler] >= MAX_SPRITES) return FALSE;
    sprite = &gSprites[gBattlerSpriteIds[battler]];
    return sprite->inUse && !sprite->invisible && sprite->callback == SpriteCallbackDummy;
}

/* One eligible battler per side, including in doubles. Back animations
 * read the party slot through sprite->data[0], so validate it first. */
static u8 PickIdle(u8 side)
{
    u8 first = Next() % MAX_BATTLERS_COUNT;
    for (u8 i = 0; i < MAX_BATTLERS_COUNT; ++i)
    {
        u8 b = (first + i) % MAX_BATTLERS_COUNT;
        if (b >= gBattlersCount || GetBattlerSide(b) != side || !CanTaunt(b)) continue;
        if (side == B_SIDE_PLAYER && (gSprites[gBattlerSpriteIds[b]].data[0] != b
            || gBattlerPartyIndexes[b] >= PARTY_SIZE)) continue;
        return b;
    }
    return MAX_BATTLERS_COUNT;
}

static void React(u8 b)
{
    struct Sprite *sprite = &gSprites[gBattlerSpriteIds[b]];
    u16 species = gBattleMons[b].species;
    bool8 cry = CtrSettings_GetInt("battle_taunt_cry", 1) != 0;
    if (GetBattlerSide(b) == B_SIDE_PLAYER)
    {
        BattleAnimateBackSprite(sprite, species);
        if (cry) PlayCry_Normal(species, -25);
    }
    else
    {
        if (!cry && HasTwoFramesAnimation(species)) StartSpriteAnim(sprite, 1);
        DoMonFrontSpriteAnimation(sprite, species, !cry, 1);
    }
}

void CtrBattleTaunt_Waiting(void)
{
    static u64 last, due, answer, expires;
    static int previous = -1;
    static u8 reply = MAX_BATTLERS_COUNT;
    static u16 species;
    u64 now = CtrPlatform_FrameCount();
    int mode = CtrSettings_GetInt("battle_taunt", TAUNT_FOE);
    bool8 reset = previous != mode || now - last > 1 || gMain.heldKeys || gMain.newKeys;
    previous = mode;
    last = now;
    if (reset || mode < TAUNT_FOE || mode > TAUNT_BOTH || (gHitMarker & HITMARKER_NO_ANIMATIONS))
    {
        reply = MAX_BATTLERS_COUNT;
        due = 0;
        return;
    }
    if (!due) due = now + 300 + Next() % 301;
    if (now < (reply == MAX_BATTLERS_COUNT ? due : answer)) return;
    if (reply != MAX_BATTLERS_COUNT)
    {
        /* A long cry may delay the answer briefly. Never queue another answer. */
        u8 b = reply;
        if (now <= expires && IsCryPlaying()) return;
        reply = MAX_BATTLERS_COUNT;
        if (now <= expires && b < gBattlersCount && gBattleMons[b].species == species && CanTaunt(b)
            && (GetBattlerSide(b) != B_SIDE_PLAYER || (gSprites[gBattlerSpriteIds[b]].data[0] == b
                && gBattlerPartyIndexes[b] < PARTY_SIZE)))
            React(b);
        return;
    }
    due = now + 300 + Next() % 301;
    if (!IsCryPlaying())
    {
        u8 side = mode == TAUNT_BOTH ? ((Next() & 1) ? B_SIDE_PLAYER : B_SIDE_OPPONENT)
                                     : (mode == TAUNT_YOURS ? B_SIDE_PLAYER : B_SIDE_OPPONENT);
        u8 lead = PickIdle(side);
        if (lead == MAX_BATTLERS_COUNT) return;
        if (mode == TAUNT_BOTH)
        {
            reply = PickIdle(side == B_SIDE_PLAYER ? B_SIDE_OPPONENT : B_SIDE_PLAYER);
            if (reply == MAX_BATTLERS_COUNT) return;
            species = gBattleMons[reply].species;
            answer = now + 54 + Next() % 37; /* 0.9 to 1.5 seconds */
            expires = now + 150;
        }
        React(lead);
    }
}

#else

void CtrBattleTaunt_Waiting(void) {}

#endif
