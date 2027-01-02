/*
 * Entry point: the real game, driven by its own AgbMain loop.
 *
 * Phases 1-4 ran a bootstrap that owned the frame loop and called selected
 * game routines. From here the ownership is inverted, exactly as on hardware:
 * AgbMain runs forever and every iteration blocks in WaitForVBlank ->
 * VBlankIntrWait, which is where the 3DS backend presents the frame, pumps APT
 * and scans HID. Nothing about the game's control flow is re-implemented.
 */

/* Before the game's headers, whose global.h defines abs and friends. */
#include "3ds_data_paths.h"
#include <setjmp.h>
#include <stdlib.h>

#include "global.h"
#include "main.h"
#include "overworld.h"
#include "gba/flash_internal.h"
#include "gpu_regs.h"
#include "cgb_audio.h"
#include "sound.h"
#include "sound_mixer.h"
#include "m4a.h"
#include "scanline_effect.h"
#include "item_menu.h"
#include "party_menu.h"
#include "battle.h"
#include "constants/moves.h"
#include "battle_main.h"
#include "fldeff_misc.h"
#include "field_effect.h"
#include "constants/field_effects.h"
#include "battle_pyramid.h"
#include "rtc.h"
#include "constants/map_types.h"
#include "sprite.h"
#include "palette.h"
#include "pokemon.h"
#include "random.h"
#include "constants/party_menu.h"
#ifdef CTR_TEST_BATTLE
#include "battle_setup.h"
#include "script_pokemon_util.h"
#include "constants/species.h"
#endif
#ifdef CTR_TEST_EVOLUTION
#include "evolution_scene.h"
#include "constants/species.h"
#endif
#ifdef CTR_MEASURE_AID
#include "script.h"
#include "palette.h"
#include "battle_setup.h"
#include "script_pokemon_util.h"
#include "constants/species.h"
#include "field_screen_effect.h"
#endif
#ifdef CTR_TEST_EXT_PALETTE
#include "palette.h"
#include "pokemon.h"
#include "pokemon_icon.h"
#include "script.h"
#include "field_weather.h"
#include "event_object_movement.h"
#include "constants/field_weather.h"
#include "constants/pokemon_icon.h"
#include "constants/species.h"
#include "constants/maps.h"
#include "battle_setup.h"
#include "field_screen_effect.h"
#include "script_pokemon_util.h"
#endif
#include "librfu.h"
#ifdef CTR_TEST_SWOOP
#include "field_screen_effect.h"
#include "script.h"
#include "constants/maps.h"
#endif
#include "region_map.h"
#include "script.h"
#include "constants/region_map_sections.h"
#include "event_data.h"
#include "constants/flags.h"
#include "port_platform.h"
#include "port_log.h"
#include "port_prof.h"

#include "3ds_battle_hud.h"
#include "3ds_platform.h"
#ifdef CTR_RA_DIAGNOSTIC
#include "3ds_ra_game.h"
#endif
#ifdef CTR_RA_PREVIEW
#include "3ds_ra_device.h"
#endif
#include "3ds_input.h"
#include "3ds_video.h"
#include "3ds_fly_sky.h"

#include "3ds_assets.h"
#include "3ds_audio.h"
#include "3ds_bottom.h"
#ifdef CTR_STEREO_BATTLE
#include "3ds_stereo_mon.h"
#endif
#include "3ds_dex_top.h"
#include "3ds_extras.h"
#include "3ds_field_terrain.h"
#include "3ds_sprite_ids.h"

#include <stdio.h>
#include <string.h>

void AgbMain(void);
extern IntrFunc gIntrTable[];
void CtrEmu_Reset(void);
u16 Platform_GetKeyInput(void);
void CtrEmu_BeginVBlank(void);
void CtrEmu_EndVBlank(void);

/* gIntrTableTemplate order: VCount, Serial, Timer3, HBlank, VBlank, ... */
#define INTR_INDEX_VBLANK 4

static u32 sFrames;
static bool sStarted;
/* The field's fade in held behind the voxel world's black (HoldFieldFade),
 * and for how many presented frames of that black. A soft reset clears it. */
static bool sFadeHeld;
static u32 sFadeHeldFrames;
static u32 sFadeLastVideoFrame;

/*
 * The CGB channels are generated in software beside the sample mixer, and they
 * need the output rate before the first note. m4a fixes that rate itself the
 * moment it starts (pcmSamplesPerVBlank is 701 under PORTABLE, pcmFreq is 60
 * times that), but it starts inside AgbMain, after the first mix could already
 * have happened. So the rate is set from the same constant the DSP was opened
 * with, and checked against what m4a actually chose on the first frame.
 */
static void StartCgbChannels(void)
{
    cgb_audio_init(CTR_AUDIO_SAMPLE_RATE);
}

/*
 * Soft reset: L+R+START+SELECT (CTR_SOFT_RESET_KEYS), and the game's own
 * DoSoftReset (after the save is cleared, a failed save, the clock reset and
 * the like). The GBA clears its RAM and starts the game again. Here the game's
 * variables (its .data and .bss, gathered by emerald3ds.ld.in) are put back as
 * they were when AgbMain first started, the emulated hardware is cleared, and
 * AgbMain is entered again. Not
 * put back: the game's platform/ layer (emulated hardware, the flash with the
 * save), the port's state and the data the port loaded before AgbMain.
 */
extern char __ctr_game_data[], __ctr_game_data_end[];
extern char __ctr_game_bss[], __ctr_game_bss_end[];
static char *sGameAtStart;
static jmp_buf sAgbMainEntry;
static u32 sResets;

static size_t GameDataBytes(void) { return (size_t)(__ctr_game_data_end - __ctr_game_data); }
static size_t GameBssBytes(void) { return (size_t)(__ctr_game_bss_end - __ctr_game_bss); }

static void KeepGameAtStart(void)
{
    sGameAtStart = malloc(GameDataBytes() + GameBssBytes());
    if (sGameAtStart == NULL)
    {
        CtrLog_Write(CTR_LOG_ERROR, "soft reset unavailable: no memory for %lu KiB",
                     (unsigned long)((GameDataBytes() + GameBssBytes()) >> 10));
        return;
    }
    memcpy(sGameAtStart, __ctr_game_data, GameDataBytes());
    memcpy(sGameAtStart + GameDataBytes(), __ctr_game_bss, GameBssBytes());
    CtrLog_Write(CTR_LOG_GAME, "soft reset ready: game data %lu KiB, bss %lu KiB",
                 (unsigned long)(GameDataBytes() >> 10), (unsigned long)(GameBssBytes() >> 10));
}

/*
 * The game reads the keys the frame boundary scanned, and a reset comes before
 * the next boundary: with L+R+START+SELECT still held, AgbMain would reset
 * again at once, for ever, and nothing would scan the keys (nor answer HOME).
 * The GBA reads them live and resets until they are let go; here the reset
 * waits, frame by frame, until they are.
 */
static void WaitForResetKeysUp(void)
{
    const u16 keys = CTR_SOFT_RESET_KEYS;

    while ((Platform_GetKeyInput() & keys) == keys)
    {
        CtrPlatform_SleepUs(1000000 / 60);
        if (!CtrPlatform_BeginFrame())
        {
            CtrPlatform_Shutdown();
            exit(0);
        }
    }
}

/* follower_mon.c, from the optional follower feature (patch 0056); without
 * it there is nothing to free. */
void __attribute__((weak)) FollowerMon_ReleaseAll(void)
{
}

static bool sFlyAsked; /* the Fly cinematic's (below) */
static unsigned sFlyBusyFrames;
/* The sky scene's music (FlyMusic): the old map's faded out, the new map's
 * left to the scene to fade in. */
static bool sFlyMusicOut, sFlyMusicLater;

void CtrGame_SoftReset(void)
{
    if (sGameAtStart == NULL)
    {
        CTR_STUB("RESET", "soft reset unavailable");
        return;
    }
    /* Port state that belongs to the running game lives outside the restored
     * sections: the bottom screen's would keep acting as if in the field. */
    CtrBottom_SoftReset();
#ifdef CTR_RA_PREVIEW
    CtrRaDevice_GameReset();
#endif
    /* A Fly under way is dropped with the game it belonged to: its cover,
     * its sky scene and the landing's weather. */
    CtrVideo_FlyCancel();
    CtrFlySky_Reset();
    sFlyAsked = false;
    sFlyBusyFrames = 0;
    sFlyMusicOut = sFlyMusicLater = false;
    /* The follower's buffers are malloc'd and only pointed to from the game's
     * data, which the copy below puts back to NULL: freed first, or leaked. */
    FollowerMon_ReleaseAll();
    /* The sound worker mixes from the game's variables: not while they change. */
    CtrAudio_LockSound();
    memcpy(__ctr_game_data, sGameAtStart, GameDataBytes());
    memcpy(__ctr_game_bss, sGameAtStart + GameDataBytes(), GameBssBytes());
    /* The fade starts again with the game: nothing of the last one is held. */
    sFadeHeld = false;
    sFadeHeldFrames = 0;
    sFadeLastVideoFrame = CtrVideo_GetStats()->frames;
    CtrEmu_Reset();
    StartCgbChannels();
    CtrAudio_UnlockSound();
    ++sResets;
    CtrPlatform_ReportMemory("at soft reset");
    /* Out of the battle scene: the game's variables are back to boot (the
     * save block pointers NULL until the intro sets them), and the key read
     * below must not take the battle speed's keys, which read the save. */
    CtrPlatform_SetBattleScene(false);
    WaitForResetKeysUp();
    longjmp(sAgbMainEntry, 1);
}

static void CheckAudioRate(void)
{
    static bool checked;
    const struct SoundInfo *info = SOUND_INFO_PTR;
    unsigned expected;

    if (checked || info == NULL || info->ident != ID_NUMBER)
        return;
    checked = true;
    expected = (unsigned)info->pcmFreq;
    if (expected != CTR_AUDIO_SAMPLE_RATE)
    {
        /* Pitch and the CGB channels would both be wrong; say so rather than
         * let it pass as a mysteriously detuned soundtrack. */
        CtrLog_Write(CTR_LOG_ERROR,
                     "mixer runs at %u Hz but the DSP was opened at %d Hz",
                     expected, CTR_AUDIO_SAMPLE_RATE);
        cgb_audio_init(expected);
    }
    else
    {
        CtrLog_Write(CTR_LOG_AUDIO, "mixer and DSP agree at %u Hz, %u samples per frame",
                     expected, (unsigned)info->pcmSamplesPerVBlank);
    }
}

