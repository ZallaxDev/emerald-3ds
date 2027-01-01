/* Host harness for settings_matrix_test.py. All files are disposable and
 * contain only synthetic game state; the real input/option functions are
 * extracted into the generated header, not rewritten here. */
#include <assert.h>
#include <errno.h>
#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "3ds_platform.h"
#include "3ds_daynight.h"
#include "3ds_save_io.h"
#include "3ds_clock_store.h"
#include "3ds_extras.h"

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint8_t bool8;
#define TRUE 1
#define FALSE 0
enum { OPT_TEXT_SPEED, OPT_BATTLE_SCENE, OPT_BATTLE_STYLE, OPT_SOUND, OPT_BUTTON_MODE, OPT_FRAME,
       OPT_FPS, OPT_VOXEL, OPT_VOXEL_PITCH, OPT_VOXEL_ZOOM, OPT_VOXEL_BLUR, OPT_VOXEL_BATTLE, OPTION_ROWS };
#define OPTION_SHOWN OPTION_ROWS
enum { ROW_GAME, ROW_EXTRA, ROW_INFO };
enum { KIND_TOGGLE, KIND_VALUE, KIND_ACTION, KIND_INFO };
typedef struct { u8 type, game; const char *key, *label; bool8 confirm; } OptRowDef;
typedef struct { const OptRowDef *def; const CtrExtra *extra; } OptRow;
enum { CAT_GENERAL, CAT_3D, CAT_WORLD, CAT_GAME, CAT_CHEATS, CAT_COUNT };
enum { OPT_POPUP_NONE, OPT_POPUP_HELP, OPT_POPUP_CONFIRM };
enum { HIT_OPTION = 0xC0, HIT_OPTION_BACK = 16, HIT_CAT = 0xE0, HIT_GROUP = 0xE8,
       HIT_HELP = 0xF0, HIT_NO = 80, HIT_YES, HIT_OK, OPT_ROWS_MAX = 6, OPT_GROUPS_MAX = 4 };
enum { DPAD_UP = 1, DPAD_DOWN = 2, DPAD_LEFT = 4, DPAD_RIGHT = 8, A_BUTTON = 16,
       B_BUTTON = 32, L_BUTTON = 64, R_BUTTON = 128, SELECT_BUTTON = 256 };
enum { SE_SELECT, SE_SUCCESS, SE_FAILURE };
enum { SCR_MAP, INSIDE_NONE = 0, INSIDE_OPTIONS };
enum { OPTIONS_TEXT_SPEED_SLOW, OPTIONS_TEXT_SPEED_MID, OPTIONS_TEXT_SPEED_FAST };
#define ARRAY_COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define CTR_TEXT(a, ...) a
#define GAME_ROW(opt,label) {ROW_GAME,opt,NULL,label,FALSE}
#define EXTRA_ROW(key) {ROW_EXTRA,0,key,NULL,FALSE}

/* Just the tested fields of the game's save block, with their original
 * widths; this is not a GBA save-image parser. */
typedef struct {
    u8 optionsButtonMode;
    u16 optionsTextSpeed:3, optionsWindowFrameType:5, optionsSound:1,
        optionsBattleStyle:1, optionsBattleSceneOff:1, regionMapZoom:1;
} FixtureSave;
static FixtureSave sGame, *gSaveBlock2Ptr = &sGame;
static struct { bool forceMidTextSpeed; } gTextFlags;
static u8 sOptPage, sOptPopup, sOptFocus, sInside, sScreen, sFocus;
static struct { u16 physicalDown; } sInput;
#define CtrInput_Get() (&sInput)
static unsigned sounds[3], stereoValue, stereoCalls, syncCalls;
static unsigned sGroup;
static bool sRTCValid = true, sCanSync = true;
static unsigned sLocalSeconds = 17 * 3600, sConsoleSeconds = 15 * 3600;
static int64_t sWallSeconds = 100000;
static uint64_t sNow;

