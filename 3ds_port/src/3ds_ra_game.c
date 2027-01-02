/* Deliberately limited to reviewed byte-compatible structures.
 * Unknown addresses remain invalid, never fabricated. */
#include "3ds_data_paths.h"
#include "global.h"
#include "battle.h"
#include "load_save.h"
#include "pokemon.h"
#include "battle_setup.h"
#include "contest.h"
#include "fldeff.h"
#include "play_time.h"
#include "sound.h"
#include "main.h"
#include "slot_machine.h"
#include "berry_blender.h"
#include "3ds_ra_game.h"
#include <stddef.h>
#include <string.h>
#ifdef CTR_RA_DIAGNOSTIC
#include <stdio.h>
#endif
#include "3ds_log.h"

#if defined(CTR_RA_MAP_HEADER) && GAME_LANGUAGE == LANGUAGE_ENGLISH && !CTR_LANG_PT_BR
#include CTR_RA_MAP_HEADER
#if !RA_MAP_IS_VERIFIED && !defined(CTR_RA_COMPILE_ONLY)
#if !defined(CTR_RA_DIAGNOSTIC) || !defined(RA_MAP_IS_REFERENCE_CHECKED) || !RA_MAP_IS_REFERENCE_CHECKED
#error "Unverified RA memory map must never run in a game build"
#endif
#endif

