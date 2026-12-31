#!/usr/bin/env python3
"""MOVE HELD ITEMS, KEEP FREED ITEM, PICKUP NOTICE, BERRY LIST, NO CHAT CALLS
and RELEARN MORE (patch 0125): their option rows, and the game code that does
them. Runs the patched sources of a prepared tree (--tree); no ROM or
devkitARM needed. The berry list's panel is bottom_map_test.py's."""
from pathlib import Path
import argparse
import json
import os
import re
import subprocess
import tempfile

HERE = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument("--tree", type=Path, default=HERE.parent)
args = parser.parse_args()

options = (HERE / "src/3ds_bottom_options.inc").read_text(encoding="utf-8")
extras = (HERE / "src/3ds_extras.c").read_text(encoding="utf-8")
helps = (HERE / "src/3ds_bottom_options_help.inc").read_text(encoding="utf-8")
limit = int(re.search(r"#define OPT_ROWS_MAX (\d+)", options)[1])
for key, group in (("move_item", "sRowsHeld"), ("release_item", "sRowsHeld"), ("pickup_notice", "sRowsHeld"),
                   ("berry_list", "sRowsHeld"), ("no_match_calls", "sRowsRules"), ("relearn_more", "sRowsMoves")):
    rows = re.search(r"%s\[\] = \{(.*?)\n\};" % group, options, re.S)[1]
    assert 'EXTRA_ROW("%s")' % key in rows and rows.count("_ROW(") <= limit, key
    assert extras.count('"%s", 2, 0, gCtrExtrasOffOn' % key) == 1, key
    assert '{"%s", 0, CTR_TEXT(' % key in helps, key
for groups in re.findall(r"sGroups\w+\[\] = \{(.*?)\n\};", options, re.S):
    assert groups.count("GROUP(") <= int(re.search(r"#define OPT_GROUPS_MAX (\d+)", options)[1])

read = lambda name: (args.tree / name).read_text(encoding="utf-8")
battle, storage, party = read("src/battle_script_commands.c"), read("src/pokemon_storage_system.c"), read("src/party_menu.c")
pokemon, calls = read("src/pokemon.c"), read("src/match_call.c")


def function(text, start):
    begin = text.index(start + "\n{")
    return text[begin:text.index("\n}\n", begin) + 3]


# Only the calls of the walk are stopped, not a script's.
assert 'CtrExtras_Get("no_match_calls")' in function(calls, "bool32 TryStartMatchCall(void)")
assert calls.count("no_match_calls") == 1

# The party is looked at before and after the items are given.
pickup = function(battle, "static void Cmd_pickup(void)")
assert pickup.index("CtrPickup_Before();") < pickup.index("Random()") < pickup.index("CtrPickup_After();")

# Each tree's route in the berry list is where the maps have it.
trees = {}
for line in read("include/constants/berry.h").splitlines():
    m = re.match(r"#define (BERRY_TREE_\w+)\s+(\d+)", line)
    if m:
        trees[m[1]] = int(m[2])
found = {}
for path in (args.tree / "data/maps").glob("*/map.json"):
    data = json.loads(path.read_text(encoding="utf-8"))
    for event in data.get("object_events") or []:
        if event.get("movement_type") == "MOVEMENT_TYPE_BERRY_TREE_GROWTH":
            tree = event["trainer_sight_or_berry_tree_id"]
            found[trees[tree] if tree in trees else int(tree)] = data["region_map_section"]
snapshot = (HERE / "src/3ds_bottom_snapshot.inc").read_text(encoding="utf-8")
table = [int(n) for n in re.findall(r"\d+", re.search(r"sBerryTreeRoute\[\] = \{(.*?)\};", snapshot, re.S)[1])]
assert found, "no maps in the tree"
assert {i: "MAPSEC_ROUTE_%d" % n for i, n in enumerate(table) if n} == found
assert len(table) <= int(re.search(r"#define BERRY_ROWS (\d+)", snapshot)[1])