static void PlaySE(unsigned id) { assert(id < ARRAY_COUNT(sounds)); ++sounds[id]; }
static void SetPokemonCryStereo(unsigned value) { stereoValue = value; ++stereoCalls; }
static void OpenConfirm(const OptRow *r) { (void)r; assert(!"unexpected confirmation"); }
static void OpenHelp(unsigned r) { (void)r; assert(!"unexpected help"); }
static void AcceptPopup(void) { assert(!"unexpected popup"); }
static void ClosePopup(void) { assert(!"unexpected popup"); }
static void CountCheatTap(void) { assert(!"unexpected cheat"); }
static void ShowOptionGroup(int cat, int group) { (void)cat; (void)group; assert(!"unexpected navigation"); }
static void StepGroup(int dir) { (void)dir; assert(!"unexpected group"); }
static void PopupKeys(u16 down) { (void)down; assert(!"unexpected popup keys"); }
static void MoveFocus(u8 *focus, u8 to) { *focus = to; }
static int ShownRows(OptRow *rows);

const char *const gCtrExtrasOffOn[] = {"OFF", "ON"};
bool CtrExtras_NeedsVoxel(const CtrExtra *extra) { (void)extra; return false; }

uint64_t CtrPlatform_Milliseconds(void) { return sNow; }
int64_t CtrPlatform_WallSeconds(void) { return sWallSeconds; }
bool CtrGame_IsOutdoor(void) { return true; }
bool CtrScenario_SaveWrites(void) { return true; }
unsigned CtrSave_ActiveSlot(void) { return 0; }
bool CtrGame_LocalTimeSeconds(unsigned *seconds)
{
    if (!sRTCValid)
        return false;
    *seconds = sLocalSeconds;
    return true;
}
bool CtrGame_SetLocalTimeToConsole(void)
{
    ++syncCalls;
    if (!sCanSync)
        return false;
    sLocalSeconds = sConsoleSeconds;
    return true;
}

/* Capture the frame requested by the game's user-border consumer. The
 * standard message border uses a fixed synthetic sprite, unaffected by FRAME. */
#define WINDOW_BG 0
#define PLTT_SIZE_4BPP 32
static unsigned requestedFrame, frameLoads, messageLoads, framePaletteLoads;
struct TilesPal { const unsigned *tiles, *pal; };
static const unsigned gMessageBox_Gfx[1] = {0};
static const unsigned sPalette[1] = {0};
static unsigned GetWindowAttribute(unsigned id, unsigned attr) { (void)id; (void)attr; return 0; }
static const unsigned *GetOverworldTextboxPalettePtr(void) { return sPalette; }
static void LoadBgTiles(unsigned bg, const unsigned *tiles, unsigned size, unsigned offset)
{
    (void)bg; (void)offset;
    if (tiles == gMessageBox_Gfx)
    {
        assert(size == 0x1C0);
        ++messageLoads;
    }
    else
    {
        assert(size == 0x120 && *tiles > 0);
        requestedFrame = *tiles - 1;
        ++frameLoads;
    }
}
static void LoadPalette(const unsigned *palette, unsigned offset, unsigned size)
{
    (void)offset;
    assert(size == PLTT_SIZE_4BPP);
    if (palette != sPalette)
    {
        assert(*palette == requestedFrame + 1);
        ++framePaletteLoads;
    }
}

#include "settings_matrix_generated.h"

/* Menu presentation/game-device state only. The actual row transition,
 * left/right and tap handlers above are taken from production source. */
static const CtrExtra sClockExtras[] = {
    {0,"DAY/NIGHT","day_night",2,0,gCtrExtrasOffOn,NULL,NULL,NULL},
    {0,"CLOCK SPEED","clock_speed",6,0,NULL,NULL,NULL,NULL},
    {0,"SHOW CLOCK","show_clock",2,0,gCtrExtrasOffOn,NULL,NULL,NULL},
    {0,"TIMED","timed_encounters",2,0,gCtrExtrasOffOn,NULL,NULL,NULL},
    {0,"NOTICE","clock_notice",2,0,gCtrExtrasOffOn,NULL,NULL,NULL},
    {0,"SYNC CLOCK","clock_sync",0,0,NULL,SyncClock,NULL,NULL},
};
static int ShownRows(OptRow *rows)
{
    const OptRowDef *defs = sGroup == 0 ? sRowsBasics : sGroup == 1 ? sRowsClock : sRowsCamera;
    int count = sGroup == 0 ? ARRAY_COUNT(sRowsBasics) : sGroup == 1 ? ARRAY_COUNT(sRowsClock) : ARRAY_COUNT(sRowsCamera);
    for (int i = 0; i < count; ++i)
    {
        rows[i].def = &defs[i];
        rows[i].extra = NULL;
        if (sGroup == 1)
        {
            assert(strcmp(defs[i].key, sClockExtras[i].key) == 0);
            rows[i].extra = &sClockExtras[i];
        }
    }
    return count;
}