/* Compile-time checks for every mapped field, including its GBA offset. */
#define CHECK(name, test) _Static_assert((test), #name)
CHECK(box, sizeof(struct BoxPokemon) == 80);
CHECK(pokemon, sizeof(struct Pokemon) == 100);
CHECK(pokemon_secure, offsetof(struct BoxPokemon, secure) == 32);
CHECK(pokemon_status, offsetof(struct Pokemon, status) == 80);
CHECK(battle, sizeof(struct BattlePokemon) == 88);
CHECK(battle_hp, offsetof(struct BattlePokemon, hp) == 0x28);
CHECK(storage, sizeof(struct PokemonStorage) == 0x83D0);
CHECK(storage_boxes, offsetof(struct PokemonStorage, boxes) == 4);
CHECK(save1, sizeof(struct SaveBlock1) == 0x3D88);
CHECK(save2, sizeof(struct SaveBlock2) == 0xF2C);
#define FIELD_CHECK(type, field, offset_) CHECK(type##_##field, offsetof(struct type, field) == (offset_))
FIELD_CHECK(SaveBlock1, pos, 0x0);
FIELD_CHECK(SaveBlock1, location, 0x4);
FIELD_CHECK(SaveBlock1, playerPartyCount, 0x234);
FIELD_CHECK(SaveBlock1, playerParty, 0x238);
FIELD_CHECK(SaveBlock1, money, 0x490);
FIELD_CHECK(SaveBlock1, coins, 0x494);
FIELD_CHECK(SaveBlock1, registeredItem, 0x496);
FIELD_CHECK(SaveBlock1, pcItems, 0x498);
FIELD_CHECK(SaveBlock1, bagPocket_Items, 0x560);
FIELD_CHECK(SaveBlock1, bagPocket_KeyItems, 0x5D8);
FIELD_CHECK(SaveBlock1, bagPocket_PokeBalls, 0x650);
FIELD_CHECK(SaveBlock1, bagPocket_TMHM, 0x690);
FIELD_CHECK(SaveBlock1, bagPocket_Berries, 0x790);
FIELD_CHECK(SaveBlock1, seen1, 0x988);
FIELD_CHECK(SaveBlock1, flags, 0x1270);
FIELD_CHECK(SaveBlock1, vars, 0x139C);
FIELD_CHECK(SaveBlock1, gameStats, 0x159C);
FIELD_CHECK(SaveBlock1, seen2, 0x3B24);
FIELD_CHECK(SaveBlock2, playerName, 0x00);
FIELD_CHECK(SaveBlock2, playerGender, 0x08);
FIELD_CHECK(SaveBlock2, playerTrainerId, 0x0A);
FIELD_CHECK(SaveBlock2, pokedex, 0x18);
FIELD_CHECK(SaveBlock2, encryptionKey, 0xAC);
CHECK(dex_owned, offsetof(struct Pokedex, owned) == 0x10);
CHECK(dex_seen, offsetof(struct Pokedex, seen) == 0x44);
FIELD_CHECK(SaveBlock2, frontier, 0x64C);
CHECK(frontier_challengeStatus, offsetof(struct BattleFrontier, challengeStatus) + 0x64C == 0xCA8);
CHECK(frontier_selectedPartyMons, offsetof(struct BattleFrontier, selectedPartyMons) + 0x64C == 0xCAA);
CHECK(frontier_curChallengeBattleNum, offsetof(struct BattleFrontier, curChallengeBattleNum) + 0x64C == 0xCB2);
CHECK(frontier_trainerIds, offsetof(struct BattleFrontier, trainerIds) + 0x64C == 0xCB4);
CHECK(frontier_winStreakActiveFlags, offsetof(struct BattleFrontier, winStreakActiveFlags) + 0x64C == 0xCDC);
CHECK(frontier_towerWinStreaks, offsetof(struct BattleFrontier, towerWinStreaks) + 0x64C == 0xCE0);
CHECK(frontier_towerRecordWinStreaks, offsetof(struct BattleFrontier, towerRecordWinStreaks) + 0x64C == 0xCF0);
CHECK(frontier_battledBrainFlags, offsetof(struct BattleFrontier, battledBrainFlags) + 0x64C == 0xD00);
CHECK(frontier_towerNumWins, offsetof(struct BattleFrontier, towerNumWins) + 0x64C == 0xD04);
CHECK(frontier_towerBattleOutcome, offsetof(struct BattleFrontier, towerBattleOutcome) + 0x64C == 0xD06);
CHECK(frontier_towerLvlMode, offsetof(struct BattleFrontier, towerLvlMode) + 0x64C == 0xD07);
CHECK(frontier_domeLvlMode, offsetof(struct BattleFrontier, domeLvlMode) + 0x64C == 0xD0A);
CHECK(frontier_domeBattleMode, offsetof(struct BattleFrontier, domeBattleMode) + 0x64C == 0xD0B);
CHECK(frontier_domeWinStreaks, offsetof(struct BattleFrontier, domeWinStreaks) + 0x64C == 0xD0C);
CHECK(frontier_domeRecordWinStreaks, offsetof(struct BattleFrontier, domeRecordWinStreaks) + 0x64C == 0xD14);
CHECK(frontier_domeTotalChampionships, offsetof(struct BattleFrontier, domeTotalChampionships) + 0x64C == 0xD1C);
CHECK(frontier_palaceWinStreaks, offsetof(struct BattleFrontier, palaceWinStreaks) + 0x64C == 0xDC8);
CHECK(frontier_palaceRecordWinStreaks, offsetof(struct BattleFrontier, palaceRecordWinStreaks) + 0x64C == 0xDD0);
CHECK(frontier_arenaWinStreaks, offsetof(struct BattleFrontier, arenaWinStreaks) + 0x64C == 0xDDA);
CHECK(frontier_arenaRecordStreaks, offsetof(struct BattleFrontier, arenaRecordStreaks) + 0x64C == 0xDDE);
CHECK(frontier_factoryWinStreaks, offsetof(struct BattleFrontier, factoryWinStreaks) + 0x64C == 0xDE2);
CHECK(frontier_factoryRecordWinStreaks, offsetof(struct BattleFrontier, factoryRecordWinStreaks) + 0x64C == 0xDEA);
CHECK(frontier_pikeWinStreaks, offsetof(struct BattleFrontier, pikeWinStreaks) + 0x64C == 0xE04);
CHECK(frontier_pikeRecordStreaks, offsetof(struct BattleFrontier, pikeRecordStreaks) + 0x64C == 0xE08);
CHECK(frontier_pikeTotalStreaks, offsetof(struct BattleFrontier, pikeTotalStreaks) + 0x64C == 0xE0C);
CHECK(frontier_pyramidWinStreaks, offsetof(struct BattleFrontier, pyramidWinStreaks) + 0x64C == 0xE1A);
CHECK(frontier_pyramidRecordStreaks, offsetof(struct BattleFrontier, pyramidRecordStreaks) + 0x64C == 0xE1E);
CHECK(frontier_pyramidRandoms, offsetof(struct BattleFrontier, pyramidRandoms) + 0x64C == 0xE22);
CHECK(frontier_pyramidTrainerFlags, offsetof(struct BattleFrontier, pyramidTrainerFlags) + 0x64C == 0xE2A);
CHECK(frontier_verdanturfTentPrize, offsetof(struct BattleFrontier, verdanturfTentPrize) + 0x64C == 0xE6A);
CHECK(frontier_fallarborTentPrize, offsetof(struct BattleFrontier, fallarborTentPrize) + 0x64C == 0xE6C);
CHECK(frontier_slateportTentPrize, offsetof(struct BattleFrontier, slateportTentPrize) + 0x64C == 0xE6E);
CHECK(frontier_battlePoints, offsetof(struct BattleFrontier, battlePoints) + 0x64C == 0xEB8);
CHECK(frontier_cardBattlePoints, offsetof(struct BattleFrontier, cardBattlePoints) + 0x64C == 0xEBA);
CHECK(frontier_battlesCount, offsetof(struct BattleFrontier, battlesCount) + 0x64C == 0xEBC);
#undef FIELD_CHECK

