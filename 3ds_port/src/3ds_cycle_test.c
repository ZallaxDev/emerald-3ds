/*
 * Scene cycling for the GPU memory gate of phase F2 (-DCTR_CYCLE_TEST=cycles):
 * "100 scene cycles and a long session without a failure, corruption or loss
 * of 3D". Built only for that test; an ordinary build has none of it.
 *
 * From the player's save it presses A until the field is up, then cycles: the
 * voxel world on or off, the battle over it on or off and the 3D slider at 0
 * or 1 (the eight combinations in turn), a few seconds of field, a wild
 * battle, out of it by RUN (the action cursor set to it, A pressed), and back
 * to the field. Each cycle is logged; the frame profile's segments say how
 * much 3D each scene showed and GPUMEM what failed. The settings it changes
 * are not saved, and the game is never saved.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "global.h"
#include "main.h"
#include "battle.h"
#include "battle_setup.h"
#include "battle_interface.h"
#include "script_pokemon_util.h"
#include "overworld.h"
#include "constants/species.h"
#include "constants/opponents.h"
#include "trainer_see.h"
#include "pokemon.h"
#include "string_util.h"
#include "3ds_platform.h"

#ifdef CTR_CYCLE_TEST

extern u8 gActionSelectionCursor[MAX_BATTLERS_COUNT];

#define CYCLE_FIELD_FRAMES 300
#define CYCLE_PRESS_EVERY 20

static u32 sFrame, sFieldSince, sCycle, sBattles;
static bool8 sStarted, sInBattle, sPress;

void CtrCycle_Frame(void)
{
    bool8 field = gMain.callback2 == CB2_Overworld && !gMain.inBattle;

    ++sFrame;
    if (!sStarted)
    {
        sStarted = TRUE;
        CtrSettings_Freeze();
        CtrSettings_ApplyLine("speed=1");
        CtrLog_Write(CTR_LOG_GAME, "CYCLE test: %u cycles", (unsigned)CTR_CYCLE_TEST);
    }
    sPress = FALSE;
    if (gMain.inBattle)
    {
        if (!sInBattle)
            ++sBattles;
        sInBattle = TRUE;
        for (unsigned i = 0; i < MAX_BATTLERS_COUNT; ++i)
            gActionSelectionCursor[i] = 3;
        sPress = (sFrame % CYCLE_PRESS_EVERY) < 2;
        sFieldSince = 0;
        return;
    }
    sInBattle = FALSE;
    if (!field)
    {
        /* The title and the main menu: CONTINUE is the default. */
        sPress = sCycle == 0 && (sFrame % 40) < 2;
        sFieldSince = 0;
        return;
    }
    if (!sFieldSince)
    {
        unsigned k = sCycle;
        char line[32];

        if (sCycle == CTR_CYCLE_TEST)
        {
            CtrLog_Write(CTR_LOG_GAME, "CYCLE test done: %lu cycles, %lu battles", (unsigned long)sCycle,
                         (unsigned long)sBattles);
            CtrPlatform_RequestExit();
            sFieldSince = sFrame;
            return;
        }
        snprintf(line, sizeof(line), "voxel=%u", k & 1);
        CtrSettings_ApplyLine(line);
        snprintf(line, sizeof(line), "voxel_battle=%u", (k >> 1) & 1);
        CtrSettings_ApplyLine(line);
        CtrScenario_ForceSlider((k >> 2) & 1 ? 1.0f : 0.0f);
        CtrLog_Write(CTR_LOG_GAME, "CYCLE %u voxel=%u battle3d=%u slider=%u at frame %lu", k, k & 1, (k >> 1) & 1,
                     (k >> 2) & 1, (unsigned long)sFrame);
        sFieldSince = sFrame;
        return;
    }
    if (sCycle < CTR_CYCLE_TEST && sFrame - sFieldSince == CYCLE_FIELD_FRAMES)
    {
        ++sCycle;
        CreateScriptedWildMon(SPECIES_ZIGZAGOON, 5, 0);
        BattleSetup_StartScriptedWildBattle();
    }
}

void CtrCycle_Input(CtrInputSample *sample)
{
    if (sPress)
        sample->buttons |= 1;
}

#elif defined(CTR_FIELD_TEST)

/*
 * A list of things to do in the field, for forcing a report from a player in
 * an emulator (-DCTR_FIELD_TEST=1): A through the title, then the lines of
 * sdmc:/3ds/emerald3ds/field.txt in order, each once the field is up and the
 * player free to move:
 *
 *   warp GROUP NUM X Y       that map, on that square
 *   hold KEYS FRAMES         the GBA's keys (16 right 32 left 64 up 128 down),
 *                            pressed whatever is on the screen
 *   mash KEYS FRAMES         the same keys, 2 frames of every 20
 *   wait FRAMES
 *   flag N / unflag N        a flag of the save
 *   var N VALUE
 *   gender N                 the player a boy (0) or a girl (1), from the next map on
 *   pals                     every object on the map, its palette and whether
 *                            the colours it is drawn with are its own, logged
 *   mon SLOT SPECIES LEVEL MOVE MOVE
 *   set KEY=VALUE            a setting (settings.txt's names), not saved
 *   clear                    the end of the League: the Hall of Fame, the
 *                            credits and their save, as its script does
 *   save                     a normal save, its status logged
 *   hofpc                    the Hall of Fame on a PC
 *   battle N                 that trainer's battle (TRAINER_x), won: a hit takes
 *                            each foe, the player's own stays full
 *   legend SPECIES           that legendary's battle (SPECIES_x), with its own
 *                            transition
 *   stage KIND ID N          a battle looked at and left: KIND 0 that wild
 *                            Pokemon (SPECIES_x), 1 that trainer (TRAINER_x),
 *                            2 that wild Pokemon to the turns' first move.
 *                            Pictures N with the first message up, N + 1 with
 *                            the action menu and, of KIND 2, every 12 frames
 *                            of the move from N + 2 to N + 9
 *   eat KIB                  the heap taken until that much is left of it
 *   left LINEAR VRAM         the GPU's memory taken until those KiB are left
 *   dock SCREEN FRAMES       a button of the bottom screen's dock (SCR_x), over
 *                            whatever is up, then nothing pressed for so long
 *   key KEYS FRAMES          those keys for 4 frames, the same way
 *   tap X Y FRAMES           a touch of the bottom screen there, the same way
 *   boxes                    the PC's menu of the boxes
 *   sync                     SYNC CLOCK, the game's clock logged
 *   seed                     the game's chance the same every run from here on,
 *                            whatever a frame took: two builds' people walk alike
 *   weather N                that weather (WEATHER_x) at once
 *   slider F                 the 3D slider fixed
 *   avatar FLAGS             the player on a bike and so on (PLAYER_AVATAR_FLAG_x)
 *   icon N                   that emote over the player (FLDEFF_x)
 *   move N                   the first Pokemon's banner for that field move (FLDEFF_x)
 *   fly GROUP NUM X Y        Fly, to that map
 *   pyramid                  the Battle Pyramid: from its lobby a level 50
 *                            challenge with the first three Pokemon, as its
 *                            attendant starts one once they are chosen (it
 *                            saves); from a floor, the next
 *   shot N AFTER STEP COUNT  pictures to frames.raw (FRAME_DUMP=1 DUMP_ASKED=1)
 *                            numbered from N, COUNT of them STEP frames apart,
 *                            the first AFTER frames from now: the steps that
 *                            follow go on meanwhile, over any screen
 *   quit
 *
 * Outside the field (a battle, the credits, the title) and while a script has
 * the player, A is pressed every 40 frames.
 * Each step is logged ("FIELD test") with where the player is.
 */