void CtrLog_Write(CtrLogCategory category, const char *format, ...)
{ (void)category; (void)format; }

/* Actual FILE operations go to a private temp directory supplied by Python.
 * Only the save module's write/close/rename calls are interposed. */
static bool failOpen, failWrite, failFlush, failClose, fat;
static unsigned renameMask, renames;
static const char *Name(const char *path)
{
    return strncmp(path, "sdmc:", 5) == 0 ? strrchr(path, '/') + 1 : path;
}
FILE *CtrFs_OpenData(const char *name, const char *mode)
{
    if (failOpen && mode[0] == 'w') { errno = EIO; return NULL; }
    return fopen(Name(name), mode);
}
FILE *TestOpen(const char *path, const char *mode) { return CtrFs_OpenData(path,mode); }
size_t TestWrite(const void *data, size_t size, size_t count, FILE *file)
{ return fwrite(data, size, failWrite && count ? count - 1 : count, file); }
int TestFlush(FILE *file) { int result = fflush(file); return failFlush ? EOF : result; }
int TestClose(FILE *file) { int result = fclose(file); return failClose ? EOF : result; }
int TestRename(const char *from, const char *to)
{
    assert(renames < 31);
    bool fail = ((renameMask >> renames++) & 1u) || (fat && access(Name(to), F_OK) == 0);
    if (fail) { errno = EIO; return -1; }
    return rename(Name(from), Name(to));
}
int TestRemove(const char *path) { return remove(Name(path)); }

static void Write(const char *name, const void *data, size_t size)
{
    FILE *f = fopen(name, "wb");
    assert(f && fwrite(data, 1, size, f) == size && fclose(f) == 0);
}
static void TextFile(const char *name, const char *text) { Write(name,text,strlen(text)); }
static bool FileEquals(const char *name, const void *expected, size_t size)
{
    unsigned char buf[4096];
    FILE *f = fopen(name, "rb");
    if (!f) return false;
    assert(size < sizeof(buf));
    bool same = fread(buf,1,sizeof(buf),f) == size && memcmp(buf,expected,size) == 0;
    assert(fclose(f) == 0);
    return same;
}
static bool TextEquals(const char *name, const char *text) { return FileEquals(name,text,strlen(text)); }
static void CleanSettings(void)
{
    remove("settings.txt"); remove("settings.txt.tmp"); remove("settings.txt.bak");
    failOpen = failWrite = failFlush = failClose = fat = false; renames = renameMask = 0;
}
static void CheckClock(unsigned expected, unsigned expectedRate)
{
    unsigned seconds, rate;
    assert(CtrDayNight_Time(&seconds, &rate) && seconds == expected && rate == expectedRate);
}
static void Advance(unsigned milliseconds)
{
    sNow += milliseconds;
    sWallSeconds += milliseconds / 1000;
}

/* Every legal value in each cartridge option, both directions and wrap,
 * through the actual keyboard/touch path and the display snapshot. */