#define ADD_GLOBAL(symbol) do { \
    CHECK(symbol##_size, sizeof(symbol) == RA_SIZE_##symbol); \
    if (!CtrRaMemory_Add(&memory->map, RA_ADDR_##symbol, &(symbol), sizeof(symbol))) return false; \
} while (0)
#define ADD_FIELD(pointer, type, field, base) do { \
    if (!CtrRaMemory_Add(&memory->map, (base) + offsetof(struct type, field), \
                         &(pointer)->field, sizeof((pointer)->field))) return false; \
} while (0)

static uint32_t Decode(const uint8_t p[4])
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

bool CtrRaGame_Build(CtrRaGameMemory *memory)
{
    uint32_t save1, save2, storage;
    if (!memory)
        return false;
    CtrRaMemory_Init(&memory->map);
    if (!CtrRaMemory_GuestPointer(RA_ADDR_gSaveblock1, sizeof(*gSaveBlock1Ptr),
            (uintptr_t)&gSaveblock1, (uintptr_t)gSaveBlock1Ptr, sizeof(gSaveblock1), memory->save1Pointer)
        || !CtrRaMemory_GuestPointer(RA_ADDR_gSaveblock2, sizeof(*gSaveBlock2Ptr),
            (uintptr_t)&gSaveblock2, (uintptr_t)gSaveBlock2Ptr, sizeof(gSaveblock2), memory->save2Pointer)
        || !CtrRaMemory_GuestPointer(RA_ADDR_gPokemonStorage, sizeof(*gPokemonStoragePtr),
            (uintptr_t)&gPokemonStorage, (uintptr_t)gPokemonStoragePtr, sizeof(gPokemonStorage), memory->storagePointer)) {
        memory->map.valid = false;
        return false;
    }
    save1 = Decode(memory->save1Pointer);
    save2 = Decode(memory->save2Pointer);
    storage = Decode(memory->storagePointer);
    CHECK(save1_aslr, sizeof(gSaveblock1) == RA_SIZE_gSaveblock1);
    CHECK(save2_aslr, sizeof(gSaveblock2) == RA_SIZE_gSaveblock2);
    CHECK(storage_aslr, sizeof(gPokemonStorage) == RA_SIZE_gPokemonStorage);
    CHECK(save1_ptr, RA_SIZE_gSaveBlock1Ptr == 4);
    CHECK(save2_ptr, RA_SIZE_gSaveBlock2Ptr == 4);
    CHECK(storage_ptr, RA_SIZE_gPokemonStoragePtr == 4);
    if (!CtrRaMemory_Add(&memory->map, RA_ADDR_gSaveBlock1Ptr, memory->save1Pointer, 4)
        || !CtrRaMemory_Add(&memory->map, RA_ADDR_gSaveBlock2Ptr, memory->save2Pointer, 4)
        || !CtrRaMemory_Add(&memory->map, RA_ADDR_gPokemonStoragePtr, memory->storagePointer, 4))
        return false;
    ADD_GLOBAL(gPlayerParty);
    ADD_GLOBAL(gPlayerPartyCount);
    ADD_GLOBAL(gEnemyParty);
    ADD_GLOBAL(gEnemyPartyCount);
    ADD_GLOBAL(gBattleTypeFlags);
    ADD_GLOBAL(gBattleOutcome);
    ADD_GLOBAL(gBattlerPartyIndexes);
    ADD_GLOBAL(gBattleMons);
    ADD_GLOBAL(gTrainerBattleOpponent_A);
    ADD_GLOBAL(gSpecialVar_ContestCategory);
    ADD_GLOBAL(gSpecialVar_ContestRank);
    /* Snapshot only the live scalar values exposed by the original code,
     * not native pointers nor any audio assets. All three are private
     * original symbols in the reference ELF. */
    memory->playTimeState = CtrRaPlayTimeCounterState();
    memory->cutSquareSide = CtrRaCutSquareSide();
    {
        u16 songId = GetCurrentMapMusic();
        memory->currentMapMusic[0] = (uint8_t)songId;
        memory->currentMapMusic[1] = (uint8_t)(songId >> 8);
    }
    CHECK(play_time_state_size, sizeof(memory->playTimeState) == RA_SIZE_sPlayTimeCounterState);
    CHECK(cut_square_side_size, sizeof(memory->cutSquareSide) == RA_SIZE_sCutSquareSide);
    CHECK(map_music_id_size, sizeof(memory->currentMapMusic) == RA_SIZE_sCurrentMapMusic);
    if (!CtrRaMemory_Add(&memory->map, RA_ADDR_sPlayTimeCounterState, &memory->playTimeState, sizeof(memory->playTimeState))
        || !CtrRaMemory_Add(&memory->map, RA_ADDR_sCutSquareSide, &memory->cutSquareSide, sizeof(memory->cutSquareSide))
        || !CtrRaMemory_Add(&memory->map, RA_ADDR_sCurrentMapMusic, memory->currentMapMusic, sizeof(memory->currentMapMusic)))
        return false;
    {
        u8 slotState = 0, blenderEndState = 0;
        u16 slotPayout = 0, blenderPlayers = 0;
        bool slotActive = CtrRaSlotMachineState(&slotState, &slotPayout);
        bool blenderActive = CtrRaBerryBlenderState(&blenderEndState, &blenderPlayers);
        if (!CtrRaMemory_AddMinigames(&memory->map, slotActive, slotState, slotPayout,
                                      blenderActive, blenderEndState, blenderPlayers))
            return false;
    }
    ADD_FIELD(gSaveBlock1Ptr, SaveBlock1, pos, save1);
    ADD_FIELD(gSaveBlock1Ptr, SaveBlock1, location, save1);
    ADD_FIELD(gSaveBlock1Ptr, SaveBlock1, playerPartyCount, save1);
    ADD_FIELD(gSaveBlock1Ptr, SaveBlock1, playerParty, save1);
    ADD_FIELD(gSaveBlock1Ptr, SaveBlock1, money, save1);
    ADD_FIELD(gSaveBlock1Ptr, SaveBlock1, coins, save1);
    ADD_FIELD(gSaveBlock1Ptr, SaveBlock1, registeredItem, save1);
    ADD_FIELD(gSaveBlock1Ptr, SaveBlock1, pcItems, save1);
    ADD_FIELD(gSaveBlock1Ptr, SaveBlock1, bagPocket_Items, save1);
    ADD_FIELD(gSaveBlock1Ptr, SaveBlock1, bagPocket_KeyItems, save1);
    ADD_FIELD(gSaveBlock1Ptr, SaveBlock1, bagPocket_PokeBalls, save1);
    ADD_FIELD(gSaveBlock1Ptr, SaveBlock1, bagPocket_TMHM, save1);
    ADD_FIELD(gSaveBlock1Ptr, SaveBlock1, bagPocket_Berries, save1);
    ADD_FIELD(gSaveBlock1Ptr, SaveBlock1, seen1, save1);
    ADD_FIELD(gSaveBlock1Ptr, SaveBlock1, flags, save1);
    ADD_FIELD(gSaveBlock1Ptr, SaveBlock1, vars, save1);
    /* Live official-rule replay found these original save fields accessed
     * indirectly through the translated save-block pointers. Map only
     * reviewed byte-compatible typed storage, not the surrounding heap. */
    CHECK(rematches_layout, offsetof(struct SaveBlock1, trainerRematches) == 0x9CA && sizeof(((struct SaveBlock1*)0)->trainerRematches) == 0x64);
    CHECK(secret_bases_layout, offsetof(struct SaveBlock1, secretBases) == 0x1A9C && sizeof(((struct SaveBlock1*)0)->secretBases) == 0xC80);
    CHECK(room_decor_layout, offsetof(struct SaveBlock1, playerRoomDecorations) == 0x271C && sizeof(((struct SaveBlock1*)0)->playerRoomDecorations) == 12);
    CHECK(room_decor_pos_layout, offsetof(struct SaveBlock1, playerRoomDecorationPositions) == 0x2728 && sizeof(((struct SaveBlock1*)0)->playerRoomDecorationPositions) == 12);
    CHECK(news_layout, offsetof(struct SaveBlock1, pokeNews) == 0x2B50 && sizeof(((struct SaveBlock1*)0)->pokeNews) == 0x40);
    CHECK(hill_save_layout, offsetof(struct SaveBlock1, trainerHill) == 0x3D64 && sizeof(((struct SaveBlock1*)0)->trainerHill) == 0xC);
    CHECK(hill_times_layout, offsetof(struct SaveBlock1, trainerHillTimes) == 0x3718 && sizeof(((struct SaveBlock1*)0)->trainerHillTimes) == 0x10);
    ADD_FIELD(gSaveBlock1Ptr, SaveBlock1, trainerRematches, save1);
    ADD_FIELD(gSaveBlock1Ptr, SaveBlock1, secretBases, save1);
    ADD_FIELD(gSaveBlock1Ptr, SaveBlock1, playerRoomDecorations, save1);
    ADD_FIELD(gSaveBlock1Ptr, SaveBlock1, playerRoomDecorationPositions, save1);
#define DECOR_FIELD(field, off, len) do { \
    CHECK(field##_layout, offsetof(struct SaveBlock1, field) == (off) && sizeof(((struct SaveBlock1*)0)->field) == (len)); \
    ADD_FIELD(gSaveBlock1Ptr, SaveBlock1, field, save1); \
} while (0)
    DECOR_FIELD(decorationDesks, 0x2734, 10);
    DECOR_FIELD(decorationChairs, 0x273E, 10);
    DECOR_FIELD(decorationPlants, 0x2748, 10);
    DECOR_FIELD(decorationOrnaments, 0x2752, 30);
    DECOR_FIELD(decorationMats, 0x2770, 30);
    DECOR_FIELD(decorationPosters, 0x278E, 10);
    DECOR_FIELD(decorationDolls, 0x2798, 40);
    DECOR_FIELD(decorationCushions, 0x27C0, 10);
    /* Existing decoration rules also read the original first padding byte
     * immediately after cushions. Preserve the real saved object byte; do
     * not invent a constant or expose the surrounding padding. */
    CHECK(decor_padding_layout, offsetof(struct SaveBlock1, decorationCushions) + sizeof(((struct SaveBlock1*)0)->decorationCushions) == 0x27CA
                                && offsetof(struct SaveBlock1, tvShows) == 0x27CC);
    if (!CtrRaMemory_Add(&memory->map, save1 + 0x27CA, (const uint8_t *)gSaveBlock1Ptr + 0x27CA, 1))
        return false;
#undef DECOR_FIELD
    ADD_FIELD(gSaveBlock1Ptr, SaveBlock1, pokeNews, save1);
    ADD_FIELD(gSaveBlock1Ptr, SaveBlock1, trainerHill, save1);
    ADD_FIELD(gSaveBlock1Ptr, SaveBlock1, trainerHillTimes, save1);

    ADD_FIELD(gSaveBlock1Ptr, SaveBlock1, gameStats, save1);
    ADD_FIELD(gSaveBlock1Ptr, SaveBlock1, seen2, save1);
    ADD_FIELD(gSaveBlock2Ptr, SaveBlock2, playerName, save2);
    ADD_FIELD(gSaveBlock2Ptr, SaveBlock2, playerGender, save2);
    ADD_FIELD(gSaveBlock2Ptr, SaveBlock2, playerTrainerId, save2);
    ADD_FIELD(gSaveBlock2Ptr, SaveBlock2, pokedex, save2);
    ADD_FIELD(gSaveBlock2Ptr, SaveBlock2, encryptionKey, save2);
    CHECK(apprentice_layout, offsetof(struct SaveBlock2, playerApprentice) == 0xB0 && sizeof(((struct SaveBlock2*)0)->playerApprentice) == 0x2C);
    ADD_FIELD(gSaveBlock2Ptr, SaveBlock2, playerApprentice, save2);
    CHECK(apprentice_records_layout, offsetof(struct SaveBlock2, apprentices) == 0xDC && sizeof(((struct SaveBlock2*)0)->apprentices) == 0x110);
    CHECK(apprentice_record_size, sizeof(struct Apprentice) == 68);
    CHECK(apprentice_owner_layout, offsetof(struct Apprentice, playerId) == 0x34);
    CHECK(apprentice_checksum_layout, offsetof(struct Apprentice, checksum) == 0x40);
    ADD_FIELD(gSaveBlock2Ptr, SaveBlock2, apprentices, save2);
    ADD_FIELD(&gSaveBlock2Ptr->frontier, BattleFrontier, challengeStatus, save2 + 0x64C);
    ADD_FIELD(&gSaveBlock2Ptr->frontier, BattleFrontier, selectedPartyMons, save2 + 0x64C);
    ADD_FIELD(&gSaveBlock2Ptr->frontier, BattleFrontier, curChallengeBattleNum, save2 + 0x64C);
    ADD_FIELD(&gSaveBlock2Ptr->frontier, BattleFrontier, trainerIds, save2 + 0x64C);
    ADD_FIELD(&gSaveBlock2Ptr->frontier, BattleFrontier, winStreakActiveFlags, save2 + 0x64C);
    ADD_FIELD(&gSaveBlock2Ptr->frontier, BattleFrontier, towerWinStreaks, save2 + 0x64C);
    ADD_FIELD(&gSaveBlock2Ptr->frontier, BattleFrontier, towerRecordWinStreaks, save2 + 0x64C);
    ADD_FIELD(&gSaveBlock2Ptr->frontier, BattleFrontier, battledBrainFlags, save2 + 0x64C);
    ADD_FIELD(&gSaveBlock2Ptr->frontier, BattleFrontier, towerNumWins, save2 + 0x64C);
    ADD_FIELD(&gSaveBlock2Ptr->frontier, BattleFrontier, towerBattleOutcome, save2 + 0x64C);
    ADD_FIELD(&gSaveBlock2Ptr->frontier, BattleFrontier, towerLvlMode, save2 + 0x64C);
    ADD_FIELD(&gSaveBlock2Ptr->frontier, BattleFrontier, domeLvlMode, save2 + 0x64C);
    ADD_FIELD(&gSaveBlock2Ptr->frontier, BattleFrontier, domeBattleMode, save2 + 0x64C);
    ADD_FIELD(&gSaveBlock2Ptr->frontier, BattleFrontier, domeWinStreaks, save2 + 0x64C);
    ADD_FIELD(&gSaveBlock2Ptr->frontier, BattleFrontier, domeRecordWinStreaks, save2 + 0x64C);
    ADD_FIELD(&gSaveBlock2Ptr->frontier, BattleFrontier, domeTotalChampionships, save2 + 0x64C);
    ADD_FIELD(&gSaveBlock2Ptr->frontier, BattleFrontier, palaceWinStreaks, save2 + 0x64C);
    ADD_FIELD(&gSaveBlock2Ptr->frontier, BattleFrontier, palaceRecordWinStreaks, save2 + 0x64C);
    ADD_FIELD(&gSaveBlock2Ptr->frontier, BattleFrontier, arenaWinStreaks, save2 + 0x64C);
    ADD_FIELD(&gSaveBlock2Ptr->frontier, BattleFrontier, arenaRecordStreaks, save2 + 0x64C);
    ADD_FIELD(&gSaveBlock2Ptr->frontier, BattleFrontier, factoryWinStreaks, save2 + 0x64C);
    ADD_FIELD(&gSaveBlock2Ptr->frontier, BattleFrontier, factoryRecordWinStreaks, save2 + 0x64C);
    ADD_FIELD(&gSaveBlock2Ptr->frontier, BattleFrontier, pikeWinStreaks, save2 + 0x64C);
    ADD_FIELD(&gSaveBlock2Ptr->frontier, BattleFrontier, pikeRecordStreaks, save2 + 0x64C);
    ADD_FIELD(&gSaveBlock2Ptr->frontier, BattleFrontier, pikeTotalStreaks, save2 + 0x64C);
    ADD_FIELD(&gSaveBlock2Ptr->frontier, BattleFrontier, pyramidWinStreaks, save2 + 0x64C);
    ADD_FIELD(&gSaveBlock2Ptr->frontier, BattleFrontier, pyramidRecordStreaks, save2 + 0x64C);
    ADD_FIELD(&gSaveBlock2Ptr->frontier, BattleFrontier, pyramidRandoms, save2 + 0x64C);
    ADD_FIELD(&gSaveBlock2Ptr->frontier, BattleFrontier, pyramidTrainerFlags, save2 + 0x64C);
    ADD_FIELD(&gSaveBlock2Ptr->frontier, BattleFrontier, verdanturfTentPrize, save2 + 0x64C);
    ADD_FIELD(&gSaveBlock2Ptr->frontier, BattleFrontier, fallarborTentPrize, save2 + 0x64C);
    ADD_FIELD(&gSaveBlock2Ptr->frontier, BattleFrontier, slateportTentPrize, save2 + 0x64C);
    ADD_FIELD(&gSaveBlock2Ptr->frontier, BattleFrontier, battlePoints, save2 + 0x64C);
    ADD_FIELD(&gSaveBlock2Ptr->frontier, BattleFrontier, cardBattlePoints, save2 + 0x64C);
    ADD_FIELD(&gSaveBlock2Ptr->frontier, BattleFrontier, battlesCount, save2 + 0x64C);
    ADD_FIELD(gPokemonStoragePtr, PokemonStorage, currentBox, storage);
    ADD_FIELD(gPokemonStoragePtr, PokemonStorage, boxes, storage);
    /* Already a reviewed SaveBlock2 field above. Keep only a transient
     * identity for state boundaries; never log or expose another address. */
    CHECK(trainer_identity, sizeof(gSaveBlock2Ptr->playerTrainerId) == sizeof(memory->trainerId));
    memcpy(memory->trainerId, gSaveBlock2Ptr->playerTrainerId, sizeof(memory->trainerId));
    return memory->map.valid;
}

bool CtrRaGame_IsMinigameActive(void)
{
    return CtrRaSlotMachineState(NULL, NULL) || CtrRaBerryBlenderState(NULL, NULL);
}

const char *CtrRaGame_Hash(void) { return RA_ROM_MD5; }
#else
bool CtrRaGame_Build(CtrRaGameMemory *memory)
{
    if (memory) {
        CtrRaMemory_Init(&memory->map);
        memory->map.valid = false;
    }
    return false;
}
bool CtrRaGame_IsMinigameActive(void) { return false; }
const char *CtrRaGame_Hash(void) { return NULL; }
#endif

#ifdef CTR_RA_DIAGNOSTIC
/* A supplemental diagnostic records canonical single-field hashes, rather
 * than raw creature structures that naturally differ between random runs.
 * It reads the same mapped bytes used by the evaluator and decodes only a
 * disposable local copy. No live game state is changed. */
static uint64_t DiagnosticScalarHash(u32 value)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    for (unsigned i = 0; i < 4; ++i) {
        hash ^= (uint8_t)(value >> (8*i));
        hash *= UINT64_C(1099511628211);
    }
    return hash;
}

