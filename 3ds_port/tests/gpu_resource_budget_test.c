/*
 * ROM-free host test of the real port's GPU allocation accounting using a
 * synthetic, two-bank VRAM allocator with libctru's documented mapping.
 * Linear memory's deliberately small fixture capacity is not a 3DS limit.
 * No GPU or physical console performance is simulated.
 */
#include <assert.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include "resource_budgets.h"
#include "../src/3ds_gpumem.c"
#include "../src/voxel/voxel_arena.h"

#define UNIT 128u
#define KIB 1024u
#define BANK (OS_VRAM_SIZE / 2u)
#define VUNITS (OS_VRAM_SIZE / UNIT)
#define LINEAR_FIXTURE_BYTES (2u * 1024u * 1024u)
#define LUNITS (LINEAR_FIXTURE_BYTES / UNIT)
#define LBASE 0x30000000u
#define FIXTURE_RECORDS 512u

_Static_assert(VOXEL_CHUNK_VRAM_BUDGET % UNIT == 0 &&
               VOXEL_PAGE_VRAM_BUDGET % UNIT == 0, "VRAM arena alignment");
_Static_assert(VOXEL_CHUNK_VRAM_BUDGET <= BANK &&
               VOXEL_PAGE_VRAM_BUDGET <= BANK, "Each arena must fit a VRAM bank");
/* ctr_voxel.c documents the live demand of two 512 KiB pages and a 64 KiB
 * small page near Slateport and the Battle Frontier. Retain that capacity. */
_Static_assert(VOXEL_PAGE_VRAM_BUDGET >= (512u + 512u + 64u) * KIB,
               "Building page arena must still fit documented scene demand");
_Static_assert(VOXEL_COLD_BYTES > 0 && VOXEL_COLD_HEAP_MARGIN > 0,
               "Cold heap cache and spare heap threshold must be positive");

typedef struct {
    uint8_t *used;
    unsigned units;
    uintptr_t base;
} FixturePool;
typedef struct {
    void *ptr;
    FixturePool *pool;
    unsigned first, units;
} FixtureRecord;
static uint8_t vramMap[VUNITS], linearMap[LUNITS];
static FixturePool vram = {vramMap, VUNITS, OS_VRAM_VADDR};
static FixturePool linear = {linearMap, LUNITS, LBASE};
static FixtureRecord allocations[FIXTURE_RECORDS];
static unsigned logFailures, nested;

static unsigned FreeUnits(FixturePool *pool, unsigned lo, unsigned hi)
{
    unsigned freeUnits = 0;
    for (unsigned i = lo; i < hi; i++)
        freeUnits += pool->used[i] == 0;
    return freeUnits;
}

uint32_t vramSpaceFree(void) { return FreeUnits(&vram, 0, VUNITS) * UNIT; }
uint32_t linearSpaceFree(void) { return FreeUnits(&linear, 0, LUNITS) * UNIT; }

static unsigned Largest(FixturePool *pool, unsigned lo, unsigned hi)
{
    unsigned longest = 0, run = 0;
    for (unsigned i = lo; i < hi; i++)
    {
        run = pool->used[i] ? 0 : run + 1;
        if (run > longest) longest = run;
    }
    return longest * UNIT;
}

static uint32_t MaxBankGap(void)
{
    unsigned a = Largest(&vram, 0, VUNITS / 2u), b = Largest(&vram, VUNITS / 2u, VUNITS);
    return a > b ? a : b;
}

static void *AllocBetween(FixturePool *pool, size_t size, size_t align, unsigned lo, unsigned hi)
{
    if (size == 0 || size > (hi - lo) * UNIT || align == 0 || (align & (align - 1u)))
        return NULL;
    unsigned units = (unsigned)((size + UNIT - 1u) / UNIT);
    for (unsigned i = lo; i + units <= hi; i++)
    {
        uintptr_t address = pool->base + i * UNIT;
        if (address % align != 0) continue;
        unsigned n = 0;
        while (n < units && !pool->used[i+n]) ++n;
        if (n != units) { i += n; continue; }
        unsigned slot = 0;
        while (slot < FIXTURE_RECORDS && allocations[slot].ptr != NULL) ++slot;
        assert(slot < FIXTURE_RECORDS);
        memset(pool->used + i, 1, units);
        allocations[slot] = (FixtureRecord){(void *)address, pool, i, units};
        return allocations[slot].ptr;
    }
    return NULL;
}