static void Menu(void)
{
    static const unsigned counts[] = {3,2,2,2,3,WINDOW_FRAMES_COUNT};
    static const u8 delays[] = {8,4,1};
    u8 before[OPTION_ROWS], after[OPTION_ROWS];
    CtrSettings_Defaults();
    sGame.regionMapZoom = 1;
    sGroup = 0;
    ReadOptionValues(before);
    for (unsigned row = 0; row < ARRAY_COUNT(counts); ++row)
    {
        sOptFocus = (u8)row;
        /* Complete cycle clockwise and backwards, preserving other fields. */
        for (unsigned variant = 0; variant < 2; ++variant)
            for (unsigned step = 0; step < counts[row]; ++step)
            {
                ReadOptionValues(before);
                unsigned oldStereo = stereoCalls;
                if (row == OPT_BATTLE_SCENE)
                    OptionKeys(variant ? DPAD_LEFT : DPAD_RIGHT);
                else if (variant)
                    ActivateOption(HIT_OPTION + HIT_OPTION_BACK + row);
                else
                    OptionKeys(DPAD_RIGHT);
                ReadOptionValues(after);
                assert(after[row] == (before[row] + (variant ? counts[row]-1 : 1)) % counts[row]);
                for (unsigned other = 0; other < OPTION_ROWS; ++other)
                    if (other != row)
                        assert(after[other] == before[other]);
                assert(sGame.regionMapZoom);
                if (row == OPT_SOUND)
                    assert(stereoCalls == oldStereo + 1 && stereoValue == after[row]);
                else
                    assert(stereoCalls == oldStereo);
                if (row == OPT_TEXT_SPEED)
                    assert(GetPlayerTextSpeedDelay() == delays[after[row]]);
                if (row == OPT_FRAME)
                {
                    unsigned oldLoads = frameLoads, oldMessages = messageLoads, oldPalettes = framePaletteLoads;
                    LoadUserWindowBorderGfx(0, 64, 8);
                    assert(frameLoads == oldLoads + 1 && requestedFrame == after[row] && framePaletteLoads == oldPalettes + 1);
                    LoadMessageBoxGfx(0, 64, 8);
                    assert(messageLoads == oldMessages + 1 && requestedFrame == after[row] && framePaletteLoads == oldPalettes + 1);
                }
            }
    }
    /* Some special dialogue intentionally forces MID. Ordinary dialogue
     * still reads the chosen preference, including after the override. */
    for (unsigned speed = 0; speed < 3; ++speed)
    {
        sGame.optionsTextSpeed = speed;
        gTextFlags.forceMidTextSpeed = true;
        assert(GetPlayerTextSpeedDelay() == delays[1] && sGame.optionsTextSpeed == speed);
        gTextFlags.forceMidTextSpeed = false;
        assert(GetPlayerTextSpeedDelay() == delays[speed]);
    }
    sGame.optionsTextSpeed = 7;
    assert(GetPlayerTextSpeedDelay() == 4 && sGame.optionsTextSpeed == 1);
    /* "Frame" selection and speed are game-save fields; settings.txt must
     * not silently substitute values for them. Exercise a synthetic flash
     * save reload through the production range writer. */
    sOptFocus = OPT_TEXT_SPEED;
    OptionKeys(DPAD_RIGHT);
    sOptFocus = OPT_FRAME;
    ActivateOption(HIT_OPTION + OPT_FRAME);
    FixtureSave chosen = sGame;
    unsigned char image[64] = {0};
    assert(CtrFlash_WriteRange("old.sav", image, sizeof(image), 8, 16, &chosen, sizeof(chosen)));
    FILE *f = fopen("old.sav","rb");
    assert(f && fseek(f,16,SEEK_SET) == 0);
    memset(&sGame,0,sizeof(sGame));
    assert(fread(&sGame,1,sizeof(sGame),f) == sizeof(sGame) && fclose(f) == 0);
    assert(sGame.optionsTextSpeed == chosen.optionsTextSpeed && sGame.optionsWindowFrameType == chosen.optionsWindowFrameType);
    assert(GetPlayerTextSpeedDelay() == delays[chosen.optionsTextSpeed]);
    LoadUserWindowBorderGfx(0,64,8);
    assert(requestedFrame == chosen.optionsWindowFrameType);

    /* Voxel camera options are ignored when inactive, selected when live. */
    sGroup = 2;
    sOptFocus = 0;
    ReadOptionValues(before);
    ActivateOption(HIT_OPTION + 1);
    ReadOptionValues(after);
    assert(memcmp(before,after,sizeof(before)) == 0);
    OptionKeys(DPAD_DOWN);
    assert(sOptFocus == 0);
    OptionKeys(A_BUTTON);
    assert(CtrSettings_Voxel());
    OptionKeys(DPAD_DOWN);
    assert(sOptFocus == 1);
    OptionKeys(DPAD_RIGHT);
    assert(CtrSettings_VoxelPitch() == 43);
    OptionKeys(DPAD_DOWN);
    OptionKeys(DPAD_RIGHT);
    assert(CtrSettings_VoxelZoom() == 110);
    OptionKeys(DPAD_DOWN);
    OptionKeys(DPAD_RIGHT);
    assert(CtrSettings_VoxelBlurStrength() == 0);
    StepGameOption(OPT_FPS, FALSE);
    assert(CtrSettings_ShowFps() == (CTR_SHOW_FPS != 0));

    /* SYNC CLOCK is an action, not a toggle; left/right never run it.
     * The action calls the production day/night sync and updates the real
     * clock_speed setting, then a synthetic save persists the sidecar. */
    sGroup = 1; sOptFocus = 2;
    OptionKeys(A_BUTTON);
    assert(CtrSettings_GetInt("show_clock", 0) == 1);
    sOptFocus = 1;
    OptionKeys(DPAD_RIGHT);
    OptionKeys(DPAD_RIGHT);
    assert(CtrSettings_GetInt("clock_speed", 0) == 2);
    CheckClock(sLocalSeconds,12);
    Advance(2000);
    CheckClock(sLocalSeconds+24,12);
    CtrDayNightSnapshot beforeSync, afterSync;
    assert(CtrDayNight_Snapshot(&beforeSync) && beforeSync.shifted);
    sOptFocus = 5;
    OptionKeys(DPAD_LEFT);
    OptionKeys(DPAD_RIGHT);
    ActivateOption(HIT_OPTION + HIT_OPTION_BACK + 5);
    assert(syncCalls == 0);
    sCanSync = false;
    unsigned failures = sounds[SE_FAILURE];
    OptionKeys(A_BUTTON);
    assert(syncCalls == 1 && sounds[SE_FAILURE] == failures+1);
    assert(CtrSettings_GetInt("clock_speed", 0) == 2 && sLocalSeconds != sConsoleSeconds);
    sCanSync = true;
    unsigned success = sounds[SE_SUCCESS];
    ActivateOption(HIT_OPTION + 5);
    assert(syncCalls == 2 && sounds[SE_SUCCESS] == success+1);
    assert(CtrSettings_GetInt("clock_speed", 1) == 0 && CtrSettings_GetInt("clock_sync",-1) == -1);
    CheckClock(sConsoleSeconds,1);
    assert(CtrDayNight_Snapshot(&afterSync) && !afterSync.shifted && afterSync.berryBonusMs == beforeSync.berryBonusMs);
    assert(CtrClockStore_Save(image,sizeof(image)));
    CtrSettings_Shutdown();
    CtrSettings_Defaults();
    CtrSettings_Load();
    assert(CtrSettings_Voxel() && CtrSettings_VoxelPitch() == 43 &&
           CtrSettings_VoxelZoom() == 110 && CtrSettings_VoxelBlurStrength() == 0);
    assert(CtrSettings_GetInt("show_clock",0) == 1 && CtrSettings_GetInt("clock_speed",1) == 0);
    assert(CtrSettings_ShowFps() == (CTR_SHOW_FPS != 0));
    assert(CtrClockStore_Load(image,sizeof(image)));
    CheckClock(sConsoleSeconds,1);
    puts("PASS production options (64+ cartridge steps, text delays, frame selection, voxel gating and clock action/reload)");
}

