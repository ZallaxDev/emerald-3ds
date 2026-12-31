"""Host regression test for the actual staged battle and AI hooks (#367)."""
import argparse
from pathlib import Path
import subprocess
import tempfile

from voxel_runtime_test import function, ROOT


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--tree", type=Path, required=True)
    parser.add_argument("--cc", default="cc")
    args = parser.parse_args()
    battle = (args.tree / "src/battle_script_commands.c").read_text()
    ai = (args.tree / "src/battle_ai_script_commands.c").read_text()
    source = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "3ds_status_immunity.h"
#include "constants/battle_string_ids.h"
#include "constants/battle_script_commands.h"

#define PLATFORM_3DS
typedef uint8_t bool8;
#define TRUE 1
#define FALSE 0
static int setting;
int CtrExtras_Get(const char *key)
{
    assert(strcmp(key, CTR_STATUS_IMMUNITY_KEY) == 0);
    return setting;
}
static uint32_t gBattleTypeFlags, gHitMarker, gMoveResultFlags;
static unsigned gEffectBattler, gBattlerTarget, gLastUsedAbility;
static unsigned recordedBattler, recordedAbility;
static struct { unsigned types[2], ability; } gBattleMons[4];
static unsigned gBattleCommunication[8];
static const uint8_t instructions[8], BattleScript_PRLZPrevention[1], aiBranch[1];
static const uint8_t *gBattlescriptCurrInstr, *gAIScriptPtr, *pushed;
static struct { unsigned funcResult; } thinking;
#define AI_THINKING_STRUCT (&thinking)
#define T1_READ_PTR(p) ((void)(p), aiBranch)
static void RecordAbilityBattle(unsigned battler, unsigned ability)
{
    recordedBattler = battler;
    recordedAbility = ability;
}
static void BattleScriptPush(const uint8_t *ptr) { pushed = ptr; }
'''
    source += function(battle, "static bool8 TryPreventModernParalysis(bool8 primary)")
    source += function(ai, "static void Cmd_if_target_immune_to_paralysis(void)\n{")
    source += r'''
static void Reset(void)
{
    memset(gBattleMons, 0, sizeof(gBattleMons));
    memset(gBattleCommunication, 0, sizeof(gBattleCommunication));
    setting = 1;
    gBattleTypeFlags = gHitMarker = gMoveResultFlags = gLastUsedAbility = 0;
    gEffectBattler = 1;
    gBattlerTarget = 1;
    recordedBattler = recordedAbility = 0;
    gBattlescriptCurrInstr = gAIScriptPtr = instructions;
    pushed = NULL;
    thinking.funcResult = ABILITY_NONE;
    gBattleCommunication[MOVE_EFFECT_BYTE] = MOVE_EFFECT_PARALYSIS;
}