/*
 * The screens staged as one whole GBA picture (compat/ctr_gba_stage.h) or shown
 * centred (compat/ctr_gba_centred.h) install their VBlank callbacks through
 * here, so every callback in a set belongs to one of them. The mode lasts
 * while one of those is the active callback.
 * Between two scenes the game clears the callback for a frame or two; those
 * frames keep whatever the last callback said, so a scene change does not
 * flash the next frame at the other scale.
 */
#define CTR_STAGE_CALLBACKS 48
typedef struct
{
    IntrCallback callbacks[CTR_STAGE_CALLBACKS];
    /* For the centred set, which screen installed each callback. */
    uint8_t screens[CTR_STAGE_CALLBACKS];
    unsigned count;
    bool on;
    /* The screen of the active callback, kept across the gaps between scenes. */
    unsigned screen;
    const char *name;
} StageSet;
/* Pictures staged whole (ctr_gba_stage.h), screens shown centred
 * (ctr_gba_centred.h) and the battle scene (ctr_gba_battle.h). */
static StageSet sStage = {.name = "GBA stage"}, sCentred = {.name = "GBA centred"};
static StageSet sBattle = {.name = "GBA battle"};
/* The battle transitions (ctr_gba_transition.h), over the field. */
static StageSet sTransition = {.name = "GBA transition"};
/* A transition drawn over the field's own VBlank callback (UpdateStage). */
static bool sFieldTransition;

static bool TransitionOn(void)
{
    return sTransition.on || sFieldTransition;
}

static void RememberCallback(StageSet *set, IntrCallback callback, unsigned screen)
{
    unsigned i;

    for (i = 0; callback && i < set->count; ++i)
        if (set->callbacks[i] == callback) break;
    if (callback && i == set->count && i < CTR_STAGE_CALLBACKS)
        set->callbacks[set->count++] = callback;
    if (callback && i < set->count)
        set->screens[i] = (uint8_t)screen;
}

void CtrStage_SetVBlankCallback(IntrCallback callback)
{
    RememberCallback(&sStage, callback, 0);
    SetVBlankCallback(callback);
}

/* A stage whose every layer fades into the margins (ctr_gba_stage.h). */
void CtrStageFaded_SetVBlankCallback(IntrCallback callback)
{
    RememberCallback(&sStage, callback, 1);
    SetVBlankCallback(callback);
}

/* A stage magnified to fit the screen (ctr_gba_stage.h). */
void CtrStageZoomed_SetVBlankCallback(IntrCallback callback)
{
    RememberCallback(&sStage, callback, 2);
    SetVBlankCallback(callback);
}

/* A stage scaled to cover the screen (ctr_gba_stage.h). */
void CtrStageCovered_SetVBlankCallback(IntrCallback callback)
{
    RememberCallback(&sStage, callback, 3);
    SetVBlankCallback(callback);
}

/* The contest hall (ctr_gba_stage.h, ctr_contest_layout.h). */
void CtrStageContest_SetVBlankCallback(IntrCallback callback)
{
    RememberCallback(&sStage, callback, 4);
    SetVBlankCallback(callback);
}

static void SetCentredCallback(IntrCallback callback, unsigned screen)
{
    RememberCallback(&sCentred, callback, screen);
    SetVBlankCallback(callback);
}

void CtrCentred_SetVBlankCallback(IntrCallback callback)
{
    SetCentredCallback(callback, CTR_CENTRED_PLAIN);
}

void CtrCentredMainMenu_SetVBlankCallback(IntrCallback callback)
{
    SetCentredCallback(callback, CTR_CENTRED_MAIN_MENU);
}

void CtrCentredNaming_SetVBlankCallback(IntrCallback callback)
{
    SetCentredCallback(callback, CTR_CENTRED_NAMING);
}

void CtrCentredClock_SetVBlankCallback(IntrCallback callback)
{
    SetCentredCallback(callback, CTR_CENTRED_CLOCK);
}

void CtrCentredStarter_SetVBlankCallback(IntrCallback callback)
{
    SetCentredCallback(callback, CTR_CENTRED_STARTER);
}

void CtrCentredPokenav_SetVBlankCallback(IntrCallback callback)
{
    SetCentredCallback(callback, CTR_CENTRED_POKENAV);
}

void CtrCentredStorage_SetVBlankCallback(IntrCallback callback)
{
    SetCentredCallback(callback, CTR_CENTRED_STORAGE);
}

void CtrCentredSummary_SetVBlankCallback(IntrCallback callback)
{
    SetCentredCallback(callback, CTR_CENTRED_SUMMARY);
}

void CtrCentredShop_SetVBlankCallback(IntrCallback callback)
{
    SetCentredCallback(callback, CTR_CENTRED_SHOP);
}

void CtrCentredBlender_SetVBlankCallback(IntrCallback callback)
{
    SetCentredCallback(callback, CTR_CENTRED_BLENDER);
}

void CtrCentredRoulette_SetVBlankCallback(IntrCallback callback)
{
    SetCentredCallback(callback, CTR_CENTRED_ROULETTE);
}

void CtrCentredSlots_SetVBlankCallback(IntrCallback callback)
{
    SetCentredCallback(callback, CTR_CENTRED_SLOTS);
}

void CtrCentredHallOfFame_SetVBlankCallback(IntrCallback callback)
{
    SetCentredCallback(callback, CTR_CENTRED_HALL_OF_FAME);
}

void CtrCentredFactory_SetVBlankCallback(IntrCallback callback)
{
    SetCentredCallback(callback, CTR_CENTRED_FACTORY);
}

/* trade.c: the trade menu's VBlank callback; the trade's is the other. */
IntrCallback CtrTrade_MenuVBlankCallback(void);

void CtrCentredTrade_SetVBlankCallback(IntrCallback callback)
{
    SetCentredCallback(callback, callback == CtrTrade_MenuVBlankCallback() ? CTR_CENTRED_TRADE_MENU
                                                                           : CTR_CENTRED_TRADE);
}

bool8 CtrBag_InWindow(void);

/* The bag from the field, its party menu, a battle, the PC or a shop's SELL
 * goes in the game screen's window (or is drawn natively,
 * 3ds_bottom_game.inc), from anywhere else over the whole bottom screen. */
void CtrCentredBag_SetVBlankCallback(IntrCallback callback)
{
    SetCentredCallback(callback, CtrBag_InWindow() ? CTR_CENTRED_BAG : CTR_CENTRED_BAG_WHOLE);
}

bool8 CtrParty_InWindow(void);

/* The party menu from the field or a battle's own goes in the game screen's
 * window (or is drawn natively), from a contest or a facility over the whole
 * bottom screen. */
void CtrCentredParty_SetVBlankCallback(IntrCallback callback)
{
    SetCentredCallback(callback, CtrParty_InWindow() ? CTR_CENTRED_PARTY : CTR_CENTRED_PARTY_WHOLE);
}

/* trainer_card.c: the field's card in the bottom screen's window, a link
 * partner's centred on the top screen. */
bool8 CtrTrainerCard_FieldOpen(void);

void CtrCentredCard_SetVBlankCallback(IntrCallback callback)
{
    SetCentredCallback(callback, CtrTrainerCard_FieldOpen() ? CTR_CENTRED_CARD : CTR_CENTRED_PLAIN);
}

/* frontier_pass.c: the pass PLAYER opens with the classic menus, its map and
 * the card it opens, in the bottom screen's window as the card. */
bool8 CtrFrontierPass_FieldOpen(void);

void CtrCentredPass_SetVBlankCallback(IntrCallback callback)
{
    SetCentredCallback(callback, CtrFrontierPass_FieldOpen() ? CTR_CENTRED_CARD : CTR_CENTRED_PLAIN);
}

IntrCallback CtrPokedex_VBlankCallback(void);
bool8 CtrPokedex_IsCaughtMonPage(void);

void CtrCentredPokedex_SetVBlankCallback(IntrCallback callback)
{
    if (callback == CtrPokedex_VBlankCallback())
    {
        SetCentredCallback(callback, CTR_CENTRED_POKEDEX);
        return;
    }
    SetVBlankCallback(callback);
}

void CtrBattle_SetVBlankCallback(IntrCallback callback)
{
    RememberCallback(&sBattle, callback, 0);
    SetVBlankCallback(callback);
}

void CtrTransition_SetVBlankCallback(IntrCallback callback)
{
    RememberCallback(&sTransition, callback, 0);
    SetVBlankCallback(callback);
}

static void UpdateSet(StageSet *set, IntrCallback callback)
{
    bool on = false;

    for (unsigned i = 0; i < set->count; ++i)
        if (set->callbacks[i] == callback)
        {
            on = true;
            set->screen = set->screens[i];
        }
    if (on != set->on)
        CtrLog_Write(CTR_LOG_VIDEO, "%s %s at frame %lu", set->name, on ? "on" : "off",
                     (unsigned long)sFrames);
    set->on = on;
}

static void UpdateStage(void)
{
    IntrCallback callback = gMain.vblankCallback;
    bool caughtMonPage = CtrPokedex_IsCaughtMonPage();

    if (callback)
    {
        UpdateSet(&sStage, callback);
        UpdateSet(&sCentred, callback);
        UpdateSet(&sBattle, callback);
        UpdateSet(&sTransition, callback);
    }
    /* A transition that keeps the field's VBlank callback - the Poké Balls
     * trail, the grid squares, the spiral, the Frontier's squares and
     * circles - draws only BG0 and its sprites over the field, which then
     * runs as CB2_OverworldBasic: only BattleTransition_StartOnField sets
     * that. Shown as a transition too, or its GBA picture covers a 240x160
     * part of the wide field. */
    {
        bool field = !sTransition.on && gMain.callback2 == CB2_OverworldBasic;

        if (field != sFieldTransition)
            CtrLog_Write(CTR_LOG_VIDEO, "GBA transition over the field's callback %s at frame %lu",
                         field ? "on" : "off", (unsigned long)sFrames);
        sFieldTransition = field;
    }
    CtrVideo_SetStage(!caughtMonPage && sStage.on);
    CtrVideo_SetStageFaded(!caughtMonPage && sStage.on && sStage.screen == 1);
    CtrVideo_SetStageZoomed(!caughtMonPage && sStage.on && sStage.screen == 2);
    CtrVideo_SetStageCovered(!caughtMonPage && sStage.on && sStage.screen == 3);
    CtrVideo_SetStageContest(!caughtMonPage && sStage.on && sStage.screen == 4);
    CtrVideo_SetCentred(caughtMonPage ? CTR_CENTRED_POKEDEX_CAUGHT
                                    : sCentred.on ? sCentred.screen : CTR_CENTRED_NONE);
    CtrVideo_SetBattle(!caughtMonPage && sBattle.on);
    CtrVideo_SetTransition(!caughtMonPage && TransitionOn());
    /* The battle's info boxes made ready on a worker while the transition
     * plays, not in a frame of the battle (3ds_battle_hud.c). Any transition,
     * the ones over the field's own callback too: a trainer's double battle
     * comes in that way, and its first battle of a session read and traced
     * them in its first frame (53 ms in Azahar). */
    if (TransitionOn())
        CtrBattleHud_Warm();
}

