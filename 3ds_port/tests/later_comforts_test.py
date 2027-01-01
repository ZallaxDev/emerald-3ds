#!/usr/bin/env python3
"""NO FIELD POISON, RENAME, SORT BAG, MORE REGISTERED and SWAP ON CATCH
(patch 0123): their option rows, and the game code that does them. Runs the
patched sources of a prepared tree (--tree); no ROM or devkitARM needed."""
from pathlib import Path
import argparse
import os
import re
import subprocess
import tempfile

HERE = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument("--tree", type=Path, default=HERE.parent)
parser.add_argument("--options-only", action="store_true", help="Verify option placement without a prepared upstream tree")
args = parser.parse_args()
src = args.tree / "src"

options = (HERE / "src/3ds_bottom_options.inc").read_text(encoding="utf-8")
extras = (HERE / "src/3ds_extras.c").read_text(encoding="utf-8")
helps = (HERE / "src/3ds_bottom_options_help.inc").read_text(encoding="utf-8")
limit = int(re.search(r"#define OPT_ROWS_MAX (\d+)", options)[1])
for key, group in (("no_field_poison", "sRowsRules"), ("catch_swap", "sRowsRules"), ("bag_sort", "sRowsHeld"),
                   ("more_registered", "sRowsMenus"), ("rename_mon", "sRowsMenus"),
                   ("live_party", "sRowsMenus"), ("live_bag", "sRowsMenus"), ("live_nav", "sRowsMenus")):
    rows = re.search(r"%s\[\] = \{(.*?)\n\};" % group, options, re.S)[1]
    assert rows.count('EXTRA_ROW("%s")' % key) == 1, f"{key} missing or duplicated in {group}"
    assert rows.count("_ROW(") <= limit, f"{group} exceeds {limit} visible rows"
    assert options.count('EXTRA_ROW("%s")' % key) == 1, f"{key} appears more than once"
    assert '"%s", 2, 0, gCtrExtrasOffOn' % key in extras
    assert '{"%s", 0, CTR_TEXT(' % key in helps

if args.options_only:
    print("PASS later comforts: options present exactly once, default-off, help and row limits verified")
    raise SystemExit(0)

read = lambda name: (src / name).read_text(encoding="utf-8")
item, battle, field, party = read("item.c"), read("battle_script_commands.c"), read("field_control_avatar.c"), read("party_menu.c")


def function(text, start):
    begin = text.index(start + "\n{")
    return text[begin:text.index("\n}\n", begin) + 3]


# The question comes before the nickname, whose own message says where the mon goes.
script = (args.tree / "data/battle_scripts_2.s").read_text(encoding="utf-8")
nick = script[script.index("BattleScript_TryNicknameCaughtMon::"):]
assert nick.index("VARIOUS_CTR_SWAP_ON_CATCH") < nick.index("STRINGID_GIVENICKNAMECAPTURED")
# Not asked, it takes no frame (one more would move the RNG): the next command runs in its place.
assert nick.split("\n")[1].split() == ["various", "BS_ATTACKER,", "VARIOUS_CTR_SWAP_ON_CATCH"]
case = battle[battle.index("    case VARIOUS_CTR_SWAP_ON_CATCH:"):]
assert re.match(r".*?if \(sCtrCatch\.state == 0 && !CtrCatch_Offered\(\)\)\s*\{[^}]*gBattlescriptCurrInstr \+= 3;\s*"
                r"gBattleScriptingCommandsTable\[gBattlescriptCurrInstr\[0\]\]\(\);\s*return;\s*\}", case, re.S)
assert "unused_9C2" not in item

COMMON = r'''
#include <stdio.h>
#include <string.h>
#define PLATFORM_3DS 1
#define TRUE 1
#define FALSE 0
#define EOS 0xFF
#define ARRAY_COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define min(a, b) ((a) < (b) ? (a) : (b))
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned u32; typedef signed char s8; typedef int s32;
typedef unsigned char bool8;
#include "constants/items.h"
#include "constants/moves.h"
#include "constants/item.h"
static int sOn, sBad;
static int CtrExtras_Get(const char *k) { (void)k; return sOn; }
#define CHECK(x) do { if (!(x)) { ++sBad; printf("line %d: %s\n", __LINE__, #x); } } while (0)
'''

