/* The chunks built ahead of time: voxel_baked.h. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "port_log.h"
#include "voxel_baked.h"
#include "voxel_building.h"
#include "voxel_file.h"
#include "voxel_lighting.h"
#include "voxel_relief.h"
#include "voxel_tree.h"
#include "voxel_who.h"

#ifdef VOXEL_HOST_FILES
#define FOLDER "romfs/voxel/"
#else
#define FOLDER "voxel/"
#endif
#ifndef VOXEL_BAKED_PATH
#define VOXEL_BAKED_PATH FOLDER "baked.bin"
#endif

/* The blocks held: a map and all it is joined to is 1.3 MB at the most
 * (Route 124), a few hundred KB as a rule. */
#define BLOCKS 24u
#define BLOCK_BYTES (2048u * 1024u)
#define READ_STEP (32u * 1024u)

enum { BLOCK_FREE, BLOCK_WANTED, BLOCK_READY, BLOCK_BAD };

typedef struct
{
    volatile int state;
    int layoutId;
    uint32_t frame;         /* last asked for */
    const VoxelBakedLayout *layout;
    uint8_t *data;
    uint32_t read, crc;     /* the reader's */
} BakedBlock;

static VoxelBakedFile sFile;
static bool sOpen;
static VoxelBakedSun *sSuns;
static VoxelBakedLayout *sLayouts;
static BakedBlock sBlocks[BLOCKS];
static const uint8_t *sPinned;
static size_t sHeld;
static uint32_t sFrame;
/* The reader's own. */
static FILE *sStream;

static inline void Barrier(void)
{
    __sync_synchronize();
}

uint32_t VoxelBaked_Crc(uint32_t crc, const uint8_t *data, size_t bytes)
{
    static uint32_t table[256];
    static volatile bool made;

    if (!made)
    {
        for (uint32_t i = 0; i < 256u; ++i)
        {
            uint32_t c = i;

            for (int k = 0; k < 8; ++k)
                c = c & 1u ? c >> 1 ^ 0xEDB88320u : c >> 1;
            table[i] = c;
        }
        Barrier();
        made = true;
    }
    crc = ~crc;
    while (bytes-- != 0)
        crc = crc >> 8 ^ table[(crc ^ *data++) & 0xFFu];
    return ~crc;
}

const VoxelBakedFile *VoxelBaked_File(void)
{
    return sOpen ? &sFile : NULL;
}

void VoxelBaked_Shutdown(void)
{
    sOpen = false;
    if (sStream != NULL)
        fclose(sStream);
    sStream = NULL;
    for (unsigned i = 0; i < BLOCKS; ++i)
        free(sBlocks[i].data);
    memset(sBlocks, 0, sizeof(sBlocks));
    free(sSuns);
    free(sLayouts);
    sSuns = NULL;
    sLayouts = NULL;
    sPinned = NULL;
    sHeld = 0;
}

static uint32_t FileBytes(const char *path)
{
    FILE *file = VoxelFile_Open(path);
    long bytes = 0;

    if (file == NULL)
        return 0;
    if (fseek(file, 0, SEEK_END) != 0 || (bytes = ftell(file)) < 0)
        bytes = 0;
    fclose(file);
    return (uint32_t)bytes;
}