#include "event_data.h"
#include "field_screen_effect.h"
#include "3ds_daynight.h"
#include "rtc.h"
#include "field_player_avatar.h"
#include "fieldmap.h"
#include "event_object_movement.h"
#include "palette.h"
#include "sprite.h"
int GameClear(void);
void *linearAlloc(size_t size);
void *vramAlloc(size_t size);
u32 linearSpaceFree(void);
u32 vramSpaceFree(void);
void AccessHallOfFamePC(void);
void *__real_malloc(size_t size);
void CtrBottom_TestDock(u8 screen);
static bool8 sDocked, sPending, sWin;
static u32 sTap;
void ShowPokemonStorageSystemPC(void);
#include "battle_setup.h"
#include "trainer_see.h"
#include "save.h"
#include "script.h"

#include "field_effect.h"
#include "field_weather.h"
#include "random.h"
#include "constants/field_effects.h"
#include "battle_pyramid.h"
#include "load_save.h"
#include "party_menu.h"
#include "constants/battle_frontier.h"

extern const u8 BattleFrontier_BattlePyramidLobby_EventScript_SaveBeforeChallenge[];
extern const u8 BattlePyramid_WarpToNextFloor[];

extern unsigned gCtrDumpAsked __attribute__((weak)); /* video/present.inc, DUMP_ASKED=1 */
static struct { u32 frame; int number, step, count; } sShots[8];

static char sLine[80];
static FILE *sSteps;

/* stage: a battle's pictures, one camera after another */
#include "script_pokemon_util.h"
#include "battle_gfx_sfx_util.h"
#include "window.h"
#include "battle_anim.h"
const u8 *const *Port_BattleAnimPlaying(u16 *id);
static u32 sStageFrames, sStageMenu, sStageMove;
static bool8 sStageOn, sStageSecond, sStageFight;
static int sStageShot;
static u32 sFrame, sFieldFrames, sLeft;
static u16 sKeys, sHeld;
static bool8 sMash, sDone, sNew, sSeeded;
static u32 sTouchUntil;
static u16 sTouchX, sTouchY;

/* The colours of the palette each object is drawn with, against its own. */
static void ReportObjectPalettes(void)
{
    for (u32 i = 0; i < OBJECT_EVENTS_COUNT; ++i)
    {
        const struct ObjectEvent *object = &gObjectEvents[i];
        const struct ObjectEventGraphicsInfo *info;
        const struct Sprite *sprite;
        const u16 *own, *drawn;
        u8 ext;

        if (!object->active) continue;
        info = GetObjectEventGraphicsInfo(object->graphicsId);
        sprite = &gSprites[object->spriteId];
        ext = GetSpriteExtPalette(sprite);
        own = ObjectEventPaletteByTag(info->paletteTag);
        if (own != NULL) own = Port_ResolveAssetPointerSized(own, PLTT_SIZE_4BPP);
        drawn = &gPlttBufferUnfaded[ext != 0xFF ? PLTT_EXT_ID(ext) : OBJ_PLTT_ID(sprite->oam.paletteNum)];
        CtrLog_Write(CTR_LOG_GAME, "FIELD pals: object %lu of map %d.%d, gfx %d at %d,%d: tag %04x in %s %d: %s",
                     (unsigned long)i, object->mapGroup, object->mapNum, object->graphicsId,
                     object->currentCoords.x - MAP_OFFSET, object->currentCoords.y - MAP_OFFSET, info->paletteTag,
                     ext != 0xFF ? "ext" : "slot", ext != 0xFF ? ext : sprite->oam.paletteNum,
                     own == NULL ? "no table palette" : memcmp(own, drawn, PLTT_SIZE_4BPP) == 0 ? "its own" : "WRONG COLOURS");
    }
}