ITEM = COMMON + r'''
#define LANGUAGE_JAPANESE 1
#define GAME_LANGUAGE 2
#define CHAR_A 0xBB
#define CHAR_Z 0xD4
#define CHAR_a 0xD5
#define CHAR_z 0xEE
#define ITEM_NAME_LENGTH 14
struct ItemSlot { u16 itemId, quantity; };
struct BagPocket { struct ItemSlot *itemSlots; u8 capacity; };
static struct { u16 registeredItem; u8 pad[2]; u8 unused_9C2[6]; } sSave, *gSaveBlock1Ptr = &sSave;
static int sMissing;
static int GetItemPocket(u16 i) { return i >= ITEM_MACH_BIKE ? POCKET_KEY_ITEMS : POCKET_ITEMS; }
static bool8 CheckBagHasItem(u16 i, u16 n) { return n && i != sMissing; }
static const char *sNames[ITEMS_COUNT];
static void CopyItemName(u16 item, u8 *dst)
{
    const char *n = sNames[item] ? sNames[item] : "Z";
    for (; *n; n++)
        *dst++ = *n == '^' ? 0x02 : *n == ' ' ? 0 : *n >= 'a' ? CHAR_a + *n - 'a' : CHAR_A + *n - 'A';   /* ^ is an accented A */
    *dst = EOS;
}
static void CompactItemsInBagPocket(struct BagPocket *p)
{
    int n = 0;
    for (int i = 0; i < p->capacity; i++)
        if (p->itemSlots[i].quantity)
            p->itemSlots[n++] = p->itemSlots[i];
    memset(p->itemSlots + n, 0, (p->capacity - n) * sizeof(*p->itemSlots));
}
static int sSet[3], sWrites;
static int CtrSettings_GetInt(const char *k, int d) { int v = sSet[k[11] - '2']; return v ? v : d; }
static void CtrSettings_SetInt(const char *k, int v) { ++sWrites; sSet[k[11] - '2'] = v; }
''' + "#define CTR_MORE_REGISTERED 3\n" + re.search(r"static const char \*const sCtrRegisteredKeys.*?\n", item)[0] + "\n".join(function(item, f) for f in (
    "static u16 CtrRegistered_Extra(u8 i)", "static void CtrRegistered_SwapBike(void)",
    "static u8 CtrItem_Kind(u16 item)", "static u16 CtrItem_Letter(u8 c)", "static s32 CtrItem_CompareNames(u16 a, u16 b)",
    "void CtrItem_SortPocket(struct BagPocket *bagPocket, bool8 byName)", "u8 CtrRegistered_List(u16 *items)",
    "bool8 CtrRegistered_Has(u16 item)", "bool8 CtrRegistered_Toggle(u16 item)", "void SwapRegisteredBike(void)")) + r'''
int main(void)
{
    struct ItemSlot slots[10] = {{ITEM_HARBOR_MAIL, 1}, {ITEM_LEFTOVERS, 2}, {ITEM_NONE, 0}, {ITEM_FIRE_STONE, 3}, {ITEM_REPEL, 4},
                                 {ITEM_X_ATTACK, 5}, {ITEM_HP_UP, 6}, {ITEM_NUGGET, 7}, {ITEM_POTION, 8}};
    static const u16 kind[] = {ITEM_POTION, ITEM_HP_UP, ITEM_X_ATTACK, ITEM_REPEL, ITEM_FIRE_STONE, ITEM_LEFTOVERS, ITEM_NUGGET, ITEM_HARBOR_MAIL, 0, 0};
    static const u16 name[] = {ITEM_X_ATTACK, ITEM_POTION, ITEM_REPEL, ITEM_NUGGET, ITEM_HP_UP, ITEM_LEFTOVERS, ITEM_FIRE_STONE, ITEM_HARBOR_MAIL, 0, 0};
    struct BagPocket pocket = {slots, 10};
    u16 items[4];
    int total = 0;

    sNames[ITEM_X_ATTACK] = "aB"; sNames[ITEM_POTION] = "^Ca"; sNames[ITEM_REPEL] = "B"; sNames[ITEM_NUGGET] = "Ba";
    sNames[ITEM_HP_UP] = "Mx"; sNames[ITEM_LEFTOVERS] = "N"; sNames[ITEM_FIRE_STONE] = "S"; sNames[ITEM_HARBOR_MAIL] = "T";
    CtrItem_SortPocket(&pocket, FALSE);
    for (int i = 0; i < 10; i++) { CHECK(slots[i].itemId == kind[i]); total += slots[i].quantity; }
    CHECK(total == 36 && slots[0].quantity == 8 && slots[7].quantity == 1);
    CtrItem_SortPocket(&pocket, TRUE);
    for (int i = 0; i < 10; i++) CHECK(slots[i].itemId == name[i]);
    CHECK(slots[1].quantity == 8);

    /* off: one, as in the original */
    CHECK(CtrRegistered_Toggle(ITEM_MACH_BIKE) && CtrRegistered_Toggle(ITEM_OLD_ROD) && sSave.registeredItem == ITEM_OLD_ROD);
    CHECK(CtrRegistered_Toggle(ITEM_OLD_ROD) && sSave.registeredItem == ITEM_NONE);
    sOn = 1;
    CHECK(CtrRegistered_Toggle(ITEM_MACH_BIKE) && CtrRegistered_Toggle(ITEM_OLD_ROD) && CtrRegistered_Toggle(ITEM_ITEMFINDER) && CtrRegistered_Toggle(ITEM_COIN_CASE));
    CHECK(CtrRegistered_List(items) == 4 && items[0] == ITEM_MACH_BIKE && items[3] == ITEM_COIN_CASE);
    CHECK(!CtrRegistered_Toggle(ITEM_GOOD_ROD) && CtrRegistered_List(items) == 4);
    CHECK(CtrRegistered_Toggle(ITEM_MACH_BIKE) && CtrRegistered_List(items) == 3 && sSave.registeredItem == ITEM_OLD_ROD);
    CHECK(CtrRegistered_Toggle(ITEM_MACH_BIKE) && CtrRegistered_Has(ITEM_MACH_BIKE));
    SwapRegisteredBike(); CHECK(!CtrRegistered_Has(ITEM_MACH_BIKE) && CtrRegistered_Has(ITEM_ACRO_BIKE));
    sMissing = ITEM_OLD_ROD; CHECK(CtrRegistered_List(items) == 3 && items[0] == ITEM_ITEMFINDER);
    sOn = 0; sMissing = 0; CHECK(CtrRegistered_List(items) == 1 && !CtrRegistered_Has(ITEM_ACRO_BIKE));
    /* set again while off: not twice in the list */
    sSave.registeredItem = ITEM_COIN_CASE; sOn = 1; CHECK(CtrRegistered_List(items) == 3);
    sSet[0] = -5; sSet[1] = 0xFFFF; sSet[2] = 0; CHECK(CtrRegistered_List(items) == 1);     /* nonsense in the file */
    /* the save's own bytes are never written, nor the file for nothing */
    for (int i = 0; i < 6; i++) CHECK(sSave.unused_9C2[i] == 0);
    sOn = 0; sWrites = 0; CtrRegistered_Toggle(ITEM_MACH_BIKE); SwapRegisteredBike(); CHECK(sWrites == 0 && sSave.registeredItem == ITEM_ACRO_BIKE);
    return sBad != 0;
}
'''