bool VoxelBaked_Init(void)
{
    static const char *const sources[4] = {FOLDER "relief.bin", FOLDER "buildings.bin", FOLDER "regions.bin",
                                           FOLDER "signposts.bin"};
    const char *why = "damaged";
    uint32_t made[4];
    long length;

    VoxelBaked_Shutdown();
    sStream = VoxelFile_Open(VOXEL_BAKED_PATH);
    if (sStream == NULL)
    {
        PORT_LOG("[VIDEO] VOXEL baked: no file, every chunk is built here\n");
        return false;
    }
    if (fseek(sStream, 0, SEEK_END) == 0 && ftell(sStream) == 0)
    {
        /* (tools/dev_assets.py, with a relief changed since the bake) */
        PORT_LOG("[VIDEO] VOXEL baked: left empty, every chunk is built here\n");
        VoxelBaked_Shutdown();
        return false;
    }
    if (fseek(sStream, 0, SEEK_END) != 0 || (length = ftell(sStream)) < (long)sizeof(sFile)
     || fseek(sStream, 0, SEEK_SET) != 0 || fread(&sFile, sizeof(sFile), 1, sStream) != 1
     || memcmp(sFile.magic, VOXEL_BAKED_MAGIC, 4) != 0)
        goto fail;
    if (sFile.version != VOXEL_BAKED_VERSION || sFile.suns != VOXEL_BAKED_KEYS)
    {
        why = "another version's";
        goto fail;
    }
    memcpy(made, &sFile.reliefBytes, sizeof(made));
    for (unsigned i = 0; i < 4; ++i)
        if (FileBytes(sources[i]) != made[i])
        {
            why = "made from other relief or models";
            goto fail;
        }
    sSuns = malloc(sFile.suns * sizeof(*sSuns));
    sLayouts = malloc((sFile.layouts + 1u) * sizeof(*sLayouts));
    if (sSuns == NULL || sLayouts == NULL
     || fread(sSuns, sizeof(*sSuns), sFile.suns, sStream) != sFile.suns
     || fread(sLayouts, sizeof(*sLayouts), sFile.layouts, sStream) != sFile.layouts)
        goto fail;
    for (unsigned i = 0; i < sFile.layouts; ++i)
        if (sLayouts[i].offset > (uint32_t)length || sLayouts[i].bytes > (uint32_t)length - sLayouts[i].offset
         || sLayouts[i].bytes < sizeof(VoxelBakedMap) || sLayouts[i].bytes > BLOCK_BYTES
         || (i != 0 && sLayouts[i].layoutId <= sLayouts[i - 1u].layoutId))
            goto fail;
    sOpen = true;
    PORT_LOG("[VIDEO] VOXEL baked: %u layouts, %ld bytes\n", sFile.layouts, length);
    return true;
fail:
    PORT_LOG("[ERROR] VOXEL baked: the file is %s, every chunk is built here\n", why);
    VoxelBaked_Shutdown();
    return false;
}

static const VoxelBakedLayout *FindLayout(int layoutId)
{
    unsigned low = 0, high = sOpen ? sFile.layouts : 0;

    while (low < high)
    {
        unsigned mid = (low + high) / 2u;

        if (sLayouts[mid].layoutId == layoutId)
            return &sLayouts[mid];
        if (sLayouts[mid].layoutId < layoutId)
            low = mid + 1u;
        else
            high = mid;
    }
    return NULL;
}

static BakedBlock *FindBlock(int layoutId)
{
    for (unsigned i = 0; i < BLOCKS; ++i)
        if (sBlocks[i].state != BLOCK_FREE && sBlocks[i].layoutId == layoutId)
            return &sBlocks[i];
    return NULL;
}

/* (render thread) A block the reader has done with, given back. */
static size_t Drop(BakedBlock *block)
{
    size_t bytes = block->data != NULL ? block->layout->bytes : 0;

    if ((block->state != BLOCK_READY && block->state != BLOCK_BAD)
     || (block->data != NULL && block->data == sPinned))
        return 0;
    free(block->data);
    block->data = NULL;
    sHeld -= bytes;
    block->state = BLOCK_FREE;
    return bytes;
}

static BakedBlock *Oldest(void)
{
    BakedBlock *oldest = NULL;

    for (unsigned i = 0; i < BLOCKS; ++i)
    {
        BakedBlock *b = &sBlocks[i];

        if ((b->state == BLOCK_READY || b->state == BLOCK_BAD) && b->frame != sFrame
         && (b->data == NULL || b->data != sPinned)
         && (oldest == NULL || (int32_t)(b->frame - oldest->frame) < 0))
            oldest = b;
    }
    return oldest;
}

void VoxelBaked_Want(int layoutId, uint32_t frame)
{
    BakedBlock *block = FindBlock(layoutId), *old;
    const VoxelBakedLayout *layout;

    sFrame = frame;
    if (block != NULL)
    {
        block->frame = frame;
        return;
    }
    layout = FindLayout(layoutId);
    if (layout == NULL)
        return;
    while (sHeld + layout->bytes > BLOCK_BYTES)
        if ((old = Oldest()) == NULL || Drop(old) == 0)
            return;
    for (unsigned i = 0; i < BLOCKS && block == NULL; ++i)
        if (sBlocks[i].state == BLOCK_FREE)
            block = &sBlocks[i];
    if (block == NULL)
    {
        block = Oldest();
        if (block == NULL || (Drop(block), block->state != BLOCK_FREE))
            return;
    }
    block->data = malloc(layout->bytes);
    if (block->data == NULL)
        return;
    sHeld += layout->bytes;
    block->layoutId = layoutId;
    block->layout = layout;
    block->frame = frame;
    block->read = block->crc = 0;
    Barrier();
    block->state = BLOCK_WANTED;
}

