/* Real allocation-fallback and cold-cache policy, using a bounded synthetic
 * heap and controllable allocation failures. This is not an emulated 3DS
 * heap or a claim about the amount of physical memory available to a title. */
#include <assert.h>
#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "3ds.h"
#include "3ds_platform.h"
#include "resource_budgets.h"
#include "../src/voxel/voxel_arena.h"

typedef struct { void *ptr; size_t size; } Block;
static Block blocks[32];
static size_t limit, live, peak;
static unsigned calls, order[32], yields;
static void *coldCache, *assetCache;
static bool background, failNext;

static size_t HeapRoom(void) { return limit - live; }
static void *threadGetCurrent(void) { return background ? &background : NULL; }

static Block *Find(void *ptr)
{
    for (unsigned i = 0; i < sizeof(blocks) / sizeof(blocks[0]); ++i)
        if (blocks[i].ptr == ptr)
            return &blocks[i];
    assert(!"unrecognized fixture pointer");
    return NULL;
}

void *__real_malloc(size_t size)
{
    ++calls;
    if (size == 0 || size > HeapRoom() || failNext)
    {
        failNext = false;
        return NULL;
    }
    Block *entry = Find(NULL);
    entry->ptr = malloc(size);
    assert(entry->ptr);
    entry->size = size;
    live += size;
    if (live > peak) peak = live;
    return entry->ptr;
}

static void FakeFree(void *ptr)
{
    if (!ptr) return;
    Block *entry = Find(ptr);
    assert(entry->size <= live);
    live -= entry->size;
    free(ptr);
    entry->ptr = NULL;
    entry->size = 0;
}

void *__real_calloc(size_t count, size_t size)
{
    if (size && count > SIZE_MAX / size)
    {
        ++calls;
        return NULL;
    }
    void *ptr = __real_malloc(count * size);
    if (ptr) memset(ptr, 0, count * size);
    return ptr;
}

void *__real_realloc(void *old, size_t size)
{
    if (!old) return __real_malloc(size);
    ++calls;
    Block *entry = Find(old);
    if (size == 0 || size > HeapRoom() + entry->size) return NULL;
    void *ptr = realloc(old, size);
    assert(ptr);
    live = live - entry->size + size;
    if (live > peak) peak = live;
    entry->ptr = ptr;
    entry->size = size;
    return ptr;
}

void *__real_memalign(size_t alignment, size_t size)
{
    ++calls;
    if (size == 0 || size > HeapRoom()) return NULL;
    void *ptr = NULL;
    assert(posix_memalign(&ptr, alignment, size) == 0 && ptr);
    Block *entry = Find(NULL);
    entry->ptr = ptr;
    entry->size = size;
    live += size;
    if (live > peak) peak = live;
    return ptr;
}

/* Exact source region extracted from 3ds_platform.c (as the existing
 * frame-pacing test does with video/report.inc). */
#include "heap_yield.inc"

static bool YieldCold(void)
{
    assert(yields < sizeof(order) / sizeof(order[0]));
    order[yields++] = CTR_HEAP_VOXEL;
    if (!coldCache) return false;
    FakeFree(coldCache);
    coldCache = NULL;
    return true;
}
static bool YieldAssets(void)
{
    assert(yields < sizeof(order) / sizeof(order[0]));
    order[yields++] = CTR_HEAP_ASSETS;
    if (!assetCache) return false;
    FakeFree(assetCache);
    assetCache = NULL;
    return true;
}

static void Reset(size_t cap)
{
    assert(live == 0);
    limit = cap;
    calls = yields = 0;
    background = failNext = false;
    coldCache = assetCache = NULL;
    CtrPlatform_SetHeapYield(CTR_HEAP_VOXEL, NULL);
    CtrPlatform_SetHeapYield(CTR_HEAP_ASSETS, NULL);
}

static void SetPressure(size_t cold, size_t assets, size_t room)
{
    Reset(cold + assets + room);
    coldCache = __real_malloc(cold);
    assetCache = __real_malloc(assets);
    assert(coldCache && assetCache);
    CtrPlatform_SetHeapYield(CTR_HEAP_VOXEL, YieldCold);
    CtrPlatform_SetHeapYield(CTR_HEAP_ASSETS, YieldAssets);
}

