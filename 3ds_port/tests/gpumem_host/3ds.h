#ifndef CTR_TEST_3DS_H
#define CTR_TEST_3DS_H
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* libctru's 6 MiB VRAM mapping (two 3 MiB banks, neither can be spanned).
 * These are GPU address tokens only; the fixture never dereferences them. */
#define OS_VRAM_VADDR 0x1F000000u
#define OS_VRAM_SIZE 0x600000u
typedef enum { VRAM_ALLOC_A = 1, VRAM_ALLOC_B = 2, VRAM_ALLOC_ANY = 3 } vramAllocPos;

typedef int LightLock;
static inline void LightLock_Lock(LightLock *lock)
{
    assert(*lock == 1);
    *lock = 0;
}
static inline void LightLock_Unlock(LightLock *lock)
{
    assert(*lock == 0);
    *lock = 1;
}

uint32_t vramSpaceFree(void);
uint32_t linearSpaceFree(void);
#endif