bool VoxelBaked_Waiting(void)
{
    for (unsigned i = 0; i < BLOCKS; ++i)
        if (sBlocks[i].state == BLOCK_WANTED)
            return true;
    return false;
}

bool VoxelBaked_Held(int layoutId)
{
    return FindBlock(layoutId) != NULL || FindLayout(layoutId) == NULL;
}

bool VoxelBaked_Coming(int layoutId)
{
    const BakedBlock *block = FindBlock(layoutId);

    return block != NULL && block->state == BLOCK_WANTED;
}

bool VoxelBaked_ReadStep(void)
{
    BakedBlock *block = NULL;
    uint32_t left;

    /* one begun is finished first, else the one asked for last */
    for (unsigned i = 0; i < BLOCKS; ++i)
        if (sBlocks[i].state == BLOCK_WANTED
         && (block == NULL || sBlocks[i].read > block->read
          || (block->read == 0 && (int32_t)(sBlocks[i].frame - block->frame) > 0)))
            block = &sBlocks[i];
    if (block == NULL || sStream == NULL)
        return false;
    Barrier();
    left = block->layout->bytes - block->read;
    if (left > READ_STEP)
        left = READ_STEP;
    if (fseek(sStream, (long)(block->layout->offset + block->read), SEEK_SET) != 0
     || fread(block->data + block->read, 1, left, sStream) != left)
    {
        Barrier();
        block->state = BLOCK_BAD;
        return true;
    }
    block->crc = VoxelBaked_Crc(block->crc, block->data + block->read, left);
    block->read += left;
    if (block->read == block->layout->bytes)
    {
        const VoxelBakedMap *map = (const VoxelBakedMap *)(const void *)block->data;
        bool good = block->crc == block->layout->crc
                 && (uint32_t)map->w * map->h <= (block->layout->bytes - sizeof(*map)) / sizeof(VoxelBakedEntry);

        Barrier();
        block->state = good ? BLOCK_READY : BLOCK_BAD;
        if (!good)
            PORT_LOG("[ERROR] VOXEL baked: layout %d is damaged, built here\n", block->layoutId);
    }
    return true;
}

const uint8_t *VoxelBaked_Find(int layoutId, bool pin)
{
    const BakedBlock *block = FindBlock(layoutId);

    if (block == NULL || block->state != BLOCK_READY)
        return NULL;
    Barrier();
    if (pin)
        sPinned = block->data;
    return block->data;
}

size_t VoxelBaked_Yield(void)
{
    size_t bytes = 0;

    for (unsigned i = 0; i < BLOCKS; ++i)
        bytes += Drop(&sBlocks[i]);
    return bytes;
}

size_t VoxelBaked_Bytes(void)
{
    return sHeld;
}

uint32_t VoxelBaked_Guard(const VoxelBakedFile *file, const VoxelMapInstance *inst,
                          int x0, int y0, int x1, int y1)
{
    const int gx0 = x0 - file->west, gy0 = y0 - file->north, gx1 = x1 + file->east, gy1 = y1 + file->south;
    uint32_t guard = VoxelWorld_BlockHash(gx0, gy0, gx1, gy1);

    for (unsigned i = 0; i < VoxelWorld_InstanceCount(); ++i)
    {
        const VoxelMapInstance *at = VoxelWorld_Instance(i);
        uint32_t tag;

        if (at->originX >= gx1 || at->originY >= gy1
         || at->originX + at->width <= gx0 || at->originY + at->height <= gy0)
            continue;
        tag = (uint32_t)at->layoutId * 16777619u;
        tag = (tag ^ (uint32_t)(at->originX - x0)) * 16777619u;
        tag = (tag ^ (uint32_t)(at->originY - y0)) * 16777619u;
        tag = (tag ^ (uint32_t)(at->lift - inst->lift)) * 16777619u;
        tag = (tag ^ (at->indoor ? 1u : 0u)) * 16777619u;
        guard ^= tag ^ tag >> 15;   /* (in any order) */
    }
    return guard;
}

int VoxelBaked_SunKey(float dx, float dz)
{
    int best = -1;
    float least = 0.002f;

    for (unsigned k = 0; sOpen && k < sFile.suns; ++k)
    {
        float away = fabsf(sSuns[k].dx - dx) + fabsf(sSuns[k].dz - dz);

        if (away < least)
        {
            least = away;
            best = (int)k;
        }
    }
    return best;
}