static void CheckHeapYield(void)
{
    SetPressure(4096, 4096, 4096);
    void *small = __wrap_malloc(1024);
    assert(small && yields == 0);
    FakeFree(small);

    /* Cold cache is first and is the only one needed. */
    void *need = __wrap_malloc(8192);
    assert(need && yields == 1 && order[0] == CTR_HEAP_VOXEL);
    assert(!coldCache && assetCache);
    FakeFree(need);
    FakeFree(assetCache);
    assetCache = NULL;

    /* If cold is insufficient, retry it until empty, then ask assets. */
    SetPressure(4096, 4096, 4096);
    need = __wrap_calloc(3072, 4);
    assert(need && yields == 3);
    assert(order[0] == CTR_HEAP_VOXEL && order[1] == CTR_HEAP_VOXEL && order[2] == CTR_HEAP_ASSETS);
    for (unsigned i = 0; i < 12288; ++i) assert(((uint8_t *)need)[i] == 0);
    FakeFree(need);

    /* The entire asset cache must not be discarded for an impossible
     * large request, or from a worker instead of the game thread. */
    SetPressure(4096, HEAP_ASSETS_MAX, 4096);
    assert(__wrap_malloc(HEAP_ASSETS_MAX + 1u) == NULL);
    assert(assetCache && !coldCache && yields == 2);
    FakeFree(assetCache);
    assetCache = NULL;

    SetPressure(4096, 4096, 4096);
    background = true;
    assert(__wrap_malloc(12288) == NULL);
    assert(assetCache && !coldCache && yields == 2);
    background = false;
    FakeFree(assetCache);
    assetCache = NULL;

    /* Exactly the asset cutoff may be retried. */
    SetPressure(4096, HEAP_ASSETS_MAX, 4096);
    need = __wrap_memalign(128, HEAP_ASSETS_MAX);
    assert(need && (uintptr_t)need % 128u == 0 && !assetCache && !coldCache);
    FakeFree(need);

    /* Failed or zero-sized requests must not turn into spurious eviction. */
    SetPressure(4096, 4096, 4096);
    assert(__wrap_calloc(SIZE_MAX / 2u + 2u, 2u) == NULL);
    assert(yields == 0 && coldCache && assetCache);
    assert(__wrap_malloc(0) == NULL && yields == 0);
    FakeFree(coldCache);
    FakeFree(assetCache);
    coldCache = assetCache = NULL;

    Reset(4096);
    need = __wrap_malloc(4096);
    assert(need);
    memset(need, 0xA5, 4096);
    assert(__wrap_realloc(need, 8192) == NULL);
    for (unsigned i = 0; i < 4096; ++i) assert(((uint8_t *)need)[i] == 0xA5);
    FakeFree(need);
    puts("PASS: heap pressure, bounded eviction order, allocation overflow, alignment, and failed realloc data preservation");
}

/* Actual cold-cache functions extracted from ctr_voxel.c. Only the state
 * they use is represented; unrelated map/GPU behavior stays outside this
 * synthetic fixture. */
typedef struct { bool used; } ColdMesh;
static ColdMesh sCold[VOXEL_COLD_MESHES];
static VoxelArena sColdArena;
static VoxelArenaPiece sColdPieces[VOXEL_COLD_MESHES + 1u];
static LightLock sColdLock = 1;
static void *sColdBlock;
static bool sKeysOn, inBattle;
static uint32_t sFrame, sColdHoldUntil, sBakedHoldUntil;
static unsigned sColdPendingCount, bakedReleased;
static struct {
    unsigned coldYieldedMeshes, coldYields, epochGlobal, coldReleases, coldNoHeap;
} sKeyCounts;
static bool CtrVoxel_InBattle(void) { return inBattle; }
static unsigned VoxelBaked_Yield(void) { unsigned result = bakedReleased; bakedReleased = 0; return result; }
static void BakedYield(void) { (void)VoxelBaked_Yield(); }
size_t CtrPlatform_HeapRoom(void) { return HeapRoom(); }

/* The production build's linker wraps malloc. Here only the cold-code
 * region is routed through the tested wrappers and bounded fixture. */
#define malloc __wrap_malloc
#define free FakeFree
#include "cold_cache.inc"
#undef malloc
#undef free

static void CheckColdCache(void)
{
    size_t need = VOXEL_COLD_BYTES + VOXEL_COLD_HEAP_MARGIN;
    Reset(need - 1u);
    sKeysOn = true;
    sFrame = 10;
    assert(!ColdEnsureBlock());
    assert(sKeyCounts.coldNoHeap == 1 && !sColdBlock && calls == 0);
    assert(sColdHoldUntil == sFrame + VOXEL_COLD_HOLD_FRAMES);
    limit = need;
    assert(!ColdEnsureBlock() && calls == 0); /* hold-off survives new room */
    sFrame = sColdHoldUntil;
    inBattle = true;
    assert(!ColdEnsureBlock() && calls == 0);
    inBattle = false;
    assert(ColdEnsureBlock() && sColdBlock && sColdArena.size == VOXEL_COLD_BYTES);
    assert(live == VOXEL_COLD_BYTES && HeapRoom() == VOXEL_COLD_HEAP_MARGIN);
    assert(ColdEnsureBlock() && calls == 1); /* repeat is not another allocation */
    sCold[0].used = true;
    sCold[1].used = true;
    CtrPlatform_SetHeapYield(CTR_HEAP_VOXEL, ColdYield);
    /* A failed allocation asks the real cold cache to yield its block. */
    void *demand = __wrap_malloc(VOXEL_COLD_HEAP_MARGIN + 1u);
    assert(demand && !sColdBlock && sColdArena.used == 0);
    assert(sKeyCounts.coldYields == 1 && sKeyCounts.coldYieldedMeshes == 2);
    assert(!ColdEnsureBlock());
    FakeFree(demand);

    /* A cold block may return after its hold-off. Battle releases it
     * immediately and never lets it compete with battle allocations. */
    sFrame = sColdHoldUntil;
    assert(ColdEnsureBlock());
    sColdPendingCount = 1;
    bakedReleased = 1;
    CtrVoxel_ColdRelease();
    assert(!sColdBlock && live == 0 && bakedReleased == 0 && sColdPendingCount == 0);
    assert(sKeyCounts.coldReleases == 1);
    assert(!ColdEnsureBlock());

    /* Even with admission room known, a real allocator failure (e.g.
     * fragmentation) is safe and delays the next attempt. */
    sFrame = sColdHoldUntil;
    failNext = true;
    assert(!ColdEnsureBlock() && !sColdBlock && live == 0);
    assert(sKeyCounts.coldNoHeap == 2 && !ColdEnsureBlock());
    puts("PASS: cold-cache admission threshold, pressure yield, hold-off, battle release and allocation failure");
}

int main(void)
{
    CheckHeapYield();
    CheckColdCache();
    assert(live == 0);
    printf("PASS: heap fixture released everything; peak %zu bytes (synthetic only)\n", peak);
    return 0;
}
