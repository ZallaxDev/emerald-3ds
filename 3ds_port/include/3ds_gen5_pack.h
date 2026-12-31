#ifndef CTR_GEN5_PACK_H
#define CTR_GEN5_PACK_H
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#define CTR_GEN5_DIM 128u
#define CTR_GEN5_PIXELS (CTR_GEN5_DIM * CTR_GEN5_DIM)
#define CTR_GEN5_MAX_FRAMES 64u
#define CTR_GEN5_FRAME_BYTES (2u + 512u + CTR_GEN5_PIXELS + 4u)
#define CTR_GEN5_HEADER_BYTES 16u

typedef struct { uint16_t frames; } CtrGen5Pack;
typedef struct {
    uint16_t ticks;
    uint8_t palette[512];
    uint8_t indices[CTR_GEN5_PIXELS];
} CtrGen5Frame;

/* G5SP: little-endian fixed-size records with per-frame RGBA5551 palettes and CRC32.
 * Index zero is transparent; nonzero entries must be opaque when used.
 * Only file data is read, never pointers or unbounded allocations. */
bool CtrGen5Pack_Open(FILE *file, CtrGen5Pack *pack);
bool CtrGen5Pack_Delays(FILE *file, const CtrGen5Pack *pack, uint16_t delays[CTR_GEN5_MAX_FRAMES], unsigned *cycle);
bool CtrGen5Pack_Read(FILE *file, const CtrGen5Pack *pack, unsigned index, CtrGen5Frame *frame);
void CtrGen5Pack_Decode(const CtrGen5Frame *frame, uint16_t output[CTR_GEN5_PIXELS]);

#endif