static void Release(void *p)
{
    if (!p) return;
    for (unsigned i = 0; i < FIXTURE_RECORDS; i++)
        if (allocations[i].ptr == p)
        {
            FixtureRecord r = allocations[i];
            memset(r.pool->used + r.first, 0, r.units);
            allocations[i].ptr = NULL;
            return;
        }
    assert(!"unknown fixture block");
}

void *__real_vramMemAlignAt(size_t size, size_t align, vramAllocPos pos)
{
    void *p = NULL;
    if (pos != VRAM_ALLOC_B &&
        (pos == VRAM_ALLOC_A || FreeUnits(&vram, 0, VUNITS / 2u) >= FreeUnits(&vram, VUNITS / 2u, VUNITS)))
    {
        p = AllocBetween(&vram, size, align, 0, VUNITS / 2u);
        if (p || pos == VRAM_ALLOC_A) return p;
        return AllocBetween(&vram, size, align, VUNITS / 2u, VUNITS);
    }
    p = AllocBetween(&vram, size, align, VUNITS / 2u, VUNITS);
    if (p || pos == VRAM_ALLOC_B) return p;
    return AllocBetween(&vram, size, align, 0, VUNITS / 2u);
}
void *__real_vramMemAlign(size_t size, size_t align) { return __real_vramMemAlignAt(size, align, VRAM_ALLOC_ANY); }
void *__real_vramAlloc(size_t size) { return __real_vramMemAlign(size, UNIT); }
void *__real_vramAllocAt(size_t size, vramAllocPos pos) { return __real_vramMemAlignAt(size, UNIT, pos); }
void *__real_vramRealloc(void *mem, size_t size)
{
    /* libctru currently returns NULL. The old live block remains valid. */
    (void)mem;
    (void)size;
    return NULL;
}
void __real_vramFree(void *mem) { Release(mem); }
void *__real_linearMemAlign(size_t bytes, size_t align) { return AllocBetween(&linear, bytes, align, 0, LUNITS); }
void *__real_linearAlloc(size_t bytes) { return __real_linearMemAlign(bytes, UNIT); }
void *__real_linearRealloc(void *mem, size_t size) { (void)mem; (void)size; return NULL; }
void __real_linearFree(void *mem) { Release(mem); }

bool __real_C3D_TexInitWithParams(C3D_Tex *tex, C3D_TexCube *cube, C3D_TexInitParams p)
{
    (void)cube;
    tex->data = __wrap_vramAlloc(p.bytes);
    /* Fake a nested wrapped allocator accounting for the same pointer. */
    if (tex->data && nested)
        Added(tex->data, p.bytes, POOL_VRAM, 0x1234);
    return tex->data != NULL;
}
C3D_RenderTarget *__real_C3D_RenderTargetCreate(int width, int height, GPU_COLORBUF colorFmt, C3D_DEPTHTYPE depthFmt)
{
    (void)width; (void)height; (void)colorFmt; (void)depthFmt;
    return NULL;
}
C3D_RenderTarget *__real_C3D_RenderTargetCreateFromTex(C3D_Tex *tex, GPU_TEXFACE face, int level, C3D_DEPTHTYPE depthFmt)
{
    (void)tex; (void)face; (void)level; (void)depthFmt;
    return NULL;
}
bool CtrLog_Enabled(void) { return true; }
void CtrLog_Write(CtrLogCategory category, const char *format, ...)
{
    (void)category;
    char buffer[512];
    va_list args;
    va_start(args, format);
    int n = vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    assert(n >= 0 && n < (int)sizeof(buffer));
    if (strstr(buffer, "GPUMEM fail")) ++logFailures;
}