/*
 * The registers of every line of a battle transition's frame. On a GBA the
 * transitions change them between lines, from an HBlank interrupt (the swirl,
 * the slice, the ripple...) or an HBlank DMA (the wipes' window edges, the
 * white bars' brightness); here the frame is composed at once, after the
 * VBlank handler. So the lines are played through here: for each one the
 * registers are recorded, then the HBlank DMAs and the HBlank interrupt run
 * as they would at the end of that line. Afterwards the registers are put
 * back as the VBlank handler left them, which is what line 0 shows, and the
 * DMA channels are untouched: nothing else runs them, and the transitions
 * arm them again at every VBlank.
 */
#define INTR_INDEX_HBLANK 3
static uint16_t sLineRegs[CTR_GBA_LINES][CTR_LINE_REGS];

static void HBlankDmas(unsigned line)
{
    for (unsigned n = 0; n < 4; ++n)
    {
        const uint8_t *src = (const uint8_t *)(uintptr_t)(&REG_DMA0SAD)[n * 3];
        uintptr_t dest = (uintptr_t)(&REG_DMA0DAD)[n * 3];
        u32 control = (&REG_DMA0CNT)[n * 3];
        unsigned flags = control >> 16, count = control & 0xFFFF;
        unsigned unit = (flags & DMA_32BIT) ? 4 : 2;
        uintptr_t reg = dest - (uintptr_t)REG_BASE;

        if (!(flags & DMA_ENABLE) || (flags & DMA_START_MASK) != DMA_START_HBLANK)
            continue;
        if (src == NULL || reg < CTR_LINE_REG_FIRST
         || reg + count * unit > CTR_LINE_REG_FIRST + CTR_LINE_REGS * 2)
            continue;
        /* A repeating HBlank DMA reloads its count and keeps its source
         * moving: the end of line y copies entry y of the table. */
        if ((flags & DMA_SRC_MASK) == DMA_SRC_INC)
            src += (size_t)line * count * unit;
        memcpy((uint8_t *)REG_BASE + reg, src, count * unit);
    }
}

static void CaptureLineRegisters(void)
{
    static uint16_t saved[CTR_LINE_REGS];
    uint16_t *regs = (uint16_t *)((uint8_t *)REG_BASE + CTR_LINE_REG_FIRST);
    bool hblank = REG_IME && (REG_IE & INTR_FLAG_HBLANK) && (REG_DISPSTAT & DISPSTAT_HBLANK_INTR)
               && gIntrTable[INTR_INDEX_HBLANK];

    if (!TransitionOn())
    {
        CtrVideo_SetLineRegisters(NULL, 0);
        return;
    }
    memcpy(saved, regs, sizeof(saved));
    for (unsigned y = 0; y < CTR_GBA_LINES; ++y)
    {
        memcpy(sLineRegs[y], regs, sizeof(saved));
        if (y + 1 == CTR_GBA_LINES)
            break;
        REG_VCOUNT = y;
        HBlankDmas(y);
        if (hblank)
            gIntrTable[INTR_INDEX_HBLANK]();
    }
    memcpy(regs, saved, sizeof(saved));
    REG_VCOUNT = 0;
    CtrVideo_SetLineRegisters(&sLineRegs[0][0], CTR_GBA_LINES);
}

/*
 * The per-scanline register values of the frame about to be presented. On a
 * GBA an HBlank DMA feeds them to one register line by line; here the VBlank
 * handler has just armed that transfer (ScanlineEffect_InitHBlankDmaTransfer)
 * and swapped buffers, so the buffer the DMA would read is the other one.
 * Background scroll registers are handed over, which is what the waves of the
 * intro and the title screen drive, and window 0's edges, which the PokéNav
 * moves to light its chosen option.
 */
/*
 * The dark of a cave that needs Flash, and of the Battle Pyramid: the field
 * writes a circle of window 0 edges round the middle of the screen, line by
 * line (src/field_screen_effect.c SetFlashScanlineEffectWindowBoundaries),
 * with everything outside it hidden but the text layer. An 8-bit edge cannot
 * reach across 400 pixels, so the compositor is handed the circle itself:
 * its radius, read back from the line through its centre, where the game
 * writes exactly centre -/+ radius, and the player it is centred on (on the
 * GBA the middle of the screen is the middle of the player's metatile).
 */
static bool CaptureFieldLight(const struct ScanlineEffect *effect, bool active)
{
    const struct Sprite *player;
    unsigned across, left, radius;

    if (!active || effect->dmaDest != &REG_WIN0H || ((effect->dmaControl >> 16) & DMA_32BIT)
     || sTransition.on || gSaveBlock1Ptr == NULL || gMapHeader.mapLayout == NULL
     || (gSaveBlock1Ptr->flashLevel == 0 && !InBattlePyramid_())
     || gPlayerAvatar.spriteId >= MAX_SPRITES)
        return false;
    /* Both buffers hold the same circle once the radius settles; the one the
     * DMA would read this frame is the one just swapped out. */
    across = gScanlineEffectRegBuffers[effect->srcBuffer ^ 1][DISPLAY_HEIGHT / 2];
    left = across >> 8;
    radius = left > 0 ? DISPLAY_WIDTH / 2 - left : DISPLAY_WIDTH / 2;
    if ((across & 0xFF) == 0 && left == 0) return false;
    player = &gSprites[gPlayerAvatar.spriteId];
    CtrVideo_SetFieldLight(true, player->x + gSpriteCoordOffsetX,
                           player->y + gSpriteCoordOffsetY + 8, (int)radius);
    return true;
}

static void CaptureLineScroll(void)
{
    const struct ScanlineEffect *effect = &gScanlineEffect;
    uintptr_t reg = (uintptr_t)effect->dmaDest - (uintptr_t)REG_ADDR_BG0HOFS;
    bool wide = ((effect->dmaControl >> 16) & DMA_32BIT) != 0;
    bool active = effect->state != 0 && effect->state != 3 && effect->dmaDest;

    if (CaptureFieldLight(effect, active))
    {
        CtrVideo_SetLineWindow(NULL, 0, false);
        CtrVideo_SetLineScroll(0, false, NULL, 0);
        CtrVideo_SetLineAlpha(NULL, 0);
        return;
    }
    CtrVideo_SetFieldLight(false, 0, 0, 0);
    /* Surf's and Muddy Water's wave: BLDALPHA line by line. */
    if (active && effect->dmaDest == &REG_BLDALPHA && !wide)
        CtrVideo_SetLineAlpha((const uint16_t *)effect->dmaSrcBuffers[effect->srcBuffer ^ 1], DISPLAY_HEIGHT);
    else
        CtrVideo_SetLineAlpha(NULL, 0);
    /* 32-bit: WIN0H and WIN1H together, as the condition graph writes them. */
    if (active && effect->dmaDest == &REG_WIN0H)
        CtrVideo_SetLineWindow(effect->dmaSrcBuffers[effect->srcBuffer ^ 1], 160, wide);
    else
        CtrVideo_SetLineWindow(NULL, 0, false);
    if (!active || reg >= 0x10 || (reg & 1) || (wide && reg + 4 > 0x10))
    {
        /* Anything else line by line shows entry 0's value: counted. */
        if (active && effect->dmaDest != &REG_WIN0H && !(effect->dmaDest == &REG_BLDALPHA && !wide))
            CtrVideo_NoteLineDropped();
        CtrVideo_SetLineScroll(0, false, NULL, 0);
        return;
    }
    CtrVideo_SetLineScroll((unsigned)reg, wide,
                           effect->dmaSrcBuffers[effect->srcBuffer ^ 1], DISPLAY_HEIGHT);
}

/*
 * A centred screen that moves its windows from an HBlank interrupt, and
 * changes what they show (the Battle Dome's tourney tree: two narrow windows
 * along the bracket's middle lines, hiding one layer or another): the
 * interrupt is played through the lines as for a transition, and the windows'
 * edges and WININ each line shows go to the compositor. Without it the
 * windows stayed as the screen opened them, two black bars the whole height
 * of the picture. Only when they differ from line to line: the trainer
 * card's interrupt moves a layer, not its windows.
 */
static void CaptureLineWindows(void)
{
    static uint16_t across[CTR_GBA_LINES][2], inside[CTR_GBA_LINES];
    static uint16_t saved[CTR_LINE_REGS];
    uint16_t *regs = (uint16_t *)((uint8_t *)REG_BASE + CTR_LINE_REG_FIRST);
    bool moved = false;

    if (!sCentred.on || TransitionOn() || !(REG_IME && (REG_IE & INTR_FLAG_HBLANK)
     && (REG_DISPSTAT & DISPSTAT_HBLANK_INTR) && gIntrTable[INTR_INDEX_HBLANK]))
    {
        CtrVideo_SetLineWindowInside(NULL);
        return;
    }
    memcpy(saved, regs, sizeof(saved));
    /* The interrupt also comes in the VBlank's lines: line 0 shows what it
     * left at the last of them, not what the screen opened with. */
    REG_VCOUNT = 227;
    gIntrTable[INTR_INDEX_HBLANK]();
    for (unsigned y = 0; y < CTR_GBA_LINES; ++y)
    {
        across[y][0] = REG_WIN0H;
        across[y][1] = REG_WIN1H;
        inside[y] = REG_WININ;
        moved |= y > 0 && (across[y][0] != across[0][0] || across[y][1] != across[0][1] || inside[y] != inside[0]);
        REG_VCOUNT = y;
        gIntrTable[INTR_INDEX_HBLANK]();
    }
    memcpy(regs, saved, sizeof(saved));
    REG_VCOUNT = 0;
    if (!moved)
    {
        CtrVideo_SetLineWindowInside(NULL);
        return;
    }
    CtrVideo_SetLineWindow(&across[0][0], CTR_GBA_LINES, true);
    CtrVideo_SetLineWindowInside(inside);
}

