/* Deliberately limited to reviewed byte-compatible structures.
 * Unknown addresses remain invalid, never fabricated. */
#include "global.h"
#include "battle.h"
#include "load_save.h"
#include "pokemon.h"
#include "3ds_ra_game.h"
#include <stddef.h>
#include <string.h>
#include "3ds_log.h"

#if defined(CTR_RA_MAP_HEADER) && GAME_LANGUAGE == LANGUAGE_ENGLISH && !CTR_LANG_PT_BR
#include CTR_RA_MAP_HEADER
#if !RA_MAP_IS_VERIFIED && !defined(CTR_RA_COMPILE_ONLY)
#error "Synthetic RA memory map must never run in a game build"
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
    ADD_FIELD(gSaveBlock1Ptr, SaveBlock1, gameStats, save1);
    ADD_FIELD(gSaveBlock1Ptr, SaveBlock1, seen2, save1);
    ADD_FIELD(gSaveBlock2Ptr, SaveBlock2, playerName, save2);
    ADD_FIELD(gSaveBlock2Ptr, SaveBlock2, playerGender, save2);
    ADD_FIELD(gSaveBlock2Ptr, SaveBlock2, playerTrainerId, save2);
    ADD_FIELD(gSaveBlock2Ptr, SaveBlock2, pokedex, save2);
    ADD_FIELD(gSaveBlock2Ptr, SaveBlock2, encryptionKey, save2);
    ADD_FIELD(gPokemonStoragePtr, PokemonStorage, currentBox, storage);
    ADD_FIELD(gPokemonStoragePtr, PokemonStorage, boxes, storage);
    return memory->map.valid;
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
const char *CtrRaGame_Hash(void) { return NULL; }
#endif

#ifdef CTR_RA_DIAGNOSTIC
void CtrRaGame_Diagnostic(void)
{
    CtrRaGameMemory memory;
    static bool priorValid;
    static bool reported;
    static uint8_t priorPointers[12];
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
    }
    if (!reported || valid != priorValid || (valid && memcmp(pointers, priorPointers, sizeof(pointers)))) {
        CtrLog_Write(CTR_LOG_GAME, "RA memory diagnostic: %s (%u mapped regions; no server requests)",
                     valid ? "valid" : "unavailable", valid ? (unsigned)memory.map.count : 0u);
        if (valid)
            memcpy(priorPointers, pointers, sizeof(pointers));
        priorValid = valid;
        reported = true;
    }
}
#endif
