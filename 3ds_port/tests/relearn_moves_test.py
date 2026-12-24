#!/usr/bin/env python3
"""RELEARN MOVES and FORGET HMS (patch 0113): the party menu's own action list
and dispatch, with and without the option, and the HM checks. Runs the patched
sources of a prepared tree (--tree); no ROM or devkitARM needed."""
from pathlib import Path
import argparse
import os
import re
import subprocess
import tempfile

HERE = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument("--tree", type=Path, default=HERE.parent)
parser.add_argument("--src", type=Path, help="patched sources, if not the tree's src/")
args = parser.parse_args()
src = args.src or args.tree / "src"

options = (HERE / "src/3ds_bottom_options.inc").read_text(encoding="utf-8")
extras = (HERE / "src/3ds_extras.c").read_text(encoding="utf-8")
helps = (HERE / "src/3ds_bottom_options_help.inc").read_text(encoding="utf-8")
for key in ("relearn_moves", "forget_hms"):
    assert options.count('EXTRA_ROW("%s")' % key) == 1
    assert '"%s", 2, 0, gCtrExtrasOffOn' % key in extras
    assert '{"%s", 0, CTR_TEXT(' % key in helps

party = (src / "party_menu.c").read_text(encoding="utf-8")
pokemon = (src / "pokemon.c").read_text(encoding="utf-8")
relearner = (src / "move_relearner.c").read_text(encoding="utf-8")


def function(text, start):
    begin = text.index(start + "\n{")
    return text[begin:text.index("\n}\n", begin) + 3]


# Every read of an action's entry goes through the two that know RELEARN.
assert party.count("sCursorOptions[") == 4
house = function(relearner, "void TeachMoveRelearnerMove(void)")
assert "sCtrReturnTo = NULL;" in house