const VoxelBakedEntry *VoxelBaked_Entry(const uint8_t *block, const VoxelMapInstance *inst, int cx, int cy)
{
    const VoxelBakedMap *map = (const VoxelBakedMap *)(const void *)block;
    const VoxelBakedEntry *entry;
    float from, to, add;
    int x0, y0, x1, y1;

    if (cx < 0 || cy < 0 || cx >= map->w || cy >= map->h || inst->indoor
     || VoxelRelief_Stretch(inst, &from, &to, &add))
        return NULL;
    entry = (const VoxelBakedEntry *)(const void *)(map + 1) + cy * map->w + cx;
    if (entry->raw == 0)
        return NULL;
    x0 = inst->originX + cx * 8;
    y0 = inst->originY + cy * 8;
    x1 = x0 + 8 < inst->originX + inst->width ? x0 + 8 : inst->originX + inst->width;
    y1 = y0 + 8 < inst->originY + inst->height ? y0 + 8 : inst->originY + inst->height;
    return VoxelBaked_Guard(&sFile, inst, x0, y0, x1, y1) == entry->guard ? entry : NULL;
}

bool VoxelBaked_Unpack(const uint8_t *src, size_t packed, uint8_t *dst, size_t raw)
{
    const uint8_t *end = src + packed;
    uint8_t *out = dst, *stop = dst + raw;

    while (src < end)
    {
        unsigned token = *src++, count = token >> 4, more, away;
        const uint8_t *from;

        if (count == 15u)
            do
            {
                if (src == end)
                    return false;
                more = *src++;
                count += more;
            } while (more == 255u);
        if (count > (size_t)(end - src) || count > (size_t)(stop - out))
            return false;
        memcpy(out, src, count);
        out += count;
        src += count;
        if (src == end)
            break; /* the last sequence has no match */
        if (end - src < 2)
            return false;
        away = src[0] | (unsigned)src[1] << 8;
        src += 2;
        if (away == 0 || away > (size_t)(out - dst))
            return false;
        count = token & 15u;
        if (count == 15u)
            do
            {
                if (src == end)
                    return false;
                more = *src++;
                count += more;
            } while (more == 255u);
        count += 4u;
        if (count > (size_t)(stop - out))
            return false;
        from = out - away;
        if (away >= count)
        {
            memcpy(out, from, count);
            out += count;
        }
        else if (away >= 4u)
        {
            /* a word at a time: each is whole before it is read again */
            for (; count >= 4u; count -= 4u, out += 4, from += 4)
                memcpy(out, from, 4);
            while (count-- != 0)
                *out++ = *from++;
        }
        else
            while (count-- != 0)
                *out++ = *from++;
    }
    return out == stop;
}

/* What a decoding works with, a thread its own. */
typedef struct
{
    uint8_t on[VOXEL_BAKED_MAX_TABLE];
    int16_t dark[VOXEL_BAKED_MAX_TABLE], bright[VOXEL_BAKED_MAX_TABLE], shade[VOXEL_BAKED_MAX_TABLE];
    uint16_t base[VOXEL_BAKED_MAX_TABLE];
    uint8_t page[VOXEL_BAKED_MAX_TABLE];
    /* (an index is a byte over its cluster's first vertex) */
    int16_t light[VOXEL_BAKED_MAX_VERTICES + 256u];
    uint16_t place[VOXEL_BAKED_MAX_VERTICES + 256u];
} BakedWork;
static BakedWork sWorkOf[VOXEL_THREADS];

#define NO_PAGE 0xFFu
/* 0.02 in 1/16384: a cell whose nine points' light spreads wider is four
 * quads (voxel_lighting.c, LightFace). */
#define CUT_SPREAD 328

static inline int Abs(int v)
{
    return v < 0 ? -v : v;
}

static inline uint16_t *Cut(uint16_t *d, unsigned a, unsigned b, unsigned c, unsigned e, bool other)
{
    d[0] = (uint16_t)a;
    d[1] = (uint16_t)b;
    if (other)
    {
        d[2] = (uint16_t)e;
        d[3] = (uint16_t)b;
        d[4] = (uint16_t)c;
        d[5] = (uint16_t)e;
    }
    else
    {
        d[2] = (uint16_t)c;
        d[3] = (uint16_t)a;
        d[4] = (uint16_t)c;
        d[5] = (uint16_t)e;
    }
    return d + 6;
}

/* As RawQuad cuts a flat quad: along the diagonal lit most alike. */
static inline uint16_t *CutFree(uint16_t *d, const int16_t *l, unsigned a, unsigned b, unsigned c, unsigned e)
{
    return Cut(d, a, b, c, e, Abs(l[a] - l[c]) > Abs(l[b] - l[e]));
}