static void FieldStep(void)
{
    int a, b, c, d, e;
    u32 value;

    CtrLog_Write(CTR_LOG_GAME, "FIELD test: frame %lu map %d.%d at %d,%d hof %lu: %s", (unsigned long)sFrame,
                 gSaveBlock1Ptr->location.mapGroup, gSaveBlock1Ptr->location.mapNum, gSaveBlock1Ptr->pos.x,
                 gSaveBlock1Ptr->pos.y, (unsigned long)GetGameStat(GAME_STAT_ENTERED_HOF), sLine);
    CtrPlatform_ReportMemory("FIELD test");
    if (sscanf(sLine, "warp %d %d %d %d", &a, &b, &c, &d) == 4)
    {
        SetWarpDestination(a, b, WARP_ID_NONE, c, d);
        DoWarp();
        ResetInitialPlayerAvatarState();
        sLeft = 60;
    }
    else if (sscanf(sLine, "hold %d %d", &a, &b) == 2 || sscanf(sLine, "mash %d %d", &a, &b) == 2)
    {
        sKeys = a;
        sLeft = b;
        sMash = sLine[0] == 'm';
    }
    else if (sscanf(sLine, "wait %d", &a) == 1) sLeft = a;
    else if (sscanf(sLine, "flag %i", &a) == 1) FlagSet(a);
    else if (sscanf(sLine, "unflag %i", &a) == 1) FlagClear(a);
    else if (sscanf(sLine, "var %i %d", &a, &b) == 2) VarSet(a, b);
    else if (sscanf(sLine, "gender %d", &a) == 1) gSaveBlock2Ptr->playerGender = a;
    else if (strncmp(sLine, "pals", 4) == 0) ReportObjectPalettes();
    else if (sscanf(sLine, "mon %d %d %d %d %d", &a, &b, &c, &d, &e) == 5)
    {
        CreateMon(&gPlayerParty[a], b, c, 31, TRUE, 0, OT_ID_PLAYER_ID, 0);
        SetMonMoveSlot(&gPlayerParty[a], d, 0);
        SetMonMoveSlot(&gPlayerParty[a], e, 1);
        CalculatePlayerPartyCount();
    }
    else if (strncmp(sLine, "set ", 4) == 0) CtrSettings_ApplyLine(sLine + 4);
    else if (strncmp(sLine, "clear", 5) == 0)
    {
        LockPlayerFieldControls();
        GameClear();
        sLeft = 60;
    }
    else if (strncmp(sLine, "save", 4) == 0)
    {
        value = TrySavingData(SAVE_NORMAL);
        CtrLog_Write(CTR_LOG_GAME, "FIELD test: save status %lu, damaged %lx", (unsigned long)value,
                     (unsigned long)gDamagedSaveSectors);
    }
    else if (strncmp(sLine, "boxes", 5) == 0)
    {
        LockPlayerFieldControls();
        ShowPokemonStorageSystemPC();
        sDocked = TRUE; /* the next step over its menu */
        sLeft = 60;
    }
    else if (strncmp(sLine, "hofpc", 5) == 0)
    {
        AccessHallOfFamePC();
        sLeft = 60;
    }
    else if (sscanf(sLine, "battle %d", &a) == 1)
    {
        gNoOfApproachingTrainers = 1;
        gTrainerBattleOpponent_A = a;
        gSaveBlock2Ptr->optionsBattleStyle = OPTIONS_BATTLE_STYLE_SET; /* no question between two foes */
        BattleSetup_StartTrainerBattle();
        sWin = TRUE;
        sLeft = 60;
    }
    else if (sscanf(sLine, "stage %d %d %d", &a, &b, &c) == 3)
    {
        sStageShot = c;
        sStageOn = TRUE;
        sStageFrames = sStageMenu = sStageMove = 0;
        sStageSecond = FALSE;
        sStageFight = a == 2;
        /* (on the Seaside Cycling Road's deck, as its riders are: a cell of
         * either level leaves a warped player under it) */
        if (gObjectEvents[gPlayerAvatar.objectEventId].currentElevation == 0)
            gObjectEvents[gPlayerAvatar.objectEventId].currentElevation = 4;
        HealPlayerParty();
        if (a != 1)
        {
            CreateScriptedWildMon(b, 30, 0);
            BattleSetup_StartScriptedWildBattle();
        }
        else
        {
            gNoOfApproachingTrainers = 1;
            gTrainerBattleOpponent_A = b;
            BattleSetup_StartTrainerBattle();
        }
        sLeft = 60;
    }
    else if (sscanf(sLine, "legend %d", &a) == 1)
    {
        CreateMon(&gEnemyParty[0], a, 70, 31, FALSE, 0, OT_ID_PLAYER_ID, 0);
        LockPlayerFieldControls();
        BattleSetup_StartLegendaryBattle();
        sLeft = 60;
        sDocked = TRUE; /* (the keys that follow are pressed in it) */
    }
    else if (sscanf(sLine, "eat %d", &a) == 1)
    {
        /* (not malloc: it would ask the voxel world's cache to give way) */
        for (unsigned size = 1u << 20; size >= 8; size >>= 1)
            while ((a == 0 || CtrPlatform_HeapRoom() > (unsigned)a * 1024u + size) && __real_malloc(size) != NULL) {}
        CtrPlatform_ReportMemory("FIELD test, eaten");
    }
    else if (sscanf(sLine, "left %d %d", &a, &b) == 2)
    {
        while (linearSpaceFree() > (unsigned)a * 1024u + 8192u && linearAlloc(8192)) {}
        while (vramSpaceFree() > (unsigned)b * 1024u + 8192u && vramAlloc(8192)) {}
        CtrPlatform_ReportMemory("FIELD test, taken");
    }
    else if (strncmp(sLine, "sync", 4) == 0)
    {
        struct Time was;

        RtcCalcLocalTime();
        was = gLocalTime;
        value = CtrDayNight_SyncToConsole();
        RtcCalcLocalTime();
        CtrLog_Write(CTR_LOG_GAME, "FIELD test: sync %lu, day %d %02d:%02d -> day %d %02d:%02d", (unsigned long)value,
                     was.days, was.hours, was.minutes, gLocalTime.days, gLocalTime.hours, gLocalTime.minutes);
    }
    else if (strncmp(sLine, "seed", 4) == 0) sSeeded = TRUE;
    else if (sscanf(sLine, "weather %d", &a) == 1) SetWeather(a);
    else if (strncmp(sLine, "slider ", 7) == 0) CtrScenario_ForceSlider(strtof(sLine + 7, NULL));
    else if (sscanf(sLine, "avatar %d", &a) == 1) SetPlayerAvatarTransitionFlags(a);
    else if (sscanf(sLine, "icon %d", &a) == 1)
    {
        const struct ObjectEvent *player = &gObjectEvents[gPlayerAvatar.objectEventId];

        gFieldEffectArguments[0] = player->localId;
        gFieldEffectArguments[1] = player->mapNum;
        gFieldEffectArguments[2] = player->mapGroup;
        FieldEffectStart(a);
    }
    else if (sscanf(sLine, "move %d", &a) == 1)
    {
        gFieldEffectArguments[0] = 0;
        FieldEffectStart(a);
    }
    else if (sscanf(sLine, "fly %d %d %d %d", &a, &b, &c, &d) == 4)
    {
        SetWarpDestination(a, b, WARP_ID_NONE, c, d);
        ReturnToFieldFromFlyMapSelect();
        sLeft = 60;
    }
    else if (strncmp(sLine, "pyramid", 7) == 0)
    {
        if (CurrentBattlePyramidLocation() == PYRAMID_LOCATION_FLOOR)
            ScriptContext_SetupScript(BattlePyramid_WarpToNextFloor);
        else
        {
            VarSet(VAR_FRONTIER_FACILITY, FRONTIER_FACILITY_PYRAMID);
            VarSet(VAR_FRONTIER_BATTLE_MODE, FRONTIER_MODE_SINGLES);
            SavePlayerParty();
            gSaveBlock2Ptr->frontier.lvlMode = FRONTIER_LVL_50;
            for (e = 0; e < FRONTIER_PARTY_SIZE; ++e)
                gSelectedOrderFromParty[e] = e + 1;
            ScriptContext_SetupScript(BattleFrontier_BattlePyramidLobby_EventScript_SaveBeforeChallenge);
        }
        sLeft = 60;
    }
    else if (sscanf(sLine, "shot %d %d %d %d", &a, &b, &c, &d) == 4)
    {
        for (e = 0; e < (int)ARRAY_COUNT(sShots); ++e)
            if (sShots[e].count == 0)
            {
                sShots[e].frame = sFrame + b + 1;
                sShots[e].number = a;
                sShots[e].step = c;
                sShots[e].count = d;
                break;
            }
    }
    else if (strncmp(sLine, "quit", 4) == 0)
    {
        sDone = TRUE;
        CtrLog_Write(CTR_LOG_GAME, "FIELD test done");
        CtrPlatform_RequestExit();
    }
}

/* The stage's battle, a frame of it: true while A is to be pressed. */
static bool8 StageFrame(void)
{
    u16 id;

    ++sStageFrames;
    if (sStageFrames == 370) gCtrDumpAsked = sStageShot;
    if (sStageFrames < 376) return FALSE;
    if (!sStageSecond)
    {
        /* On to the action menu: the turn's state holds there. */
        sStageMenu = gBattleCommunication[0] == 2 && sStageFrames > 600 ? sStageMenu + 1 : 0;
        if (sStageMenu == 130) gCtrDumpAsked = sStageShot + 1;
        sStageSecond = sStageMenu == 136;
        return sStageFrames % 16 < 2 && sStageMenu == 0;
    }
    if (sStageFight && sStageMove < 100 && sStageFrames < 2400)
    {
        /* A, A: fight, the first move; then the move's pictures. */
        if (sStageMove == 0 && !(gAnimScriptActive && Port_BattleAnimPlaying(&id) != NULL))
            return sStageFrames % 24 < 2;
        if (++sStageMove % 12 == 0) gCtrDumpAsked = sStageShot + 1 + sStageMove / 12;
        return FALSE;
    }
    CtrLog_Write(CTR_LOG_GAME, "FIELD stage: left after %lu frames", (unsigned long)sStageFrames);
    sStageOn = FALSE;
    gBattleOutcome = B_OUTCOME_RAN;
    FreeAllWindowBuffers();
    FreeMonSpritesGfx();
    FreeBattleResources();
    FreeBattleSpritesData();
    ResetSpriteData();
    gSpecialVar_Result = gBattleOutcome;
    gMain.inBattle = FALSE;
    gMain.callback1 = gPreBattleCallback1;
    SetMainCallback2(gMain.savedCallback);
    return FALSE;
}

/* The pictures whose turn it is (shot). */
static void Shots(void)
{
    for (u32 i = 0; i < ARRAY_COUNT(sShots); ++i)
        if (&gCtrDumpAsked != NULL && sShots[i].count != 0 && sFrame >= sShots[i].frame)
        {
            CtrLog_Write(CTR_LOG_GAME, "FIELD shot: picture %d", sShots[i].number);
            ReportObjectPalettes();
            gCtrDumpAsked = sShots[i].number++;
            sShots[i].frame += sShots[i].step;
            --sShots[i].count;
        }
}

/* A step that waits for no field. */
static bool8 AnyScreen(void)
{
    return strncmp(sLine, "dock ", 5) == 0 || strncmp(sLine, "key ", 4) == 0 || strncmp(sLine, "tap ", 4) == 0;
}