POISON = COMMON + r'''
enum { MAP_TYPE_SECRET_BASE = 1, FLDPSN_NONE, FLDPSN_PSN, FLDPSN_FNT, VAR_POISON_STEP_COUNTER, PYRAMID_LOCATION_NONE = 0 };
static struct { int mapType; } gMapHeader;
static u16 sSteps; static int sPike, sHill, sPyramid, sHurt;
static u16 *GetVarPointer(int v) { (void)v; return &sSteps; }
static int DoPoisonFieldEffect(void) { ++sHurt; return FLDPSN_FNT; }
static int InBattlePike(void) { return sPike; }
static int InTrainerHillChallenge(void) { return sHill; }
static int CurrentBattlePyramidLocation(void) { return sPyramid; }
''' + function(field, "static bool8 UpdatePoisonStepCounter(void)") + r'''
static int Walk(void) { sHurt = 0; for (int i = 0; i < 8; i++) UpdatePoisonStepCounter(); return sHurt; }
int main(void)
{
    CHECK(Walk() == 2);
    sOn = 1; CHECK(Walk() == 0);
    sPike = 1; CHECK(Walk() == 2); sPike = 0;
    sHill = 1; CHECK(Walk() == 2); sHill = 0;
    sPyramid = 1; CHECK(Walk() == 2);
    return sBad != 0;
}
'''