void CtrGame_VBlank(void)
{
    PORT_PROF_BEGIN(vblank);
    CtrEmu_BeginVBlank();
    /*
     * The GBA VBlank handler is the game's own VBlankIntr: it runs the vblank
     * callback, applies buffered GPU registers and services DMA3 requests. It
     * must observe the same enable bits the game sets.
     */
    if (REG_IME && (REG_IE & INTR_FLAG_VBLANK) && gIntrTable[INTR_INDEX_VBLANK])
    {
        /* The field's 2D terrain, left undrawn while the voxel world was
         * drawn alone, drawn again for a frame that may show it: the
         * handler's DMA takes it to VRAM before this frame's present. Only
         * when the handler runs: otherwise the terrain stays stale, and the
         * present does not show it (FieldCamera_TerrainStale). */
        FieldCamera_SyncTerrain();
        gIntrTable[INTR_INDEX_VBLANK]();
    }
    /* The emulated Wireless Adapter's "interrupts" (3ds_rfu_adapter.c). */
    PortRfu_Frame();
    CtrEmu_EndVBlank();
    PORT_PROF_END(vblank, PORT_PROF_VBLANK);
    UpdateStage();
    PORT_PROF_BEGIN(lines);
    CaptureLineScroll();
    CaptureLineWindows();
    CaptureLineRegisters();
    PORT_PROF_END(lines, PORT_PROF_LINES);
    CheckAudioRate();
    ++sFrames;
}

/* A field effect that stores into VRAM itself, past the copies that announce
 * their writes (field_effect.c: the field move's streaks, Rayquaza's
 * spotlight): the compositor compares VRAM in full meanwhile. */
bool CtrGame_FieldRawVram(void)
{
    return FieldEffectActiveListContains(FLDEFF_FIELD_MOVE_SHOW_MON)
        || FieldEffectActiveListContains(FLDEFF_FIELD_MOVE_SHOW_MON_INIT)
        || FieldEffectActiveListContains(FLDEFF_RAYQUAZA_SPOTLIGHT);
}

bool CtrGame_IsOverworld(void)
{
    if (gMapHeader.mapLayout == NULL || gSaveBlock1Ptr == NULL)
        return false;
    return gMain.callback2 == CB2_Overworld || gMain.callback2 == CB2_OverworldBasic;
}

bool CtrGame_IsOutdoor(void)
{
    if (gMapHeader.mapLayout == NULL)
        return false;
    switch (gMapHeader.mapType)
    {
    case MAP_TYPE_TOWN:
    case MAP_TYPE_CITY:
    case MAP_TYPE_ROUTE:
    case MAP_TYPE_OCEAN_ROUTE:
        return true;
    default:
        return false;
    }
}

bool CtrGame_LocalTimeSeconds(unsigned *seconds)
{
    /* RtcGetInfo leaves rtc unwritten when the RTC call fails (locked):
       start from rtc.c's 2000-01-01 fallback, never stack garbage. */
    struct SiiRtcInfo rtc = { .month = MONTH_JAN, .day = 1 };
    struct Time local;

    if (gSaveBlock2Ptr == NULL || gMapHeader.mapLayout == NULL)
        return false;
    if (RtcGetErrorStatus() & RTC_ERR_FLAG_MASK)
        return false;
    RtcGetInfo(&rtc);
    RtcCalcTimeDifference(&rtc, &local, &gSaveBlock2Ptr->localTimeOffset);
    if (local.hours < 0 || local.hours >= 24 || local.minutes < 0 || local.minutes >= 60
     || local.seconds < 0 || local.seconds >= 60)
        return false;
    *seconds = local.hours * 3600u + local.minutes * 60u + local.seconds;
    return true;
}

static void ShiftTime(struct Time *time, s32 seconds)
{
    s32 total = time->hours * 3600 + time->minutes * 60 + time->seconds + seconds;

    for (; total < 0; total += 86400)
        --time->days;
    for (; total >= 86400; total -= 86400)
        ++time->days;
    time->hours = total / 3600;
    time->minutes = total / 60 % 60;
    time->seconds = total % 60;
}

/*
 * SYNC CLOCK's half in the save: localTimeOffset is what was set on the
 * bedroom's clock, once for the whole game, so a wrong hour there (or the
 * offset of the cartridge or emulator a save comes from) stayed wrong. To the
 * nearest of the console's hours, forwards or back; the berries' last update
 * moves with it, so what they have grown and still have to grow is the same.
 */
bool CtrGame_SetLocalTimeToConsole(void)
{
    struct SiiRtcInfo rtc = { .month = MONTH_JAN, .day = 1 };
    struct Time local;
    s32 shift;

    if (gSaveBlock2Ptr == NULL || (RtcGetErrorStatus() & RTC_ERR_FLAG_MASK))
        return false;
    /* Not set yet: the bedroom's clock does it. */
    if (!FlagGet(FLAG_SYS_CLOCK_SET))
        return true;
    RtcGetInfo(&rtc);
    RtcCalcTimeDifference(&rtc, &local, &gSaveBlock2Ptr->localTimeOffset);
    shift = (s32)(ConvertBcdToBinary(rtc.hour) * 3600 + ConvertBcdToBinary(rtc.minute) * 60
                  + ConvertBcdToBinary(rtc.second))
          - (local.hours * 3600 + local.minutes * 60 + local.seconds);
    if (shift > 43200)
        shift -= 86400;
    else if (shift < -43200)
        shift += 86400;
    /* Not before the game's first day. */
    if (local.days == 0 && local.hours * 3600 + local.minutes * 60 + local.seconds + shift < 0)
        shift += 86400;
    ShiftTime(&local, shift);
    ShiftTime(&gSaveBlock2Ptr->lastBerryTreeUpdate, shift);
    RtcCalcTimeDifference(&rtc, &gSaveBlock2Ptr->localTimeOffset, &local);
    gLocalTime = local;
    return true;
}

/* The poison step's effect is running (see DrawPoisonVeil in 3ds_video.c). */
bool CtrGame_FieldPoison(void)
{
    return FldEffPoison_IsActive() != 0;
}

/* The console's timing folded into the original 16-bit seed space. The
 * emulated GBA timer is not a running timer. This is a gameplay seed, not a
 * cryptographic random number or a shiny boost. A zero result and collisions
 * are valid in the original 16-bit seed space. */
static u16 TimingSeed(void)
{
    uint64_t seed;

    seed = CtrPlatform_Ticks() ^ ((uint64_t)CtrPlatform_WallSeconds() + UINT64_C(0x9e3779b97f4a7c15));
    /* SplitMix64's finalizer folds high tick/time bits into the low seed bits. */
    seed = (seed ^ (seed >> 30)) * UINT64_C(0xbf58476d1ce4e5b9);
    seed = (seed ^ (seed >> 27)) * UINT64_C(0x94d049bb133111eb);
    seed ^= seed >> 31;
    return (u16)(seed ^ (seed >> 16) ^ (seed >> 32) ^ (seed >> 48));
}

/* Called at AgbMain entry (cold boot and soft reset). RANDOM BOOT SEED
 * defaults to console timing. Turning it off restores Emerald's zero seed.
 * Scenarios retain their historical seed so existing recordings replay. */
u16 Port_RngSeed(u16 fallback)
{
    if (CtrScenario_Active() || CtrExtras_Get(CTR_BOOT_SEED_KEY) != 1)
        return fallback;
    return TimingSeed();
}

/* PORTABLE generates both trainer-ID halves from Random(). Reseed immediately
 * before that reachable path, whatever the boot seed option says (the portable
 * path has no GBA timer to take it from), but leave the existing scenario
 * stream untouched. */
void Port_ReseedForNewGame(void)
{
#ifdef CTR_RA_PREVIEW
    CtrRaDevice_GameReset();
#endif
    if (!CtrScenario_Active())
        SeedRng(TimingSeed());
}

void CtrGame_Init(void)
{
    const struct CtrAssetStats *stats;

    if (sStarted)
    {
        /* Once: a soft reset re-enters AgbMain itself (CtrGame_SoftReset). */
        CTR_STUB("RESET", "CtrGame_Init called again");
        return;
    }
    sStarted = true;

    /* Before anything reads a game table: the game's linked read-only data
     * lives in the data pack, and its region is empty until this returns. */
    if (!CtrGameData_Init())
        CtrAssets_Fatal("the game data bundle is required before anything else");
    CtrEmu_Reset();
    memset(FLASH_BASE, 0xFF, sizeof(FLASH_BASE));

    /* Fail loudly here rather than letting the game read stub bytes as tiles,
     * or zeroes as script opcodes. */
    Port_AssetPreload();
    CtrAssets_StartWarmup();
    if (!CtrScripts_Init())
        CtrAssets_Fatal("the script bundle is required before AgbMain");
    if (!CtrMaps_Init())
        CtrAssets_Fatal("map payloads are required to reach the overworld");
    /* gSongTable already points into this region; without it every song header
     * is zeroes and MP2K would run a silent, malformed track. */
    if (!CtrSongs_Init())
        CtrAssets_Fatal("the song bundle is required before AgbMain");
    Port_PreloadLatinFonts();
    /* The bottom screen decodes its graphics once, here, off any frame. */
    CtrBottom_Init();
    /* Before AgbMain, because CheckForFlashMemory asks Port_SaveIsAvailable
     * early and a save that loads later would never be seen. */
    Port_SaveInit();
    StartCgbChannels();

    stats = CtrAssets_GetStats();
    CtrLog_Write(CTR_LOG_FS, "resources ready: %lu assets, index %lu KiB, maps %lu KiB, scripts %lu KiB",
                 (unsigned long)stats->entries, (unsigned long)(stats->indexBytes >> 10),
                 (unsigned long)(CtrMaps_Bytes() >> 10), (unsigned long)(CtrScripts_Bytes() >> 10));
    CtrLog_Write(CTR_LOG_AUDIO, "songs: %lu KiB resident, game data %lu KiB",
                 (unsigned long)(CtrSongs_Bytes() >> 10), (unsigned long)(CtrGameData_Bytes() >> 10));

    CtrVideo_Bind((CtrVideoMemory){VRAM_, (const uint16_t *)PLTT,
                  (const uint16_t *)OAM, (const uint16_t *)REG_BASE});
    /* A 3DSX gets far less memory under a homebrew loader than an emulator
     * hands out, and the first thing AgbMain does is allocate. Record what is
     * left before and during the first frames so a failure there is readable. */
    KeepGameAtStart();
    CtrPlatform_ReportMemory("before AgbMain");
    if (setjmp(sAgbMainEntry) == 0)
        CtrLog_Write(CTR_LOG_GAME, "entering AgbMain");
    else
        CtrLog_Write(CTR_LOG_GAME, "soft reset %lu: entering AgbMain again", (unsigned long)sResets);
    AgbMain();
    CtrPlatform_Fatal("AgbMain returned");
}