void CtrCycle_Frame(void)
{
    ++sFrame;
    Shots();
    if (sSeeded) SeedRng(sFrame);
    sHeld = 0;
    if (sDone) return;
    if (gMain.inBattle && sStageOn)
    {
        sHeld = StageFrame() ? 1 : 0;
        return;
    }
    if (gMain.inBattle && sWin)
    {
        if (gBattleMons[1].hp > 1) gBattleMons[1].hp = 1;
        if (gBattleMons[0].hp) gBattleMons[0].hp = gBattleMons[0].maxHP;
        gBattleMons[0].pp[0] = 10;
    }
    if (sLeft != 0)
    {
        --sLeft;
        if (sTap ? sLeft + 4 >= sTap : !sMash || sLeft % 20 < 2) sHeld = sKeys;
        return;
    }
    sKeys = 0;
    sMash = FALSE;
    sTap = 0;
    /* The dock's steps need no field: one after another, over any screen. */
    if (sDocked || AnyScreen())
    {
        int screen, frames, x, y;

        if (sDocked)
        {
            CtrLog_Write(CTR_LOG_GAME, "FIELD shot: %s", sLine);
            if (sSteps == NULL || fgets(sLine, sizeof(sLine), sSteps) == NULL) sLine[0] = 0;
            sLine[strcspn(sLine, "\r\n")] = 0;
        }
        sDocked = sscanf(sLine, "dock %d %d", &screen, &frames) == 2;
        if (sscanf(sLine, "key %d %d", &screen, &frames) == 2)
        {
            CtrLog_Write(CTR_LOG_GAME, "FIELD dock: key %d", screen);
            sDocked = TRUE;
            sKeys = screen;
            sLeft = sTap = frames;
        }
        else if (sscanf(sLine, "tap %d %d %d", &x, &y, &frames) == 3)
        {
            CtrLog_Write(CTR_LOG_GAME, "FIELD dock: tap %d,%d", x, y);
            sDocked = TRUE;
            sTouchX = x;
            sTouchY = y;
            sTouchUntil = sFrame + 6;
            sLeft = frames;
        }
        else if (sDocked)
        {
            CtrLog_Write(CTR_LOG_GAME, "FIELD dock: %d", screen);
            CtrBottom_TestDock(screen);
            sLeft = frames;
        }
        else
            sPending = TRUE;
        return;
    }
    if (gMain.callback2 != CB2_Overworld || gMain.inBattle)
    {
        if (sFrame % 40 < 2) sHeld = 1;
        return;
    }
    if (ArePlayerFieldControlsLocked() && sFrame % 40 < 2) sHeld = 1;
    /* A map's own script that never ends here (the Battle Frontier's rooms). */
    static u32 sLocked;
    sLocked = ArePlayerFieldControlsLocked() ? sLocked + 1 : 0;
    if (sLocked > 900)
    {
        sLocked = 0;
        ScriptContext_Init();
        UnlockPlayerFieldControls();
    }
    if (++sFieldFrames < 90 || ArePlayerFieldControlsLocked()) return;
    if (!sNew)
    {
        sNew = TRUE;
        CtrSettings_Freeze();
        sSteps = fopen("sdmc:/3ds/emerald3ds/field.txt", "r");
    }
    if (!sPending && (sSteps == NULL || fgets(sLine, sizeof(sLine), sSteps) == NULL)) return;
    sPending = FALSE;
    sLine[strcspn(sLine, "\r\n")] = 0;
    if (AnyScreen()) return; /* above, next frame */
    FieldStep();
}

void CtrCycle_Input(CtrInputSample *sample)
{
    sample->buttons |= sHeld;
    if (sFrame < sTouchUntil)
    {
        sample->touchActive = true;
        sample->touchX = sTouchX;
        sample->touchY = sTouchY;
    }
}

#elif defined(CTR_BATTLE_TEST)

/*
 * A battle on demand, for looking at the battle screen in an emulator
 * (-DCTR_BATTLE_TEST=SPECIES_x, optionally -DCTR_BATTLE_TEST_LEVEL=n, or
 * -DCTR_BATTLE_TEST_TRAINER=TRAINER_x for that trainer's battle - a double
 * one for a doubles trainer): a second and a half after the field is up,
 * every time it is; in battle A is pressed every 12 frames, so that its
 * turns play (FIGHT, the first move, the messages). A is pressed through the
 * title too, CONTINUE being the default.
 *
 * sdmc:/3ds/emerald3ds/battletest.txt, optional, one key=value a line, for
 * measuring one battle over and over: species= level= (the wild one), move=
 * (the lead's first move, its PP and both sides' HP kept full so the battle
 * never ends), trainer= (that trainer's battle instead, a double one for a
 * doubles trainer), slider= (the 3D slider fixed), frames= (the app quits after
 * that many battle frames, "BATTLE test done" in the log), vramleft= (KiB of
 * VRAM left free from battle frame vramat= on (1), the rest held, as on a
 * console with the voxel world's atlases in it).
 *
 * Under a scenario's playback (an input of its own, all zeros, made by
 * scripts/make_idle_scenario.py) the clock and so the battle are the same
 * every run: the double battle of the engine measurements (trainer=271
 * move=57: TATE&LIZA against Surf).
 */
#ifndef CTR_BATTLE_TEST_LEVEL
#define CTR_BATTLE_TEST_LEVEL 50
#endif
static u32 sFrame, sFieldSince, sBattleFrames;
static bool8 sFieldSeen, sConfigRead;
static int sSpecies = CTR_BATTLE_TEST, sLevel = CTR_BATTLE_TEST_LEVEL, sMove, sQuitAfter, sTrainer, sVramLeft, sVramAt = 1;
void *vramAlloc(size_t size);
u32 vramSpaceFree(void);

static void BattleTestConfig(void)
{
    FILE *file = fopen("sdmc:/3ds/emerald3ds/battletest.txt", "r");
    char line[64];

    sConfigRead = TRUE;
    if (file == NULL) return;
    while (fgets(line, sizeof(line), file))
    {
        int value;
        float slider;

        if (sscanf(line, "species=%d", &value) == 1) sSpecies = value;
        else if (sscanf(line, "level=%d", &value) == 1) sLevel = value;
        else if (sscanf(line, "move=%d", &value) == 1) sMove = value;
        else if (sscanf(line, "frames=%d", &value) == 1) sQuitAfter = value;
        else if (sscanf(line, "trainer=%d", &value) == 1) sTrainer = value;
        else if (sscanf(line, "slider=%f", &slider) == 1) CtrScenario_ForceSlider(slider);
        else if (sscanf(line, "vramleft=%d", &value) == 1) sVramLeft = value;
        else if (sscanf(line, "vramat=%d", &value) == 1) sVramAt = value;
    }
    fclose(file);
    CtrLog_Write(CTR_LOG_GAME, "BATTLE test: species %d lv %d move %d, %d frames", sSpecies, sLevel, sMove,
                 sQuitAfter);
}

#ifdef CTR_BATTLE_TEST_STATUS
/*
 * -DCTR_BATTLE_TEST_STATUS: from battle frame 400 on, every 400 frames the
 * battlers take the next row of statuses (all five pills across the rows,
 * the first two columns for a single battle), held every 20 frames against
 * the battle's own cures, so the info boxes' status labels can be looked at
 * in each language.
 */
static void BattleTestStatuses(void)
{
    static const u32 rows[3][4] = {
        {STATUS1_POISON, STATUS1_PARALYSIS, STATUS1_SLEEP_TURN(5), STATUS1_BURN},
        {STATUS1_FREEZE, STATUS1_TOXIC_POISON, STATUS1_BURN, STATUS1_PARALYSIS},
        {STATUS1_SLEEP_TURN(5), STATUS1_FREEZE, STATUS1_POISON, STATUS1_FREEZE},
    };
    unsigned i, phase = ((sBattleFrames - 400) / 400) % 3;

    if (sBattleFrames < 400 || sBattleFrames % 20 != 0) return;
    for (i = 0; i < gBattlersCount && i < 4; ++i)
    {
        struct Pokemon *mon = GetBattlerSide(i) == B_SIDE_PLAYER ? &gPlayerParty[gBattlerPartyIndexes[i]]
                                                                  : &gEnemyParty[gBattlerPartyIndexes[i]];
        u32 status = rows[phase][i];

        SetMonData(mon, MON_DATA_STATUS, &status);
        gBattleMons[i].status1 = status;
        UpdateHealthboxAttribute(gHealthboxSpriteIds[i], mon, HEALTHBOX_STATUS_ICON);
    }
}
#endif