static const char oldText[] = "voxel=0\nfuture_key=17\nvoxel_blur=1\nspeed=1.5\n";
static const char newText[] = "voxel=1\nclock_speed=4\n#end\n";
static const char backText[] = "voxel=0\nclock_speed=2\n#end\n";
static void LoadExpect(bool voxel, int clockSpeed)
{
    CtrSettings_Defaults();
    CtrSettings_Load();
    assert(CtrSettings_Voxel() == voxel && CtrSettings_GetInt("clock_speed",0) == clockSpeed);
}
static void Recovery(void)
{
    CleanSettings();
    LoadExpect(false,0);
    TextFile("settings.txt",oldText);
    TextFile("settings.txt.tmp",newText);
    TextFile("settings.txt.bak",backText);
    LoadExpect(false,0); /* legacy primary wins, even without trailer */
    assert(CtrSettings_VoxelBlurStrength() == 100 && CtrSettings_SpeedHalves() == 3);
    assert(CtrSettings_GetInt("future_key",0) == 17);
    remove("settings.txt");
    LoadExpect(true,4); /* complete staged before backup */
    for (unsigned n = 0; n < strlen(newText); ++n)
    {
        Write("settings.txt.tmp",newText,n); /* every interrupted-write boundary */
        LoadExpect(false,2);
    }
    TextFile("settings.txt.tmp","voxel=1\n#end\nclock_speed=4\n");
    LoadExpect(false,2); /* marker must be the last line */
    remove("settings.txt.tmp");
    LoadExpect(false,2);
    remove("settings.txt.bak");
    LoadExpect(false,0);
    CleanSettings();
    puts("PASS recovery priority: primary/legacy, whole staging, every partial staging byte and backup");
}

