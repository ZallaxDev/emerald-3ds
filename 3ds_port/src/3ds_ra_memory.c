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


/* Independent LOCAL diagnostic of the two Apprentice accomplishments.
 * This does not evaluate, replace, repair, or award the official RA rules. */
static bool ReadLocal(const CtrRaMemory *map, uint32_t addr, uint32_t size,
                      uint32_t *value)
{
    uint8_t bytes[4];
    uint32_t out = 0;
    if (!value || size == 0 || size > sizeof(bytes)
        || CtrRaMemory_Read(map, addr, bytes, size) != size)
        return false;
    for (uint32_t i = 0; i < size; ++i)
        out |= (uint32_t)bytes[i] << (i * 8);
    *value = out;
    return true;
}

static bool OwnApprentice(const CtrRaMemory *map, uint32_t save2,
                          uint32_t playerId, uint32_t trainer)
{
    uint8_t bytes[68];
    uint32_t sum = 0, owner = 0, checksum = 0;
    /* Original Battle Tower trainer IDs 400..403 identify the four
     * Apprentice records; the original record checksum sums 16 words. */
    if (trainer < 400 || trainer >= 404
        || CtrRaMemory_Read(map, save2 + 0xDC + (trainer - 400) * 68,
                           bytes, sizeof(bytes)) != sizeof(bytes))
        return false;
    unsigned levelMode = (bytes[0] >> 5) & 3;
    if (levelMode != 1 && levelMode != 2)
        return false;
    for (unsigned j = 0; j < 64; j += 4)
        sum += (uint32_t)bytes[j] | (uint32_t)bytes[j+1] << 8
             | (uint32_t)bytes[j+2] << 16 | (uint32_t)bytes[j+3] << 24;
    for (unsigned j = 0; j < 4; ++j) {
        owner |= (uint32_t)bytes[0x34+j] << (j * 8);
        checksum |= (uint32_t)bytes[0x40+j] << (j * 8);
    }
    return checksum == sum && owner == playerId;
}

uint8_t CtrRaMemory_LocalApprenticeFrame(const CtrRaMemory *map,
                                       CtrRaLocalApprentice *state)
{
    uint32_t live, save1Guest, save2Guest, save1, save2, playerId;
    uint32_t location, opponent, outcome, candidate, partner;
    uint8_t events = 0;
    if (!state)
        return 0;
    /* If any necessary read is unavailable, discard transition history.
     * Do not fabricate bytes and do not re-arm an already reported result. */
    if (!ReadLocal(map, 0xE08, 1, &live) || !live
        || !ReadLocal(map, 0x5D8C, 4, &save1Guest)
        || !ReadLocal(map, 0x5D90, 4, &save2Guest)
        || save1Guest < CTR_RA_EWRAM_BASE
        || save2Guest < CTR_RA_EWRAM_BASE
        || !CtrRaMemory_Offset(save1Guest, 0xC, &save1)
        || !CtrRaMemory_Offset(save2Guest, 0xCD8, &save2)
        || !ReadLocal(map, save1 + 4, 2, &location)) {
        state->stable = 0;
        return 0;
    }
    /* The mapped mapGroup/mapNum bytes are little endian. Outside the
     * three relevant rooms there is no need to inspect any records. */
    location = ((location & 0xFF) << 8) | (location >> 8);
    if ((location != 0x1A08 && location != 0x1A0F && location != 0x1A11)
        || !ReadLocal(map, save2 + 0xA, 4, &playerId)
        || !ReadLocal(map, 0x40BCA, 2, &opponent)
        || !ReadLocal(map, 0x2C33A, 1, &outcome)
        || !ReadLocal(map, save2 + 0xCC0, 2, &candidate)
        || !ReadLocal(map, save2 + 0xCD6, 2, &partner)) {
        state->stable = 0;
        return 0;
    }
    bool opponentOwned = OwnApprentice(map, save2, playerId, opponent);
    bool candidateOwned = OwnApprentice(map, save2, playerId, candidate);
    if (!state->stable || state->save1 != save1 || state->save2 != save2
        || state->playerId != playerId) {
        state->stable = 1;
    } else {
        if (state->stable < 20)
            ++state->stable;
        else if (state->location == location) {
            /* Battle Tower singles/doubles and multi battle rooms. */
            if ((location == 0x1A08 || location == 0x1A11)
                && state->opponent == opponent && state->opponentOwned
                && opponentOwned && state->outcome == 0 && outcome == 1)
                events |= CTR_RA_LOCAL_APPRENTICE_DEFEATED;
            /* During partner acceptance trainerIds[6] can be overwritten
             * while trainerIds[17] receives the selected partner. Check
             * the previous candidate and the live record's ownership. */
            if (location == 0x1A0F && state->candidateOwned
                && state->partner != state->candidate
                && partner == state->candidate
                && OwnApprentice(map, save2, playerId, partner))
                events |= CTR_RA_LOCAL_APPRENTICE_PARTNERED;
        }
    }
    state->save1 = save1;
    state->save2 = save2;
    state->playerId = playerId;
    state->location = (uint16_t)location;
    state->opponent = (uint16_t)opponent;
    state->candidate = (uint16_t)candidate;
    state->partner = (uint16_t)partner;
    state->outcome = (uint8_t)outcome;
    state->opponentOwned = opponentOwned;
    state->candidateOwned = candidateOwned;
    events &= (uint8_t)~state->seen;
    state->seen |= events;
    return events;
}
