#!/usr/bin/env python3
"""The bottom screen's MOVE EFFECT, STAT CHANGES and WEATHER, TURNS (3ds_bottom_battleinfo.inc).

Compiles the production functions against the tree's own headers, type chart,
moves and species, and checks known match-ups. No ROM or devkitARM needed.
"""
from pathlib import Path
import argparse
import os
import re
import subprocess
import tempfile

HERE = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument("--tree", type=Path, default=HERE.parent)
tree = parser.parse_args().tree.resolve()

# Registered default off, once, under WORLD, in groups the panel shows whole
# (OPT_ROWS_MAX), with their help.
options = (HERE / "src/3ds_bottom_options.inc").read_text(encoding="utf-8")
groups = {name: re.search(rf"{name}\[\] = \{{(.*?)\n\}};", options, re.S)[1] for name in ("sRowsHelpers", "sRowsMoves")}
assert all(rows.count("_ROW(") <= int(re.search(r"OPT_ROWS_MAX (\d+)", options)[1]) for rows in groups.values())
extras = (HERE / "src/3ds_extras.c").read_text(encoding="utf-8")
helps = (HERE / "src/3ds_bottom_options_help.inc").read_text(encoding="utf-8")
for key, group in (("move_effect", "sRowsMoves"), ("stat_changes", "sRowsHelpers"), ("battle_turns", "sRowsHelpers")):
    assert options.count(f'EXTRA_ROW("{key}")') == 1 and f'EXTRA_ROW("{key}")' in groups[group]
    assert re.search(rf'"{key}", 2, 0, gCtrExtrasOffOn', extras)
    assert f'{{"{key}", 0, CTR_TEXT(' in helps

chart = re.search(r"const u8 gTypeEffectiveness\[\d*\] =\s*\{.*?\n\};",
                  (tree / "src/battle_main.c").read_text(encoding="utf-8"), re.S)[0]
ui = (HERE / "src/3ds_bottom_ui.c").read_text(encoding="utf-8")
views = ui[ui.index("/* A battler the target choice shows"):ui.index("} TurnsView;") + len("} TurnsView;")]