static void Transactions(void)
{
    /* Failure injection at every small-store stage leaves the primary or
     * a known-complete recovery candidate. Actual CtrSave_Replace is used. */
    for (int fault = 0; fault < 4; ++fault)
    {
        CleanSettings();
        TextFile("settings.txt",oldText);
        failOpen = fault == 0; failWrite = fault == 1; failFlush = fault == 2; failClose = fault == 3;
        assert(!CtrSave_Replace("settings.txt","settings.txt.tmp","settings.txt.bak",newText,strlen(newText)));
        assert(TextEquals("settings.txt",oldText));
        assert(access("settings.txt.tmp",F_OK) != 0);
    }
    /* POSIX overwrite succeeds; FAT overwrite takes a previous snapshot. */
    CleanSettings(); TextFile("settings.txt",oldText);
    assert(CtrSave_Replace("settings.txt","settings.txt.tmp","settings.txt.bak",newText,strlen(newText)));
    assert(TextEquals("settings.txt",newText) && renames == 1);
    CleanSettings(); TextFile("settings.txt",oldText); TextFile("settings.txt.bak","stale");
    fat = true;
    assert(CtrSave_Replace("settings.txt","settings.txt.tmp","settings.txt.bak",newText,strlen(newText)));
    assert(TextEquals("settings.txt",newText) && TextEquals("settings.txt.bak",oldText) && renames == 3);
    /* If the backup rename fails, primary remains. */
    CleanSettings(); TextFile("settings.txt",oldText); fat = true; renameMask = 1u << 1;
    assert(!CtrSave_Replace("settings.txt","settings.txt.tmp","settings.txt.bak",newText,strlen(newText)));
    assert(TextEquals("settings.txt",oldText) && access("settings.txt.tmp",F_OK) != 0);
    /* If promotion fails, restoration must leave the original at target. */
    CleanSettings(); TextFile("settings.txt",oldText); fat = true; renameMask = 1u << 2;
    assert(!CtrSave_Replace("settings.txt","settings.txt.tmp","settings.txt.bak",newText,strlen(newText)));
    assert(TextEquals("settings.txt",oldText) && access("settings.txt.tmp",F_OK) != 0 && renames == 4);
    /* If both promotion and restore fail, the complete staging and previous
     * backup survive. Load recovers them without erasing either one. */
    CleanSettings(); TextFile("settings.txt",oldText); fat = true; renameMask = (1u << 2) | (1u << 3);
    assert(!CtrSave_Replace("settings.txt","settings.txt.tmp","settings.txt.bak",newText,strlen(newText)));
    assert(access("settings.txt",F_OK) != 0 && TextEquals("settings.txt.tmp",newText) && TextEquals("settings.txt.bak",oldText));
    LoadExpect(true,4);
    /* New card, promotion fails: fully written staging is recoverable. */
    CleanSettings(); renameMask = 1;
    assert(!CtrSave_Replace("settings.txt","settings.txt.tmp","settings.txt.bak",newText,strlen(newText)));
    assert(TextEquals("settings.txt.tmp",newText));
    LoadExpect(true,4);
    CleanSettings();
    puts("PASS save transaction faults: open/write/flush/close, FAT replacement, backup/promotion/rollback failures");
}