COMMON = r'''
#include <stdio.h>
#include <string.h>
#define PLATFORM_3DS 1
#define TRUE 1
#define FALSE 0
#define EOS 0xFF
#define ARRAY_COUNT(a) (sizeof(a) / sizeof((a)[0]))
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned u32; typedef signed char s8; typedef short s16; typedef int s32;
typedef unsigned char bool8;
enum { SPECIES_NONE, PARTY_SIZE = 6, POKEMON_NAME_LENGTH = 10, ITEM_NAME_LENGTH = 14, MAX_MON_MOVES = 4, ITEM_NONE = 0 };
enum { MON_DATA_SPECIES_OR_EGG, MON_DATA_HELD_ITEM, MON_DATA_MAIL, MON_DATA_NICKNAME, MON_DATA_IS_EGG };
struct Pokemon { u16 species, item; u8 mail, egg; };
static struct Pokemon gPlayerParty[PARTY_SIZE];
static u32 MonData(struct Pokemon *m, int f, u8 *s)
{
    switch (f) { case MON_DATA_SPECIES_OR_EGG: return m->species; case MON_DATA_HELD_ITEM: return m->item; case MON_DATA_MAIL: return m->mail;
    case MON_DATA_IS_EGG: return m->egg; }
    s[0] = (u8)(m - gPlayerParty); s[1] = EOS; return 0;
}
#define PICK(a, b, c, d, ...) d
static u32 MonData2(struct Pokemon *m, int f) { return MonData(m, f, NULL); }
#define GetMonData(...) PICK(__VA_ARGS__, MonData, MonData2, )(__VA_ARGS__)
static void SetMonData(struct Pokemon *m, int f, const void *v) { if (f == MON_DATA_HELD_ITEM) m->item = *(const u16 *)v; else m->mail = *(const u8 *)v; }
static int sOn, sBad;
static int CtrExtras_Get(const char *k) { (void)k; return sOn; }
static u8 *StringCopy(u8 *d, const u8 *s) { while ((*d = *s) != EOS) d++, s++; return d; }
#define CHECK(x) do { if (!(x)) { ++sBad; printf("line %d: %s\n", __LINE__, #x); } } while (0)
'''