/*
 * Called by the portable VBlankIntrWait. One iteration per frame: present,
 * then acquire the next frame's input. A closed lid, a Home menu exit or the
 * exit chord ends the process from here, which is the only place where the
 * game is at a consistent point.
 */
/*
 * A 64-column background only fills the viewport if the whole chain does its
 * part: the field camera has to draw the extra columns, CopyBgTilemapBufferToVram
 * has to move both screenblocks, and the renderer has to read the second one.
 * Counting live entries per screenblock says which link is missing.
 */
static void ReportTilemapFill(void)
{
    char text[128] = "";
    size_t used = 0;

    for (unsigned bg = 1; bg <= 3 && used < sizeof(text) - 24; ++bg)
    {
        unsigned control = GetGpuReg(REG_OFFSET_BG0CNT + bg * 2);
        const u16 *map = (const u16 *)(VRAM_ + ((control >> 8) & 31) * 0x800);
        unsigned first = 0, second = 0;

        for (unsigned i = 0; i < 1024; ++i)
        {
            if (map[i]) ++first;
            if (map[1024 + i]) ++second;
        }
        int written = snprintf(text + used, sizeof(text) - used, "BG%u %u/%u ", bg, first, second);
        if (written < 0 || (size_t)written >= sizeof(text) - used)
        {
            text[used] = '\0';
            break;
        }
        used += (size_t)written;
    }
    CtrLog_Write(CTR_LOG_VIDEO, "tilemap entries per screenblock: %s", text);
}

/*
 * A measured scenario's game-state digest (3ds_scenario.c): what a playback
 * must share with its recording - the save blocks, the party, the random
 * number and where the main loop is. Contents only: code addresses differ
 * between the two builds a measurement compares.
 */
static u32 Fnv(u32 hash, const void *data, size_t size)
{
    const u8 *bytes = data;

    while (size--)
        hash = (hash ^ *bytes++) * 16777619u;
    return hash;
}

static u32 GameStateDigest(void)
{
    u32 hash = 2166136261u;

    /* Not the object templates: their script pointers point into the script
     * region, which each executable places differently. */
    if (gSaveBlock1Ptr != NULL)
    {
        const u8 *block = (const u8 *)gSaveBlock1Ptr;
        size_t templates = offsetof(struct SaveBlock1, objectEventTemplates);
        size_t after = templates + sizeof(gSaveBlock1Ptr->objectEventTemplates);

        hash = Fnv(hash, block, templates);
        hash = Fnv(hash, block + after, sizeof(*gSaveBlock1Ptr) - after);
    }
    if (gSaveBlock2Ptr != NULL)
        hash = Fnv(hash, gSaveBlock2Ptr, sizeof(*gSaveBlock2Ptr));
    hash = Fnv(hash, gPlayerParty, sizeof(gPlayerParty));
    hash = Fnv(hash, &gRngValue, sizeof(gRngValue));
    hash = Fnv(hash, &gMain.state, sizeof(gMain.state));
    return hash;
}

static void ScenarioCheckpoints(void)
{
    static bool sField;

    if (!sField && gMain.callback2 == CB2_Overworld)
    {
        sField = true;
        CtrScenario_Checkpoint("field", GameStateDigest());
    }
    if (CtrScenario_CheckpointDue())
        CtrScenario_Checkpoint("state", GameStateDigest());
}

#ifdef CTR_TEST_EXT_PALETTE
/*
 * Azahar check of the ext palettes (-DCTR_TEST_EXT_PALETTE, include/palette.h):
 * the icon of a party mon a tile right of the player, on an ext palette that
 * holds its icon colours with the channels turned round (red from green, green
 * from blue, blue from red), so that drawn with any other palette it shows.
 * It should fade, darken and brighten with the weather exactly as the people
 * on the map do. Every ten seconds of free walking the screen fades out and
 * in as a script's fadescreen does (the weather's own fade-in included), the
 * icon turning into the next party mon's while the screen is black: its
 * palette freed, the next one loaded into the slot that frees. A warp, a
 * battle or a menu takes it with the field; it comes back on the field.
 */
enum { TEST_EXT_WALK, TEST_EXT_FADING_OUT, TEST_EXT_FADING_IN };
/* A tag of its own, not the icon's: the visible wild mons load the icon
 * palettes into the GBA's slots, and a tag held there and here at once would
 * have one side free the other's palette (FreeSpritePaletteByTag). */
#define TEST_EXT_TAG 0x7E3D
static u8 sTestExtSprite = MAX_SPRITES, sTestExtState, sTestExtMon;
static u16 sTestExtColors[16];
static u32 sTestExtWalked;
/* The palettes as loaded, put back while the screen is black, as a warp
 * reloads them: FadeScreen leaves the weather's colours as the unfaded ones,
 * and the weather's fade-in would apply its colour map over them again. */
static u16 sTestExtUnfaded[PLTT_BUFFER_ALLOC];

static void SpriteCB_TestExtPalette(struct Sprite *sprite)
{
    const struct Sprite *player = &gSprites[gPlayerAvatar.spriteId];

    sprite->x = player->x + 16;
    sprite->y = player->y;
    sprite->invisible = player->invisible;
    sprite->oam.priority = player->oam.priority;
    sprite->subpriority = player->subpriority;
    UpdateMonIconFrame(sprite);
}

static bool TestExtSpriteAlive(void)
{
    return sTestExtSprite < MAX_SPRITES && gSprites[sTestExtSprite].inUse
        && gSprites[sTestExtSprite].callback == SpriteCB_TestExtPalette
        && IndexOfSpritePaletteExtTag(TEST_EXT_TAG) != 0xFF;
}

static void TestExtSpriteCreate(void)
{
    u16 species = SPECIES_ZIGZAGOON;
    u32 personality = 0;
    const u16 *icon;
    u8 slot, spriteId;

    if (gPlayerPartyCount != 0)
    {
        sTestExtMon %= gPlayerPartyCount;
        species = GetMonData(&gPlayerParty[sTestExtMon], MON_DATA_SPECIES_OR_EGG);
        personality = GetMonData(&gPlayerParty[sTestExtMon], MON_DATA_PERSONALITY);
    }
    icon = Port_ResolveAssetPointerSized(gMonIconPaletteTable[GetValidMonIconPalIndex(species)].data,
                                         PLTT_SIZE_4BPP);
    for (unsigned i = 0; i < 16; ++i)
    {
        u16 c = icon[i];
        sTestExtColors[i] = ((c >> 5) & 31) | (((c >> 10) & 31) << 5) | ((c & 31) << 10);
    }
    slot = LoadSpritePaletteExt(&(const struct SpritePalette){sTestExtColors, TEST_EXT_TAG});
    if (slot == 0xFF)
    {
        CtrLog_Write(CTR_LOG_GAME, "ext palette test: no ext palette free");
        sTestExtSprite = MAX_SPRITES;
        return;
    }
    UpdateSpritePaletteExtWithWeather(slot);
    spriteId = CreateMonIcon(species, SpriteCB_TestExtPalette, 0, 0, 0, personality, TRUE);
    if (spriteId >= MAX_SPRITES)
    {
        FreeSpritePaletteByTag(TEST_EXT_TAG);
        sTestExtSprite = MAX_SPRITES;
        return;
    }
    sTestExtSprite = spriteId;
    /* CreateMonIcon leaves the template pointing at its stack. */
    gSprites[spriteId].template = &gDummySpriteTemplate;
    gSprites[spriteId].coordOffsetEnabled = TRUE;
    /* Bound by hand, as an object event's sprite will be: the icon's template
     * names the icon's tag, not this one. */
    SetSpriteExtPalette(&gSprites[spriteId], slot);
    CtrLog_Write(CTR_LOG_GAME, "ext palette test: species %u on ext palette %u", species, slot);
    SpriteCB_TestExtPalette(&gSprites[spriteId]);
}

static void TestExtSpriteDestroy(void)
{
    if (sTestExtSprite < MAX_SPRITES && gSprites[sTestExtSprite].inUse
     && gSprites[sTestExtSprite].callback == SpriteCB_TestExtPalette)
        FreeAndDestroyMonIconSprite(&gSprites[sTestExtSprite]);
    if (IndexOfSpritePaletteExtTag(TEST_EXT_TAG) != 0xFF)
        FreeSpritePaletteByTag(TEST_EXT_TAG);
    sTestExtSprite = MAX_SPRITES;
}

/*
 * Commands from TEST_EXT_COMMANDS, one a file, read while the player walks
 * freely and removed once read, to reach each case of the extended palettes'
 * console checks without walking there: "weather N" (as a map's script
 * sets it: SetSavedWeather, DoCurrentWeather), "warp GROUP NUM X Y" (through
 * the warp's fade), "battle" (a wild Zigzagoon), "sweet" (Sweet Scent from the
 * first mon), "fade" (the fade cycle now) and "auto 0/1" (the fade cycle every
 * ten seconds off/on). True when the command takes the player's controls.
 */
#define TEST_EXT_COMMANDS CTR_DATA_DIR "ext_test.txt"
static bool8 sTestExtAuto = TRUE;

static bool TestExtCommand(void)
{
    static u8 sPoll;
    char line[64];
    unsigned a, b, c, d;
    size_t got;
    FILE *file;

    if (++sPoll < 30)
        return FALSE;
    sPoll = 0;
    file = fopen(TEST_EXT_COMMANDS, "rb");
    if (file == NULL)
        return FALSE;
    got = fread(line, 1, sizeof(line) - 1, file);
    fclose(file);
    remove(TEST_EXT_COMMANDS);
    line[got] = '\0';
    line[strcspn(line, "\r\n")] = '\0';
    CtrLog_Write(CTR_LOG_GAME, "ext palette test: command '%s'", line);
    if (sscanf(line, "weather %u", &a) == 1)
    {
        SetSavedWeather(a);
        DoCurrentWeather();
    }
    else if (sscanf(line, "warp %u %u %u %u", &a, &b, &c, &d) == 4)
    {
        SetWarpDestination(a, b, WARP_ID_NONE, c, d);
        DoWarp();
        return TRUE;
    }
    else if (strcmp(line, "battle") == 0)
    {
        CreateScriptedWildMon(SPECIES_ZIGZAGOON, 5, 0);
        BattleSetup_StartScriptedWildBattle();
        return TRUE;
    }
    else if (strcmp(line, "sweet") == 0)
    {
        gFieldEffectArguments[0] = 0;
        FieldEffectStart(FLDEFF_SWEET_SCENT);
        return TRUE;
    }
    else if (strcmp(line, "fade") == 0)
        sTestExtWalked = 600;
    else if (sscanf(line, "auto %u", &a) == 1)
        sTestExtAuto = a != 0;
    return FALSE;
}