static bool WriteCreatureFields(FILE *f, const CtrRaMemory *map,
                                const char *party, uint32_t gbaBase)
{
    static const struct { const char *name; s32 field; } fields[] = {
        {"species", MON_DATA_SPECIES}, {"held_item", MON_DATA_HELD_ITEM},
        {"experience", MON_DATA_EXP}, {"friendship", MON_DATA_FRIENDSHIP},
        {"move1", MON_DATA_MOVE1}, {"move2", MON_DATA_MOVE2},
        {"move3", MON_DATA_MOVE3}, {"move4", MON_DATA_MOVE4},
        {"pp1", MON_DATA_PP1}, {"pp2", MON_DATA_PP2},
        {"pp3", MON_DATA_PP3}, {"pp4", MON_DATA_PP4},
        {"level", MON_DATA_LEVEL}, {"status", MON_DATA_STATUS},
        {"hp", MON_DATA_HP}, {"max_hp", MON_DATA_MAX_HP},
        {"met_location", MON_DATA_MET_LOCATION}, {"met_level", MON_DATA_MET_LEVEL},
        {"pokeball", MON_DATA_POKEBALL}, {"is_egg", MON_DATA_IS_EGG}
    };
    uint32_t base;
    if (!CtrRaMemory_Offset(gbaBase, PARTY_SIZE * sizeof(struct Pokemon), &base))
        return false;
    for (unsigned slot = 0; slot < PARTY_SIZE; ++slot) {
        struct Pokemon copy;
        if (CtrRaMemory_Read(map, base + slot * sizeof(copy), &copy, sizeof(copy)) != sizeof(copy))
            return false;
        if (GetMonData(&copy, MON_DATA_SPECIES) == 0)
            continue;
        for (unsigned i = 0; i < ARRAY_COUNT(fields); ++i) {
            u32 value = GetMonData(&copy, fields[i].field);
            if (fprintf(f, "P %s %u %s %016llx\n", party, slot, fields[i].name,
                        (unsigned long long)DiagnosticScalarHash(value)) <= 0)
                return false;
        }
    }
    return true;
}

