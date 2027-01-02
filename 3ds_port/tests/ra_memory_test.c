#include "3ds_ra_memory.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>


static void Put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
}
static void Put32(uint8_t *p, uint32_t v)
{
    for (unsigned i = 0; i < 4; ++i) p[i] = (uint8_t)(v >> (8*i));
}
static void SetRecord(uint8_t *p, uint32_t owner)
{
    memset(p, 0, 68);
    p[0] = 0x21; /* level mode 1, fixture Apprentice ID 1 */
    Put32(p + 0x34, owner);
    Put32(p + 0x40, (uint32_t)p[0] + owner);
}

static void TestLocalApprentice(void)
{
    const uint32_t playerId = UINT32_C(0x12345678);
    uint8_t play = 1, p1[4], p2[4], loc[2] = {26, 8}, owner[4],
        records[4*68], ids[40], opponent[2], outcome = 0;
    CtrRaMemory map;
    CtrRaLocalApprentice local;
    Put32(p1, 0x02010000);
    Put32(p2, 0x02020000);
    Put32(owner, playerId);
    memset(records, 0, sizeof(records));
    memset(ids, 0, sizeof(ids));
    CtrRaMemory_Init(&map);
    assert(CtrRaMemory_Add(&map, 0x03000E08, &play, 1));
    assert(CtrRaMemory_Add(&map, 0x03005D8C, p1, 4));
    assert(CtrRaMemory_Add(&map, 0x03005D90, p2, 4));
    assert(CtrRaMemory_Add(&map, 0x02010004, loc, 2));
    assert(CtrRaMemory_Add(&map, 0x0202000A, owner, 4));
    assert(CtrRaMemory_Add(&map, 0x020200DC, records, sizeof(records)));
    assert(CtrRaMemory_Add(&map, 0x02020CB4, ids, sizeof(ids)));
    assert(CtrRaMemory_Add(&map, 0x02038BCA, opponent, 2));
    assert(CtrRaMemory_Add(&map, 0x0202433A, &outcome, 1));

    for (unsigned index = 0; index < 4; ++index) {
        const uint16_t id = (uint16_t)(400 + index);
        for (unsigned scenario = 0; scenario < 5; ++scenario) {
            memset(&local, 0, sizeof(local));
            memset(records, 0, sizeof(records));
            SetRecord(records + index*68,
                      scenario == 1 ? playerId + 1 : playerId);
            if (scenario == 2) records[index*68 + 0x40] ^= 1;
            Put16(opponent, id);
            loc[1] = scenario == 3 ? 5 : 8;
            outcome = scenario == 4 ? 1 : 0; /* already-completed state */
            for (unsigned i = 0; i < 25; ++i)
                assert(!CtrRaMemory_LocalApprenticeFrame(&map, &local));
            outcome = 1;
            assert(CtrRaMemory_LocalApprenticeFrame(&map, &local)
                   == (scenario == 0 ? CTR_RA_LOCAL_APPRENTICE_DEFEATED : 0));
            assert(!CtrRaMemory_LocalApprenticeFrame(&map, &local));
            /* Official notification stays denied even for a valid local check. */
            assert(!CtrRaMemory_PreviewNoticeAllowed(&map, 537238));
        }
        for (unsigned scenario = 0; scenario < 5; ++scenario) {
            memset(&local, 0, sizeof(local));
            memset(records, 0, sizeof(records));
            memset(ids, 0, sizeof(ids));
            SetRecord(records + index*68,
                      scenario == 1 ? playerId + 1 : playerId);
            if (scenario == 2) records[index*68 + 0x40] ^= 1;
            Put16(ids + 2*6, id);
            Put16(ids + 2*17, scenario == 4 ? id : 12);
            loc[1] = scenario == 3 ? 5 : 15;
            outcome = 0;
            for (unsigned i = 0; i < 25; ++i)
                assert(!CtrRaMemory_LocalApprenticeFrame(&map, &local));
            Put16(ids + 2*17, id);
            Put16(ids + 2*6, 10); /* candidate list is replaced on acceptance */
            assert(CtrRaMemory_LocalApprenticeFrame(&map, &local)
                   == (scenario == 0 ? CTR_RA_LOCAL_APPRENTICE_PARTNERED : 0));
            assert(!CtrRaMemory_LocalApprenticeFrame(&map, &local));
            assert(!CtrRaMemory_PreviewNoticeAllowed(&map, 537239));
        }
    }

    /* Invalid map/reload must discard previous outcome and selection history. */
    memset(&local, 0, sizeof(local));
    memset(records, 0, sizeof(records));
    SetRecord(records, playerId);
    Put16(opponent, 400); loc[1] = 8; outcome = 0;
    for (unsigned i = 0; i < 25; ++i)
        assert(!CtrRaMemory_LocalApprenticeFrame(&map, &local));
    map.valid = false; outcome = 1;
    assert(!CtrRaMemory_LocalApprenticeFrame(&map, &local));
    map.valid = true;
    for (unsigned i = 0; i < 25; ++i)
        assert(!CtrRaMemory_LocalApprenticeFrame(&map, &local));
    outcome = 0;
    assert(!CtrRaMemory_LocalApprenticeFrame(&map, &local));
    outcome = 1;
    assert(CtrRaMemory_LocalApprenticeFrame(&map, &local)
           == CTR_RA_LOCAL_APPRENTICE_DEFEATED);
    assert(!CtrRaMemory_LocalApprenticeFrame(NULL, &local));
    assert(local.seen == CTR_RA_LOCAL_APPRENTICE_DEFEATED);
    /* No repeated local notice within this session, even after a reload. */
    outcome = 0;
    for (unsigned i = 0; i < 25; ++i)
        assert(!CtrRaMemory_LocalApprenticeFrame(&map, &local));
    outcome = 1;
    assert(!CtrRaMemory_LocalApprenticeFrame(&map, &local));
}