/*
 * Once a second with no fade running, the colours of the ext palette and of
 * its model, OBJ palette 2, against what the weather's colour map makes of
 * their unfaded ones now (each put back after): a palette left out of a copy
 * or a fade (Sweet Scent, fadescreenswapbuffers) shows as ext colours off while
 * the model's are right. Logged when either is off, and every ten seconds.
 */
static void TestExtCheck(void)
{
    static u16 sTicks, sReports;
    u16 faded[16], model[16];
    unsigned extOff = 0, modelOff = 0, i;
    u8 slot = IndexOfSpritePaletteExtTag(TEST_EXT_TAG);
    u16 ext = PLTT_EXT_ID(slot), npc = OBJ_PLTT_ID(PLTT_EXT_MODEL);

    if (++sTicks < 60 || slot == 0xFF || gPaletteFade.active || !IsWeatherNotFadingIn()
     || gWeatherPtr->palProcessingState == WEATHER_PAL_STATE_SCREEN_FADING_OUT)
        return;
    sTicks = 0;
    memcpy(faded, &gPlttBufferFaded[ext], sizeof(faded));
    UpdateSpritePaletteExtWithWeather(slot);
    for (i = 0; i < 16; i++)
        extOff += gPlttBufferFaded[ext + i] != faded[i];
    memcpy(&gPlttBufferFaded[ext], faded, sizeof(faded));
    /* ApplyWeatherColorMapToPal on the model applies the ext palettes too. */
    memcpy(model, &gPlttBufferFaded[npc], sizeof(model));
    ApplyWeatherColorMapToPal(16 + PLTT_EXT_MODEL);
    for (i = 0; i < 16; i++)
        modelOff += gPlttBufferFaded[npc + i] != model[i];
    memcpy(&gPlttBufferFaded[npc], model, sizeof(model));
    memcpy(&gPlttBufferFaded[ext], faded, sizeof(faded));
    if (extOff || modelOff || ++sReports >= 10)
    {
        sReports = 0;
        CtrLog_Write(CTR_LOG_GAME, "ext palette test: check ext %u/16 off, model %u/16 off "
                     "(weather %u, colour map %d, state %u)", extOff, modelOff, gWeatherPtr->currWeather,
                     gWeatherPtr->colorMapIndex, gWeatherPtr->palProcessingState);
    }
}

/* Run at the start of a frame, before the game's tasks and its palette fade. */
static void TestExtPalette(void)
{
    bool calm;

    if (gMain.callback2 != CB2_Overworld || gPlayerAvatar.spriteId >= MAX_SPRITES)
    {
        if (sTestExtState != TEST_EXT_WALK)
            UnlockPlayerFieldControls();
        sTestExtState = TEST_EXT_WALK;
        return;
    }
    calm = !gPaletteFade.active && IsWeatherNotFadingIn();
    switch (sTestExtState)
    {
    case TEST_EXT_WALK:
        if (!calm)
            break;
        if (!TestExtSpriteAlive())
        {
            TestExtSpriteDestroy();
            TestExtSpriteCreate();
        }
        TestExtCheck();
        if (ArePlayerFieldControlsLocked() || ScriptContext_IsEnabled())
            break;
        if (TestExtCommand())
            break;
        if (sTestExtWalked < 600 && (!sTestExtAuto || ++sTestExtWalked < 600))
            break;
        sTestExtWalked = 0;
        LockPlayerFieldControls();
        memcpy(sTestExtUnfaded, gPlttBufferUnfaded, sizeof(sTestExtUnfaded));
        FadeScreen(FADE_TO_BLACK, 0);
        sTestExtState = TEST_EXT_FADING_OUT;
        break;
    case TEST_EXT_FADING_OUT:
        if (gPaletteFade.active)
            break;
        memcpy(gPlttBufferUnfaded, sTestExtUnfaded, sizeof(sTestExtUnfaded));
        TestExtSpriteDestroy();
        ++sTestExtMon;
        TestExtSpriteCreate();
        FadeScreen(FADE_FROM_BLACK, 0);
        sTestExtState = TEST_EXT_FADING_IN;
        break;
    case TEST_EXT_FADING_IN:
        if (!calm)
            break;
        UnlockPlayerFieldControls();
        sTestExtState = TEST_EXT_WALK;
        break;
    }
}
#endif

#ifdef CTR_MEASURE_AID
/*
 * Measurement aid (-DCTR_MEASURE_AID): measure.txt in the played scenario's
 * folder (a console queue gives each run its own), else
 * sdmc:/3ds/emerald3ds/measure.txt. Read once at boot, one step a line, each
 * run in order once its frame has come and the player walks freely: "FRAME
 * warp GROUP NUM X Y" or "FRAME battle" (a wild Zigzagoon). One build reaches
 * every measured place.
 */
static void MeasureAid(void)
{
    static struct { u32 frame; u8 battle, to[4]; } sSteps[8];
    static u8 sCount, sNext, sRead;

    if (!sRead)
    {
        const char *save = CtrScenario_SavePath();
        const char *slash = save == NULL ? NULL : strrchr(save, '/');
        char line[128];
        FILE *file = NULL;
        unsigned f, g, n, x, y;

        sRead = 1;
        if (slash != NULL && strlen(save) < sizeof(line))
        {
            size_t prefixSize = (size_t)(slash - save) + 1;
            if (prefixSize <= sizeof(line) - sizeof("measure.txt"))
            {
                memcpy(line, save, prefixSize);
                memcpy(line + prefixSize, "measure.txt", sizeof("measure.txt"));
                file = fopen(line, "r");
            }
        }
        if (file == NULL)
            file = fopen(CTR_DATA_DIR "measure.txt", "r");
        while (file != NULL && sCount < ARRAY_COUNT(sSteps) && fgets(line, sizeof(line), file))
        {
            if (sscanf(line, "%u warp %u %u %u %u", &f, &g, &n, &x, &y) == 5)
                sSteps[sCount++] = (typeof(sSteps[0])){f, 0, {g, n, x, y}};
            else if (sscanf(line, "%u battle", &f) == 1)
                sSteps[sCount++] = (typeof(sSteps[0])){f, 1, {0}};
        }
        if (file != NULL)
            fclose(file);
        CtrLog_Write(CTR_LOG_GAME, "measure aid: %u steps", sCount);
    }
    if (sNext >= sCount || sFrames < sSteps[sNext].frame || gMain.callback2 != CB2_Overworld
     || gPaletteFade.active || ArePlayerFieldControlsLocked() || ScriptContext_IsEnabled())
        return;
    CtrLog_Write(CTR_LOG_GAME, "measure aid: step %u at frame %lu", sNext, (unsigned long)sFrames);
    if (sSteps[sNext].battle)
    {
        CreateScriptedWildMon(SPECIES_ZIGZAGOON, 5, 0);
        BattleSetup_StartScriptedWildBattle();
    }
    else
    {
        const u8 *to = sSteps[sNext].to;

        SetWarpDestination(to[0], to[1], WARP_ID_NONE, to[2], to[3]);
        DoWarp();
    }
    sNext++;
}
#endif

/*
 * After a door or a warp the voxel field is black while it builds the new
 * map (3ds_video.c, CtrVideoStats.warmupBlack; ctr_voxel.c, the warm-up),
 * which can outlast the game's fade in from black - and the exit through a door
 * (field_screen_effect.c, Task_ExitDoor) waits for that fade alone: the door
 * had opened, the player stepped out and the door closed behind the black
 * before the first picture. While the frame just shown was that black, the
 * fade in waits with it: palette.c asks Port_HoldPaletteFade at its delay
 * gate, between two whole steps, and a held step is a delay frame. (Not
 * gPaletteFade.bufferTransferDisabled: under PORT_BRIDGE UpdatePaletteFade
 * does not wait for the last step's transfer, so that switch froze PLTT and
 * left the fade - and the door - running.) The game is not stopped - the
 * music, the tasks, the scripts run on; only what waits for the fade waits
 * longer, and the world, once there, fades in from black as in 2D.
 *
 * Nothing the hold stops can keep it on: the black ends with the warm-up
 * (ctr_voxel.c, VOXEL_WARMUP_FRAMES, 180, set again only by another cut),
 * which builds the world whatever the fade does; FIELD_FADE_HOLD_MAX lets go
 * after that many presented frames, and is not started again before that
 * black is over. Hidden logical frames do not advance the warm-up or this
 * bound: fast-forward and real-time catch-up keep the fade held between
 * pictures. A fade out, a fast or hardware fade and a weather fade (rain:
 * field_weather.c, which does not use gPaletteFade) are not held.
 *
 * Only the warm-up's black: a frame whose voxel world was not drawn while
 * the 2D terrain was left stale (FieldCamera_TerrainStale) is black too
 * (CTR_ROUTE_BLANK), but held for it, the fade would move by a frame against
 * the VBlank's Random() calls, and the game's timing would depend on whether
 * the port had drawn the terrain.
 */
#define FIELD_FADE_HOLD_MAX 240u

static bool FieldFadeHold(bool blankField, bool fadingIn, u32 heldFrames)
{
    return blankField && fadingIn && heldFrames < FIELD_FADE_HOLD_MAX;
}

bool8 Port_HoldPaletteFade(void)
{
    return sFadeHeld && gPaletteFade.active && gPaletteFade.yDec;
}

/*
 * The Fly cinematic (3ds_video.c, voxel_fly.c). The game's Fly asks, from
 * the bird's swoop with the player on it (field_effect.c), whether the bird
 * is to hover: the first ask of a flight starts the cinematic, with the way
 * from this map's region-map place to the destination's, and the bird hangs
 * on while the camera climbs into the cloud. Only Fly out: the bird of the
 * landing (FLDEFF_FLY_IN) swoops in the same way and is never held. Then the
 * landing asks whether to wait (Task_FlyIntoMap) while the camera comes down
 * out of the cloud over the new map.
 */
static void FlyDirection(float *dirX, float *dirZ)
{
    const struct MapHeader *to = GetDestinationWarpMapHeader();
    u8 from = gMapHeader.regionMapSectionId;
    u8 dest = to != NULL ? to->regionMapSectionId : MAPSEC_NONE;

    *dirX = 0.0f;
    *dirZ = -1.0f;
    if (from >= MAPSEC_NONE || dest >= MAPSEC_NONE)
        return;
    /* Region-map cells, x east and y south: the voxel world's +X and +Z. */
    *dirX = ((float)gRegionMapEntries[dest].x + gRegionMapEntries[dest].width * 0.5f)
          - ((float)gRegionMapEntries[from].x + gRegionMapEntries[from].width * 0.5f);
    *dirZ = ((float)gRegionMapEntries[dest].y + gRegionMapEntries[dest].height * 0.5f)
          - ((float)gRegionMapEntries[from].y + gRegionMapEntries[from].height * 0.5f);
}