static void WriteComparisonCreatureFields(const CtrRaMemory *map, const char *label)
{
    char path[128], tmp[132];
    int len = snprintf(path, sizeof(path), CTR_DATA_DIR "ra-fields-%s.txt", label);
    if (len < 0 || (size_t)len >= sizeof(path))
        return;
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    FILE *f = fopen(tmp, "wb");
    if (!f)
        return;
    bool ok = fprintf(f, "RA_FIELDS 1 %s\n", label) > 0
        && WriteCreatureFields(f, map, "player", RA_ADDR_gPlayerParty)
        && WriteCreatureFields(f, map, "enemy", RA_ADDR_gEnemyParty);
    /* Battle structs are unencrypted, and the fingerprint is computed
     * directly through the reviewed bridge for the individual field. */
    static const struct { const char *name; uint32_t offset, size; } fields[] = {
#define BFIELD(field) {#field, offsetof(struct BattlePokemon, field), sizeof(((struct BattlePokemon *)0)->field)}
        BFIELD(species), BFIELD(moves), BFIELD(pp), BFIELD(hp), BFIELD(level),
        BFIELD(maxHP), BFIELD(item), BFIELD(ability), BFIELD(types),
        BFIELD(experience), BFIELD(status1), BFIELD(status2), BFIELD(statStages)
#undef BFIELD
    };
    if (gMain.inBattle) {
        uint32_t flatBase;
        ok = ok && CtrRaMemory_Offset(RA_ADDR_gBattleMons, sizeof(gBattleMons), &flatBase);
        for (unsigned slot = 0; ok && slot < MAX_BATTLERS_COUNT; ++slot) {
            uint32_t base = flatBase + slot * sizeof(struct BattlePokemon);
            u16 species = 0;
            if (CtrRaMemory_Read(map, base + offsetof(struct BattlePokemon, species),
                                 &species, sizeof(species)) != sizeof(species)) {
                ok = false;
                break;
            }
            if (!species)
                continue;
            for (unsigned i = 0; ok && i < ARRAY_COUNT(fields); ++i) {
                uint64_t hash;
                ok = CtrRaMemory_Fingerprint(map, base + fields[i].offset, fields[i].size, &hash)
                    && fprintf(f, "B %u %s %016llx\n", slot, fields[i].name, (unsigned long long)hash) > 0;
            }
        }
    }
    if (ok)
        ok = fprintf(f, "END %s\n", label) > 0 && fflush(f) == 0 && !ferror(f);
    if (fclose(f))
        ok = false;
    if (!ok || rename(tmp, path) != 0) {
        remove(tmp);
        CtrLog_Write(CTR_LOG_ERROR, "RA creature field checkpoint unavailable");
    }
}