CATCH = COMMON + r'''
enum { PARTY_SIZE = 6, POKEMON_NAME_LENGTH = 10, MSG_DISPLAY = 7, MULTIUSE_STATE = 0, CURSOR_POSITION = 1, B_WIN_MSG = 0,
       MON_DATA_IS_EGG = 1, MON_DATA_NICKNAME, MON_DATA_LEVEL, MON_DATA_SPECIES, SPECIES_NONE = 0, B_POSITION_PLAYER_LEFT = 0, STR_CONV_MODE_LEFT_ALIGN = 9, MON_GIVEN_TO_PC = 1, B_WAIT_TIME_LONG = 64,
       SE_SELECT, SE_FAILURE, DPAD_UP = 1, DPAD_DOWN = 2, DPAD_LEFT = 4, DPAD_RIGHT = 8, A_BUTTON = 16, B_BUTTON = 32 };
struct Pokemon { int id, egg, mail, move; } gPlayerParty[PARTY_SIZE], sPc[4];
static u8 gBattleCommunication[8], gDisplayedStringBattle[300], gLeveledUpInBattle;
static const u32 gBitTable[] = {1, 2, 4, 8, 16, 32};
static u16 gBattlerPartyIndexes[4];
static struct { u16 playerMon1Species; u8 playerMon1Name[11]; } gBattleResults;
static u8 GetBattlerAtPosition(u8 p) { return p; }
static int gBattle_BG0_X, gBattle_BG0_Y, sKeys, sTap = -9, sFails, sInPc, sText, sFull;
#define JOY_NEW(k) (sKeys & (k))
static u8 *Put(u8 *d, const u8 *s) { while (*s != EOS) *d++ = *s++; *d = EOS; return d; }
static u8 *StringCopy(u8 *d, const u8 *s) { return Put(d, s); }
static u8 *StringAppend(u8 *d, const u8 *s) { while (*d != EOS) d++; return Put(d, s); }
static void StringGet_Nickname(u8 *s) { (void)s; }
static void ConvertIntToDecimalStringN(u8 *d, int n, int m, int l) { (void)n; (void)m; (void)l; *d = EOS; }
static void BattlePutTextOnWindow(const u8 *t, u8 w) { (void)w; sText = t[0]; }
static int IsTextPrinterActive(u8 w) { (void)w; return 0; }
static int GetMonData_(struct Pokemon *m, int f, u8 *out) { if (out) { out[0] = m->id; out[1] = EOS; } return f == MON_DATA_IS_EGG ? m->egg : 5; }
#define GMD(m, f, o, ...) GetMonData_(m, f, o)
#define GetMonData(...) GMD(__VA_ARGS__, NULL, NULL)
static bool8 MonKnowsMove(struct Pokemon *m, u16 move) { return m->move == move; }
static bool8 MonHasMail(struct Pokemon *m) { return m->mail; }
static void ZeroMonData(struct Pokemon *m) { memset(m, 0, sizeof(*m)); }
static int CalculatePlayerPartyCount(void) { int i = 0; while (i < PARTY_SIZE && gPlayerParty[i].id) i++; return i; }
static u8 CtrParty_MonToPC(struct Pokemon *m) { if (sFull) return 2; sPc[sInPc++] = *m; return MON_GIVEN_TO_PC; }
static const u8 *CtrCatch_Text(u8 w) { static u8 t[8][2]; t[w][0] = 100 + w; t[w][1] = EOS; return t[w]; }
static void PlaySE(int s) { sFails += s == SE_FAILURE; }
static void CtrBattle_YesNoTouch(u8 *c) { if (sTap >= 0) { *c = sTap; sKeys = A_BUTTON; sTap = -9; } }
static void CtrMenu_Custom(u8 n, u8 c, const u8 *const *t) { (void)n; (void)c; (void)t; }
static bool8 CtrMenu_CustomTake(s8 *e) { if (sTap == -9) return FALSE; *e = sTap; sTap = -9; return TRUE; }
enum { CTR_CATCH_ASK, CTR_CATCH_WHICH, CTR_CATCH_MAIL, CTR_CATCH_HM, CTR_CATCH_SENT, CTR_CATCH_LEVEL };
static struct { u8 state, cursor, timer; } sCtrCatch;
''' + "\n".join(function(battle, f) for f in ("static bool8 CtrCatch_Offered(void)", "static void CtrCatch_Print(const u8 *text)",
    "static bool8 CtrCatch_NeededHm(u8 slot)", "static bool8 CtrCatch_Swap(void)")) + r'''
static void Start(void)
{
    memset(&sCtrCatch, 0, sizeof(sCtrCatch)); memset(gPlayerParty, 0, sizeof(gPlayerParty));
    for (int i = 0; i < PARTY_SIZE; i++) gPlayerParty[i].id = i + 1;
    sInPc = sFails = 0; gLeveledUpInBattle = 0x3F;
}
static int Key(int k) { sKeys = k; int r = CtrCatch_Swap(); sKeys = 0; return r; }
static int Tap(int t) { sTap = t; return Key(0); }
int main(void)
{
    int n;
    Start(); CHECK(!CtrCatch_Offered());                         /* off */
    sOn = 1; gPlayerParty[5].id = 0; CHECK(!CtrCatch_Offered()); /* room */
    gPlayerParty[5].id = 6; CHECK(CtrCatch_Offered());
    Start(); CHECK(!Key(0)); CHECK(Key(A_BUTTON) && !sInPc);     /* A at once is NO */
    Start(); CHECK(!Key(0)); CHECK(Key(B_BUTTON) && !sInPc);
    Start(); Key(0); CHECK(!Tap(0) && sCtrCatch.state == 2);
    CHECK(Tap(-1) && !sInPc);                                    /* CANCEL */
    Start(); Key(0); Key(DPAD_UP); CHECK(!Key(A_BUTTON));
    Key(DPAD_DOWN); Key(DPAD_RIGHT); CHECK(sCtrCatch.cursor == 3);
    Key(DPAD_DOWN); Key(DPAD_LEFT); CHECK(sCtrCatch.cursor == 4);
    Key(DPAD_DOWN); CHECK(sCtrCatch.cursor == 5);
    Key(DPAD_UP); CHECK(sCtrCatch.cursor == 3);
    gPlayerParty[3].mail = 1; CHECK(!Key(A_BUTTON) && sFails == 1 && !sInPc && sText == 102);
    gPlayerParty[2].move = MOVE_SURF; CHECK(!Tap(2) && sFails == 2 && !sInPc && sText == 103);
    /* The one that fought: noted before its place is the new one's. */
    gBattlerPartyIndexes[0] = 2;
    gPlayerParty[4].move = MOVE_SURF; CHECK(!Tap(2) && sInPc == 1 && sPc[0].id == 3 && !gPlayerParty[2].id);
    CHECK(gLeveledUpInBattle == 0x3B && CalculatePlayerPartyCount() == 2);
    CHECK(gBattleResults.playerMon1Species == 5 && gBattleResults.playerMon1Name[0] == 3);
    for (n = 0; n < 200 && !Key(0); n++) ;
    CHECK(n > 50 && n < 80);
    memset(&gBattleResults, 0, sizeof(gBattleResults));
    Start(); Key(0); Tap(0); CHECK(!Tap(1) && sInPc == 1 && gBattleResults.playerMon1Species == SPECIES_NONE);
    Start(); Key(0); Tap(0); sFull = 1; CHECK(Tap(0) && gPlayerParty[0].id == 1);
    return sBad != 0;
}
'''