bool8 Port_FlyHover(void)
{
    if (!FieldEffectActiveListContains(FLDEFF_USE_FLY) || FieldEffectActiveListContains(FLDEFF_FLY_IN))
        return FALSE;
    if (!sFlyAsked)
    {
        float dirX, dirZ;

        sFlyAsked = true;
        if (!FieldEffect_FlyEnhanced())
            return FALSE; /* ENHANCED FLYING off, or the 2D field: the GBA's Fly */
        FlyDirection(&dirX, &dirZ);
        if (!CtrVideo_FlyBegin(dirX, dirZ))
            return FALSE;
    }
    return CtrVideo_FlyHovers();
}

/* The landing waits on the camera, which the video steps as it draws: if
 * that stopped (no picture made for that long), the game is not held for
 * ever - the cinematic is dropped and the bird lands as the GBA's. Past the
 * longest stay a flight can have (the sky scene, then the cloud's limit). */
#define FLY_BUSY_MAX_FRAMES 1200u

bool8 Port_FlyBusy(void)
{
    if (!CtrVideo_FlyBusy())
    {
        sFlyBusyFrames = 0;
        return FALSE;
    }
    if (++sFlyBusyFrames < FLY_BUSY_MAX_FRAMES)
        return TRUE;
    CtrLog_Write(CTR_LOG_GAME, "fly: the landing waited %u frames, the cinematic is dropped", sFlyBusyFrames);
    sFlyBusyFrames = 0;
    CtrVideo_FlyCancel();
    return FALSE;
}

/* The port's Fly (field_effect.c, asked once as the Fly begins): with the
 * ENHANCED FLYING option on, and only where the cinematic can play - the
 * voxel field, nothing else under way. Otherwise the GBA's Fly, all of it:
 * the bird, westwards, the banner, the follower walking on. */
bool8 Port_FlyEnhanced(void)
{
    return CtrFlySky_Cinematic() && CtrVideo_FlyPossible();
}

/* The destination lies east: the Pokemon and its rider go out to the right
 * and come in from the left (the GBA's Fly always goes west). Asked as the
 * flight out begins, while the destination warp is set. */
bool8 Port_FlyEast(void)
{
    float dirX, dirZ;

    FlyDirection(&dirX, &dirZ);
    return dirX > 0.0f;
}

bool8 Port_FlyLanding(u8 *share)
{
    float s;

    if (!CtrVideo_FlyLanding(&s))
        return FALSE;
    *share = (u8)(s * 255.0f + 0.5f);
    return TRUE;
}

/*
 * The sky scene's music: the old map's fades out into the middle of the
 * flight and the new map's fades in from there, whenever in the scene the
 * warp happens (the cloud is the load screen; the GBA's Fly cut from the one
 * to the other as the new map was entered). m4a fades in 16 steps of `speed`
 * frames. Where both maps have the same music it plays on.
 */
#define FLY_MUSIC_SPEED 4u
#define FLY_MUSIC_FADE_FRAMES (16u * FLY_MUSIC_SPEED)

/* Asked as the map flown to is entered (FieldCallback_FlyIntoMap). */
bool8 Port_FlyMusicLater(void)
{
    unsigned frame, frames;

    if (!CtrVideo_FlySky(&frame, &frames))
        return FALSE;
    sFlyMusicLater = true;
    return TRUE;
}

/* The new map's music: faded in after the old one's fade, or, where that
 * played on (the same music, or no fade yet), as the GBA's Fly starts it. */
static void FlyMusicIn(void)
{
    if (GetCurrentMapMusic() == 0)
        Overworld_FadeInSpecialMapMusic(FLY_MUSIC_SPEED);
    else
        Overworld_PlaySpecialMapMusic();
}

static void FlyMusic(void)
{
    unsigned frame, frames;

    if (!CtrVideo_FlySky(&frame, &frames))
    {
        /* The scene over, or dropped, with the new map's music still owed:
         * now, faded in from wherever the old one has got to. */
        if (sFlyMusicLater)
            FlyMusicIn();
        sFlyMusicOut = sFlyMusicLater = false;
        return;
    }
    if (!sFlyMusicOut && frame + FLY_MUSIC_FADE_FRAMES >= frames / 2u)
    {
        u16 playing = GetCurrentMapMusic();

        /* Once a flight: after the fade the music playing is none. */
        sFlyMusicOut = true;
        if (playing != 0 && playing != GetWarpDestinationMusic() && FlagGet(FLAG_DONT_TRANSITION_MUSIC) != TRUE)
        {
            FadeOutMapMusic(FLY_MUSIC_SPEED);
            CtrLog_Write(CTR_LOG_GAME, "fly: music %u fades out at sky frame %u", playing, frame);
        }
    }
    if (sFlyMusicLater && frame >= frames / 2u)
    {
        sFlyMusicLater = false;
        FlyMusicIn();
        CtrLog_Write(CTR_LOG_GAME, "fly: new map's music in at sky frame %u", frame);
    }
}

/* The flight's start as the port plays it (field_effect.c: the Pokemon out
 * of its ball beside the player, the hop onto its back, the take-off) in
 * place of the GBA's banner and bird out of the ball: with the port's Fly
 * (field_effect.c asks it only then). */
bool8 Port_FlyIntro(void)
{
    return TRUE;
}


/* settings.txt fly_demo=1: the game flies on its own, to two places in turn,
 * a few seconds after each landing - for watching the start and the landing
 * frame by frame from outside (no hands needed). */
static void FlyDemo(void)
{
    static const u16 sPlaces[][2] = {{13, 0}, {10, 1}};
    static unsigned sNext, sWait;
    static int sOn = -1; /* the setting, read once */
    u8 slot;

    if (sOn < 0)
        sOn = CtrSettings_GetInt("fly_demo", 0) != 0;
    if (!sOn)
        return;
    /* Not in the field yet (the title, the menu): A, now and then, through
     * to the saved game. */
    if (gMain.callback2 != CB2_Overworld && !FieldEffectActiveListContains(FLDEFF_USE_FLY)
     && !FieldEffectActiveListContains(FLDEFF_FLY_IN))
    {
        if (++sWait % 40 == 0)
            CtrInput_Inject(1); /* A */
        return;
    }
    if (gMain.callback2 != CB2_Overworld
     || FieldEffectActiveListContains(FLDEFF_USE_FLY) || FieldEffectActiveListContains(FLDEFF_FLY_IN)
     || gPaletteFade.active || ArePlayerFieldControlsLocked())
    {
        sWait = 0;
        return;
    }
    if (++sWait < 240)
        return;
    sWait = 0;
    for (slot = 0; slot < PARTY_SIZE; slot++)
        if (MonKnowsMove(&gPlayerParty[slot], MOVE_FLY))
            break;
    if (slot >= PARTY_SIZE)
        return;
    CtrLog_Write(CTR_LOG_GAME, "fly demo: to %u (%u) by %u", sPlaces[sNext][0], sPlaces[sNext][1], slot);
    CtrParty_Fly(slot, sPlaces[sNext][0], (u8)sPlaces[sNext][1]);
    sNext = (sNext + 1) % ARRAY_COUNT(sPlaces);
}

static void FlyFrame(void)
{
    static bool sFlyInSeen;
    bool flyIn = FieldEffectActiveListContains(FLDEFF_FLY_IN);

    FlyDemo();

    /* Asked once a flight: the next Fly asks again. The sky scene's files
     * are read as the flight starts, under the field move's banner. */
    {
        static bool sUseFlySeen;
        bool useFly = FieldEffectActiveListContains(FLDEFF_USE_FLY);

        if (!useFly)
            sFlyAsked = false;
        else if (!sUseFlySeen && FieldEffect_FlyEnhanced())
            CtrFlySky_Prefetch();
        sUseFlySeen = useFly;
    }

    /* The landing's first frame: the region's weather over the new map,
     * only after a sky that showed it - this flight's (the port's Fly; a
     * GBA's never asks the video, whose answer is the last flight's). */
    if (flyIn && !sFlyInSeen && FieldEffect_FlyEnhanced() && CtrVideo_FlySkyShown())
        CtrFlySky_Arrive();
    /* The landing over: files read for a scene that never played go too. */
    if (!flyIn && sFlyInSeen && !CtrVideo_FlyActive())
        CtrFlySky_Release();

    sFlyInSeen = flyIn;
    CtrFlySky_ArriveTick();
    FlyMusic();
}


static void HoldFieldFade(void)
{
    const CtrVideoStats *video = CtrVideo_GetStats();
    bool presented = video->frames != sFadeLastVideoFrame;
    sFadeLastVideoFrame = video->frames;
    bool blank = video->mode == CTR_MODE_FIELD_VOXEL && video->warmupBlack && CtrGame_IsOverworld();
    bool hold = FieldFadeHold(blank, gPaletteFade.active && gPaletteFade.yDec, sFadeHeldFrames);

    if (hold)
    {
        if (!sFadeHeld)
            CtrLog_Write(CTR_LOG_VIDEO, "field fade in held for the voxel world (frame %lu)",
                         (unsigned long)sFrames);
        sFadeHeld = true;
        if (presented)
            ++sFadeHeldFrames;
        return;
    }
    if (sFadeHeld)
        CtrLog_Write(CTR_LOG_VIDEO, "field fade in let go after %lu presented frames%s", (unsigned long)sFadeHeldFrames,
                     sFadeHeldFrames >= FIELD_FADE_HOLD_MAX ? " (the bound)" : "");
    sFadeHeld = false;
    /* Counted per black: the bound is not started again until it is over. */
    if (!blank)
        sFadeHeldFrames = 0;
}

/* What the frame's record says of the game (3ds_prof.c): the battle animation
 * playing, whether it is a double battle, and the sprites in use. */
const u8 *const *Port_BattleAnimPlaying(u16 *id);
extern const u8 *const gBattleAnims_Moves[], *const gBattleAnims_General[];
extern const u8 *const gBattleAnims_Special[], *const gBattleAnims_StatusConditions[];