begin = battle.index("static u8 sCtrPickupEmpty;")
notice = (HERE / "src/3ds_pickup_notice.c").read_text(encoding="utf-8")
PICKUP = COMMON + r'''
#include <stddef.h>
enum { WINDOW_NONE = 0xFF, POKEMON_NAME_BUFFER_SIZE = 20, REG_OFFSET_BG0VOFS = 0 };
static struct { void (*callback2)(void); } gMain; static struct { int active; } gPaletteFade;
static void CB2_Overworld(void) {}
static int sLocked, sScript, sPopup = WINDOW_NONE, sScroll, sUp, sHides, sShown[8], sCount, sFail;
static bool8 ArePlayerFieldControlsLocked(void) { return sLocked; }
static bool8 ScriptContext_IsEnabled(void) { return sScript; }
static int GetMapNamePopUpWindowId(void) { return sPopup; }
static int GetGpuReg(int r) { (void)r; return sScroll; }
static bool8 CtrTag_IsUp(u8 w) { return w == 3 && sUp; }
static void CtrTag_Hide(u8 w) { if (CtrTag_IsUp(w)) { sUp = 0; ++sHides; } }
static u8 CtrTag_Show(const u8 *s, u8 l, u8 t) { CHECK(!sUp && l == 1 && t == 1); if (sFail) return WINDOW_NONE; sUp = 1; sShown[sCount++] = s[0] * 100 + s[1]; return 3; }
static void StringGet_Nickname(u8 *s) { (void)s; }
static void CopyItemName(u16 i, u8 *d) { d[0] = i; d[1] = EOS; }
void CtrPickup_Text(u8 *d, size_t z, const u8 *n, const u8 *i) { CHECK(z >= 64); d[0] = n[0]; d[1] = i[0]; }
''' + notice[notice.index("#define NOTICE_WAIT"):] + battle[begin:battle.index("\n#endif", begin)] + r'''
static void Frames(int n) { while (n--) CtrPickup_Field(); }
static void Battle(int a, int b)
{
    for (int i = 0; i < PARTY_SIZE; i++) gPlayerParty[i].item = 0;
    gPlayerParty[0].item = 9; CtrPickup_Before();
    gPlayerParty[1].item = a; gPlayerParty[4].item = b; CtrPickup_After();
    sCount = sHides = 0;
}
int main(void)
{
    for (int i = 0; i < 5; i++) gPlayerParty[i].species = 1;
    gMain.callback2 = CB2_Overworld;
    Battle(20, 21); Frames(999); CHECK(sCount == 0);                /* off */
    sOn = 1; Battle(20, 21);
    gMain.callback2 = NULL; Frames(300); CHECK(sCount == 0);        /* still in battle */
    gMain.callback2 = CB2_Overworld; gPaletteFade.active = 1; Frames(300); gPaletteFade.active = 0;
    sScript = sLocked = 1; Frames(300); CHECK(sCount == 0);         /* the trainer talks */
    sScript = sLocked = 0; Frames(15); CHECK(!sUp); Frames(1); CHECK(sUp && sShown[0] == 120);
    Frames(100); sLocked = 1; Frames(1); CHECK(!sUp); sLocked = 0;  /* a menu takes it away at once, and it comes back whole */
    Frames(16); CHECK(sUp && sCount == 2 && sShown[1] == 120); Frames(179); CHECK(sUp); Frames(1); CHECK(!sUp);
    Frames(16); CHECK(sUp && sShown[2] == 421); sPopup = 1; Frames(1); CHECK(!sUp); sPopup = WINDOW_NONE; sScroll = 40; Frames(99); CHECK(!sUp); sScroll = 0;
    Frames(999); CHECK(!sUp && sCount == 4 && sHides == 4);         /* told, and not again */
    Battle(22, 0); Frames(50); CHECK(sUp); gPlayerParty[1].item = 0; Frames(1); CHECK(!sUp); Frames(999); CHECK(sCount == 1);
    Battle(23, 0); Frames(50); sUp = 0; Frames(1); CHECK(sUp && sCount == 2);   /* the windows were reset */
    Frames(999); Battle(24, 0); sFail = 1; Frames(999); CHECK(!sUp); sFail = 0; Frames(999); CHECK(sCount == 0);
    Battle(0, 0); Frames(999); CHECK(sCount == 0);
    return sBad != 0;
}
'''

begin = storage.index("static void CtrRelease_KeepItem(void)")
RELEASE = COMMON + r'''
static struct { u16 displayMonItemId; u8 displayMonItemName[36]; } sSt, *sStorage = &sSt;
static u8 sCtrFreedItem[36]; static bool8 sCtrFreedToPC; static int sBag, sPC, sBagFull, sPCFull;
static bool8 ItemIsMail(u16 i) { return i == 50; }
static bool8 AddBagItem(u16 i, u16 n) { if (sBagFull) return FALSE; sBag += i * n; return TRUE; }
static bool8 AddPCItem(u16 i, u16 n) { if (sPCFull) return FALSE; sPC += i * n; return TRUE; }
''' + function(storage, "static void CtrRelease_KeepItem(void)") + r'''
int main(void)
{
    sSt.displayMonItemId = 7; sSt.displayMonItemName[0] = 1; sSt.displayMonItemName[1] = EOS;
    CtrRelease_KeepItem(); CHECK(!sBag && !sPC && sCtrFreedItem[0] == EOS);
    sOn = 1; CtrRelease_KeepItem(); CHECK(sBag == 7 && !sPC && sCtrFreedItem[0] == 1 && !sCtrFreedToPC);
    sBagFull = 1; CtrRelease_KeepItem(); CHECK(sBag == 7 && sPC == 7 && sCtrFreedItem[0] == 1 && sCtrFreedToPC);
    sPCFull = 1; CtrRelease_KeepItem(); CHECK(sPC == 7 && sCtrFreedItem[0] == EOS);
    sBagFull = sPCFull = 0; sSt.displayMonItemId = 50; CtrRelease_KeepItem(); CHECK(sBag == 7 && sCtrFreedItem[0] == EOS);
    sSt.displayMonItemId = 0; CtrRelease_KeepItem(); CHECK(sBag == 7 && sCtrFreedItem[0] == EOS);
    return sBad != 0;
}
'''

