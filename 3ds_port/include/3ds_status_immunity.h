#ifndef CTR_STATUS_IMMUNITY_H
#define CTR_STATUS_IMMUNITY_H

#include <stdint.h>
#include "3ds_extras.h"
#include "constants/abilities.h"
#include "constants/battle.h"
#include "constants/pokemon.h"

#define CTR_STATUS_IMMUNITY_KEY "status_immunity"

enum CtrParalysisImmunity
{
    CTR_PARALYSIS_NONE,
    CTR_PARALYSIS_TYPE,
    CTR_PARALYSIS_ABILITY,
};

/* The original engine already blocks poison (Poison/Steel), burns (Fire),
 * freeze (Ice), and the corresponding existing immunity abilities.
 * This optional rule adds Electric and, as requested in #367, Lightning Rod.
 * Link peers and Battle Frontier recordings have no shared rule negotiation
 * or replay metadata for this setting, so retain the original rules there.
 * Use the battler's current types/ability, not its species' default types. */
static inline enum CtrParalysisImmunity CtrStatusImmunity_Paralysis(
    uint32_t battleFlags, unsigned type1, unsigned type2, unsigned ability)
{
    if (battleFlags & (BATTLE_TYPE_LINK | BATTLE_TYPE_LINK_IN_BATTLE
                       | BATTLE_TYPE_TOWER_LINK_MULTI | BATTLE_TYPE_FRONTIER
                       | BATTLE_TYPE_RECORDED | BATTLE_TYPE_RECORDED_LINK))
        return CTR_PARALYSIS_NONE;
    if (!CtrExtras_Get(CTR_STATUS_IMMUNITY_KEY))
        return CTR_PARALYSIS_NONE;
    if (type1 == TYPE_ELECTRIC || type2 == TYPE_ELECTRIC)
        return CTR_PARALYSIS_TYPE;
    if (ability == ABILITY_LIGHTNING_ROD)
        return CTR_PARALYSIS_ABILITY;
    return CTR_PARALYSIS_NONE;
}

#endif