fixture = r'''
#include <stdio.h>
#include <string.h>
#define PLATFORM_3DS 1
#define TRUE 1
#define FALSE 0
#define ARRAY_COUNT(a) (sizeof(a) / sizeof((a)[0]))
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned char bool8; typedef unsigned bool32;
typedef void (*MainCallback)(void);
enum { MENU_SUMMARY, MENU_SWITCH, MENU_CANCEL1, MENU_ITEM, MENU_MAIL, MENU_FIELD_MOVES = 19 };
enum { MON_DATA_SPECIES, MON_DATA_HELD_ITEM, MON_DATA_MOVE1 = 13 };
enum { SPECIES_NONE, MAX_MON_MOVES = 4, FIELD_MOVES_COUNT = 99, SE_SELECT = 5, KEEP_PARTY_LAYOUT = 1,
       PARTY_MSG_DO_WHAT_WITH_MON = 2, NUM_HIDDEN_MACHINES = 2, NUM_TECHNICAL_MACHINES = 1, HM_MOVES_END = 0xFFFF };
#define CTR_MENU_RELEARN 0xFF
#define CTR_MENU_RENAME 0xFE
#define CTR_MENU_MOVE_ITEM 0xFD
struct Pokemon { int species; int moves[4]; int forgotten; };
static struct { u8 actions[8]; u8 numActions; MainCallback exitCallback; } sInternal, *sPartyMenuInternal = &sInternal;
static struct { u8 menuType, action, slotId; MainCallback exitCallback; } gPartyMenu;
static struct { int bufferTransferDisabled; } gPaletteFade;
static const u16 sFieldMoves[] = {1, 2, 3, 4, 5, FIELD_MOVES_COUNT};
static const u16 sTMHMMoves[] = {50, 1, 2}, sHMMoves[] = {1, 2, HM_MOVES_END};
static int sRelearn, sForget, sPike, sWindow, sRan, sClosed, sInit, sSlot;
static MainCallback sBack;
static int CtrExtras_Get(const char *k) { return strcmp(k, "forget_hms") == 0 ? sForget : -1; }
static bool8 CtrMoves_RelearnHere(void) { return sRelearn; }
static bool8 CtrMoves_RelearnToField(void) { return sWindow; }
static const u8 *CtrMoves_RelearnLabel(void) { return (const u8 *)"RELEARN"; }
static void CtrRelearner_Open(u8 slot, MainCallback back) { sSlot = slot; sBack = back; }
static int sRename, sRenamed;
static bool8 CtrParty_CanRename(struct Pokemon *m) { (void)m; return sRename; }
static const u8 *CtrParty_RenameLabel(void) { return (const u8 *)"NAME"; }
static int sMoved;
static const u8 *CtrParty_MoveItemLabel(void) { return (const u8 *)"MOVE"; }
static void CtrParty_MoveItem(u8 t) { sMoved = t; }
static void CB2_CtrOpenRename(void) { ++sRenamed; }
static int GetNumberOfRelearnableMoves(struct Pokemon *m) { return m->forgotten; }
static int GetMonData(struct Pokemon *m, int f) { return f == MON_DATA_SPECIES ? m->species : f >= MON_DATA_MOVE1 ? m->moves[f - MON_DATA_MOVE1] : 0; }
static int InBattlePike(void) { return sPike; }
static int ItemIsMail(int i) { return i; }
static void PlaySE(int s) { (void)s; }
static void Task_ClosePartyMenu(u8 t) { (void)t; ++sClosed; }
static void Task_TryCreateSelectionWindow(u8 t) { (void)t; }
#define InitPartyMenu(...) (++sInit)
static void AppendToList(u8 *l, u8 *n, u8 v) { if (*n >= 8) printf("overflow\n"); l[(*n)++] = v; }
static void Ran(u8 t) { sRan = t; }
static const struct { const u8 *text; void (*func)(u8); } sCursorOptions[] = {[0 ... 30] = {(const u8 *)"X", Ran}};
static void Field(void) {}
''' + "\n".join(function(party, name) for name in (
    "static const u8 *CtrParty_ActionText(u8 action)",
    "static void CB2_CtrReturnFromRelearner(void)",
    "static void CB2_CtrOpenRelearner(void)",
    "static void CtrParty_RunAction(u8 action, u8 taskId)",
    "static void SetPartyMonFieldSelectionActions(struct Pokemon *mons, u8 slotId)",
    "bool8 IsMoveHm(u16 move)")) + function(pokemon, "bool32 IsHMMove2(u16 move)") + r'''
static int sBad;
#define CHECK(x) do { if (!(x)) { ++sBad; printf("line %d: %s\n", __LINE__, #x); } } while (0)
static int Has(void) { for (int i = 0; i < sInternal.numActions; ++i) if (sInternal.actions[i] == CTR_MENU_RELEARN) return i; return -1; }
int main(void)
{
    struct Pokemon mons[2] = {{7, {60, 61, 62, 63}, 3}, {8, {1, 60, 0, 0}, 0}};
    SetPartyMonFieldSelectionActions(mons, 0); CHECK(Has() < 0 && sInternal.numActions == 4);
    sRelearn = 1;
    SetPartyMonFieldSelectionActions(mons, 0);
    CHECK(Has() == 3 && sInternal.numActions == 5 && sInternal.actions[4] == MENU_CANCEL1);
    SetPartyMonFieldSelectionActions(mons, 1); CHECK(Has() < 0);      /* nothing forgotten */
    mons[0].moves[0] = 1; mons[0].moves[1] = 2; mons[0].moves[2] = 3;
    SetPartyMonFieldSelectionActions(mons, 0); CHECK(Has() == 6 && sInternal.numActions == 8);
    mons[0].moves[3] = 4;                                             /* four field moves: full */
    SetPartyMonFieldSelectionActions(mons, 0); CHECK(Has() < 0 && sInternal.numActions == 8 && sInternal.actions[7] == MENU_CANCEL1);
    /* RENAME (patch 0114) after it, where there is still room before CANCEL. */
    sRename = 1; mons[0].moves[2] = mons[0].moves[3] = 60;
    SetPartyMonFieldSelectionActions(mons, 0);
    CHECK(sInternal.numActions == 8 && sInternal.actions[5] == CTR_MENU_RELEARN && sInternal.actions[6] == CTR_MENU_RENAME
          && sInternal.actions[7] == MENU_CANCEL1);
    mons[0].moves[2] = 3; SetPartyMonFieldSelectionActions(mons, 0);
    CHECK(sInternal.numActions == 8 && sInternal.actions[6] == CTR_MENU_RELEARN && sInternal.actions[7] == MENU_CANCEL1);
    CHECK(!strcmp((const char *)CtrParty_ActionText(CTR_MENU_RENAME), "NAME"));
    CtrParty_RunAction(CTR_MENU_RENAME, 2); sInternal.exitCallback(); CHECK(sRenamed == 1); sClosed = 0;
    CHECK(!strcmp((const char *)CtrParty_ActionText(CTR_MENU_RELEARN), "RELEARN") && *CtrParty_ActionText(0) == 'X');
    /* MOVE HELD ITEMS (patch 0118) stays in the menu. */
    CHECK(!strcmp((const char *)CtrParty_ActionText(CTR_MENU_MOVE_ITEM), "MOVE"));
    CtrParty_RunAction(CTR_MENU_MOVE_ITEM, 3); CHECK(sMoved == 3 && !sClosed);
    CtrParty_RunAction(MENU_SUMMARY, 9); CHECK(sRan == 9 && !sClosed);
    gPartyMenu.slotId = 4; gPartyMenu.exitCallback = Field;
    CtrParty_RunAction(CTR_MENU_RELEARN, 2); CHECK(sClosed == 1 && sInternal.exitCallback);
    sInternal.exitCallback(); CHECK(sSlot == 4 && sBack == CB2_CtrReturnFromRelearner);
    sBack(); CHECK(sInit == 1);
    sWindow = 1; sInternal.exitCallback(); CHECK(sBack == Field);
    CHECK(IsMoveHm(1) && IsHMMove2(2) && !IsMoveHm(60) && !IsHMMove2(60));
    sForget = 1; CHECK(!IsMoveHm(1) && !IsHMMove2(2));
    if (!sBad) puts("relearn moves: ok");
    return sBad != 0;
}
'''
with tempfile.TemporaryDirectory() as tmp:
    c, exe = Path(tmp) / "t.c", Path(tmp) / "t.exe"
    c.write_text(fixture, encoding="utf-8")
    subprocess.run([os.environ.get("HOSTCC") or "gcc", "-std=gnu99", "-w", str(c), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