static void CheckAccounting(void)
{
    /* All tested requests are whole allocator units. This is stronger than
     * production tracking (which reports request bytes, not allocator padding). */
    assert(sStats.vram.live == OS_VRAM_SIZE - vramSpaceFree());
    assert(sStats.linear.live == LINEAR_FIXTURE_BYTES - linearSpaceFree());
    assert(sStats.vram.peak <= OS_VRAM_SIZE);
    assert(sStats.linear.peak <= LINEAR_FIXTURE_BYTES);
    assert(sStats.untracked == 0);
    unsigned liveV = 0, liveL = 0;
    for (unsigned i = 0; i < FIXTURE_RECORDS; i++)
        if (allocations[i].ptr)
        {
            if (allocations[i].pool == &vram) ++liveV;
            else ++liveL;
        }
    assert(sStats.vram.count == liveV && sStats.linear.count == liveL);
}

static void CheckEmpty(void)
{
    CheckAccounting();
    assert(sStats.vram.live == 0 && sStats.linear.live == 0);
    assert(sStats.vram.count == 0 && sStats.linear.count == 0);
    assert(CtrGpuMem_LargestVram() == BANK);
}

static void CheckSceneCycles(void)
{
    /* Use actual arena capacities; blocked reserves below are only fixture
     * pressure, NOT measurements of game framebuffer/driver allocations. */
    const unsigned rounds = 32;
    static uint8_t pageBacking[VOXEL_PAGE_VRAM_BUDGET];
    VoxelArenaPiece pagePieces[VOXEL_PAGE_PIECES];
    for (unsigned i = 0; i < rounds; i++)
    {
        void *screenA = __wrap_vramAllocAt(512u * KIB, VRAM_ALLOC_A);
        void *screenB = __wrap_vramAllocAt(512u * KIB, VRAM_ALLOC_B);
        assert(screenA && screenB);
        void *chunks = __wrap_vramAlloc(VOXEL_CHUNK_VRAM_BUDGET);
        void *pages = __wrap_vramAlloc(VOXEL_PAGE_VRAM_BUDGET);
        assert(chunks && pages);
        void *staging = __wrap_linearMemAlign(128u * KIB, UNIT);
        assert(staging);
        VoxelArena arena;
        VoxelArena_Init(&arena, pageBacking, sizeof(pageBacking), UNIT, pagePieces, VOXEL_PAGE_PIECES);
        void *large1 = VoxelArena_Alloc(&arena, 512u * KIB, false);
        void *large2 = VoxelArena_Alloc(&arena, 512u * KIB, false);
        void *small = VoxelArena_Alloc(&arena, 64u * KIB, true);
        assert(large1 && large2 && small);
        assert(arena.used == (512u + 512u + 64u) * KIB && arena.used <= arena.size);
        VoxelArena_Free(&arena, large1);
        assert(VoxelArena_LargestGap(&arena) >= 512u * KIB);
        assert(VoxelArena_Alloc(&arena, 512u * KIB, false) == large1);
        VoxelArena_Free(&arena, large2);
        VoxelArena_Free(&arena, large1);
        VoxelArena_Free(&arena, small);
        assert(arena.used == 0 && VoxelArena_LargestGap(&arena) == sizeof(pageBacking));
        C3D_Tex tex = {0};
        nested = 1;
        assert(__wrap_C3D_TexInitWithParams(&tex, NULL, (C3D_TexInitParams){256u * KIB}));
        nested = 0;
        CheckAccounting();
        assert(sStats.vram.count == 5 && sStats.linear.count == 1);
        assert(sStats.vram.live == 2u * 512u * KIB + VOXEL_CHUNK_VRAM_BUDGET + VOXEL_PAGE_VRAM_BUDGET + 256u * KIB);
        assert(CtrGpuMem_LargestVram() == MaxBankGap());
        __wrap_vramFree(tex.data);
        __wrap_linearFree(staging);
        __wrap_vramFree(pages);
        __wrap_vramFree(chunks);
        __wrap_vramFree(screenA);
        __wrap_vramFree(screenB);
        CheckEmpty();
    }
    printf("PASS: %u scene pressure/park-unpark cycles; VRAM peak %u KiB, synthetic linear peak %u KiB\n",
           rounds, sStats.vram.peak / KIB, sStats.linear.peak / KIB);
}