static uint16_t *Primitives(uint16_t *d, const uint8_t *s, unsigned n, unsigned kind, unsigned base,
                            const int16_t *l)
{
    switch (kind)
    {
    case VOXEL_BAKED_TRI:
        for (n *= 3u; n-- != 0;)
            *d++ = (uint16_t)(base + *s++);
        return d;
    case VOXEL_BAKED_FIXED:
        for (; n-- != 0; s += 4)
            d = Cut(d, base + s[0], base + s[1], base + s[2], base + s[3], false);
        return d;
    case VOXEL_BAKED_FREE:
        for (; n-- != 0; s += 4)
            d = CutFree(d, l, base + s[0], base + s[1], base + s[2], base + s[3]);
        return d;
    default:
        for (; n-- != 0; s += 9)
        {
            int lo = l[base + s[0]], hi = lo;

            for (int i = 1; i < 9; ++i)
            {
                int v = l[base + s[i]];

                if (v < lo) lo = v;
                if (v > hi) hi = v;
            }
            if (hi - lo < CUT_SPREAD)
                d = CutFree(d, l, base + s[0], base + s[2], base + s[8], base + s[6]);
            else
                for (int q = 0; q < 4; ++q)
                {
                    const uint8_t *at = s + (q >> 1) * 3 + (q & 1);

                    d = CutFree(d, l, base + at[0], base + at[1], base + at[4], base + at[3]);
                }
        }
        return d;
    }
}

static const uint8_t sPoints[4] = {3, 4, 4, 9}, sIndices[4] = {3, 6, 6, 24};

/* The next section of the chunk, `bytes` long; NULL past its end. */
static const uint8_t *Section(const uint8_t **at, const uint8_t *end, size_t bytes)
{
    const uint8_t *section = *at;

    bytes = (bytes + 3u) & ~(size_t)3u;
    if (section == NULL || bytes > (size_t)(end - section))
    {
        *at = NULL;
        return NULL;
    }
    *at = section + bytes;
    return section;
}

static unsigned Bits(unsigned v)
{
    unsigned n = 0;

    for (; v != 0; v &= v - 1u)
        ++n;
    return n;
}

/* The slot of a ground cluster's drawing, noted as SlotRead notes it
 * (voxel_mesh_builder.c); -1 with none. */
static int TileSlot(unsigned tile, const VoxelMapInstance *inst, int x0, int y0, const VoxelAtlasMap *atlas,
                    VoxelBakedMesh *out)
{
    unsigned kind = tile >> 14, id = tile & 0x3FFFu, slot;

    if (kind == VOXEL_BAKED_TILE_SOLID)
        return (int)(VOXEL_SOLID_BASE + id);
    if (kind != VOXEL_BAKED_TILE_ID)
    {
        int metatile = VoxelWorld_GetMetatileId(x0 + (int)(id & 63u) - 16, y0 + (int)(id >> 6) - 16);

        if (kind == VOXEL_BAKED_TILE_UNDER && metatile >= 0)
            metatile = VoxelTree_GroundMetatile(inst->secondaryTileset, metatile);
        if (metatile < 0)
            return -1;
        id = (unsigned)metatile;
    }
    if (id >= VOXEL_METATILE_IDS)
        return -1;
    slot = atlas->slotOf[id];
    if (out->readIds != NULL)
    {
        out->readIds[id >> 5] |= 1u << (id & 31u);
        out->readSlots[id] = (uint16_t)slot;
    }
    if (slot == 0 || slot == VOXEL_SLOT_PENDING)
    {
        ++out->uncovered;
        return -1;
    }
    return slot == VOXEL_SLOT_ABSENT ? -1 : (int)slot - 1;
}

