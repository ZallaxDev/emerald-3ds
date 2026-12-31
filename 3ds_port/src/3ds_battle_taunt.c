/* Cosmetic life at the idle action menu, and a fainting Pokémon's last
 * frames. Use a private random sequence so the timing never consumes the
 * battle RNG.
 *
 * Every 2.5 to 3.5 seconds at an untouched action menu one Pokémon moves:
 * half the time its picture alone (its species' own two-frame animation, no
 * movement), a quarter of the time that and its entrance movement,
 * and a quarter of the time a taunt: its cry and full entrance, and with
 * BOTH the other side's answer. Who taunts first leans to the side that is
 * ahead (HP, level, typing, status).
 *
 * The waits are counted in real time, not in game frames: at a faster
 * battle speed (L and R) the game runs several frames per shown frame while
 * the cries keep their own pace, so frames would bring the animations two
 * or four times as often and the answer before the taunt's cry is over. */
#include "global.h"
#include "main.h"
#include "pokemon.h"
#include "battle.h"
#include "battle_anim.h"
#include "battle_main.h"
#include "sound.h"
#include "sprite.h"
#include "task.h"
#include "util.h"
#include "constants/battle.h"
#include "constants/species.h"
#include "3ds_platform.h"
#include "3ds_log.h"
#include "3ds_battle_taunt.h"

#ifdef CTR_BATTLE_TAUNT

enum { TAUNT_OFF, TAUNT_FOE, TAUNT_YOURS, TAUNT_BOTH };
enum { ACT_FRAME, ACT_MOVE, ACT_TAUNT };

#define IDLE_MIN_MS 2500u
#define IDLE_SPREAD_MS 1001u

/* Longer than any species' movement, waits included, at any battle speed. */
#define ACT_LAST_FRAMES 900u

void CtrMonAnim_Stop(struct Sprite *sprite); /* pokemon_animation.c */

/* The movements started here: whose, and in which frame. */
static struct
{
    u64 start;
    u32 personality;
    bool8 on;
} sActing[MAX_BATTLERS_COUNT];

static u32 sSeed = 0x3d5u;

/* xorshift32, stirred with the frame count: an LCG's low bits, which the
 * rolls below take by a small modulus, repeat too soon. */