static void CheckFragmentation(void)
{
    void *a = __wrap_vramAllocAt(BANK - 512u * KIB, VRAM_ALLOC_A);
    void *b = __wrap_vramAllocAt(512u * KIB, VRAM_ALLOC_B);
    void *c = __wrap_vramAllocAt(BANK - 512u * KIB, VRAM_ALLOC_B);
    assert(a && b && c);
    /* Freeing B's lower 512 KiB would leave 1 MiB at the bank boundary,
     * but the real allocator cannot span it. */
    assert(CtrGpuMem_LargestVramWithout(&b, 1) == 512u * KIB);
    __wrap_vramFree(b);
    assert(vramSpaceFree() == 1024u * KIB && CtrGpuMem_LargestVram() == 512u * KIB);
    unsigned fails = sStats.vram.failures;
    assert(__wrap_vramAlloc(512u * KIB + UNIT) == NULL);
    assert(sStats.vram.failures == fails + 1 && logFailures > 0);
    CheckAccounting();
    __wrap_vramFree(a);
    __wrap_vramFree(c);
    CheckEmpty();
}

static uint32_t Random32(uint32_t *seed)
{
    *seed = *seed * 1664525u + 1013904223u;
    return *seed;
}

static void CheckMixedChurn(void)
{
    enum { SLOTS = 96, ROUNDS = 2000 };
    struct { void *ptr; bool isLinear; } live[SLOTS] = {{0}};
    uint32_t seed = 0x41524D31u;
    for (unsigned i = 0; i < ROUNDS; i++)
    {
        unsigned slot = Random32(&seed) % SLOTS;
        if (live[slot].ptr)
        {
            if (live[slot].isLinear) __wrap_linearFree(live[slot].ptr);
            else __wrap_vramFree(live[slot].ptr);
            live[slot].ptr = NULL;
        }
        else
        {
            /* Small enough to create many hash-table collisions and holes. */
            unsigned size = (1u + Random32(&seed) % 512u) * UNIT;
            live[slot].isLinear = (Random32(&seed) >> 20) & 1u;
            live[slot].ptr = live[slot].isLinear ? __wrap_linearAlloc(size) : __wrap_vramAlloc(size);
        }
        CheckAccounting();
        if (i % 25u == 0) assert(CtrGpuMem_LargestVram() == MaxBankGap());
    }
    for (unsigned i = 0; i < SLOTS; i++)
        if (live[i].ptr)
        {
            if (live[i].isLinear) __wrap_linearFree(live[i].ptr);
            else __wrap_vramFree(live[i].ptr);
        }
    CheckEmpty();
    printf("PASS: %u deterministic allocation/free operations, exact accounting and bank-gap probes\n", ROUNDS);
}

static void CheckFailedRealloc(void)
{
    void *v = __wrap_vramAlloc(4096u), *l = __wrap_linearAlloc(4096u);
    assert(v && l);
    unsigned vfail = sStats.vram.failures, lfail = sStats.linear.failures;
    assert(__wrap_vramRealloc(v, 8192u) == NULL);
    assert(__wrap_linearRealloc(l, 8192u) == NULL);
    assert(sStats.vram.failures == vfail + 1 && sStats.linear.failures == lfail + 1);
    /* A rejected realloc does not free the original allocation or change live. */
    assert(sStats.vram.live == 4096u && sStats.linear.live == 4096u);
    CheckAccounting();
    __wrap_vramFree(v);
    __wrap_linearFree(l);
    CheckEmpty();
}

int main(void)
{
    CheckEmpty();
    CheckSceneCycles();
    CheckFragmentation();
    CheckMixedChurn();
    CheckFailedRealloc();
    CtrGpuMem_Report("synthetic budget test");
    puts("PASS: bounded GPU memory accounting, allocation failures and full cleanup");
    return 0;
}