void CtrCycle_Frame(void)
{
    ++sFrame;
    if (!sConfigRead) BattleTestConfig();
    if (gMain.inBattle)
    {
        ++sBattleFrames;
#ifdef CTR_BATTLE_TEST_STATUS
        BattleTestStatuses();
#endif
        if (sVramLeft && sBattleFrames == (u32)sVramAt)
        {
            while (vramSpaceFree() > (u32)sVramLeft * 1024u + 8192u && vramAlloc(8192)) {}
            CtrLog_Write(CTR_LOG_GAME, "BATTLE test: VRAM held, %lu free", (unsigned long)vramSpaceFree());
        }
        if (sMove)
        {
            for (unsigned i = 0; i < gBattlersCount; ++i)
                gBattleMons[i].hp = gBattleMons[i].maxHP;
            gBattleMons[0].pp[0] = 30;
            gBattleMons[2].pp[0] = 30;
        }
        if (sQuitAfter && sBattleFrames == (u32)sQuitAfter)
        {
            CtrLog_Write(CTR_LOG_GAME, "BATTLE test done: %lu battle frames", (unsigned long)sBattleFrames);
            CtrPlatform_RequestExit();
        }
    }
    if (gMain.callback2 != CB2_Overworld || gMain.inBattle)
    {
        sFieldSince = 0;
        return;
    }
    sFieldSeen = TRUE;
    if (!sFieldSince)
        sFieldSince = sFrame;
    if (sFrame - sFieldSince == 90)
    {
        if (sMove)
        {
            /* Two of the player's own on the field for a doubles trainer: a
             * second one if the save has only the one, everyone healed. No
             * random IVs or personality, so a scenario's run stays the same. */
            if (GetMonData(&gPlayerParty[1], MON_DATA_SPECIES) == SPECIES_NONE)
            {
                CreateMon(&gPlayerParty[1], SPECIES_WAILMER, sLevel, 31, TRUE, 0, OT_ID_PLAYER_ID, 0);
                CalculatePlayerPartyCount();
            }
            HealPlayerParty();
            SetMonMoveSlot(&gPlayerParty[0], sMove, 0);
            SetMonMoveSlot(&gPlayerParty[1], sMove, 0);
            CtrLog_Write(CTR_LOG_GAME, "BATTLE test: lead knows move %d", sMove);
        }
#ifdef CTR_BATTLE_TEST_STATUS
        /* A party of its own: a save of another language keeps its nicknames
         * in that language's characters and length, which the battle's name
         * boxes of this build do not take. */
        ZeroPlayerPartyMons();
        CreateMon(&gPlayerParty[0], SPECIES_GENGAR, 48, 31, TRUE, 0, OT_ID_PLAYER_ID, 0);
        CreateMon(&gPlayerParty[1], SPECIES_UMBREON, 100, 31, TRUE, 0, OT_ID_PLAYER_ID, 0);
        CalculatePlayerPartyCount();
#endif
#ifdef CTR_BATTLE_TEST_TRAINER
        if (!sTrainer) sTrainer = CTR_BATTLE_TEST_TRAINER;
#endif
        if (sTrainer)
        {
            gNoOfApproachingTrainers = 1;
            gTrainerBattleOpponent_A = sTrainer;
            BattleSetup_StartTrainerBattle();
        }
        else
        {
            CreateScriptedWildMon(sSpecies, sLevel, 0);
            BattleSetup_StartScriptedWildBattle();
        }
    }
}

void CtrCycle_Input(CtrInputSample *sample)
{
    /* In battle, A every 12 frames: FIGHT, the first move, the messages. */
    if (gMain.inBattle && sFrame % 12 < 2)
        sample->buttons |= 1;
    /* The title and the main menu, until the field is first up. */
    if (!sFieldSeen && !gMain.inBattle && sFrame % 40 < 2)
        sample->buttons |= 1;
}

#elif defined(CTR_WEATHER_TEST)

#include "field_weather.h"
#include "constants/weather.h"

/*
 * The field's weather on demand, for frame dumps of the weather's sprites the
 * compositor carries over the view - the fog's and the ash's lattice, the
 * sandstorm, rain, snow, bubbles and clouds (-DCTR_WEATHER_TEST=frames): once
 * the field is up, each weather below in turn for that many field frames,
 * asked for again whenever a map's own takes over. Nothing is pressed (a
 * scenario's own input plays) and nothing is saved.
 */
static const u8 sWeathers[] = {
    WEATHER_FOG_HORIZONTAL, WEATHER_VOLCANIC_ASH, WEATHER_SANDSTORM, WEATHER_RAIN,
    WEATHER_SNOW, WEATHER_FOG_DIAGONAL, WEATHER_UNDERWATER_BUBBLES, WEATHER_SUNNY_CLOUDS,
};
static u32 sFieldFrames;

void CtrCycle_Frame(void)
{
    u8 wanted;

    if (gMain.callback2 != CB2_Overworld || gMain.inBattle) return;
    wanted = sWeathers[(sFieldFrames++ / CTR_WEATHER_TEST) % ARRAY_COUNT(sWeathers)];
    if (gWeatherPtr->nextWeather != wanted)
    {
        SetNextWeather(wanted);
        CtrLog_Write(CTR_LOG_GAME, "WEATHER test: weather %u at field frame %lu", (unsigned)wanted,
                     (unsigned long)sFieldFrames);
    }
}

void CtrCycle_Input(CtrInputSample *sample) { (void)sample; }

#elif defined(CTR_ROUTE_TEST)

/*
 * A ride on demand, for measuring the field on the move (-DCTR_ROUTE_TEST=laps):
 * A through the title, then the Mach Bike along the waypoints of
 * sdmc:/3ds/emerald3ds/route.txt ("group num x y" a line, each leg along one
 * axis, and "laps N" over the build's own count; a waypoint on another map than the player's is ridden towards in the
 * direction held last, across the connection), there and back `laps` times,
 * never stopping, and out ("ROUTE test done"). It steers by the player's own
 * square, so two builds whose frames cost differently ride the same way. Every
 * trainer counts as beaten; a wild battle is left by RUN. Under a scenario's
 * playback (an idle input, scripts/make_idle_scenario.py) the clock and the
 * save are the scenario's, and nothing is saved.
 */
#include "bike.h"
#include "event_object_movement.h"
#include "field_player_avatar.h"
#include "fieldmap.h"
#include "script.h"
#include "global.fieldmap.h"

#define ROUTE_POINTS 64
extern u8 gActionSelectionCursor[MAX_BATTLERS_COUNT];
static struct { s8 group, num; s16 x, y; } sPoints[ROUTE_POINTS];
static int sPointCount = -1, sNext, sStep = 1, sLapsLeft = CTR_ROUTE_TEST;
static u32 sFrame, sFieldFrames;
static u16 sHeld, sLast;

static void RouteRead(void)
{
    FILE *file = fopen("sdmc:/3ds/emerald3ds/route.txt", "r");
    char line[64];

    sPointCount = 0;
    if (file == NULL) return;
    while (sPointCount < ROUTE_POINTS && fgets(line, sizeof(line), file))
    {
        int g, n, x, y;

        if (sscanf(line, "laps %d", &g) == 1) sLapsLeft = g;
        else if (sscanf(line, "%d %d %d %d", &g, &n, &x, &y) == 4)
        {
            sPoints[sPointCount].group = g; sPoints[sPointCount].num = n;
            sPoints[sPointCount].x = x; sPoints[sPointCount].y = y;
            ++sPointCount;
        }
    }
    fclose(file);
    for (unsigned i = 1; i < TRAINERS_COUNT; ++i)
        SetTrainerFlag(i);
    CtrLog_Write(CTR_LOG_GAME, "ROUTE test: %d waypoints, %d laps", sPointCount, sLapsLeft);
}

