#include "global.h"
#include "wild_encounter.h"
#include "constants/maps.h"
#include "constants/species.h"
#include "3ds_platform.h"
#include "3ds_daynight.h"
#include "3ds_encounters.h"

#define RULE(map, slotIndex, expected, morning, day, night) \
    {MAP_GROUP(MAP_##map), MAP_NUM(MAP_##map), slotIndex, SPECIES_##expected, \
     {SPECIES_##morning, SPECIES_##day, SPECIES_##night}}

static const CtrTimedEncounterRule sRules[] = {
    RULE(ROUTE101, 2, WURMPLE, TAILLOW, WURMPLE, POOCHYENA),
    RULE(ROUTE101, 6, WURMPLE, WURMPLE, ZIGZAGOON, POOCHYENA),
    RULE(ROUTE102, 3, WURMPLE, TAILLOW, WURMPLE, POOCHYENA),
    RULE(ROUTE102, 5, LOTAD, LOTAD, LOTAD, ODDISH),
    RULE(ROUTE103, 2, POOCHYENA, WINGULL, ZIGZAGOON, POOCHYENA),
    RULE(ROUTE104, 5, POOCHYENA, TAILLOW, WINGULL, POOCHYENA),
    RULE(ROUTE104, 4, MARILL, WURMPLE, MARILL, ZUBAT),
    RULE(ROUTE110, 3, ELECTRIKE, ELECTRIKE, MINUN, ODDISH),
    RULE(ROUTE110, 7, GULPIN, GULPIN, GULPIN, ZUBAT),
    RULE(ROUTE116, 4, NINCADA, TAILLOW, NINCADA, POOCHYENA),
    RULE(ROUTE116, 7, TAILLOW, TAILLOW, TAILLOW, ZUBAT),
    RULE(ROUTE117, 3, ODDISH, MARILL, ODDISH, VOLBEAT),
    RULE(ROUTE117, 7, ILLUMISE, ILLUMISE, ROSELIA, ILLUMISE),
    RULE(ROUTE119, 2, ZIGZAGOON, ZIGZAGOON, LINOONE, ODDISH),
    RULE(ROUTE119, 7, ODDISH, TROPIUS, ODDISH, GLOOM),
    RULE(ROUTE120, 6, ODDISH, MARILL, ODDISH, MIGHTYENA),
    RULE(ROUTE121, 3, SHUPPET, ODDISH, GLOOM, SHUPPET),
    RULE(ROUTE121, 9, WINGULL, WINGULL, WINGULL, DUSKULL),
    RULE(ROUTE123, 3, SHUPPET, ODDISH, GLOOM, SHUPPET),
    RULE(ROUTE123, 9, WINGULL, WINGULL, WINGULL, DUSKULL),
    /*
     * Ruby and Sapphire's wild Pokemon that Emerald's tables lost, back where
     * those games had them, so each can be caught (Lunatone is Meteor Falls'
     * night, wild_encounter.c; Roselia is Route 117's day above):
     * Surskit by the ponds in the morning, Zangoose against Seviper by day
     * on Route 114, Meditite and Medicham meditating in the morning on Mt
     * Pyre and in Victory Road, Dusclops in the Sky Pillar at night.
     */
    RULE(ROUTE102, 4, LOTAD, SURSKIT, LOTAD, LOTAD),
    RULE(ROUTE114, 4, LOTAD, SURSKIT, LOTAD, LOTAD),
    RULE(ROUTE114, 8, SEVIPER, ZANGOOSE, ZANGOOSE, SEVIPER),
    RULE(ROUTE114, 9, SEVIPER, SEVIPER, ZANGOOSE, SEVIPER),
    RULE(ROUTE114, 10, SEVIPER, SEVIPER, ZANGOOSE, SEVIPER),
    RULE(ROUTE117, 4, MARILL, SURSKIT, MARILL, MARILL),
    RULE(ROUTE120, 4, MARILL, SURSKIT, MARILL, MARILL),
    RULE(MT_PYRE_EXTERIOR, 1, SHUPPET, MEDITITE, MEDITITE, SHUPPET),
    RULE(MT_PYRE_EXTERIOR, 3, SHUPPET, MEDITITE, SHUPPET, DUSKULL),
    RULE(VICTORY_ROAD_B1F, 3, LAIRON, MEDICHAM, LAIRON, LAIRON),
    RULE(VICTORY_ROAD_B1F, 9, MAWILE, MEDITITE, MEDITITE, MAWILE),
    RULE(VICTORY_ROAD_B2F, 3, LAIRON, MEDICHAM, MEDICHAM, LAIRON),
    RULE(VICTORY_ROAD_B2F, 9, MAWILE, MEDICHAM, MAWILE, MAWILE),
    RULE(SKY_PILLAR_1F, 5, BANETTE, BANETTE, BANETTE, DUSCLOPS),
    RULE(SKY_PILLAR_3F, 5, BANETTE, BANETTE, BANETTE, DUSCLOPS),
    RULE(SKY_PILLAR_5F, 5, BANETTE, BANETTE, BANETTE, DUSCLOPS),
};

/* Indoors too: each rule names its map, and the caves' own (Victory Road,
 * the Sky Pillar) follow the clock as the routes do. */
unsigned CtrEncounters_LandPhase(void)
{
    unsigned seconds, rate;

    if (CtrSettings_GetInt("timed_encounters", 0) != 1
     || !CtrDayNight_Time(&seconds, &rate))
        return CTR_TIME_COUNT;
    return CtrEncounters_Phase(seconds);
}

const struct WildPokemonInfo *CtrEncounters_Land(const struct WildPokemonInfo *original,
                                                unsigned mapGroup, unsigned mapNum)
{
    static struct WildPokemon slots[12];
    static struct WildPokemonInfo timed;
    unsigned phase;
    bool changed = false;

    if (!original || !original->wildPokemon)
        return original;
    phase = CtrEncounters_LandPhase();
    if (phase == CTR_TIME_COUNT)
        return original;

    for (unsigned index = 0; index < ARRAY_COUNT(slots); ++index)
    {
        slots[index] = original->wildPokemon[index];
        slots[index].species = CtrEncounters_Resolve(sRules, ARRAY_COUNT(sRules), mapGroup, mapNum,
                                                   index, slots[index].species, phase);
        changed |= slots[index].species != original->wildPokemon[index].species;
    }
    if (!changed)
        return original;
    timed = *original;
    timed.wildPokemon = slots;
    return &timed;
}

/* A separately enabled wild randomizer overrides this identity projection.
 * Keep it side-effect-free: the bottom-screen snapshot reads it every frame. */
__attribute__((weak)) uint16_t CtrEncounters_DisplaySpecies(uint16_t species)
{
    return species;
}