/* Exercise every starting byte/length against a simple covered-byte
 * oracle. Reverse permutation also tests insertion at the head/middle. */
static void TestSortedRegionLookup(void)
{
    enum { REGIONS = CTR_RA_MAX_REGIONS, STRIDE = 5, SPAN = REGIONS * STRIDE };
    uint8_t bytes[SPAN], covered[SPAN], out[12];
    CtrRaMemory map;
    for (unsigned pass = 0; pass < 3; ++pass) {
        memset(covered, 0, sizeof(covered));
        for (unsigned i = 0; i < SPAN; ++i) bytes[i] = (uint8_t)(i*19u + 7u);
        CtrRaMemory_Init(&map);
        for (unsigned i = 0; i < REGIONS; ++i) {
            unsigned index = pass == 0 ? REGIONS-1-i : (i*37u)%REGIONS;
            unsigned size = (index%3 == 0 || pass == 2) ? STRIDE : STRIDE-1;
            unsigned start = index*STRIDE;
            assert(CtrRaMemory_Add(&map, CTR_RA_EWRAM_BASE + start, bytes+start, size));
            memset(covered+start, 1, size);
        }
        assert(map.count == REGIONS);
        for (unsigned i = 0; i < REGIONS; ++i)
            assert(map.regions[i].address == CTR_RA_IWRAM_SIZE + i*STRIDE);
        for (unsigned start = 0; start < SPAN + 1; ++start) {
            for (unsigned n = 1; n <= sizeof(out); ++n) {
                bool valid = start+n <= SPAN;
                for (unsigned k = 0; valid && k < n; ++k) valid = covered[start+k] != 0;
                memset(out, 0xa5, sizeof(out));
                assert(CtrRaMemory_Read(&map, CTR_RA_IWRAM_SIZE+start, out, n) == (valid ? n : 0));
                for (unsigned k = 0; k < sizeof(out); ++k)
                    assert(out[k] == (valid && k < n ? bytes[start+k] : 0xa5));
            }
        }
        assert(!CtrRaMemory_Add(&map, CTR_RA_EWRAM_BASE + SPAN, bytes, 1));
        assert(!map.valid);
    }
    /* Overlaps with predecessor, successor, and same starting address
     * must invalidate the map; exact adjacency is legal in either order. */
    for (unsigned i = 0; i < 3; ++i) {
        const uint32_t starts[] = {12, 17, 16};
        const uint32_t sizes[] = {5, 3, 1};
        CtrRaMemory_Init(&map);
        assert(CtrRaMemory_Add(&map, CTR_RA_EWRAM_BASE+16, bytes, 4));
        assert(!CtrRaMemory_Add(&map, CTR_RA_EWRAM_BASE+starts[i], bytes, sizes[i]));
        assert(!map.valid);
    }
    CtrRaMemory_Init(&map);
    assert(CtrRaMemory_Add(&map, CTR_RA_EWRAM_BASE, bytes+1, 1));
    assert(CtrRaMemory_Add(&map, CTR_RA_IWRAM_BASE+CTR_RA_IWRAM_SIZE-1, bytes, 1));
    assert(CtrRaMemory_Read(&map, CTR_RA_IWRAM_SIZE-1, out, 2) == 2);
    assert(out[0]==bytes[0] && out[1]==bytes[1]);
}