void CtrCycle_Frame(void)
{
    const struct ObjectEvent *player;
    int x, y;

    ++sFrame;
    sHeld = 0;
    if (gMain.inBattle)
    {
        for (unsigned i = 0; i < MAX_BATTLERS_COUNT; ++i)
            gActionSelectionCursor[i] = 3;
        if ((sFrame % 20) < 2) sHeld = 1;
        return;
    }
    if (gMain.callback2 != CB2_Overworld)
    {
        if (sFieldFrames == 0 && (sFrame % 40) < 2) sHeld = 1;
        return;
    }
    if (sPointCount < 0) RouteRead();
    if (++sFieldFrames < 90 || sPointCount == 0) return;
    if (ArePlayerFieldControlsLocked())
    {
        /* A message (a sign, a call): on with B. */
        if ((sFrame % 20) < 2) sHeld = 2;
        return;
    }
    if (!TestPlayerAvatarFlags(PLAYER_AVATAR_FLAG_MACH_BIKE))
    {
        if (sFieldFrames % 30 == 0) GetOnOffBike(PLAYER_AVATAR_FLAG_MACH_BIKE);
        return;
    }
    player = &gObjectEvents[gPlayerAvatar.objectEventId];
    x = player->currentCoords.x - MAP_OFFSET;
    y = player->currentCoords.y - MAP_OFFSET;
    while (gSaveBlock1Ptr->location.mapGroup == sPoints[sNext].group
        && gSaveBlock1Ptr->location.mapNum == sPoints[sNext].num
        && x == sPoints[sNext].x && y == sPoints[sNext].y)
    {
        CtrLog_Write(CTR_LOG_GAME, "ROUTE test: waypoint %d at frame %lu", sNext, (unsigned long)sFrame);
        if ((sStep > 0 && sNext == sPointCount - 1) || (sStep < 0 && sNext == 0))
        {
            if (sStep < 0 && --sLapsLeft <= 0)
            {
                CtrLog_Write(CTR_LOG_GAME, "ROUTE test done at frame %lu", (unsigned long)sFrame);
                CtrPlatform_RequestExit();
                sPointCount = 0;
                return;
            }
            sStep = -sStep;
        }
        sNext += sStep;
    }
    if (gSaveBlock1Ptr->location.mapGroup == sPoints[sNext].group
     && gSaveBlock1Ptr->location.mapNum == sPoints[sNext].num)
    {
        if (x != sPoints[sNext].x && y != sPoints[sNext].y)
        {
            /* Off the leg: back onto it along the axis the last heading was not on. */
            if (sLast & (16 | 32)) sLast = y < sPoints[sNext].y ? 128 : 64;
            else sLast = x < sPoints[sNext].x ? 16 : 32;
        }
        else if (x != sPoints[sNext].x) sLast = x < sPoints[sNext].x ? 16 : 32;
        else sLast = y < sPoints[sNext].y ? 128 : 64;
    }
    sHeld = sLast;
}

void CtrCycle_Input(CtrInputSample *sample)
{
    sample->buttons |= sHeld;
}

#elif defined(CTR_CONTEST_TEST)

#include "contest.h"
#include "contest_util.h"
#include "3ds_game_views.h"

/*
 * A contest on demand, for looking at the contest hall on both screens in an
 * emulator (-DCTR_CONTEST_TEST=1 + CONTEST_CATEGORY_x, so 1 is COOL): A
 * pressed through the title, then, a second and a half after the field is up,
 * the lead entered in that category's NORMAL RANK contest as the lobby's
 * script does (SetContestants, CalculateRound1Points, startcontest). In the
 * contest A is pressed every 30 frames: the first move every appeal, the
 * messages. Its end goes back nowhere useful: the run is for its appeals.
 */
static u32 sFrame, sFieldSince;
static bool8 sFieldSeen, sStarted;

static bool8 CtrContestTest_Choosing(void)
{
    struct CtrContestView view;

    return CtrContest_GetView(&view) && view.state;
}

void CtrCycle_Frame(void)
{
    ++sFrame;
    if (gMain.callback2 != CB2_Overworld || gMain.inBattle)
    {
        sFieldSince = 0;
        return;
    }
    sFieldSeen = TRUE;
    if (!sFieldSince)
        sFieldSince = sFrame;
    if (sFrame - sFieldSince == 90 && !sStarted)
    {
        sStarted = TRUE;
        gLinkContestFlags = 0;
        gContestMonPartyIndex = 0;
        gSpecialVar_ContestCategory = (CTR_CONTEST_TEST - 1) % CONTEST_CATEGORIES_COUNT;
        gSpecialVar_ContestRank = CONTEST_RANK_NORMAL;
        SetContestants(gSpecialVar_ContestCategory, gSpecialVar_ContestRank);
        CalculateRound1Points(gSpecialVar_ContestCategory);
        CtrLog_Write(CTR_LOG_GAME, "CONTEST test: category %u", gSpecialVar_ContestCategory);
        StartContest();
    }
}

void CtrCycle_Input(CtrInputSample *sample)
{
    if (!sFieldSeen && sFrame % 40 < 2)
        sample->buttons |= 1;
    /* The move choice stays up four seconds, to be looked at. */
    if (sStarted && gMain.callback2 != CB2_Overworld && sFrame % (CtrContestTest_Choosing() ? 240 : 30) < 2)
        sample->buttons |= 1;
}

#elif defined(CTR_CONTEST_TOUR)

#include "contest.h"
#include "contest_util.h"
#include "event_data.h"
#include "field_screen_effect.h"
#include "malloc.h"
#include "script.h"
#include "constants/event_objects.h"
#include "constants/maps.h"
#include "constants/moves.h"
#include "constants/vars.h"
#include "constants/contest.h"

/*
 * Whole contests, one after another (-DCTR_CONTEST_TOUR=n of them): each is
 * entered as the lobby's script does, warps into its hall and is played by the
 * hall's own script - the introductions, the five appeals, the results, the
 * prize - back to the lobby, where a painter may ask for the MASTER RANK
 * winner's portrait. The rank and the category change with each one (all
 * twenty in 20), won and lost in turn (MASTER RANK always won), and the
 * contestants' moves are the game's in order, twenty a contest, so that every
 * animation a contest can play is played. "CONTEST tour" lines in the log tell
 * how far it went; the save is left alone. CTR_CONTEST_TOUR_FROM starts later.
 */
#ifndef CTR_CONTEST_TOUR_FROM
#define CTR_CONTEST_TOUR_FROM 0
#endif
static u32 sFrame, sIdleSince, sTour, sAppeal, sShown;
static bool8 sFieldSeen, sRunning, sPress;

/* The contest keeps its audience at fixed places of the heap (contest.h): what
 * is allocated must end below them. */
struct HeapBlock { u16 used, magic; u32 size; struct HeapBlock *prev, *next; };  /* malloc.c's */

static u32 HeapTop(void)
{
    const struct HeapBlock *head = (const struct HeapBlock *)gHeap, *block = head;
    u32 top = 0;

    do
    {
        if (block->used)
            top = (u32)((const u8 *)block - gHeap) + sizeof(*block) + block->size;
        block = block->next;
    } while (block != head);
    return top;
}

