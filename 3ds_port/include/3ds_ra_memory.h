#ifndef CTR_RA_MEMORY_H
#define CTR_RA_MEMORY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* RetroAchievements' GBA address space: IWRAM, EWRAM, then save RAM.
 * The native port has no corresponding contiguous RAM allocation.
 * Only explicitly reviewed, currently valid regions may be read. */
#define CTR_RA_IWRAM_BASE UINT32_C(0x03000000)
#define CTR_RA_EWRAM_BASE UINT32_C(0x02000000)
#define CTR_RA_IWRAM_SIZE UINT32_C(0x8000)
#define CTR_RA_EWRAM_SIZE UINT32_C(0x40000)
#define CTR_RA_MEMORY_SIZE (CTR_RA_IWRAM_SIZE + CTR_RA_EWRAM_SIZE)
#define CTR_RA_MAX_REGIONS 128

typedef struct {
    uint32_t address; /* flattened RetroAchievements address */
    uint32_t size;
    const uint8_t *bytes;
} CtrRaRegion;

typedef struct {
    CtrRaRegion regions[CTR_RA_MAX_REGIONS]; /* sorted by flattened address */
    size_t count;
    bool valid;
    /* Semantic projection of four documented English minigame fields;
     * stable storage even while the corresponding scene is inactive. */
    bool minigameProjectionEnabled, slotActive, blenderActive;
    uint8_t slotState, slotPayout[2], blenderEndState, blenderPlayers[2];
} CtrRaMemory;

void CtrRaMemory_Init(CtrRaMemory *map);
/* Reject unmapped addresses including save RAM (not supported yet). */
bool CtrRaMemory_Offset(uint32_t gba, uint32_t size, uint32_t *offset);
/* Reject aliasing, overlaps, empty ranges, and overflow; failure invalidates
 * the map until Init. Pointers are owned by the caller, not the map. */
bool CtrRaMemory_Add(CtrRaMemory *map, uint32_t gba, const void *bytes, uint32_t size);
/* Add only the documented English minigame fields. Inactive fields are
 * explicitly inactive, not a claim to reproduce arbitrary GBA heap bytes.
 * A slot and blender scene cannot both be active. */
bool CtrRaMemory_AddMinigames(CtrRaMemory *map, bool slotActive, uint8_t slotState,
                              uint16_t slotPayout, bool blenderActive,
                              uint8_t blenderEndState, uint16_t blenderPlayers);
/* Guard unverified official preview notices and known scene-dependent rules. */
bool CtrRaMemory_PreviewNoticeAllowed(const CtrRaMemory *map, uint32_t achievementId);
/* Local diagnosis only: never feed these observations to the official
 * evaluation or award path. Initialized to zero for each preview session. */
enum {
    CTR_RA_LOCAL_APPRENTICE_DEFEATED = 1,
    CTR_RA_LOCAL_APPRENTICE_PARTNERED = 2
};
typedef struct {
    uint32_t save1, save2, playerId;
    uint16_t location, opponent, candidate, partner;
    uint8_t outcome, stable, seen;
    bool opponentOwned, candidateOwned;
} CtrRaLocalApprentice;
uint8_t CtrRaMemory_LocalApprenticeFrame(const CtrRaMemory *map,
                                       CtrRaLocalApprentice *state);
/* Validate the entire request before copying any bytes. Never fill gaps with
 * guessed zero values: this could cause incorrect achievement unlocks. */
uint32_t CtrRaMemory_Read(const CtrRaMemory *map, uint32_t address, void *out, uint32_t size);
/* Local comparison fingerprint, not a cryptographic or privacy guarantee.
 * A complete read is required and the output is unchanged on failure. */
bool CtrRaMemory_Fingerprint(const CtrRaMemory *map, uint32_t address,
                             uint32_t size, uint64_t *out);
/* Reconstruct an original guest pointer using the live offset within the
 * corresponding native ASLR allocation; never expose the native address. */
bool CtrRaMemory_GuestPointer(uint32_t gbaBase, uint32_t nativeBlockSize,
                            uintptr_t nativeBase, uintptr_t live,
                            uint32_t allocationSize, uint8_t out[4]);
#endif