static void ProfBattleFrame(void)
{
    const u8 *const *table;
    unsigned sprites = 0, battle = 0, kind = PORT_ANIM_NONE;
    u16 id;

    if (!Port_ProfOn())
        return;
    table = Port_BattleAnimPlaying(&id);
    if (table != NULL)
        kind = table == gBattleAnims_Moves ? PORT_ANIM_MOVE : table == gBattleAnims_General ? PORT_ANIM_GENERAL
             : table == gBattleAnims_Special ? PORT_ANIM_SPECIAL : PORT_ANIM_STATUS;
    if (gMain.inBattle)
        battle = PORT_BATTLE_IN | ((gBattleTypeFlags & BATTLE_TYPE_DOUBLE) ? PORT_BATTLE_DOUBLE : 0);
    for (unsigned i = 0; i < MAX_SPRITES; ++i)
        sprites += gSprites[i].inUse;
    Port_ProfBattle(kind, table != NULL ? id : 0, battle, sprites);
}

void CtrGame_WaitFrame(void)
{
    static MainCallback lastCallback;
    static u32 nextReport;

    /* The boot crash reported on hardware happens between AgbMain and the first
     * logged frame, so the first frames are traced step by step. */
    if (sFrames < 4)
        CtrLog_Write(CTR_LOG_GAME, "frame %lu: game reached VBlank wait", (unsigned long)sFrames);
    Port_ProfScene((const void *)gMain.callback2);
    ProfBattleFrame();
#ifdef CTR_RA_DIAGNOSTIC
    if ((gMain.callback2 == CB2_Overworld || gMain.inBattle || CtrRaGame_IsMinigameActive()) && !CtrScenario_Active()) {
#ifdef CTR_RA_OFFLINE_REPLAY
        extern void CtrRaOffline_Frame(void);
        CtrRaOffline_Frame();
#endif
        if (sFrames % 120 == 0)
            CtrRaGame_Diagnostic();
    }
#endif
#ifdef CTR_RA_PREVIEW
    CtrRaDevice_Frame((gMain.callback2 == CB2_Overworld || gMain.inBattle || CtrRaGame_IsMinigameActive()) && !CtrScenario_Active());
#endif
    /* The battle scene itself, not the bag, party or summary it opens: it has
     * its own speed and keys (3ds_platform.c). */
    CtrPlatform_SetBattleScene(gMain.inBattle && gMain.callback2 == BattleMainCB2);
    /* Before the frame is drawn: the copies made this frame get theirs. */
    CtrSprites_Track();
#ifdef CTR_STEREO_BATTLE
    /* Preserve the regular game frame when stereoscopic mons are disabled. */
    if (CtrStereoBattle_Enabled()) CtrStereoMonGame_Frame();
#endif
    CtrCycle_Frame();
    CtrPlatform_EndFrame();
    /* What the frame just shown was decides the game's next fade step. */
    HoldFieldFade();
    FlyFrame();
    if (sFrames < 4)
    {
        CtrPlatform_ReportMemory("after present");
        CtrLog_Write(CTR_LOG_VIDEO, "DISPCNT=%04x BG0=%04x BG1=%04x BG2=%04x BG3=%04x",
                     GetGpuReg(REG_OFFSET_DISPCNT), GetGpuReg(REG_OFFSET_BG0CNT),
                     GetGpuReg(REG_OFFSET_BG1CNT), GetGpuReg(REG_OFFSET_BG2CNT),
                     GetGpuReg(REG_OFFSET_BG3CNT));
    }
    if (!CtrPlatform_BeginFrame())
    {
        CtrPlatform_Shutdown();
        exit(0);
    }
    if (CtrScenario_Active())
        ScenarioCheckpoints();
#ifdef CTR_TEST_SWOOP
    /* Azahar aid (-DCTR_TEST_SWOOP=frame): the swoop between the voxel world
     * and the 2D field, every way it starts - the 3D option off, then on
     * again, then a warp into a house and one back out. */
    {
        static unsigned step;
        static u32 at;

        if (step < 11 && sFrames >= CTR_TEST_SWOOP && gMain.callback2 == CB2_Overworld
            && !ArePlayerFieldControlsLocked() && sFrames - at >= 150)
        {
            at = sFrames;
            switch (step++)
            {
            case 0: /* out of doors first, wherever the save stands */
                SetWarpDestination(MAP_GROUP(MAP_LITTLEROOT_TOWN), MAP_NUM(MAP_LITTLEROOT_TOWN), WARP_ID_NONE, 5, 9);
                DoWarp();
                break;
            /* The option toggled as the player does it: OPTIONS on the bottom
             * screen, then its VOXEL 3D row tapped, off and on; in the middle
             * of Littleroot at 90%, at its west edge at 100%, in Oldale. */
            case 1: CtrBottom_TestSwoop(0); break;
            case 2: case 5: case 8: CtrBottom_TestSwoop(1); break;
            case 3: case 6: case 9: CtrBottom_TestSwoop(1); break;
            case 4:
                CtrSettings_ApplyLine("voxel_zoom=100");
                SetWarpDestination(MAP_GROUP(MAP_LITTLEROOT_TOWN), MAP_NUM(MAP_LITTLEROOT_TOWN), WARP_ID_NONE, 1, 9);
                DoWarp();
                break;
            case 7:
                SetWarpDestination(MAP_GROUP(MAP_OLDALE_TOWN), MAP_NUM(MAP_OLDALE_TOWN), WARP_ID_NONE, 8, 10);
                DoWarp();
                break;
            case 10:
                SetWarpDestination(MAP_GROUP(MAP_LITTLEROOT_TOWN_BRENDANS_HOUSE_1F),
                                   MAP_NUM(MAP_LITTLEROOT_TOWN_BRENDANS_HOUSE_1F), WARP_ID_NONE, 4, 8);
                DoWarp();
                break;
            }
        }
    }
#endif
#ifdef CTR_TEST_BATTLE
    /* Azahar measurement aid (-DCTR_TEST_BATTLE=frame): a wild battle from
     * wherever the save stands, once the field is up at that frame. */
    {
        static bool started;

        if (!started && sFrames >= CTR_TEST_BATTLE && gMain.callback2 == CB2_Overworld)
        {
            started = true;
            CreateScriptedWildMon(SPECIES_ZIGZAGOON, 5, 0);
            BattleSetup_StartScriptedWildBattle();
        }
    }
#endif
#ifdef CTR_TEST_EVOLUTION
    /* Azahar aid (-DCTR_TEST_EVOLUTION=frame): the first party member evolves
     * into Ivysaur's scene (species swapped for the sprite only) once the
     * field is up at that frame. */
    {
        static bool started;

        if (!started && sFrames >= CTR_TEST_EVOLUTION && gMain.callback2 == CB2_Overworld)
        {
            started = true;
            BeginEvolutionScene(&gPlayerParty[0], SPECIES_IVYSAUR, TRUE, 0);
        }
    }
#endif
#ifdef CTR_MEASURE_AID
    MeasureAid();
#endif
#ifdef CTR_TEST_EXT_PALETTE
    TestExtPalette();
#endif
    /* Touch was just scanned and the game has not read its keys yet. */
    {
        uint64_t start = CtrPlatform_Ticks();

        CtrBottom_Frame();
        CtrDexTopGame_Frame();
        CtrPlatform_NoteBottom(CtrPlatform_TickMs(CtrPlatform_Ticks() - start));
    }

    /* Which screen the game is on, and what the resource layer is doing for it.
     * A callback change is the only unambiguous marker of progress in the log.
     * Only with a log to write it to: without one, mallinfo and the tilemaps'
     * count still ran every 600 frames and at every callback change, for lines
     * that went nowhere. */
    if (CtrLog_Enabled() && (gMain.callback2 != lastCallback || sFrames >= nextReport))
    {
        const struct CtrAssetStats *stats = CtrAssets_GetStats();

        /* Every ten seconds, the heap's room too: what the caches may still take. */
        if (sFrames >= nextReport)
            CtrPlatform_ReportMemory("now");
        lastCallback = gMain.callback2;
        nextReport = sFrames + 600;
        CtrLog_Write(CTR_LOG_VIDEO, "DISPCNT=%04x BG0=%04x BG1=%04x BG2=%04x BG3=%04x",
                     GetGpuReg(REG_OFFSET_DISPCNT), GetGpuReg(REG_OFFSET_BG0CNT),
                     GetGpuReg(REG_OFFSET_BG1CNT), GetGpuReg(REG_OFFSET_BG2CNT),
                     GetGpuReg(REG_OFFSET_BG3CNT));
        ReportTilemapFill();
        {
            /* What the renderer actually reads: the applied register bank, not
             * the buffered value the game wrote. */
            const u16 *applied = (const u16 *)REG_BASE;
            CtrLog_Write(CTR_LOG_VIDEO, "applied BG0=%04x BG1=%04x BG2=%04x BG3=%04x "
                         "HOFS=%u/%u/%u/%u VOFS=%u/%u/%u/%u",
                         applied[0x08 / 2], applied[0x0a / 2], applied[0x0c / 2], applied[0x0e / 2],
                         applied[0x10 / 2], applied[0x14 / 2], applied[0x18 / 2], applied[0x1c / 2],
                         applied[0x12 / 2], applied[0x16 / 2], applied[0x1a / 2], applied[0x1e / 2]);
            CtrLog_Write(CTR_LOG_VIDEO, "WIN0H=%04x WIN1H=%04x WIN0V=%04x WIN1V=%04x "
                         "WININ=%04x WINOUT=%04x",
                         applied[0x40 / 2], applied[0x42 / 2], applied[0x44 / 2],
                         applied[0x46 / 2], applied[0x48 / 2], applied[0x4a / 2]);
        }
        /* The save blocks exist only once the game has allocated them. Until
         * then gSaveBlock1Ptr is null, and reading through it faults on
         * hardware, where page zero is unmapped; an emulator that maps it
         * hides the bug. */
        const struct SaveBlock1 *save = gSaveBlock1Ptr;

        CtrLog_Write(CTR_LOG_GAME,
                     "frame=%lu cb2=%08lx state=%u map=%d/%d assets=%lu/%lu %luKiB hit=%lu miss=%lu evict=%lu err=%lu "
                     "wait=%lu fail=%lu",
                     (unsigned long)sFrames, (unsigned long)(uintptr_t)gMain.callback2,
                     gMain.state, save ? save->location.mapGroup : -1,
                     save ? save->location.mapNum : -1,
                     (unsigned long)stats->loads, (unsigned long)stats->entries,
                     (unsigned long)(stats->bytes >> 10), (unsigned long)stats->hits,
                     (unsigned long)stats->misses, (unsigned long)stats->evictions,
                     (unsigned long)stats->errors, (unsigned long)stats->waits,
                     (unsigned long)stats->failures);
    }
}