SWAP = COMMON + r'''
enum { SE_SELECT, SE_FAILURE };
static struct { s8 slotId, slotId2; } gPartyMenu; static struct { u8 windowId[3], actions[8], numActions; } sInt, *sPartyMenuInternal = &sInt;
static struct { int func; } gTasks[1]; static int sPartyMenuBoxes[6], sFinished, sSprites, sGave, sSwitched, sFail;
enum { Task_ReturnToChooseMonAfterText = 5 };
static void PlaySE(int s) { sFail += s == SE_FAILURE; }
static bool8 IsSelectedMonNotEgg(u8 *s) { if (gPlayerParty[*s].egg) { PlaySE(SE_FAILURE); return FALSE; } return TRUE; }
static void FinishTwoMonAction(u8 t) { (void)t; ++sFinished; gPartyMenu.slotId = gPartyMenu.slotId2; }
static void UpdatePartyMonHeldItemSprite(struct Pokemon *m, int *b) { CHECK(m - gPlayerParty == b - sPartyMenuBoxes); ++sSprites; }
static void PartyMenuRemoveWindow(u8 *w) { (void)w; }
static void DisplayGaveHeldItemMessage(struct Pokemon *m, u16 i, bool8 k, u8 u) { (void)k; (void)u; sGave = (m - gPlayerParty) * 100 + i; }
static void DisplaySwitchedHeldItemMessage(u16 a, u16 b, bool8 k) { (void)k; sSwitched = a * 100 + b; }
''' + function(party, "static void CtrParty_SwapItems(u8 taskId)") + r'''
/* The ITEM menu: the entry before CANCEL, for a mon that holds an item. */
enum { ACTIONS_NONE, ACTIONS_ITEM, ACTIONS_MAIL, CTR_MENU_MOVE_ITEM = 0xFD };
static const u8 sItemActions[] = {1, 2, 3}, *const sPartyMenuActions[] = {NULL, sItemActions, sItemActions}, sPartyMenuActionCounts[] = {0, 3, 3};
static int gPlayerPartyCount = 2;
static void SetPartyMonFieldSelectionActions(struct Pokemon *m, u8 s) { (void)m; (void)s; }
''' + function(party, "static void SetPartyMonSelectionActions(struct Pokemon *mons, u8 slotId, u8 action)") + r'''
static void Move(int from, int to) { sFinished = sSprites = sGave = sSwitched = sFail = gTasks[0].func = 0; gPartyMenu.slotId = from; gPartyMenu.slotId2 = to; CtrParty_SwapItems(0); }
int main(void)
{
    for (int i = 0; i < 6; i++) gPlayerParty[i].mail = 0xFF;
    gPlayerParty[0].item = 9; gPlayerParty[2].item = 8; gPlayerParty[3].item = 50; gPlayerParty[3].mail = 2; gPlayerParty[4].egg = 1;
    SetPartyMonSelectionActions(gPlayerParty, 0, ACTIONS_ITEM); CHECK(sInt.numActions == 3 && sInt.actions[2] == 3);
    sOn = 1; SetPartyMonSelectionActions(gPlayerParty, 0, ACTIONS_ITEM);
    CHECK(sInt.numActions == 4 && sInt.actions[1] == 2 && sInt.actions[2] == CTR_MENU_MOVE_ITEM && sInt.actions[3] == 3);
    SetPartyMonSelectionActions(gPlayerParty, 1, ACTIONS_ITEM); CHECK(sInt.numActions == 3);
    SetPartyMonSelectionActions(gPlayerParty, 0, ACTIONS_MAIL); CHECK(sInt.numActions == 3);
    gPlayerPartyCount = 1; SetPartyMonSelectionActions(gPlayerParty, 0, ACTIONS_ITEM); CHECK(sInt.numActions == 3);
    Move(0, 1); CHECK(!gPlayerParty[0].item && gPlayerParty[1].item == 9 && sGave == 109 && sSprites == 2 && gTasks[0].func == 5);
    Move(1, 2); CHECK(gPlayerParty[1].item == 8 && gPlayerParty[2].item == 9 && sSwitched == 908);
    Move(2, 3); CHECK(gPlayerParty[2].item == 50 && gPlayerParty[2].mail == 2 && gPlayerParty[3].item == 9 && gPlayerParty[3].mail == 0xFF);
    Move(3, 4); CHECK(gPlayerParty[3].item == 9 && !gPlayerParty[4].item && sFail == 1 && !sFinished);
    Move(3, 3); CHECK(gPlayerParty[3].item == 9 && sFinished == 1 && !sSprites);
    return sBad != 0;
}
'''

