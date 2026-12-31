#ifndef TEST_CITRO2D_H
#define TEST_CITRO2D_H
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
typedef unsigned int u32;
typedef struct { void *data; } C3D_Tex;
#define GPU_RGBA5551 0
#define GPU_NEAREST 0
#define GPU_CLAMP_TO_EDGE 0
#define R_FAILED(x) ((x) < 0)
extern unsigned allocations, uploads;
static inline void *linearAlloc(size_t n) { return malloc(n); }
static inline void linearFree(void *p) { free(p); }
static inline bool C3D_TexInitVRAM(C3D_Tex *t, unsigned w, unsigned h, int fmt)
{ (void)fmt; ++allocations; return (t->data = malloc(w*h*2)) != NULL; }
static inline void C3D_TexDelete(C3D_Tex *t) { free(t->data); t->data = NULL; }
static inline void C3D_TexSetFilter(C3D_Tex *t, int a, int b) { (void)t; (void)a; (void)b; }
static inline void C3D_TexSetWrap(C3D_Tex *t, int a, int b) { (void)t; (void)a; (void)b; }
static inline int GSPGPU_FlushDataCache(const void *p, unsigned n){ (void)p; (void)n; return 0; }
static inline void C3D_SyncTextureCopy(u32 *src, unsigned a, u32 *dst, unsigned b, unsigned n, unsigned flags)
{ (void)a; (void)b; (void)flags; memcpy(dst, src, n); ++uploads; }
#endif