int main(void)
{
    Reset();
    /* Both slots, dual types, temporary ability, and ordinary recipients. */
    for (unsigned t1 = 0; t1 <= TYPE_DARK; t1++)
        for (unsigned t2 = 0; t2 <= TYPE_DARK; t2++)
        {
            bool electric = t1 == TYPE_ELECTRIC || t2 == TYPE_ELECTRIC;
            assert(CtrStatusImmunity_Paralysis(0, t1, t2, ABILITY_NONE)
                == (electric ? CTR_PARALYSIS_TYPE : CTR_PARALYSIS_NONE));
            assert(CtrStatusImmunity_Paralysis(0, t1, t2, ABILITY_LIGHTNING_ROD)
                == (electric ? CTR_PARALYSIS_TYPE : CTR_PARALYSIS_ABILITY));
        }
    gBattleMons[1].types[1] = TYPE_ELECTRIC;
    assert(TryPreventModernParalysis(TRUE));
    assert(gMoveResultFlags == MOVE_RESULT_DOESNT_AFFECT_FOE);
    assert(gBattlescriptCurrInstr == instructions + 1);
    assert(!gBattleCommunication[MOVE_EFFECT_BYTE] && !pushed);

    Reset();
    gBattleMons[1].ability = ABILITY_LIGHTNING_ROD;
    assert(TryPreventModernParalysis(TRUE));
    assert(!gMoveResultFlags && gBattlescriptCurrInstr == BattleScript_PRLZPrevention);
    assert(pushed == instructions + 1);
    assert(gLastUsedAbility == ABILITY_LIGHTNING_ROD);
    assert(recordedAbility == ABILITY_LIGHTNING_ROD && recordedBattler == 1);
    assert(gBattleCommunication[MULTISTRING_CHOOSER] == B_MSG_ABILITY_PREVENTS_MOVE_STATUS);
    assert(!gBattleCommunication[MOVE_EFFECT_BYTE]);

    /* Damaging secondary effects and reflected/contact effects: no damage
     * flag or ability text, consume the effect, preserve unrelated markers. */
    for (int primary = 0; primary <= 1; primary++)
        for (int ability = 0; ability <= 1; ability++)
        {
            Reset();
            gEffectBattler = 0; // the attacker can be the recipient
            gBattleMons[0].types[0] = ability ? TYPE_NORMAL : TYPE_ELECTRIC;
            gBattleMons[0].ability = ability ? ABILITY_LIGHTNING_ROD : ABILITY_NONE;
            gHitMarker = HITMARKER_STATUS_ABILITY_EFFECT | HITMARKER_NO_PPDEDUCT;
            gMoveResultFlags = MOVE_RESULT_SUPER_EFFECTIVE;
            assert(TryPreventModernParalysis(primary));
            assert(gMoveResultFlags == MOVE_RESULT_SUPER_EFFECTIVE);
            assert(gHitMarker == HITMARKER_NO_PPDEDUCT);
            assert(gBattlescriptCurrInstr == instructions + 1 && !pushed);
            assert(!gBattleCommunication[MOVE_EFFECT_BYTE]);
        }

    Reset();
    gBattleMons[1].types[0] = TYPE_ELECTRIC;
    gMoveResultFlags = MOVE_RESULT_SUPER_EFFECTIVE;
    assert(TryPreventModernParalysis(FALSE));
    assert(gMoveResultFlags == MOVE_RESULT_SUPER_EFFECTIVE);

    /* OFF is a genuine no-op, so the existing engine decides the result. */
    Reset();
    setting = 0;
    gBattleMons[1].types[0] = TYPE_ELECTRIC;
    gBattleMons[1].ability = ABILITY_LIGHTNING_ROD;
    gHitMarker = HITMARKER_STATUS_ABILITY_EFFECT;
    assert(!TryPreventModernParalysis(TRUE));
    assert(gBattlescriptCurrInstr == instructions && !gMoveResultFlags && !pushed);
    assert(gHitMarker == HITMARKER_STATUS_ABILITY_EFFECT);
    assert(gBattleCommunication[MOVE_EFFECT_BYTE] == MOVE_EFFECT_PARALYSIS);

    Reset();
    const uint32_t excluded[] = { BATTLE_TYPE_LINK, BATTLE_TYPE_LINK_IN_BATTLE,
        BATTLE_TYPE_TOWER_LINK_MULTI, BATTLE_TYPE_BATTLE_TOWER, BATTLE_TYPE_DOME,
        BATTLE_TYPE_PALACE, BATTLE_TYPE_ARENA, BATTLE_TYPE_FACTORY, BATTLE_TYPE_PIKE,
        BATTLE_TYPE_PYRAMID, BATTLE_TYPE_RECORDED, BATTLE_TYPE_RECORDED_LINK };
    for (unsigned i = 0; i < sizeof(excluded) / sizeof(excluded[0]); i++)
        assert(CtrStatusImmunity_Paralysis(excluded[i] | BATTLE_TYPE_DOUBLE,
            TYPE_ELECTRIC, TYPE_NORMAL, ABILITY_LIGHTNING_ROD) == CTR_PARALYSIS_NONE);
    assert(CtrStatusImmunity_Paralysis(BATTLE_TYPE_DOUBLE | BATTLE_TYPE_TRAINER,
        TYPE_NORMAL, TYPE_ELECTRIC, ABILITY_NONE) == CTR_PARALYSIS_TYPE);

    /* AI respects types and its own known/guessed ability, not hidden data. */
    Reset();
    gBattleMons[1].types[1] = TYPE_ELECTRIC;
    Cmd_if_target_immune_to_paralysis();
    assert(gAIScriptPtr == aiBranch);
    Reset();
    thinking.funcResult = ABILITY_LIGHTNING_ROD;
    Cmd_if_target_immune_to_paralysis();
    assert(gAIScriptPtr == aiBranch);
    Reset();
    gBattleMons[1].ability = ABILITY_LIGHTNING_ROD;
    Cmd_if_target_immune_to_paralysis();
    assert(gAIScriptPtr == instructions + 5);
    Reset();
    setting = 0;
    thinking.funcResult = ABILITY_LIGHTNING_ROD;
    Cmd_if_target_immune_to_paralysis();
    assert(gAIScriptPtr == instructions + 5);
    return 0;
}
'''
    # Confirm the production hook is after recipient selection in the shared
    # paralysis case, rather than merely in the direct status-move script.
    effect = function(battle, "void SetMoveEffect(bool8 primary, u8 certain)")
    assert "case STATUS1_PARALYSIS:\n#ifdef PLATFORM_3DS\n            if (TryPreventModernParalysis(primary))" in effect
    with tempfile.TemporaryDirectory() as directory:
        path = Path(directory)
        (path / "test.c").write_text(source)
        subprocess.run([args.cc, "-std=c99", "-Wall", "-Wextra", "-Werror",
                        "-I", str(ROOT / "include"), "-I", str(args.tree / "include"),
                        str(path / "test.c"), "-o", str(path / "test")], check=True)
        subprocess.run([str(path / "test")], check=True)
    print("Status immunity battle and AI regression checks passed.")


if __name__ == "__main__":
    main()