static void TourEnter(void)
{
    unsigned rank = sTour / CONTEST_CATEGORIES_COUNT % 4, category = sTour % CONTEST_CATEGORIES_COUNT;
    bool8 win = rank == CONTEST_RANK_MASTER || (sTour & 1) == 0;
    u8 best = 255;

    CreateMon(&gPlayerParty[0], SPECIES_MILOTIC, 50, 31, TRUE, 0x12345678, OT_ID_PLAYER_ID, 0);
    if (win)
        for (unsigned i = 0; i < CONTEST_CATEGORIES_COUNT; ++i)
            SetMonData(&gPlayerParty[0], MON_DATA_COOL + i, &best);
    CalculatePlayerPartyCount();
    gLinkContestFlags = 0;
    gContestMonPartyIndex = 0;
    gSpecialVar_ContestCategory = category;
    gSpecialVar_ContestRank = rank;
    CreateContestMonFromParty(0);
    SetContestants(category, rank);
    if (win)
        for (unsigned i = 0; i < CONTESTANT_COUNT - 1; ++i)
            gContestMons[i].cool = gContestMons[i].beauty = gContestMons[i].cute = gContestMons[i].smart
                                 = gContestMons[i].tough = gContestMons[i].sheen = 0;
    CalculateRound1Points(category);
    SetContestTrainerGfxIds();
    VarSet(VAR_OBJ_GFX_ID_3, OBJ_EVENT_GFX_RIVAL_BRENDAN_NORMAL);
    VarSet(VAR_CONTEST_TYPE, CONTEST_TYPE_NPC_NORMAL + rank);
    VarSet(VAR_CONTEST_HALL_STATE, 1);
    FlagSet(FLAG_HIDE_LILYCOVE_MUSEUM_CURATOR);
    SetWarpDestination(MAP_GROUP(MAP_CONTEST_HALL_COOL),
                       category == CONTEST_CATEGORY_COOL ? MAP_NUM(MAP_CONTEST_HALL_COOL)
                       : category == CONTEST_CATEGORY_BEAUTY ? MAP_NUM(MAP_CONTEST_HALL_BEAUTY)
                       : category == CONTEST_CATEGORY_CUTE ? MAP_NUM(MAP_CONTEST_HALL_CUTE)
                       : category == CONTEST_CATEGORY_SMART ? MAP_NUM(MAP_CONTEST_HALL_SMART)
                                                            : MAP_NUM(MAP_CONTEST_HALL_TOUGH),
                       WARP_ID_NONE, 7, 5);
    DoContestHallWarp();
    CtrLog_Write(CTR_LOG_GAME, "CONTEST tour %lu: rank %u category %u, to be %s", (unsigned long)sTour, rank,
                 category, win ? "won" : "lost");
}

/* Each appeal every contestant is given the next move of the game's list. */
static void TourMoves(void)
{
    if (gContestResources == NULL || gContestResources->contest == NULL)
    {
        sAppeal = ~0u;
        return;
    }
    for (unsigned i = 0; i < CONTESTANT_COUNT; ++i)
        eContestantStatus[i].noMoreTurns = eContestantStatus[i].numTurnsSkipped = 0;
    if (eContest.appealNumber == sAppeal || eContest.appealNumber >= CONTEST_NUM_APPEALS)
        return;
    sAppeal = eContest.appealNumber;
    for (unsigned i = 0; i < CONTESTANT_COUNT; ++i)
    {
        unsigned move = 1 + ((sTour * CONTEST_NUM_APPEALS + sAppeal) * CONTESTANT_COUNT + i) % (MOVES_COUNT - 1);

        for (unsigned k = 0; k < MAX_MON_MOVES; ++k)
            gContestMons[i].moves[k] = move;
    }
    CtrLog_Write(CTR_LOG_GAME, "CONTEST tour %lu: appeal %lu, moves %u to %u, heap up to 0x%lx",
                 (unsigned long)sTour, (unsigned long)sAppeal, gContestMons[0].moves[0], gContestMons[3].moves[0],
                 (unsigned long)HeapTop());
}

void CtrCycle_Frame(void)
{
    bool8 field = gMain.callback2 == CB2_Overworld && !gMain.inBattle;

    ++sFrame;
    TourMoves();
    if (!sFieldSeen)
    {
        sPress = sFrame % 40 < 2;
        if (!field) return;
        sFieldSeen = TRUE;
        sTour = CTR_CONTEST_TOUR_FROM;
    }
    if ((u32)gMain.callback2 != sShown)
    {
        sShown = (u32)gMain.callback2;
        CtrLog_Write(CTR_LOG_GAME, "CONTEST tour %lu: screen %08lx", (unsigned long)sTour, (unsigned long)sShown);
    }
    if (!field || ArePlayerFieldControlsLocked() || ScriptContext_IsEnabled() || gPaletteFade.active
     || VarGet(VAR_CONTEST_HALL_STATE) == 1)
    {
        sIdleSince = 0;
        sPress = sFrame % 16 < 2;
        return;
    }
    sPress = FALSE;
    if (!sIdleSince) sIdleSince = sFrame;
    if (sFrame - sIdleSince != 90) return;
    if (sRunning)
    {
        CtrLog_Write(CTR_LOG_GAME, "CONTEST tour %lu: back on map %d/%d, winner %u, ribbons %lu", (unsigned long)sTour,
                     gSaveBlock1Ptr->location.mapGroup, gSaveBlock1Ptr->location.mapNum, gContestFinalStandings[3],
                     (unsigned long)GetMonData(&gPlayerParty[0], MON_DATA_RIBBONS));
        ++sTour;
    }
    sRunning = TRUE;
    if (sTour == CTR_CONTEST_TOUR)
    {
        CtrLog_Write(CTR_LOG_GAME, "CONTEST tour done: %lu contests", (unsigned long)sTour);
        CtrPlatform_RequestExit();
        return;
    }
    TourEnter();
}

void CtrCycle_Input(CtrInputSample *sample)
{
    if (sPress)
        sample->buttons |= 1;
}

#elif defined(CTR_TAP_TEST)

#include "text.h"

/*
 * Taps and keys from a list (-DCTR_TAP_TEST=1), for looking at the bottom
 * screen's menus in an emulator nobody has to touch: once the field is first
 * up, sdmc:/3ds/emerald3ds/taps.txt, a line each: "tap x y" (bottom pixels),
 * "key bits" (CtrInputSample's, A is 1), "wait frames", "mark text" (a line
 * in the log, to take a picture at), "quit". Lines may be added while it runs.
 * "TAP" lines also tell every change of the game's own options and how long
 * the messages took to print.
 */
static u32 sFrame, sNext, sPressUntil, sPrinting;
static bool8 sFieldSeen;
static long sRead;
static CtrInputSample sPress;

static void TapStep(void)
{
    char line[80];
    int a, b;

    FILE *list;
    bool8 got;

    if (sFrame < sNext) return;
    sNext = sFrame + 40;
    list = fopen("sdmc:/3ds/emerald3ds/taps.txt", "r");
    if (list == NULL) return;
    got = fseek(list, sRead, SEEK_SET) == 0 && fgets(line, sizeof(line), list) && strchr(line, '\n');
    if (got) sRead = ftell(list);
    fclose(list);
    if (!got) return;
    line[strcspn(line, "\r\n")] = 0;
    if (sscanf(line, "tap %d %d", &a, &b) == 2)
    {
        sPress = (CtrInputSample){.touchActive = true, .touchX = a, .touchY = b};
        sPressUntil = sFrame + 6;
    }
    else if (sscanf(line, "key %d", &a) == 1)
    {
        sPress = (CtrInputSample){.buttons = a};
        sPressUntil = sFrame + 6;
    }
    else if (sscanf(line, "wait %d", &a) == 1)
        sNext = sFrame + a;
    else if (strncmp(line, "mark ", 5) == 0)
        CtrLog_Write(CTR_LOG_GAME, "TAP mark %s", line + 5);
    else if (strcmp(line, "quit") == 0)
        CtrPlatform_RequestExit();
}

