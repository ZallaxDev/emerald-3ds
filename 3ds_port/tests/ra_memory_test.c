#include "3ds_ra_memory.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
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
    puts("RetroAchievements memory address, bounds, overlap, ASLR, fingerprint and fail-closed tests passed");
    return 0;
}

