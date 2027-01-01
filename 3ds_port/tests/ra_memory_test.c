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
    puts("RetroAchievements memory address, bounds, overlap, ASLR and fail-closed tests passed");
    return 0;
}