begin = pokemon.index("static u8 CtrRelearn_Add(")
RELEARN = COMMON + r'''
enum { NUM_SPECIES = 8, EVOS_PER_MON = 2, MAX_LEVEL_UP_MOVES = 20, MAX_RELEARNABLE_MOVES = 60 };
#define LEVEL_UP_MOVE_ID 0x01FF
#define LEVEL_UP_MOVE_LV 0xFE00
#define LEVEL_UP_END 0xFFFF
#define M(l, m) ((l) << 9 | (m))
static const u16 none[] = {LEVEL_UP_END}, one[] = {M(1, 10), M(7, 11), M(30, 12), LEVEL_UP_END}, two[] = {M(1, 10), M(20, 13), M(25, 14), LEVEL_UP_END},
    three[] = {M(1, 10), M(36, 15), LEVEL_UP_END};
static const u16 *const gLevelUpLearnsets[NUM_SPECIES] = {none, one, two, three, none, none, none, none};
static const struct { u16 method, param, targetSpecies; } gEvolutionTable[NUM_SPECIES][EVOS_PER_MON] = {{{0, 0, 1}}, {{0, 0, 0}, {4, 16, 2}}, {{4, 32, 3}}};
static u8 CtrTutor_TaughtMoves(u16 s, u16 *m) { m[0] = 14; m[1] = 20 + s; return 2; }
''' + pokemon[begin:pokemon.index("\n#endif", begin)] + r'''
int main(void)
{
    u16 known[4] = {11, 15, 0, 0}, moves[MAX_RELEARNABLE_MOVES] = {10};
    u8 n = CtrRelearn_More(3, 26, known, moves, 1);
    CHECK(n == 4 && moves[0] == 10 && moves[1] == 13 && moves[2] == 14 && moves[3] == 23);
    n = CtrRelearn_More(3, 30, known, moves, 1); CHECK(n == 5 && moves[3] == 12);
    n = CtrRelearn_More(1, 100, known, moves, 0); CHECK(n == 2 && moves[0] == 14 && moves[1] == 21);
    for (int i = 0; i < 60; i++) moves[i] = 100 + i;
    CHECK(CtrRelearn_More(3, 100, known, moves, 60) == 60);
    return sBad != 0;
}
'''

# The list the relearner is given has room for as many, and CANCEL.
assert "#define MAX_RELEARNER_MOVES (MAX_RELEARNABLE_MOVES + 1)" in read("src/move_relearner.c")
assert "u16 moves[MAX_RELEARNABLE_MOVES];" in function(pokemon, "u8 GetNumberOfRelearnableMoves(struct Pokemon *mon)")
for name in ("u8 GetNumberOfRelearnableMoves(struct Pokemon *mon)", "u8 GetMoveRelearnerMoves(struct Pokemon *mon, u16 *moves)"):
    assert "CtrRelearn_More(species, level, learnedMoves, moves, numMoves)" in function(pokemon, name)

with tempfile.TemporaryDirectory() as temporary:
    for name, source in (("pickup", PICKUP), ("release", RELEASE), ("swap", SWAP), ("relearn", RELEARN)):
        path = Path(temporary) / (name + ".c")
        path.write_text(source, encoding="utf-8")
        exe = path.with_suffix(".exe")
        subprocess.run([os.environ.get("HOSTCC") or "gcc", "-std=gnu11", "-Wall", "-Wno-unused-function", "-Werror=implicit-function-declaration", "-O1",
                        str(path), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
print("held items: options, pickup notice, item kept on release, items moved in the party, more to relearn, berry trees' routes ok")
