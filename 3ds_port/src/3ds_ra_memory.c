#include "3ds_ra_memory.h"

#include <string.h>

void CtrRaMemory_Init(CtrRaMemory *map)
{
    if (map != NULL) {
        memset(map, 0, sizeof(*map));
        map->valid = true;
    }
}

bool CtrRaMemory_AddMinigames(CtrRaMemory *map, bool slotActive, uint8_t slotState,
                              uint16_t slotPayout, bool blenderActive,
                              uint8_t blenderEndState, uint16_t blenderPlayers)
{
    if (!map || !map->valid)
        return false;
    if ((slotActive && blenderActive) || map->minigameProjectionEnabled) {
        map->valid = false;
        return false;
    }
    /* Confirmed by the official Emerald code notes: 0xADE0, 0xADEE,
     * 0xAE43 and 0xAE5C in the flattened GBA address space. Native heap
     * placement is irrelevant. No adjacent heap bytes are exposed. */
    map->slotActive = slotActive;
    map->blenderActive = blenderActive;
    map->slotState = slotActive ? slotState : 0;
    map->slotPayout[0] = slotActive ? (uint8_t)slotPayout : 0;
    map->slotPayout[1] = slotActive ? (uint8_t)(slotPayout >> 8) : 0;
    map->blenderEndState = blenderActive ? blenderEndState : 0;
    map->blenderPlayers[0] = blenderActive ? (uint8_t)blenderPlayers : 0;
    map->blenderPlayers[1] = blenderActive ? (uint8_t)(blenderPlayers >> 8) : 0;
    if (!CtrRaMemory_Add(map, CTR_RA_EWRAM_BASE + 0x2DE0, &map->slotState, 1)
        || !CtrRaMemory_Add(map, CTR_RA_EWRAM_BASE + 0x2DEE, map->slotPayout, 2)
        || !CtrRaMemory_Add(map, CTR_RA_EWRAM_BASE + 0x2E43, &map->blenderEndState, 1)
        || !CtrRaMemory_Add(map, CTR_RA_EWRAM_BASE + 0x2E5C, map->blenderPlayers, 2))
        return false;
    map->minigameProjectionEnabled = true;
    return true;
}

bool CtrRaMemory_PreviewNoticeAllowed(const CtrRaMemory *map, uint32_t achievementId)
{
    if (!map || !map->valid)
        return false;
    /* The current official Apprentice battle definitions performed indirect
     * reads outside work RAM in both the original reference and this bridge
     * in controlled opponent-ID tests. Do not announce an unverified
     * candidate, even if a different trainer ID happens to land in RAM.
     * The offline developer evaluator remains available to investigate these
     * definitions; remove this guard only after contextual validation. */
    if (achievementId == 537238 || achievementId == 537239)
        return false;
    if (!map->minigameProjectionEnabled)
        return true;
    if (achievementId == 537229)
        return map->slotActive;
    if (achievementId == 537231)
        return map->blenderActive;
    return true;
}

bool CtrRaMemory_Offset(uint32_t gba, uint32_t size, uint32_t *offset)
{
    uint32_t start, limit, flat;
    if (offset == NULL || size == 0)
        return false;
    if (gba >= CTR_RA_IWRAM_BASE && gba - CTR_RA_IWRAM_BASE < CTR_RA_IWRAM_SIZE) {
        start = gba - CTR_RA_IWRAM_BASE;
        limit = CTR_RA_IWRAM_SIZE;
        flat = start;
    } else if (gba >= CTR_RA_EWRAM_BASE && gba - CTR_RA_EWRAM_BASE < CTR_RA_EWRAM_SIZE) {
        start = gba - CTR_RA_EWRAM_BASE;
        limit = CTR_RA_EWRAM_SIZE;
        flat = CTR_RA_IWRAM_SIZE + start;
    } else {
        return false;
    }
    if (size > limit - start)
        return false;
    *offset = flat;
    return true;
}

bool CtrRaMemory_Add(CtrRaMemory *map, uint32_t gba, const void *bytes, uint32_t size)
{
    uint32_t address;
    size_t i;
    if (map == NULL || !map->valid)
        return false;
    if (bytes == NULL || map->count >= CTR_RA_MAX_REGIONS ||
        !CtrRaMemory_Offset(gba, size, &address))
        goto invalid;
    for (i = 0; i < map->count; ++i) {
        const CtrRaRegion *r = &map->regions[i];
        if (address < r->address + r->size && r->address < address + size)
            goto invalid;
    }
    map->regions[map->count++] = (CtrRaRegion){address, size, bytes};
    return true;
invalid:
    map->valid = false;
    return false;
}

static const CtrRaRegion *Find(const CtrRaMemory *map, uint32_t address)
{
    size_t i;
    for (i = 0; i < map->count; ++i) {
        const CtrRaRegion *r = &map->regions[i];
        if (address >= r->address && address - r->address < r->size)
            return r;
    }
    return NULL;
}

uint32_t CtrRaMemory_Read(const CtrRaMemory *map, uint32_t address, void *out, uint32_t size)
{
    uint32_t position, left;
    unsigned pass;
    uint8_t *dest = out;
    if (!map || !map->valid || !out || !size || address >= CTR_RA_MEMORY_SIZE ||
        size > CTR_RA_MEMORY_SIZE - address)
        return 0;
    /* First pass validates; second copies. All access is on the game thread. */
    for (pass = 0; pass < 2; ++pass) {
        position = address;
        left = size;
        while (left) {
            const CtrRaRegion *r = Find(map, position);
            uint32_t at, chunk;
            if (!r)
                return 0;
            at = position - r->address;
            chunk = r->size - at;
            if (chunk > left)
                chunk = left;
            if (pass)
                memcpy(dest + (position - address), r->bytes + at, chunk);
            position += chunk;
            left -= chunk;
        }
    }
    return size;
}

bool CtrRaMemory_GuestPointer(uint32_t gbaBase, uint32_t nativeBlockSize,
                            uintptr_t nativeBase, uintptr_t live,
                            uint32_t allocationSize, uint8_t out[4])
{
    uint32_t guest, flat;
    uintptr_t delta;
    if (!out || !nativeBase || !live || live < nativeBase ||
        nativeBlockSize == 0 || allocationSize < nativeBlockSize ||
        !CtrRaMemory_Offset(gbaBase, allocationSize, &flat))
        return false;
    delta = live - nativeBase;
    if ((delta & 3) || delta > allocationSize - nativeBlockSize)
        return false;
    guest = gbaBase + (uint32_t)delta;
    out[0] = (uint8_t)guest;
    out[1] = (uint8_t)(guest >> 8);
    out[2] = (uint8_t)(guest >> 16);
    out[3] = (uint8_t)(guest >> 24);
    return true;
}

bool CtrRaMemory_Fingerprint(const CtrRaMemory *map, uint32_t address,
                             uint32_t size, uint64_t *out)
{
    uint8_t bytes[128];
    uint64_t hash = UINT64_C(14695981039346656037);
    if (!out || !size || address >= CTR_RA_MEMORY_SIZE || size > CTR_RA_MEMORY_SIZE - address)
        return false;
    while (size) {
        uint32_t n = size < sizeof(bytes) ? size : sizeof(bytes);
        if (CtrRaMemory_Read(map, address, bytes, n) != n)
            return false;
        for (uint32_t i = 0; i < n; ++i) {
            hash ^= bytes[i];
            hash *= UINT64_C(1099511628211);
        }
        address += n;
        size -= n;
    }
    *out = hash;
    return true;
}