bool VoxelBaked_Decode(const uint8_t *block, const VoxelBakedEntry *entry, const VoxelMapInstance *inst,
                       int cx, int cy, const VoxelAtlasMap *atlas, unsigned sun, float ambient,
                       VoxelBakedMesh *out)
{
    BakedWork *w = &sWorkOf[VOXEL_WHO];
    const VoxelBakedMap *map = (const VoxelBakedMap *)(const void *)block;
    const VoxelBakedChunk *h = (const VoxelBakedChunk *)(const void *)out->work;
    const uint8_t *at = out->work, *end = at + entry->raw;
    const int x0 = inst->originX + cx * 8, y0 = inst->originY + cy * 8;
    /* the lift its map stands at past its own base: up, and as far south
     * less the lean (VoxelBuilder_PlaceZ) */
    const float lift = (float)inst->lift / 16.0f, south = lift - VoxelRelief_Lean() * lift;
    const int liftY = (int)floorf(lift * VOXEL_POS_SCALE + 0.5f), liftZ = (int)floorf(south * VOXEL_POS_SCALE + 0.5f);
    const uint32_t *masks;
    const VoxelBakedMat *mats;
    const uint8_t *lights, *steps, *lasts, *kinds, *tileUv, *light, *index;
    const VoxelBakedCluster *clusters;
    const VoxelBakedGroup *groups;
    const int16_t *boxes, *xy, *z, *uv;
    const VoxelBakedStatic *statics;
    const uint16_t *segmentMask;
    const int32_t dark = (int32_t)(ambient * 16384.0f + 0.5f);
    const int32_t dx = (int32_t)lrintf(sSuns[sun].dx * 16384.0f), dz = (int32_t)lrintf(sSuns[sun].dz * 16384.0f);
    unsigned parts, pages = 0, first, kept, indexTotal = 0;
    uint16_t *d, *room;
    float pageU = 0.0f, pageV = 0.0f;
    bool wide;

    out->uncovered = 0;
    out->unique = out->count = out->staticCount = 0;
    if ((size_t)entry->raw + 16u > out->workRoom || entry->raw < sizeof(*h)
     || !VoxelBaked_Unpack(block + entry->offset, entry->packed, out->work, entry->raw))
        return false;
    Section(&at, end, sizeof(*h));
    if (h->vertices > VOXEL_BAKED_MAX_VERTICES || h->vertices > out->vertexRoom
     || h->groundVertices > h->vertices || h->indices > out->indexRoom || h->statics > out->staticRoom
     || h->masks > VOXEL_BAKED_MAX_TABLE || h->mats > VOXEL_BAKED_MAX_TABLE
     || h->lights > VOXEL_BAKED_MAX_TABLE || h->clusters > VOXEL_BAKED_MAX_TABLE
     || h->masks == 0 || (h->clusters != 0 && (h->mats == 0 || h->lights == 0))
     || h->boxes >> (VOXEL_BAKED_KINDS * VOXEL_BAKED_PARTS) != 0)
        return false;
    wide = (h->flags & VOXEL_BAKED_WIDE) != 0;
    parts = Bits(h->boxes);
    masks = (const uint32_t *)(const void *)Section(&at, end, h->masks * 12u);
    mats = (const VoxelBakedMat *)(const void *)Section(&at, end, h->mats * sizeof(*mats));
    lights = Section(&at, end, h->lights * (wide ? 4u : 2u));
    clusters = (const VoxelBakedCluster *)(const void *)Section(&at, end, h->clusters * sizeof(*clusters));
    groups = (const VoxelBakedGroup *)(const void *)Section(&at, end, parts * sizeof(*groups));
    boxes = (const int16_t *)(const void *)Section(&at, end, parts * 12u);
    statics = (const VoxelBakedStatic *)(const void *)Section(&at, end, h->statics * sizeof(*statics));
    segmentMask = (const uint16_t *)(const void *)Section(&at, end, h->segments * 5u);
    xy = (const int16_t *)(const void *)Section(&at, end, h->vertices * 4u);
    z = (const int16_t *)(const void *)Section(&at, end, h->vertices * 2u);
    tileUv = Section(&at, end, h->groundVertices * 2u);
    uv = (const int16_t *)(const void *)Section(&at, end, (unsigned)(h->vertices - h->groundVertices) * 4u);
    light = Section(&at, end, h->vertices * (wide ? 2u : 1u));
    index = at;
    if (index == NULL || (h->clusters != 0 && (h->segments == 0 || parts == 0)))
        return false;
    steps = (const uint8_t *)(segmentMask + h->segments);
    lasts = steps + h->segments;
    kinds = lasts + h->segments;

    /* The light of the hour: a mask is one bit, a material is two shades,
     * a light is one of its material's. */
    for (unsigned i = 0; i < h->masks; ++i)
        w->on[i] = (uint8_t)(masks[i * 3u + (sun >> 5)] >> (sun & 31u) & 1u);
    for (unsigned i = 0; i < h->mats; ++i)
    {
        const VoxelBakedMat *m = &mats[i];

        if ((m->nx | m->ny | m->nz) == 0)
            w->dark[i] = w->bright[i] = (int16_t)((m->art + 1u) >> 1);
        else
        {
            int32_t facing = ((int32_t)m->ny * 16384 - dx * m->nx - dz * m->nz) >> 14;

            facing = facing < 0 ? 0 : facing > 16384 ? 16384 : facing;
            facing = dark + (((16384 - dark) * facing + 8192) >> 14);
            w->dark[i] = (int16_t)((m->art * (uint32_t)dark + 16384u) >> 15);
            w->bright[i] = (int16_t)((m->art * (uint32_t)facing + 16384u) >> 15);
        }
    }
    for (unsigned i = 0; i < h->lights; ++i)
    {
        unsigned mat = wide ? ((const uint16_t *)(const void *)lights)[i * 2u] : lights[i * 2u];
        unsigned mask = wide ? ((const uint16_t *)(const void *)lights)[i * 2u + 1u] : lights[i * 2u + 1u];

        if (mat >= h->mats || mask >= h->masks)
            return false;
        w->shade[i] = w->on[mask] ? w->bright[mat] : w->dark[mat];
    }
    for (unsigned i = 0; i < h->vertices; ++i)
    {
        unsigned l = wide ? ((const uint16_t *)(const void *)light)[i] : light[i];

        if (l >= h->lights)
            return false;
        w->light[i] = w->shade[l];
    }

    /* Each ground cluster's page. */
    first = 0;
    for (unsigned c = 0; c < h->clusters; ++c)
    {
        w->base[c] = (uint16_t)first;
        first += clusters[c].last + 1u;
        w->page[c] = NO_PAGE;
        if (clusters[c].kind == VOXEL_BAKED_GROUND)
        {
            int slot = TileSlot(clusters[c].tile, inst, x0, y0, atlas, out);

            if (first > h->groundVertices)
                return false;
            if (slot >= 0)
            {
                w->page[c] = (uint8_t)((unsigned)slot / VOXEL_ATLAS_MAX_SLOTS);
                pages |= 1u << w->page[c];
            }
        }
        else if (first <= h->groundVertices || clusters[c].kind >= VOXEL_BAKED_KINDS)
            return false;
    }
    if (first != h->vertices)
        return false;

    /* The hour's triangles, in the order they are drawn: the ground by page,
     * the trees, the models, each by its parts. The vertices they name are
     * noted (`place`). */
    memset(w->place, 0, h->vertices * sizeof(w->place[0]));
    d = out->index;
    room = d + out->indexRoom;
    {
        const uint8_t *groundIndex = index;
        unsigned segment = 0, group = 0;

        for (unsigned range = 0; range < VOXEL_BAKED_RANGES; ++range)
        {
            const bool ground = range < VOXEL_ATLAS_PAGES;
            const unsigned kind = ground ? VOXEL_BAKED_GROUND : range - VOXEL_ATLAS_PAGES + 1u;
            const unsigned set = h->boxes >> kind * VOXEL_BAKED_PARTS & 15u;

            if (ground)
            {
                segment = group = 0;
                index = groundIndex;
            }
            for (unsigned part = 0; part < VOXEL_BAKED_PARTS; ++part)
            {
                out->end[range][part] = (unsigned)(d - out->index);
                if (!(set >> part & 1u))
                    continue;
                /* (the last page's turn is taken in any case: it is what
                 * goes past the ground's segments) */
                if (ground && !(pages >> range & 1u) && range != VOXEL_ATLAS_PAGES - 1u)
                    continue;
                unsigned c = groups[group].cluster, last = segment + groups[group].segments;

                ++group;
                if (last > h->segments)
                    return false;
                for (; segment < last; ++segment)
                {
                    unsigned n = lasts[segment] + 1u, type = kinds[segment];
                    size_t bytes;

                    c += steps[segment];
                    if (type > VOXEL_BAKED_NINE || c >= h->clusters || segmentMask[segment] >= h->masks
                     || clusters[c].kind != kind)
                        return false;
                    bytes = n * sPoints[type];
                    if (bytes > (size_t)(end - index))
                        return false;
                    if (w->on[segmentMask[segment]] && (!ground || w->page[c] == range))
                    {
                        if (n * sIndices[type] > (size_t)(room - d))
                            return false;
                        d = Primitives(d, index, n, type, w->base[c], w->light);
                    }
                    index += bytes;
                }
                out->end[range][part] = (unsigned)(d - out->index);
            }
        }
    }
    indexTotal = (unsigned)(d - out->index);
    for (unsigned i = 0; i < indexTotal; ++i)
        w->place[out->index[i]] = 1;

    /* The vertices some triangle of the hour names. */
    kept = 0;
    {
        unsigned page = map->pageW != 0 && map->pageTexH != 0;
        VoxelGpuVertex *v = out->vertices;

        if (page)
        {
            pageU = 1.0f / ((float)map->pageW * (float)(1u << map->uvShift));
            pageV = 1.0f / ((float)map->pageTexH * (float)(1u << map->uvShift));
        }
        for (unsigned c = 0; c < h->clusters; ++c)
        {
            const VoxelBakedCluster *q = &clusters[c];
            const unsigned from = w->base[c], to = from + q->last + 1u;
            const int ox = q->x, oy = q->y + liftY, oz = q->z + liftZ;
            float u0 = 0.0f, v0 = 1.0f, su, sv;

            if (q->kind == VOXEL_BAKED_GROUND)
            {
                float u1, v1;
                int slot;

                if (w->page[c] == NO_PAGE)
                    continue;
                /* (its slot again, without counting it twice) */
                {
                    unsigned uncovered = out->uncovered;

                    slot = TileSlot(q->tile, inst, x0, y0, atlas, out);
                    out->uncovered = uncovered;
                }
                if (slot < 0)
                    return false; /* the atlas's table changed meanwhile */
                VoxelAtlas_SlotUV((unsigned)slot % VOXEL_ATLAS_MAX_SLOTS, &u0, &v0, &u1, &v1);
                su = (u1 - u0) / 128.0f;
                sv = (v1 - v0) / 128.0f;
            }
            else if (q->kind == VOXEL_BAKED_TREES)
            {
                su = 1.0f / (128.0f * 32.0f);
                sv = -1.0f / (256.0f * 32.0f);
            }
            else
            {
                su = pageU;
                sv = -pageV;
            }
            for (unsigned i = from; i < to; ++i)
            {
                if (w->place[i] == 0)
                    continue;
                if (q->kind == VOXEL_BAKED_GROUND)
                {
                    v->u = u0 + (float)(int)tileUv[i * 2u] * su;
                    v->v = v0 + (float)(int)tileUv[i * 2u + 1u] * sv;
                }
                else
                {
                    const int16_t *p = &uv[(i - h->groundVertices) * 2u];

                    v->u = (float)p[0] * su;
                    v->v = v0 + (float)p[1] * sv;
                }
                v->x = (int16_t)(ox + xy[i * 2u]);
                v->y = (int16_t)(oy + xy[i * 2u + 1u]);
                v->z = (int16_t)(oz + z[i]);
                v->shade = w->light[i];
                ++v;
                w->place[i] = (uint16_t)kept++;
            }
        }
    }
    for (unsigned i = 0; i < indexTotal; ++i)
        out->index[i] = w->place[out->index[i]];

    out->unique = kept;
    out->count = indexTotal;
    out->staticCount = h->statics;
    for (unsigned i = 0; i < h->statics; ++i)
        out->statics[i] = (VoxelStaticDraw){
            .pageModel = statics[i].pageModel, .lit = true,
            .x = statics[i].x / VOXEL_POS_SCALE, .y = (statics[i].y + liftY) / VOXEL_POS_SCALE,
            .z = (statics[i].z + liftZ) / VOXEL_POS_SCALE,
            .w = statics[i].w, .d = statics[i].d, .top = statics[i].top / VOXEL_POS_SCALE};
    for (int a = 0; a < 3; ++a)
    {
        int move = a == 1 ? liftY : a == 2 ? liftZ : 0;

        out->lo[a] = h->lo[a] + move;
        out->hi[a] = h->hi[a] + move;
        if (h->vertices != 0 && (out->lo[a] < -32768 || out->hi[a] > 32767))
            return false;
    }
    for (unsigned kind = 0, group = 0; kind < VOXEL_BAKED_KINDS; ++kind)
        for (unsigned part = 0; part < VOXEL_BAKED_PARTS; ++part)
        {
            out->boxed[kind][part] = (h->boxes >> (kind * VOXEL_BAKED_PARTS + part) & 1u) != 0;
            if (!out->boxed[kind][part])
                continue;
            for (int a = 0; a < 6; ++a)
                out->box[kind][part][a] = (float)(boxes[group * 6u + a]
                                                  + (a % 3 == 1 ? liftY : a % 3 == 2 ? liftZ - liftY : 0))
                                        / VOXEL_POS_SCALE;
            ++group;
        }
    return true;
}