static u32 Next(void)
{
    sSeed ^= (u32)CtrPlatform_FrameCount();
    if (sSeed == 0) sSeed = 0x3d5u;
    sSeed ^= sSeed << 13;
    sSeed ^= sSeed >> 17;
    sSeed ^= sSeed << 5;
    return sSeed;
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

/* CanTaunt, and for the player's side the party slot the back animations
 * read through sprite->data[0]. */
static bool8 CanAct(u8 b)
{
    if (b >= gBattlersCount || !CanTaunt(b)) return FALSE;
    if (GetBattlerSide(b) == B_SIDE_PLAYER && (gSprites[gBattlerSpriteIds[b]].data[0] != b
        || gBattlerPartyIndexes[b] >= PARTY_SIZE)) return FALSE;
    return TRUE;
}

/* One eligible battler per side, including in doubles. */
static u8 PickIdle(u8 side)
{
    u8 first = Next() % MAX_BATTLERS_COUNT;
    for (u8 i = 0; i < MAX_BATTLERS_COUNT; ++i)
    {
        u8 b = (first + i) % MAX_BATTLERS_COUNT;
        if (b < gBattlersCount && GetBattlerSide(b) == side && CanAct(b)) return b;
    }
    return MAX_BATTLERS_COUNT;
}

/* A front picture with a second frame to show (Castform's, Deoxys', Spinda's
 * and Unown's other pictures are forms, not frames). Its sprite's animation 1
 * is its species' own (gMonFrontAnimsPtrTable): a few changes between the two
 * frames, ending on the first. */
static bool8 HasFrame(u8 b)
{
    return GetBattlerSide(b) == B_SIDE_OPPONENT && HasTwoFramesAnimation(gBattleMons[b].species);
}

static void Act(u8 b, u8 act)
{
    struct Sprite *sprite = &gSprites[gBattlerSpriteIds[b]];
    u16 species = gBattleMons[b].species;
    bool8 cry = act == ACT_TAUNT && CtrSettings_GetInt("battle_taunt_cry", 1) != 0;

    CtrLog_Write(CTR_LOG_GAME, "taunt: %s battler %u at %llu ms, frame %llu", act == ACT_FRAME ? "frame"
                 : act == ACT_MOVE ? "move" : "taunt", b, (unsigned long long)CtrPlatform_Milliseconds(),
                 (unsigned long long)CtrPlatform_FrameCount());
    if (act == ACT_FRAME)
    {
        if (HasFrame(b)) StartSpriteAnim(sprite, 1);
        return;
    }
    sActing[b].start = CtrPlatform_FrameCount();
    sActing[b].personality = gBattleMons[b].personality;
    sActing[b].on = TRUE;
    if (GetBattlerSide(b) == B_SIDE_PLAYER)
    {
        BattleAnimateBackSprite(sprite, species);
        if (cry) PlayCry_Normal(species, -25);
        return;
    }
    /* With its cry the game starts the frames itself. */
    if (!cry && HasFrame(b)) StartSpriteAnim(sprite, 1);
    DoMonFrontSpriteAnimation(sprite, species, !cry, 1);
}

void CtrBattleTaunt_Stop(void)
{
    for (u8 b = 0; b < MAX_BATTLERS_COUNT; ++b)
    {
        bool8 on = sActing[b].on;

        sActing[b].on = FALSE;
        /* One of a battle left behind says nothing of this one's Pokémon,
         * whose entrance is the game's. */
        if (on && b < gBattlersCount && gBattlerSpriteIds[b] < MAX_SPRITES
         && gBattleMons[b].personality == sActing[b].personality
         && CtrPlatform_FrameCount() - sActing[b].start < ACT_LAST_FRAMES)
            CtrMonAnim_Stop(&gSprites[gBattlerSpriteIds[b]]);
    }
}

/* How much each defending type lets an attacking type through, x10. */
static u32 Effect(u8 attack, u8 def1, u8 def2)
{
    u32 effect = 10;
    for (u32 i = 0; TYPE_EFFECT_ATK_TYPE(i) != TYPE_ENDTABLE; i += 3)
    {
        if (TYPE_EFFECT_ATK_TYPE(i) == TYPE_FORESIGHT) continue;
        if (TYPE_EFFECT_ATK_TYPE(i) != attack) continue;
        if (TYPE_EFFECT_DEF_TYPE(i) == def1)
            effect = effect * TYPE_EFFECT_MULTIPLIER(i) / 10;
        if (def2 != def1 && TYPE_EFFECT_DEF_TYPE(i) == def2)
            effect = effect * TYPE_EFFECT_MULTIPLIER(i) / 10;
    }
    return effect;
}

/* a's best type against d: 0 (no effect) to 40 (four times). */
static u32 BestEffect(u8 a, u8 d)
{
    u32 one = Effect(gBattleMons[a].types[0], gBattleMons[d].types[0], gBattleMons[d].types[1]);
    u32 two = Effect(gBattleMons[a].types[1], gBattleMons[d].types[0], gBattleMons[d].types[1]);
    return one > two ? one : two;
}

static s32 Clamp(s32 v, s32 lo, s32 hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

/* How far a is ahead of d, in points added to a coin toss's 50 (-35 to 35,
 * so either side may still start): the HP each has left, the levels, the
 * typing and a status condition. */
static s32 Ahead(u8 a, u8 d)
{
    s32 hpA = gBattleMons[a].maxHP ? gBattleMons[a].hp * 100 / gBattleMons[a].maxHP : 0;
    s32 hpD = gBattleMons[d].maxHP ? gBattleMons[d].hp * 100 / gBattleMons[d].maxHP : 0;
    s32 effA = (s32)BestEffect(a, d), effD = (s32)BestEffect(d, a);
    s32 score = (hpA - hpD) / 4                                              /* +-25 */
              + Clamp(((s32)gBattleMons[a].level - gBattleMons[d].level) * 2, -15, 15)
              + Clamp(effA - effD, -15, 15)                                   /* 2x vs 1x: 10 */
              + (gBattleMons[d].status1 ? 8 : 0) - (gBattleMons[a].status1 ? 8 : 0);
    return Clamp(score, -35, 35);
}

void CtrBattleTaunt_Waiting(void)
{
    static u64 last, due, answer, expires;
    static int previous = -1;
    static u8 reply = MAX_BATTLERS_COUNT;
    static u16 species;
    u64 frame = CtrPlatform_FrameCount(), now = CtrPlatform_Milliseconds();
    int mode = CtrSettings_GetInt("battle_taunt", TAUNT_FOE);
    bool8 reset = previous != mode || frame - last > 1 || gMain.heldKeys || gMain.newKeys;
    u8 act, side, lead;

    previous = mode;
    last = frame;
    /* A link battle's gBattleMons are the leader's alone: on the other consoles
     * they are what the battle before left there. */
    if ((gBattleTypeFlags & BATTLE_TYPE_LINK) && !(gBattleTypeFlags & BATTLE_TYPE_IS_MASTER)) reset = TRUE;
    if (reset || mode < TAUNT_FOE || mode > TAUNT_BOTH || (gHitMarker & HITMARKER_NO_ANIMATIONS))
    {
        reply = MAX_BATTLERS_COUNT;
        due = 0;
        return;
    }
    if (!due) due = now + IDLE_MIN_MS + Next() % IDLE_SPREAD_MS;
    if (now < (reply == MAX_BATTLERS_COUNT ? due : answer)) return;
    if (reply != MAX_BATTLERS_COUNT)
    {
        /* A long cry may delay the answer briefly. Never queue another answer. */
        u8 b = reply;
        if (now <= expires && IsCryPlaying()) return;
        reply = MAX_BATTLERS_COUNT;
        if (now <= expires && gBattleMons[b].species == species && CanAct(b))
            Act(b, ACT_TAUNT);
        return;
    }
    due = now + IDLE_MIN_MS + Next() % IDLE_SPREAD_MS;
    if (IsCryPlaying()) return;
    {
        u32 roll = Next() % 4;
        act = roll < 2 ? ACT_FRAME : roll == 2 ? ACT_MOVE : ACT_TAUNT;
    }
    if (mode != TAUNT_BOTH)
        side = mode == TAUNT_YOURS ? B_SIDE_PLAYER : B_SIDE_OPPONENT;
    else if (act != ACT_TAUNT)
        side = (Next() & 1) ? B_SIDE_PLAYER : B_SIDE_OPPONENT;
    else
    {
        /* The side that is ahead is the likelier to start. */
        u8 mine = PickIdle(B_SIDE_PLAYER), theirs = PickIdle(B_SIDE_OPPONENT);
        if (mine == MAX_BATTLERS_COUNT || theirs == MAX_BATTLERS_COUNT) return;
        side = (s32)(Next() % 100) < 50 + Ahead(mine, theirs) ? B_SIDE_PLAYER : B_SIDE_OPPONENT;
    }
    lead = PickIdle(side);
    /* The player's back picture has no second frame: with BOTH the foe takes
     * the turn, with YOURS it passes. */
    if (act == ACT_FRAME && mode == TAUNT_BOTH && (lead == MAX_BATTLERS_COUNT || !HasFrame(lead)))
        lead = PickIdle(B_SIDE_OPPONENT);
    if (lead == MAX_BATTLERS_COUNT || (act == ACT_FRAME && !HasFrame(lead))) return;
    if (act == ACT_TAUNT && mode == TAUNT_BOTH)
    {
        reply = PickIdle(side == B_SIDE_PLAYER ? B_SIDE_OPPONENT : B_SIDE_PLAYER);
        if (reply != MAX_BATTLERS_COUNT)
        {
            species = gBattleMons[reply].species;
            answer = now + 900 + Next() % 601; /* 0.9 to 1.5 seconds */
            expires = now + 2500;
        }
    }
    Act(lead, act);
}

/*
 * Fainting (OPTIONS' SLOW FAINT, settings.txt battle_slow_faint=): while the
 * fainting cry plays, before the Pokémon slides down, its front picture plays
 * its species' own frames three times slower, as fifth-generation battles
 * slow a fainting Pokémon's animation; the lead-in on the first frame left
 * out. No movement; the slide itself is the game's. Counted in game frames,
 * unlike the idle animations' waits: the game's wait for the fainting cry
 * shortens at a faster battle speed, and the frames shorten with it. Meanwhile the sprite takes this
 * file's two still frames as its animations, so the species' own does not
 * run over them; its table is given back at the end, or when the slide
 * begins (whose first step starts animation 0, the first frame, in both).
 */
#define FAINT_SLOW 3u
#define FAINT_MAX_FRAMES 84u
#define FAINT_STEPS 12
#define tBattler data[0]
#define tSpecies data[1]
static const union AnimCmd sStill0[] = {ANIMCMD_FRAME(0, 0), ANIMCMD_END};
static const union AnimCmd sStill1[] = {ANIMCMD_FRAME(1, 0), ANIMCMD_END};
static const union AnimCmd *const sStills[] = {sStill0, sStill1};
static struct
{
    const union AnimCmd *const *anims;     /* the sprite's own */
    u64 start;
    u16 at[FAINT_STEPS];    /* game frames from the start each frame shows */
    u8 image[FAINT_STEPS];
    u8 count, shown;
} sFaint[MAX_BATTLERS_COUNT];

static void FaintEnd(u8 taskId, struct Sprite *sprite, bool8 cut)
{
    u8 b = gTasks[taskId].tBattler;

    CtrLog_Write(CTR_LOG_GAME, "taunt: slow faint %s after %llu frames", cut ? "cut by the slide" : "done",
                 (unsigned long long)(CtrPlatform_FrameCount() - sFaint[b].start));
    if (sprite != NULL && sprite->inUse && sprite->anims == sStills)
    {
        sprite->anims = sFaint[b].anims;
        if (sFaint[b].shown != 0 && !sprite->animBeginning) StartSpriteAnim(sprite, 0);
    }
    DestroyTask(taskId);
}

static void Task_SlowFaint(u8 taskId)
{
    u8 b = gTasks[taskId].tBattler;
    struct Sprite *sprite;
    u64 elapsed;
    u8 step = 0;

    if (b >= gBattlersCount || gBattlerSpriteIds[b] >= MAX_SPRITES)
    {
        FaintEnd(taskId, NULL, TRUE);
        return;
    }
    sprite = &gSprites[gBattlerSpriteIds[b]];
    /* The slide has begun (its callback is the game's), or the picture went. */
    if (!sprite->inUse || sprite->callback != SpriteCallbackDummy
        || gBattleMons[b].species != (u16)gTasks[taskId].tSpecies)
    {
        FaintEnd(taskId, sprite, TRUE);
        return;
    }
    elapsed = CtrPlatform_FrameCount() - sFaint[b].start;
    while (step + 1 < sFaint[b].count && elapsed >= sFaint[b].at[step + 1]) ++step;
    if (step + 1 >= sFaint[b].count)
    {
        FaintEnd(taskId, sprite, FALSE);
        return;
    }
    if (sFaint[b].image[step] != sFaint[b].shown)
    {
        sFaint[b].shown = sFaint[b].image[step];
        StartSpriteAnim(sprite, sFaint[b].shown);
    }
}

void CtrBattleTaunt_FaintCry(u8 battler)
{
    const union AnimCmd *cmd;
    struct Sprite *sprite;
    u32 at = 0;
    u8 taskId, n = 0;
    bool8 started = FALSE;

    if (!CtrSettings_GetInt("battle_slow_faint", 1)) return;
    if (battler >= gBattlersCount || gBattleSpritesDataPtr == NULL || !HasFrame(battler)) return;
    if (gBattlerSpriteIds[battler] >= MAX_SPRITES) return;
    if (gBattleSpritesDataPtr->battlerData[battler].behindSubstitute
     || gBattleSpritesDataPtr->battlerData[battler].transformSpecies != SPECIES_NONE)
        return;
    sprite = &gSprites[gBattlerSpriteIds[battler]];
    if (!sprite->inUse || sprite->callback != SpriteCallbackDummy || sprite->images == NULL
        || sprite->anims == NULL || sprite->anims == gDummySpriteAnimTable || sprite->anims == sStills)
        return;
    /* The species' animation as frames and their times, slowed. */
    for (cmd = sprite->anims[1]; cmd->type >= 0 && n < FAINT_STEPS - 1 && at < FAINT_MAX_FRAMES; ++cmd)
    {
        if (!started && cmd->frame.imageValue == 0) continue;
        started = TRUE;
        sFaint[battler].at[n] = at;
        sFaint[battler].image[n++] = cmd->frame.imageValue > 1 ? 0 : cmd->frame.imageValue;
        at += (cmd->frame.duration ? cmd->frame.duration : 1) * FAINT_SLOW;
    }
    if (n == 0) return;
    sFaint[battler].at[n] = at;     /* the end, on the first frame */
    sFaint[battler].image[n++] = 0;
    sFaint[battler].count = n;
    sFaint[battler].shown = 0;
    sFaint[battler].start = CtrPlatform_FrameCount();
    sFaint[battler].anims = sprite->anims;
    sprite->anims = sStills;
    StartSpriteAnim(sprite, 0);
    taskId = CreateTask(Task_SlowFaint, 1);
    gTasks[taskId].tBattler = battler;
    gTasks[taskId].tSpecies = gBattleMons[battler].species;
    CtrLog_Write(CTR_LOG_GAME, "taunt: slow faint battler %u, %u pictures over %lu frames, at frame %llu", battler,
                 n, (unsigned long)at, (unsigned long long)CtrPlatform_FrameCount());
    Task_SlowFaint(taskId);
}

#undef tBattler
#undef tSpecies

#else

void CtrBattleTaunt_Waiting(void) {}
void CtrBattleTaunt_Stop(void) {}
void CtrBattleTaunt_FaintCry(u8 battler) { (void)battler; }

#endif
