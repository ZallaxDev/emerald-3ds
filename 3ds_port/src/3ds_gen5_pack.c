#include "3ds_gen5_pack.h"
#include <string.h>

static uint16_t Read16(const uint8_t *p)
{
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

/* Small nibble table: bounded memory, same CRC32 as the offline converter. */
static uint32_t CrcUpdate(uint32_t crc, const uint8_t *data, unsigned count)
{
    static const uint32_t table[16] = {
        0x00000000, 0x1db71064, 0x3b6e20c8, 0x26d930ac,
        0x76dc4190, 0x6b6b51f4, 0x4db26158, 0x5005713c,
        0xedb88320, 0xf00f9344, 0xd6d6a3e8, 0xcb61b38c,
        0x9b64c2b0, 0x86d3d2d4, 0xa00ae278, 0xbdbdf21c
    };
    for (unsigned i = 0; i < count; ++i)
    {
        crc ^= data[i];
        crc = (crc >> 4) ^ table[crc & 15];
        crc = (crc >> 4) ^ table[crc & 15];
    }
    return crc;
}

bool CtrGen5Pack_Open(FILE *file, CtrGen5Pack *pack)
{
    uint8_t head[CTR_GEN5_HEADER_BYTES];
    uint16_t frames;
    long bytes;
    if (!file || !pack) return false;
    pack->frames = 0;
    if (fseek(file, 0, SEEK_SET) || fread(head, 1, sizeof(head), file) != sizeof(head)
        || memcmp(head, "G5SP", 4) || Read16(head + 4) != 1
        || Read16(head + 6) != CTR_GEN5_DIM || Read16(head + 8) != CTR_GEN5_DIM
        || Read16(head + 12) || Read16(head + 14)) return false;
    frames = Read16(head + 10);
    if (!frames || frames > CTR_GEN5_MAX_FRAMES || fseek(file, 0, SEEK_END)) return false;
    bytes = ftell(file);
    if (bytes != (long)(CTR_GEN5_HEADER_BYTES + frames * CTR_GEN5_FRAME_BYTES)) return false;
    pack->frames = frames;
    return true;
}

bool CtrGen5Pack_Delays(FILE *file, const CtrGen5Pack *pack, uint16_t delays[CTR_GEN5_MAX_FRAMES], unsigned *cycle)
{
    uint8_t delay[2];
    unsigned total = 0;
    if (!file || !pack || !pack->frames || pack->frames > CTR_GEN5_MAX_FRAMES || !cycle) return false;
    for (unsigned i = 0; i < pack->frames; ++i)
    {
        if (fseek(file, (long)(CTR_GEN5_HEADER_BYTES + i * CTR_GEN5_FRAME_BYTES), SEEK_SET)
            || fread(delay, 1, sizeof(delay), file) != sizeof(delay)) return false;
        delays[i] = Read16(delay);
        if (!delays[i] || delays[i] > 600) return false;
        total += delays[i];
    }
    *cycle = total;
    return true;
}

bool CtrGen5Pack_Read(FILE *file, const CtrGen5Pack *pack, unsigned index, CtrGen5Frame *frame)
{
    uint8_t delay[2], checksum[4];
    bool visible = false;
    if (!file || !pack || !frame || !pack->frames || pack->frames > CTR_GEN5_MAX_FRAMES
        || index >= pack->frames
        || fseek(file, (long)(CTR_GEN5_HEADER_BYTES + index * CTR_GEN5_FRAME_BYTES), SEEK_SET)
        || fread(delay, 1, sizeof(delay), file) != sizeof(delay)
        || fread(frame->palette, 1, sizeof(frame->palette), file) != sizeof(frame->palette)
        || fread(frame->indices, 1, sizeof(frame->indices), file) != sizeof(frame->indices)
        || fread(checksum, 1, sizeof(checksum), file) != sizeof(checksum))
        return false;
    uint32_t crc = CrcUpdate(~0u, delay, sizeof(delay));
    crc = CrcUpdate(crc, frame->palette, sizeof(frame->palette));
    crc = ~CrcUpdate(crc, frame->indices, sizeof(frame->indices));
    uint32_t expected = (uint32_t)Read16(checksum) | ((uint32_t)Read16(checksum + 2) << 16);
    if (crc != expected) return false;
    frame->ticks = Read16(delay);
    if (!frame->ticks || frame->ticks > 600 || Read16(frame->palette) != 0) return false;
    for (unsigned i = 0; i < CTR_GEN5_PIXELS; ++i)
    {
        unsigned color = frame->indices[i];
        if (color)
        {
            if (!(Read16(frame->palette + 2 * color) & 1)) return false;
            visible = true;
        }
    }
    return visible;
}

/* PICA200 8x8 Morton tile order, matching CtrVideo_Texel. */
void CtrGen5Pack_Decode(const CtrGen5Frame *frame, uint16_t output[CTR_GEN5_PIXELS])
{
    uint16_t palette[256];
    for (unsigned i = 0; i < 256; ++i) palette[i] = Read16(frame->palette + 2 * i);
    for (unsigned y = 0; y < CTR_GEN5_DIM; ++y)
        for (unsigned x = 0; x < CTR_GEN5_DIM; ++x)
        {
            unsigned morton = (x & 1) | ((y & 1) << 1) | ((x & 2) << 1)
                            | ((y & 2) << 2) | ((x & 4) << 2) | ((y & 4) << 3);
            unsigned texel = ((y / 8) * (CTR_GEN5_DIM / 8) + x / 8) * 64 + morton;
            output[texel] = palette[frame->indices[y * CTR_GEN5_DIM + x]];
        }
}
