/*
 * A baked.bin that is missing, empty, cut short, damaged or another build's
 * must leave every chunk to the console's builder: never a crash (the
 * sanitizers watch), never a block that is not the one baked.
 *
 * The real file, hurt in every way an SD card or a mixed-up installation
 * hurts one. Its header is not under a CRC, so each of its bytes is.
 */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "voxel_baked.h"
#include "voxel_atlas.h"
#include "voxel_relief.h"
#include "voxel_tree.h"

#define HURT "build/voxel_baked_hurt.bin"

static uint8_t *sGood;
static size_t sBytes;
static unsigned sBlocksRead, sBlocksRefused, sFilesRefused, sFiles;

/* what the reader asks of the world, which this test has none of */
uint32_t VoxelWorld_BlockHash(int x0, int y0, int x1, int y1) { (void)x0; (void)y0; (void)x1; (void)y1; return 0; }
unsigned VoxelWorld_InstanceCount(void) { return 0; }
const VoxelMapInstance *VoxelWorld_Instance(unsigned i) { (void)i; return NULL; }
int VoxelWorld_GetMetatileId(int x, int y) { (void)x; (void)y; return -1; }
int VoxelTree_GroundMetatile(const void *tileset, int metatile) { (void)tileset; (void)metatile; return -1; }
float VoxelRelief_Lean(void) { return 0.75f; }
bool VoxelRelief_Stretch(const VoxelMapInstance *inst, float *from, float *to, float *add)
{
    (void)inst; (void)from; (void)to; (void)add;
    return false;
}
void VoxelAtlas_SlotUV(unsigned slot, float *u0, float *v0, float *u1, float *v1)
{
    (void)slot;
    *u0 = *v0 = *u1 = *v1 = 0.0f;
}
int g_PortLogActive;
void Port_Log_Printf(const char *fmt, ...) { (void)fmt; }

static void Write(const uint8_t *data, size_t bytes)
{
    FILE *f = fopen(HURT, "wb");

    assert(f != NULL && fwrite(data, 1, bytes, f) == bytes && fclose(f) == 0);
}

/* Opens it as the game does and reads some of its maps; true if it opened. */
static bool Try(unsigned from, unsigned count)
{
    const VoxelBakedFile *head = (const VoxelBakedFile *)(const void *)sGood;
    const VoxelBakedLayout *layouts = (const VoxelBakedLayout *)(const void *)(sGood + sizeof(*head)
                                    + head->suns * sizeof(VoxelBakedSun));
    bool open = VoxelBaked_Init();

    ++sFiles;
    sFilesRefused += !open;
    for (unsigned n = 0; n < count; ++n)
    {
        const VoxelBakedLayout *l = &layouts[(from + n * 37u) % head->layouts];
        const uint8_t *block;

        VoxelBaked_Want(l->layoutId, n);
        while (VoxelBaked_ReadStep())
            ;
        block = VoxelBaked_Find(l->layoutId, false);
        if (block == NULL)
            ++sBlocksRefused;
        else
        {
            assert(open && memcmp(block, sGood + l->offset, l->bytes) == 0);
            ++sBlocksRead;
        }
    }
    VoxelBaked_Shutdown();
    return open;
}

int main(void)
{
    FILE *f = fopen("romfs/voxel/baked.bin", "rb");
    const VoxelBakedFile *head;
    size_t tables;
    uint8_t *copy;
    unsigned seed = 7;

    assert(f != NULL && fseek(f, 0, SEEK_END) == 0);
    sBytes = (size_t)ftell(f);
    rewind(f);
    sGood = malloc(sBytes);
    copy = malloc(sBytes);
    assert(sGood != NULL && copy != NULL && fread(sGood, 1, sBytes, f) == sBytes);
    fclose(f);
    head = (const VoxelBakedFile *)(const void *)sGood;
    tables = sizeof(*head) + head->suns * sizeof(VoxelBakedSun) + head->layouts * sizeof(VoxelBakedLayout);

    remove(HURT);
    assert(!Try(0, 3));
    Write(sGood, 0);
    assert(!Try(0, 3));
    /* as it is: every map reads */
    Write(sGood, sBytes);
    assert(Try(0, head->layouts) && sBlocksRead == head->layouts);

    /* cut short: in the header, in the tables, in the blocks */
    for (size_t at = 1; at < tables; at += 61)
    {
        Write(sGood, at);
        assert(!Try((unsigned)at, 1));
    }
    for (unsigned i = 0; i < 4; ++i)
    {
        Write(sGood, tables + (sBytes - 1u - tables) * i / 3u);
        assert(!Try(i, 1));
    }

    /* each byte of its header and tables changed: refused, or a file whose
     * blocks are still the baked ones (only its small start is rewritten) */
    memcpy(copy, sGood, sBytes);
    Write(sGood, sBytes);
    for (size_t at = 0; at < tables; ++at)
    {
        f = fopen(HURT, "r+b");
        assert(f != NULL && fseek(f, (long)at, SEEK_SET) == 0);
        fputc(sGood[at] ^ (1 << (at % 8u)), f);
        fclose(f);
        Try((unsigned)at, 2);
        /* the magic, the version, the four sizes, the suns, the layouts */
        if (at < 26)
        {
            bool open = VoxelBaked_Init();

            VoxelBaked_Shutdown();
            assert(!open);
        }
        f = fopen(HURT, "r+b");
        assert(f != NULL && fseek(f, (long)at, SEEK_SET) == 0);
        fputc(sGood[at], f);
        fclose(f);
    }

    /* a bit of a block: that map is the console's, the others read on */
    {
        const VoxelBakedLayout *l = (const VoxelBakedLayout *)(const void *)(sGood + sizeof(*head)
                                  + head->suns * sizeof(VoxelBakedSun));

        for (unsigned i = 0; i < head->layouts; i += 5)
        {
            size_t at;

            seed = seed * 1103515245u + 12345u;
            at = l[i].offset + (seed >> 4) % l[i].bytes;
            f = fopen(HURT, "r+b");
            assert(f != NULL && fseek(f, (long)at, SEEK_SET) == 0);
            fputc(sGood[at] ^ 16, f);
            fclose(f);
        }
        sBlocksRead = sBlocksRefused = 0;
        assert(Try(0, head->layouts));
        assert(sBlocksRefused == (head->layouts + 4u) / 5u && sBlocksRead == head->layouts - sBlocksRefused);
    }
    remove(HURT);
    printf("voxel baked file: PASS (%u files, %u refused whole)\n", sFiles, sFilesRefused);
    return 0;
}