static void Migration(void)
{
    CleanSettings();
    TextFile("settings.txt","voxel=1\r\nvoxel_pitch=46\r\nvoxel_zoom=120\r\nvoxel_blur=1\n"
             "speed=1.5\nclock_speed=5\nfuture_option=-17\nfuture_option=42\n"
             "voxel=2\nvoxel_pitch=99\nvoxel_zoom=-1\nvoxel_blur=999\n"
             "speed=nan\nspeed=1.5junk\nspeed=1e99\nspeed=-1\n"
             "future_option=2147483648\nfuture_option=5x\nunknown_key=\n");
    CtrSettings_Defaults(); CtrSettings_Load();
    assert(CtrSettings_Voxel() && CtrSettings_VoxelPitch()==46 && CtrSettings_VoxelZoom()==120);
    assert(CtrSettings_VoxelBlurStrength()==100 && CtrSettings_SpeedHalves()==3);
    assert(CtrSettings_GetInt("clock_speed",0)==5 && CtrSettings_GetInt("future_option",0)==42);
    assert(CtrSettings_GetInt("unknown_key",-9)==-9);
    CtrSettings_StepVoxelPitch(1); CtrSettings_StepVoxelZoom(1);
    CtrSettings_StepVoxelBlur(1); CtrSettings_StepSpeed(1,true);
    CtrSettings_SetInt("clock_speed",0);
    CtrSettings_Shutdown();
    /* Migration writes modern representation and preserves unknown keys. */
    CtrSettings_Defaults(); CtrSettings_Load();
    assert(CtrSettings_VoxelPitch()==34 && CtrSettings_VoxelZoom()==90);
    assert(CtrSettings_VoxelBlurStrength()==0 && CtrSettings_SpeedHalves()==4);
    assert(CtrSettings_GetInt("clock_speed",5)==0 && CtrSettings_GetInt("future_option",0)==42);
    char line[64], last[64] = "";
    FILE *f = fopen("settings.txt","rb"); assert(f);
    while (fgets(line,sizeof(line),f)) strcpy(last,line);
    assert(fclose(f)==0 && strcmp(last,"#end\n")==0);
    /* A short legacy flash image is extended, original bytes kept; trailer
     * remains byte-identical on a subsequent write. */
    unsigned char image[32], saved[40];
    memset(image,0xFF,sizeof(image));
    TextFile("legacy.sav","LEGACY");
    assert(CtrFlash_WriteRange("legacy.sav",image,sizeof(image),8,12,"NEW",3));
    f=fopen("legacy.sav","ab"); assert(f && fwrite("CLOCK",1,5,f)==5 && fclose(f)==0);
    assert(CtrFlash_WriteRange("legacy.sav",image,sizeof(image),8,23,"NEXT",4));
    f=fopen("legacy.sav","rb"); assert(f);
    assert(fread(saved,1,sizeof(saved),f)==sizeof(image)+5 && fclose(f)==0);
    assert(!memcmp(saved,"LEGACY",6) && !memcmp(saved+12,"NEW",3) && !memcmp(saved+23,"NEXT",4)
           && !memcmp(saved+sizeof(image),"CLOCK",5));
    assert(!CtrFlash_WriteRange("legacy.sav",image,sizeof(image),4,0,"BAD",3));
    assert(FileEquals("legacy.sav",saved,sizeof(image)+5));
    puts("PASS legacy settings parser, unknown keys, canonical rewrite, short flash extension and trailer preservation");
}

static void Freeze(void)
{
    CleanSettings(); TextFile("settings.txt",oldText);
    CtrSettings_Defaults(); CtrSettings_Load();
    CtrSettings_Freeze();
    CtrSettings_SetVoxel(true); CtrSettings_SetInt("clock_speed",4);
    assert(CtrSettings_Voxel() && CtrSettings_GetInt("clock_speed",0)==4);
    CtrSettings_Shutdown();
    assert(TextEquals("settings.txt",oldText) && access("settings.txt.tmp",F_OK)!=0);
    puts("PASS scenario settings freeze: runtime changes never overwrite the player's card");
}

int main(int argc, char **argv)
{
    assert(argc==2);
    if (!strcmp(argv[1],"menu")) Menu();
    else if (!strcmp(argv[1],"recovery")) Recovery();
    else if (!strcmp(argv[1],"transactions")) Transactions();
    else if (!strcmp(argv[1],"migration")) Migration();
    else if (!strcmp(argv[1],"freeze")) Freeze();
    else assert(!"unknown scenario");
    return 0;
}