fixture = r'''
#include <stdio.h>
#include <string.h>
#include "global.h"
#include "battle.h"
#include "battle_controllers.h"
#include "battle_main.h"
#include "battle_util.h"
#include "event_data.h"
#include "main.h"
#include "pokedex.h"
#include "pokemon.h"
#include "constants/abilities.h"
#include "constants/battle_move_effects.h"
#include "constants/characters.h"
#include "constants/items.h"
#include "constants/moves.h"
''' + chart + r'''
#include "src/data/battle_moves.h"
#include "src/data/pokemon/species_info.h"
''' + views + r'''
typedef struct {
    bool8 safari;
    struct ChooseMoveStruct moves4;
    u8 moveEffect[MAX_MON_MOVES][2];
    bool8 twoFoes, effectRoom;
    StageLine stages[STAGE_LINES];
    TurnsView turns;
    TargetView targets[MAX_BATTLERS_COUNT];
} ViewState;
static const u8 sTargetPlatePos[4] = {B_POSITION_OPPONENT_LEFT, B_POSITION_OPPONENT_RIGHT, B_POSITION_PLAYER_LEFT, B_POSITION_PLAYER_RIGHT};
struct BattlePokemon gBattleMons[MAX_BATTLERS_COUNT];
struct BattleResources *gBattleResources;
u8 gBattlersCount = 2, gAbsentBattlerFlags, gMoveSelectionCursor[MAX_BATTLERS_COUNT];
u16 gBattleWeather;
u32 gBattleTypeFlags;
struct SideTimer gSideTimers[NUM_BATTLE_SIDES];
struct WishFutureKnock gWishFutureKnock;
static int sCaught, sOption = 1;
struct Main gMain;
static struct SaveBlock2 sSave;
struct SaveBlock2 *gSaveBlock2Ptr = &sSave;
static bool8 MakeTallPlates(void) { return TRUE; }
int CtrExtras_Get(const char *key) { (void)key; return sOption; }
u16 SpeciesToNationalPokedexNum(u16 s) { return s; }
s8 GetSetPokedexFlag(u16 n, u8 c) { (void)n; (void)c; return sCaught; }
u8 GetBattlerSide(u8 b) { return b & 1; }
u8 GetBattlerAtPosition(u8 p) { return p; }
#include "3ds_bottom_battleinfo.inc"

static int sBad;
#define CHECK(what, want) do { int got = (what); if (got != (want)) { ++sBad; printf("line %d: %d, not %d: %s\n", __LINE__, got, want, #what); } } while (0)
static void Foe(u8 b, u16 species, int slot)
{
    struct BattlePokemon *m = &gBattleMons[b];
    memset(m, 0, sizeof(*m));
    m->species = species; m->hp = 10;
    m->types[0] = gSpeciesInfo[species].types[0]; m->types[1] = gSpeciesInfo[species].types[1];
    m->ability = gSpeciesInfo[species].abilities[slot];
    for (int i = 0; i < NUM_BATTLE_STATS; ++i) m->statStages[i] = DEFAULT_STAT_STAGE;
}
static int On(u16 species, u16 move) { Foe(1, species, 0); return MoveEffectTold(move, 0, 1); }
int main(void)
{
    static ViewState s;
    static struct BattleHistory history;
    static struct BattleResources resources;
    Foe(0, SPECIES_MUDKIP, 0);
    memset(sSave.pokedex.seen, 0xFF, sizeof(sSave.pokedex.seen)); NoteSeenSpecies(); gMain.inBattle = TRUE;
    CHECK(On(SPECIES_GYARADOS, MOVE_THUNDERBOLT), EFF_QUAD);
    CHECK(On(SPECIES_GEODUDE, MOVE_WATER_GUN), EFF_QUAD);
    CHECK(On(SPECIES_TORCHIC, MOVE_WATER_GUN), EFF_DOUBLE);
    CHECK(On(SPECIES_ZIGZAGOON, MOVE_TACKLE), EFF_ONE);
    CHECK(On(SPECIES_ARON, MOVE_TACKLE), EFF_QUARTER);
    CHECK(On(SPECIES_TREECKO, MOVE_WATER_GUN), EFF_HALF);
    CHECK(On(SPECIES_SWABLU, MOVE_FURY_CUTTER), EFF_HALF);      /* one type twice counts once */
    CHECK(On(SPECIES_DUSKULL, MOVE_TACKLE), EFF_IMMUNE);
    CHECK(On(SPECIES_DUSKULL, MOVE_GROWL), EFF_NONE);
    CHECK(On(SPECIES_DUSKULL, MOVE_STRUGGLE), EFF_NONE);
    CHECK(On(SPECIES_DUSKULL, MOVE_SEISMIC_TOSS), EFF_IMMUNE);
    CHECK(On(SPECIES_ARON, MOVE_SEISMIC_TOSS), EFF_NONE);
    CHECK(On(SPECIES_ZIGZAGOON, MOVE_DRAGON_RAGE), EFF_NONE);
    CHECK(On(SPECIES_WINGULL, MOVE_FISSURE), EFF_IMMUNE);
    CHECK(On(SPECIES_GRUMPIG, MOVE_FUTURE_SIGHT), EFF_NONE);
    Foe(1, SPECIES_DUSKULL, 0); gBattleMons[1].status2 = STATUS2_FORESIGHT;
    CHECK(MoveEffectTold(MOVE_TACKLE, 0, 1), EFF_ONE);
    CHECK(MoveEffectTold(MOVE_BITE, 0, 1), EFF_DOUBLE);
    /* Abilities: certain, one of two, then shown. */
    CHECK(On(SPECIES_GASTLY, MOVE_EARTHQUAKE), EFF_IMMUNE);
    CHECK(On(SPECIES_SHEDINJA, MOVE_WATER_GUN), EFF_IMMUNE);
    CHECK(On(SPECIES_SHEDINJA, MOVE_EMBER), EFF_DOUBLE);
    CHECK(On(SPECIES_LANTURN, MOVE_THUNDERBOLT), EFF_ONE);
    gBattleResources = &resources; resources.battleHistory = &history;
    history.abilities[1] = ABILITY_VOLT_ABSORB;
    CHECK(MoveEffectTold(MOVE_THUNDERBOLT, 0, 1), EFF_IMMUNE);
    history.abilities[1] = 0;
    /* Hidden Power: all 31 is DARK, all 30 FIGHTING. Weather Ball in rain. */
    gBattleMons[0].hpIV = gBattleMons[0].attackIV = gBattleMons[0].defenseIV = gBattleMons[0].speedIV = 31;
    gBattleMons[0].spAttackIV = gBattleMons[0].spDefenseIV = 31;
    CHECK(MoveTypeNow(MOVE_HIDDEN_POWER, 0), TYPE_DARK);
    gBattleMons[0].hpIV = gBattleMons[0].attackIV = gBattleMons[0].defenseIV = gBattleMons[0].speedIV = 30;
    gBattleMons[0].spAttackIV = gBattleMons[0].spDefenseIV = 30;
    CHECK(MoveTypeNow(MOVE_HIDDEN_POWER, 0), TYPE_FIGHTING);
    CHECK(On(SPECIES_TORCHIC, MOVE_WEATHER_BALL), EFF_ONE);
    gBattleWeather = B_WEATHER_RAIN;
    CHECK(On(SPECIES_TORCHIC, MOVE_WEATHER_BALL), EFF_DOUBLE);
    Foe(1, SPECIES_RAYQUAZA, 0);
    CHECK(MoveTypeNow(MOVE_WEATHER_BALL, 0), TYPE_NORMAL);
    gBattleWeather = 0;
    /* A species met for the first time is told from the next battle on. */
    memset(sSave.pokedex.seen, 0, sizeof(sSave.pokedex.seen)); gMain.inBattle = FALSE; NoteSeenSpecies();
    gMain.inBattle = TRUE; sSave.pokedex.seen[(SPECIES_TORCHIC - 1) / 8] |= 1 << ((SPECIES_TORCHIC - 1) % 8); NoteSeenSpecies();
    CHECK(On(SPECIES_TORCHIC, MOVE_WATER_GUN), EFF_NONE);
    sCaught = 1; CHECK(On(SPECIES_TORCHIC, MOVE_WATER_GUN), EFF_DOUBLE); sCaught = 0;
    gMain.inBattle = FALSE; NoteSeenSpecies(); gMain.inBattle = TRUE;
    CHECK(On(SPECIES_TORCHIC, MOVE_WATER_GUN), EFF_DOUBLE);
    CHECK(On(SPECIES_TREECKO, MOVE_WATER_GUN), EFF_NONE);
    /* One foe: the first place. */
    Foe(1, SPECIES_TORCHIC, 0); s.moves4.moves[0] = MOVE_WATER_GUN; SnapshotMoveEffects(&s, 0);
    CHECK(s.moveEffect[0][0], EFF_DOUBLE); CHECK(s.twoFoes, 0);
    memset(sSave.pokedex.seen, 0xFF, sizeof(sSave.pokedex.seen)); gMain.inBattle = FALSE; NoteSeenSpecies(); gMain.inBattle = TRUE;
    /* The menu: two foes told apart; one down, the other's. */
    gBattlersCount = 4;
    Foe(1, SPECIES_TORCHIC, 0); Foe(2, SPECIES_ZIGZAGOON, 0); Foe(3, SPECIES_TREECKO, 0);
    s.moves4.moves[0] = MOVE_WATER_GUN; s.moves4.moves[1] = MOVE_TACKLE;
    SnapshotMoveEffects(&s, 0);
    /* Battler 1, the game's OPPONENT_LEFT, stands at the right of the screen. */
    CHECK(s.twoFoes, 1); CHECK(s.moveEffect[0][0], EFF_HALF); CHECK(s.moveEffect[0][1], EFF_DOUBLE);
    CHECK(s.moveEffect[1][0], EFF_ONE); CHECK(s.moveEffect[1][1], EFF_ONE); CHECK(s.moveEffect[2][0], EFF_NONE);
    gBattleMons[3].hp = 0; SnapshotMoveEffects(&s, 0); CHECK(s.twoFoes, 0); CHECK(s.moveEffect[0][0], EFF_DOUBLE);
    gBattleMons[3].hp = 10; gBattleMons[1].hp = 0; SnapshotMoveEffects(&s, 0); CHECK(s.twoFoes, 0); CHECK(s.moveEffect[0][0], EFF_HALF);
    gBattleMons[1].hp = 10;
    gBattleMons[3].hp = 10;
    gBattleMons[0].moves[1] = MOVE_WATER_GUN; gMoveSelectionCursor[0] = 1;
    for (int i = 0; i < 4; ++i) s.targets[i].species = 1, s.targets[i].live = 1;
    SnapshotTargetEffects(&s, 0);
    CHECK(s.targets[0].effect, EFF_DOUBLE); CHECK(s.targets[1].effect, EFF_HALF);
    CHECK(s.targets[2].effect, EFF_NONE); CHECK(s.targets[3].effect, EFF_NONE);
    /* The stages: only the right foe's, on the first line; and the chooser's. */
    gBattleMons[3].statStages[STAT_SPEED] = 5; gBattleMons[2].statStages[STAT_ATK] = 12;
    memset(gBattleMons[3].nickname, 0xBB, POKEMON_NAME_LENGTH + 1);
    SnapshotStages(&s, 2);
    CHECK(s.stages[0].shown, 1); CHECK(s.stages[0].stage[4], -1); CHECK(s.stages[1].shown, 0);
    CHECK(s.stages[0].nick[POKEMON_NAME_LENGTH], EOS);
    CHECK(s.stages[STAGE_OWN].shown, 1); CHECK(s.stages[STAGE_OWN].stage[0], 6);
    memset(&s, 0, sizeof(s)); sOption = 0; s.moves4.moves[0] = MOVE_WATER_GUN;
    SnapshotStages(&s, 2); SnapshotMoveEffects(&s, 0);
    CHECK(s.stages[0].shown, 0); CHECK(s.moveEffect[0][0], EFF_NONE); CHECK(s.effectRoom, 0);
    /* None in a link battle. */
    sOption = 1; gBattleTypeFlags = BATTLE_TYPE_LINK;
    SnapshotStages(&s, 2); SnapshotMoveEffects(&s, 0); CHECK(s.stages[0].shown, 0); CHECK(s.moveEffect[0][0], EFF_NONE); CHECK(s.effectRoom, 0);
    for (int i = 0; i < 4; ++i) s.targets[i].species = 1, s.targets[i].live = 1, s.targets[i].effect = EFF_NONE;
    SnapshotTargetEffects(&s, 0); CHECK(s.targets[0].effect, EFF_NONE); CHECK(s.targets[1].effect, EFF_NONE);
    gBattleTypeFlags = 0; SnapshotTargetEffects(&s, 0); CHECK(s.targets[1].effect != EFF_NONE, 1); CHECK(s.effectRoom, 1);
    /* The weather and the sides: counted, lasting, one of each side; none in
     * a link battle nor with the option off. */
    sOption = 1; gBattleWeather = B_WEATHER_RAIN_TEMPORARY; gWishFutureKnock.weatherDuration = 4;
    gSideTimers[B_SIDE_OPPONENT].reflectTimer = 5; gSideTimers[B_SIDE_PLAYER].spikesAmount = 2; gSideTimers[B_SIDE_PLAYER].mistTimer = 1;
    SnapshotTurns(&s);
    CHECK(s.turns.sky, SKY_RAIN); CHECK(s.turns.skyTurns, 4);
    CHECK(s.turns.side[B_SIDE_OPPONENT][SIDE_REFLECT], 5); CHECK(s.turns.side[B_SIDE_PLAYER][SIDE_REFLECT], 0);
    CHECK(s.turns.side[B_SIDE_PLAYER][SIDE_SPIKES], 2); CHECK(s.turns.side[B_SIDE_PLAYER][SIDE_MIST], 1);
    memset(&s, 0, sizeof(s)); gBattleWeather = B_WEATHER_SUN; SnapshotTurns(&s);
    CHECK(s.turns.sky, SKY_SUN); CHECK(s.turns.skyTurns, 0);
    memset(&s, 0, sizeof(s)); gBattleWeather = B_WEATHER_HAIL; SnapshotTurns(&s);
    CHECK(s.turns.sky, SKY_HAIL); CHECK(s.turns.skyTurns, 4);
    memset(&s, 0, sizeof(s)); gBattleTypeFlags = BATTLE_TYPE_LINK; SnapshotTurns(&s); CHECK(s.turns.sky, SKY_NONE);
    gBattleTypeFlags = 0; sOption = 0; SnapshotTurns(&s); CHECK(s.turns.sky, SKY_NONE); CHECK(s.turns.side[1][0], 0);
    if (!sBad) puts("battle info: ok");
    return sBad != 0;
}
'''
with tempfile.TemporaryDirectory() as tmp:
    c, exe = Path(tmp) / "t.c", Path(tmp) / "t.exe"
    c.write_text(fixture, encoding="utf-8")
    subprocess.run([os.environ.get("HOSTCC") or "gcc", "-std=gnu99", "-w", "-DPORTABLE", "-DPLATFORM_3DS", "-DMODERN=1",
                    "-DUBFIX", "-D__INTELLISENSE__", "-fsigned-char", "-I", str(HERE / "src"), "-iquote", str(HERE / "include"),
                    "-iquote", str(tree / "include"), "-iquote", str(tree), str(c), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