/* One explicit, local-only checkpoint request. This never writes game bytes
 * or makes a network call. The log subsystem is deliberately not used. */
static void WriteComparisonCheckpoint(const CtrRaGameMemory *memory)
{
    static const char request[] = CTR_DATA_DIR "ra-checkpoint.request";
    char label[35], filename[128], tmp[132];
    FILE *f = fopen(request, "rb");
    if (!f)
        return;
    size_t n = fread(label, 1, sizeof(label), f);
    bool complete = feof(f) && !ferror(f);
    fclose(f);
    if (!complete)
        return;
    while (n && (label[n-1] == '\n' || label[n-1] == '\r'))
        --n;
    if (!n || n > 32)
        return;
    for (size_t i = 0; i < n; ++i)
        if (!((label[i] >= 'a' && label[i] <= 'z') || (label[i] >= 'A' && label[i] <= 'Z')
            || (label[i] >= '0' && label[i] <= '9') || label[i] == '_' || label[i] == '-'))
            return;
    label[n] = 0;
    int len = snprintf(filename, sizeof(filename), CTR_DATA_DIR "ra-checkpoint-%s.txt", label);
    if (len < 0 || (size_t)len >= sizeof(filename))
        return;
    f = fopen(filename, "rb");
    if (f) {
        fclose(f);
        return; /* Never overwrite a completed checkpoint. */
    }
    len = snprintf(tmp, sizeof(tmp), "%s.tmp", filename);
    if (len < 0 || (size_t)len >= sizeof(tmp))
        return;
    f = fopen(tmp, "wb");
    if (!f)
        return;
    const CtrRaMemory *map = &memory->map;
    unsigned long save1 = (unsigned long)memory->save1Pointer[0]
        | (unsigned long)memory->save1Pointer[1] << 8 | (unsigned long)memory->save1Pointer[2] << 16 | (unsigned long)memory->save1Pointer[3] << 24;
    unsigned long save2 = (unsigned long)memory->save2Pointer[0]
        | (unsigned long)memory->save2Pointer[1] << 8 | (unsigned long)memory->save2Pointer[2] << 16 | (unsigned long)memory->save2Pointer[3] << 24;
    unsigned long storage = (unsigned long)memory->storagePointer[0]
        | (unsigned long)memory->storagePointer[1] << 8 | (unsigned long)memory->storagePointer[2] << 16 | (unsigned long)memory->storagePointer[3] << 24;
    const char *scene = map->slotActive ? "slot" : map->blenderActive ? "blender" : "other";
    bool ok = fprintf(f, "RA_CHECKPOINT 1 %s %s %s %u %08lx %08lx %08lx\n",
                      label, CtrRaGame_Hash(), scene, (unsigned)map->count, save1, save2, storage) > 0;
    for (size_t i = 0; ok && i < map->count; ++i) {
        uint64_t digest;
        const CtrRaRegion *r = &map->regions[i];
        ok = CtrRaMemory_Fingerprint(map, r->address, r->size, &digest)
            && fprintf(f, "R %08lx %08lx %016llx\n", (unsigned long)r->address,
                       (unsigned long)r->size, (unsigned long long)digest) > 0;
    }
    if (ok)
        ok = fprintf(f, "END %s %u\n", label, (unsigned)map->count) > 0;
    if (fflush(f) || ferror(f))
        ok = false;
    if (fclose(f))
        ok = false;
    if (ok && rename(tmp, filename) == 0) {
        WriteComparisonCreatureFields(map, label);
        remove(request);
    }
    else
        remove(tmp);
}