RENAME = COMMON + r'''
enum { MON_DATA_IS_EGG };
struct Pokemon { int egg, traded; };
static int CtrParty_RenameHere(void) { return sOn; }
static int GetMonData(struct Pokemon *m, int f) { (void)f; return m->egg; }
static int IsTradedMon(struct Pokemon *m) { return m->traded; }
''' + function(party, "static bool8 CtrParty_CanRename(struct Pokemon *mon)") + r'''
int main(void)
{
    struct Pokemon own = {0, 0}, egg = {1, 0}, traded = {0, 1};
    CHECK(!CtrParty_CanRename(&own)); sOn = 1;
    CHECK(CtrParty_CanRename(&own) && !CtrParty_CanRename(&egg) && !CtrParty_CanRename(&traded));
    return sBad != 0;
}
'''
for name, text in (("item", ITEM), ("poison", POISON), ("catch", CATCH), ("rename", RENAME)):
    with tempfile.TemporaryDirectory() as tmp:
        c, exe = Path(tmp) / "t.c", Path(tmp) / "t.exe"
        c.write_text(text, encoding="utf-8")
        subprocess.run([os.environ.get("HOSTCC") or "gcc", "-std=gnu99", "-w", "-fsigned-char", "-iquote", str(args.tree / "include"),
                        str(c), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
print("later comforts: ok")