int main(void)
{
    TestSortedRegionLookup();
    CtrRaMemory map;
    uint32_t flat;
    uint8_t a[] = {1, 2, 3, 4}, b[] = {5, 6, 7, 8}, result[8];
    uint8_t ptr[4];
    CtrRaMemory_Init(&map);
    /* Unverified Apprentice battle notices remain blocked independent of
     * scene and even before minigame projections have been added. */
    assert(!CtrRaMemory_PreviewNoticeAllowed(&map, 537238));
    assert(!CtrRaMemory_PreviewNoticeAllowed(&map, 537239));
    assert(CtrRaMemory_PreviewNoticeAllowed(&map, 537237));
    assert(CtrRaMemory_Offset(0x03000000, 1, &flat) && flat == 0);
    assert(CtrRaMemory_Offset(0x02000000, 1, &flat) && flat == 0x8000);
    assert(!CtrRaMemory_Offset(0x0203ffff, 2, &flat));
    assert(!CtrRaMemory_Offset(0x0e000000, 1, &flat));
    assert(!CtrRaMemory_Offset(0xffffffff, 2, &flat));
    assert(!CtrRaMemory_Offset(0x03000000, 0, &flat));
    assert(CtrRaMemory_Add(&map, 0x02000010, a, 4));
    assert(CtrRaMemory_Add(&map, 0x02000014, b, 4));
    assert(CtrRaMemory_Read(&map, 0x8010, result, 8) == 8);
    assert(!memcmp(result, "\1\2\3\4\5\6\7\10", 8));
    memset(result, 0xaa, sizeof(result));
    assert(!CtrRaMemory_Read(&map, 0x8011, result, 8));
    for (unsigned i = 0; i < sizeof(result); ++i) assert(result[i] == 0xaa);
    assert(!CtrRaMemory_Read(&map, 0xffffffff, result, 2));
    assert(!CtrRaMemory_Read(&map, 0x8010, result, 0));
    assert(!CtrRaMemory_Add(&map, 0x02000012, a, 4));
    assert(!CtrRaMemory_Read(&map, 0x8010, result, 1));
    CtrRaMemory_Init(&map);
    assert(CtrRaMemory_Add(&map, 0x03000020, a, 4));
    assert(CtrRaMemory_Read(&map, 0x20, result, 4) == 4);
    a[1] = 42;
    assert(CtrRaMemory_Read(&map, 0x21, result, 1) == 1 && result[0] == 42);
    assert(CtrRaMemory_GuestPointer(0x02010000, 32, 0x1000000, 0x100000c, 160, ptr));
    assert(!memcmp(ptr, "\x0c\x00\x01\x02", 4));
    assert(!CtrRaMemory_GuestPointer(0x02010000, 32, 0x1000000, 0, 160, ptr));
    assert(!CtrRaMemory_GuestPointer(0x02010000, 32, 0x1000000, 0x1000001, 160, ptr));
    assert(!CtrRaMemory_GuestPointer(0x02010000, 32, 0x1000000, 0x1000084, 160, ptr));
    assert(!CtrRaMemory_GuestPointer(0x0203fffe, 32, 0x1000000, 0x1000000, 160, ptr));
    CtrRaMemory_Init(&map);
    for (unsigned i = 0; i < CTR_RA_MAX_REGIONS; ++i)
        assert(CtrRaMemory_Add(&map, 0x03000000 + i, a, 1));
    assert(!CtrRaMemory_Add(&map, 0x03000000 + CTR_RA_MAX_REGIONS, a, 1));
    /* Only the four documented heap projections exist, never arbitrary
     * adjacent native heap data. Test inactive -> slots -> blender ->
     * inactive and deny impossible simultaneous scenes. */
    CtrRaMemory_Init(&map);
    assert(CtrRaMemory_AddMinigames(&map, false, 99, 0xffff, false, 99, 0xffff));
    assert(map.count == 4);
    assert(CtrRaMemory_Read(&map, 0xade0, result, 1) == 1 && result[0] == 0);
    assert(CtrRaMemory_Read(&map, 0xadee, result, 2) == 2 && result[0] == 0 && result[1] == 0);
    assert(CtrRaMemory_Read(&map, 0xae43, result, 1) == 1 && result[0] == 0);
    assert(CtrRaMemory_Read(&map, 0xae5c, result, 2) == 2 && result[0] == 0 && result[1] == 0);
    assert(!CtrRaMemory_PreviewNoticeAllowed(&map, 537229));
    assert(!CtrRaMemory_PreviewNoticeAllowed(&map, 537231));
    assert(CtrRaMemory_PreviewNoticeAllowed(&map, 1));
    assert(!CtrRaMemory_PreviewNoticeAllowed(&map, 537238));
    assert(!CtrRaMemory_PreviewNoticeAllowed(&map, 537239));
    assert(CtrRaMemory_PreviewNoticeAllowed(&map, 537237));
    assert(!CtrRaMemory_Read(&map, 0xade1, result, 1));
    assert(!CtrRaMemory_Read(&map, 0xade0, result, 2));
    CtrRaMemory_Init(&map);
    assert(CtrRaMemory_AddMinigames(&map, true, 0x0f, 0x1234, false, 0xff, 0xffff));
    assert(CtrRaMemory_Read(&map, 0xade0, result, 1) == 1 && result[0] == 0x0f);
    assert(CtrRaMemory_Read(&map, 0xadee, result, 2) == 2 && result[0] == 0x34 && result[1] == 0x12);
    assert(CtrRaMemory_Read(&map, 0xae43, result, 1) == 1 && result[0] == 0);
    assert(CtrRaMemory_PreviewNoticeAllowed(&map, 537229));
    assert(!CtrRaMemory_PreviewNoticeAllowed(&map, 537238));
    assert(!CtrRaMemory_PreviewNoticeAllowed(&map, 537239));
    assert(!CtrRaMemory_PreviewNoticeAllowed(&map, 537231));
    CtrRaMemory_Init(&map);
    assert(CtrRaMemory_AddMinigames(&map, false, 0x0f, 0x1234, true, 5, 4));
    assert(CtrRaMemory_Read(&map, 0xae43, result, 1) == 1 && result[0] == 5);
    assert(CtrRaMemory_Read(&map, 0xae5c, result, 2) == 2 && result[0] == 4 && result[1] == 0);
    assert(CtrRaMemory_Read(&map, 0xadee, result, 2) == 2 && result[0] == 0 && result[1] == 0);
    assert(!CtrRaMemory_PreviewNoticeAllowed(&map, 537229));
    assert(CtrRaMemory_PreviewNoticeAllowed(&map, 537231));
    assert(!CtrRaMemory_PreviewNoticeAllowed(&map, 537238));
    assert(!CtrRaMemory_PreviewNoticeAllowed(&map, 537239));
    CtrRaMemory_Init(&map);
    assert(CtrRaMemory_AddMinigames(&map, false, 0, 0, false, 0, 0));
    assert(CtrRaMemory_Read(&map, 0xae5c, result, 2) == 2 && result[0] == 0 && result[1] == 0);
    assert(!CtrRaMemory_PreviewNoticeAllowed(&map, 537231));
    CtrRaMemory_Init(&map);
    assert(!CtrRaMemory_AddMinigames(&map, true, 1, 1, true, 1, 1));
    assert(!map.valid && !CtrRaMemory_PreviewNoticeAllowed(&map, 537229));
    CtrRaMemory_Init(&map);
    assert(CtrRaMemory_Add(&map, CTR_RA_EWRAM_BASE + 0x2DE0, a, 1));
    assert(!CtrRaMemory_AddMinigames(&map, false, 0, 0, false, 0, 0));
    assert(!map.valid);
    CtrRaMemory_Init(&map);
    uint64_t fingerprint = UINT64_C(42);
    uint8_t hello[] = { 'h', 'e', 'l', 'l', 'o' };
    assert(CtrRaMemory_Add(&map, 0x03000000, hello, sizeof(hello)));
    assert(CtrRaMemory_Fingerprint(&map, 0, sizeof(hello), &fingerprint));
    assert(fingerprint == UINT64_C(0xa430d84680aabd0b));
    assert(!CtrRaMemory_Fingerprint(&map, 0, 6, &fingerprint));
    assert(fingerprint == UINT64_C(0xa430d84680aabd0b));
    TestLocalApprentice();
    puts("RetroAchievements memory address, bounds, overlap, ASLR, fingerprint and fail-closed tests passed");
    return 0;
}