void CtrRaGame_Diagnostic(void)
{
    CtrRaGameMemory memory;
    static bool priorValid;
    static bool reported;
    static uint8_t priorPointers[12];
    static unsigned snapshot;
    uint8_t pointers[12], scratch[8];
    bool valid = CtrRaGame_Build(&memory);
    if (valid) {
        /* Read both endpoints of each checked region without disclosing
         * player data. A pointer movement also produces a fresh report. */
        for (size_t i = 0; i < memory.map.count; ++i) {
            const CtrRaRegion *r = &memory.map.regions[i];
            uint32_t n = r->size < sizeof(scratch) ? r->size : sizeof(scratch);
            if (CtrRaMemory_Read(&memory.map, r->address, scratch, n) != n ||
                memcmp(scratch, r->bytes, n) ||
                CtrRaMemory_Read(&memory.map, r->address + r->size - n, scratch, n) != n ||
                memcmp(scratch, r->bytes + r->size - n, n)) {
                valid = false;
                break;
            }
        }
        memcpy(pointers, memory.save1Pointer, 4);
        memcpy(pointers + 4, memory.save2Pointer, 4);
        memcpy(pointers + 8, memory.storagePointer, 4);
        if (valid)
            WriteComparisonCheckpoint(&memory);
    }
    if (!reported || valid != priorValid || (valid && memcmp(pointers, priorPointers, sizeof(pointers)))) {
        CtrLog_Write(CTR_LOG_GAME, "RA memory diagnostic: %s (%u mapped regions; no server requests)",
                     valid ? "valid" : "unavailable", valid ? (unsigned)memory.map.count : 0u);
        if (valid) {
            const char *hash = CtrRaGame_Hash();
            /* Address/length metadata only. Distinct complete snapshots are
             * never unioned by the offline auditor: relocation matters. */
            ++snapshot;
            CtrLog_Write(CTR_LOG_GAME, "RA coverage begin %u %s %u", snapshot,
                         hash, (unsigned)memory.map.count);
            for (size_t i = 0; i < memory.map.count; ++i) {
                const CtrRaRegion *r = &memory.map.regions[i];
                CtrLog_Write(CTR_LOG_GAME, "RA coverage region %u %08lx %08lx",
                             snapshot, (unsigned long)r->address, (unsigned long)r->size);
            }
            CtrLog_Write(CTR_LOG_GAME, "RA coverage end %u", snapshot);
            memcpy(priorPointers, pointers, sizeof(pointers));
        }
        priorValid = valid;
        reported = true;
    }
}
#endif