void CtrCycle_Frame(void)
{
    static u32 sShown = ~0u;
    u32 options = gSaveBlock2Ptr->optionsTextSpeed | gSaveBlock2Ptr->optionsWindowFrameType << 4
                | gSaveBlock2Ptr->optionsBattleSceneOff << 12 | gSaveBlock2Ptr->optionsBattleStyle << 13
                | gSaveBlock2Ptr->optionsSound << 14 | gSaveBlock2Ptr->optionsButtonMode << 16;

    ++sFrame;
    if (!sFieldSeen)
    {
        sFieldSeen = gMain.callback2 == CB2_Overworld;
        sNext = sFrame + 120;
        return;
    }
    if (options != sShown)
        CtrLog_Write(CTR_LOG_GAME, "TAP options: text speed %u frame %u scene off %u style %u sound %u buttons %u",
                     gSaveBlock2Ptr->optionsTextSpeed, gSaveBlock2Ptr->optionsWindowFrameType,
                     gSaveBlock2Ptr->optionsBattleSceneOff, gSaveBlock2Ptr->optionsBattleStyle,
                     gSaveBlock2Ptr->optionsSound, gSaveBlock2Ptr->optionsButtonMode);
    sShown = options;
    if (IsTextPrinterActive(0))
        ++sPrinting;
    else if (sPrinting)
    {
        CtrLog_Write(CTR_LOG_GAME, "TAP message printed in %lu frames", (unsigned long)sPrinting);
        sPrinting = 0;
    }
    TapStep();
}

void CtrCycle_Input(CtrInputSample *sample)
{
    if (!sFieldSeen)
    {
        if (sFrame % 40 < 2) sample->buttons |= 1;
    }
    else if (sFrame < sPressUntil)
    {
        sample->buttons |= sPress.buttons;
        if (sPress.touchActive)
        {
            sample->touchActive = true;
            sample->touchX = sPress.touchX;
            sample->touchY = sPress.touchY;
        }
    }
}

#elif defined(CTR_TOUR_TEST)

/*
 * A tour of the world, for looking at every place in an emulator
 * (TEST_FLAGS=-DCTR_TOUR_TEST=1 FRAME_DUMP=1 DUMP_ASKED=1): A
 * through the title, then each stop of sdmc:/3ds/emerald3ds/tour.txt ("group
 * num x y frames" a line): warped to, waited at for that many field frames,
 * its picture written to frames.raw under the stop's number, and in the log
 * what the voxel world still lacks there (CtrVoxel_ViewFaults). The characters
 * are hidden and no script runs: two builds, or two settings, show the same
 * picture but for what they draw differently. With a button and a number of
 * frames after it ("0 35 12 18 300 U 40") the player is seen, and holds that
 * way on the pad (U D L R) for as long before the picture: a walk under a
 * bridge (a stop on water surfs), over a seam. V turns the 3D world off, or
 * on again, that long before the picture; S changes the quality of its
 * shadows; M mirrors the metatiles round the player, west for east, as a
 * script changes them (MapGridSetMetatileIdAt). Nothing is saved.
 */
#include "event_object_movement.h"
#include "field_camera.h"
#include "field_screen_effect.h"
#include "fieldmap.h"
#include "script.h"
#include "constants/maps.h"

/* (native: voxel/ctr_voxel.h, video/present.inc) */
void CtrVoxel_ViewFaults(char *text, unsigned size);
extern unsigned gCtrDumpAsked;
static FILE *sTour;
static bool8 sTourOpen, sAtStop, sFieldSeen;
static u32 sFrame, sSince, sWait, sStop;
static int sGroup, sNum, sX, sY, sHold;
static char sPad;

static void MirrorRound(int x, int y)
{
    for (int dy = -8; dy <= 4; ++dy)
        for (int dx = 1; dx <= 10; ++dx)
        {
            int west = MapGridGetMetatileIdAt(x - dx, y + dy), east = MapGridGetMetatileIdAt(x + dx, y + dy);

            MapGridSetMetatileIdAt(x - dx, y + dy, east);
            MapGridSetMetatileIdAt(x + dx, y + dy, west);
        }
    DrawWholeMapView();
}

static bool8 TourNext(void)
{
    char line[64];
    int frames;

    if (!sTourOpen)
    {
        sTourOpen = TRUE;
        sTour = fopen("sdmc:/3ds/emerald3ds/tour.txt", "r");
    }
    while (sTour != NULL && fgets(line, sizeof(line), sTour))
        if ((sPad = 0, sHold = 0, sscanf(line, "%d %d %d %d %d %c %d", &sGroup, &sNum, &sX, &sY, &frames,
                                         &sPad, &sHold)) >= 5)
        {
            ++sStop;
            sSince = 0;
            sWait = frames < 60 ? 60 : frames;
            sAtStop = TRUE;
            SetWarpDestination(sGroup, sNum, WARP_ID_NONE, sX, sY);
            DoWarp();
            return TRUE;
        }
    return FALSE;
}

void CtrCycle_Frame(void)
{
    ++sFrame;
    if (gMain.callback2 != CB2_Overworld || gMain.inBattle)
    {
        sSince = 0;
        return;
    }
    sFieldSeen = TRUE;
    for (unsigned i = 0; i < OBJECT_EVENTS_COUNT; ++i)
        if (gObjectEvents[i].active && !(sPad != 0 && gObjectEvents[i].isPlayer))
            gObjectEvents[i].invisible = TRUE;
    if (ScriptContext_IsEnabled())
        ScriptContext_Init();
    ++sSince;
    if (sAtStop && sPad == 'V' && sSince + sHold == sWait)
        CtrSettings_SetVoxel(!CtrSettings_Voxel());
    if (sAtStop && sPad == 'S' && sSince + sHold == sWait)
        CtrSettings_SetInt("voxel_shadows", CtrSettings_VoxelShadowsHigh() ? 1 : 2);
    if (sAtStop && sPad == 'M' && sSince + sHold == sWait)
        MirrorRound(gSaveBlock1Ptr->pos.x + MAP_OFFSET, gSaveBlock1Ptr->pos.y + MAP_OFFSET);
    if (sSince < sWait)
        return;
    if (sAtStop)
    {
        char faults[160];

        if (sSince == sWait)
            gCtrDumpAsked = sStop;
        if (sSince < sWait + 4)
            return;
        CtrVoxel_ViewFaults(faults, sizeof(faults));
        CtrLog_Write(CTR_LOG_GAME, "TOUR %lu at %d.%d %d,%d (is %d.%d %d,%d): %s", (unsigned long)sStop,
                     sGroup, sNum, sX, sY, gSaveBlock1Ptr->location.mapGroup, gSaveBlock1Ptr->location.mapNum,
                     gSaveBlock1Ptr->pos.x, gSaveBlock1Ptr->pos.y, faults);
        sAtStop = FALSE;
    }
    if (!TourNext())
    {
        CtrLog_Write(CTR_LOG_GAME, "TOUR done at frame %lu", (unsigned long)sFrame);
        CtrPlatform_RequestExit();
        sWait = ~0u;
    }
}

void CtrCycle_Input(CtrInputSample *sample)
{
    if (!sFieldSeen && sFrame % 40 < 2)
        sample->buttons |= 1;
    if (sFieldSeen && sPad != 0 && strchr("UDLR", sPad) != NULL && sAtStop && sSince + 8 < sWait && sSince + 8 + sHold >= sWait)
        sample->buttons |= sPad == 'U' ? DPAD_UP : sPad == 'D' ? DPAD_DOWN : sPad == 'L' ? DPAD_LEFT : DPAD_RIGHT;
}
#elif defined(CTR_LINK_TEST)

#include "3ds_link_test.inc"

#else

void CtrCycle_Frame(void) {}
void CtrCycle_Input(CtrInputSample *sample) { (void)sample; }

#endif
