/* Bounded, reproducible mutation fuzzing of the production SDK-free pack parser.
 * All bytes are generated below; there is no ROM or generated game data. */
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "3ds_pak.h"

#define FILE_BYTES 256u
#define COUNT 3u
#define ABI 0x12345678u
#define INDEX_AT CTR_PAK_HEADER_BYTES
#define DATA_AT (INDEX_AT + COUNT * CTR_PAK_ENTRY_BYTES)
static const uint8_t kRom[20] = {0x42, 0xf2, 0x17}; /* invented digest */
static const char *const kPaths[] = {"fixture/one", "fixture/two", "fixture/three"};
static uint32_t rng = 0x7b1a902du;
static unsigned accepted, rejected, parsedIndexes;

static uint32_t Next(void)
{
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return rng;
}

static void Put32(uint8_t *p, uint32_t n)
{
    for (unsigned i = 0; i < 4; ++i)
        p[i] = (uint8_t)(n >> (8 * i));
}
static void Put64(uint8_t *p, uint64_t n)
{
    Put32(p, (uint32_t)n);
    Put32(p + 4, (uint32_t)(n >> 32));
}

/* Independent bit-at-a-time CRC, so mutations with repaired checksums reach
 * deeper validation branches instead of almost always stopping at the CRC. */
static uint32_t Crc(const uint8_t *p, size_t n)
{
    uint32_t crc = UINT32_MAX;
    while (n--)
    {
        crc ^= *p++;
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc & 1) ? (crc >> 1) ^ 0xedb88320u : crc >> 1;
    }
    return ~crc;
}

static void Seal(uint8_t *bytes, bool index)
{
    if (index)
        Put32(bytes + 56, Crc(bytes + INDEX_AT, COUNT * CTR_PAK_ENTRY_BYTES));
    Put32(bytes + 60, Crc(bytes, 60));
}

static void Fixture(uint8_t *bytes)
{
    uint64_t ids[COUNT];
    memset(bytes, 0, FILE_BYTES);
    memcpy(bytes, "EM3DPAK\0", 8);
    Put32(bytes + 8, CTR_PAK_SCHEMA_VERSION);
    Put32(bytes + 12, ABI);
    memcpy(bytes + 16, kRom, sizeof(kRom));
    Put32(bytes + 36, COUNT);
    Put64(bytes + 40, INDEX_AT);
    Put64(bytes + 48, DATA_AT);
    for (unsigned i = 0; i < COUNT; ++i)
        ids[i] = CtrPak_PathId(kPaths[i]);
    for (unsigned i = 1; i < COUNT; ++i)
        for (unsigned j = i; j > 0 && ids[j] < ids[j - 1]; --j)
        {
            uint64_t temp = ids[j];
            ids[j] = ids[j - 1];
            ids[j - 1] = temp;
        }
    for (unsigned i = 0; i < COUNT; ++i)
    {
        uint8_t *entry = bytes + INDEX_AT + i * CTR_PAK_ENTRY_BYTES;
        unsigned offset = DATA_AT + i * 8;
        Put64(entry, ids[i]);
        Put64(entry + 16, offset);
        Put32(entry + 24, 8);
        Put32(entry + 28, 8);
        for (unsigned k = 0; k < 8; ++k)
            bytes[offset + k] = (uint8_t)(i * 8 + k);
        Put32(entry + 32, Crc(bytes + offset, 8));
    }
    Seal(bytes, true);
}

/* Match the caller's actual buffer contract: do not call a fixed-size header
 * parser with a truncated buffer, or the index parser with an unvalidated
 * header. Allocate exactly the advertised index and entries to expose OOB. */
static CtrPakStatus Exercise(const uint8_t *bytes, size_t size)
{
    CtrPakHeader header;
    CtrPakStatus status = CTR_PAK_BAD_MAGIC;
    uint8_t *raw = malloc(size ? size : 1);
    assert(raw);
    memcpy(raw, bytes, size);
    if (size >= CTR_PAK_HEADER_BYTES)
        status = CtrPak_ParseHeader(raw, ABI, kRom, size, &header);
    if (status == CTR_PAK_OK)
    {
        assert(header.indexOffset >= CTR_PAK_HEADER_BYTES);
        assert(header.indexOffset <= header.dataOffset && header.dataOffset <= size);
        assert(header.entryCount > 0 && header.entryCount <= (size - header.indexOffset) / CTR_PAK_ENTRY_BYTES);
        size_t indexBytes = (size_t)header.entryCount * CTR_PAK_ENTRY_BYTES;
        uint8_t *index = malloc(indexBytes);
        CtrPakEntry *entries = calloc(header.entryCount, sizeof(*entries));
        assert(index && entries);
        memcpy(index, raw + header.indexOffset, indexBytes);
        ++parsedIndexes;
        status = CtrPak_ParseIndex(index, &header, size, entries);
        if (status == CTR_PAK_OK)
        {
            for (uint32_t i = 0; i < header.entryCount; ++i)
            {
                const CtrPakEntry *entry = &entries[i];
                assert(i == 0 || entries[i - 1].id < entry->id);
                assert(entry->offset >= header.dataOffset && entry->offset <= size);
                assert(entry->storedSize == entry->rawSize);
                assert(entry->storedSize <= size - entry->offset);
                assert(!(entry->flags & CTR_PAK_FLAG_COMPRESSED));
                assert(CtrPak_Crc32(0, raw + entry->offset, entry->storedSize) ==
                       Crc(raw + entry->offset, entry->storedSize));
            }
            for (unsigned i = 0; i < sizeof(kPaths) / sizeof(*kPaths); ++i)
            {
                uint64_t want = CtrPak_PathId(kPaths[i]);
                const CtrPakEntry *expected = NULL;
                for (uint32_t j = 0; j < header.entryCount; ++j)
                    if (entries[j].id == want)
                    {
                        expected = &entries[j];
                        break;
                    }
                assert(CtrPak_Find(entries, header.entryCount, kPaths[i]) == expected);
            }
        }
        free(index);
        free(entries);
    }
    free(raw);
    if (status == CTR_PAK_OK) ++accepted;
    else ++rejected;
    return status;
}

static uint32_t ParseArg(const char *arg, uint32_t max)
{
    char *end;
    errno = 0;
    unsigned long n = strtoul(arg, &end, 0);
    if (errno || *arg == '-' || end == arg || *end || n == 0 || n > max)
    {
        fprintf(stderr, "Invalid fuzz option: %s\n", arg);
        exit(2);
    }
    return (uint32_t)n;
}

int main(int argc, char **argv)
{
    unsigned scale = 1;
    if (argc == 3)
    {
        scale = ParseArg(argv[1], 10);
        rng = ParseArg(argv[2], UINT32_MAX);
    }
    else if (argc != 1)
    {
        fprintf(stderr, "Usage: %s [scale seed]\n", argv[0]);
        return 2;
    }
    uint32_t seed = rng;
    uint8_t base[FILE_BYTES], mutated[FILE_BYTES];
    Fixture(base);
    assert(Exercise(base, sizeof(base)) == CTR_PAK_OK);
    for (size_t n = 0; n < FILE_BYTES; ++n)
        Exercise(base, n);
    for (unsigned turn = 0; turn < 20000 * scale; ++turn)
    {
        memcpy(mutated, base, sizeof(mutated));
        size_t size = sizeof(mutated);
        switch (turn % 5)
        {
        case 0: /* Raw bit flips and truncations. */
            for (unsigned i = 0, n = 1 + Next() % 8; i < n; ++i)
            {
                unsigned at = Next() % sizeof(mutated);
                mutated[at] ^= (uint8_t)(1u << (Next() % 8));
            }
            size = Next() % (FILE_BYTES + 1);
            break;
        case 1: /* Header with repaired CRC, including extreme count/offsets. */
            for (unsigned i = 0; i < 4; ++i)
            {
                unsigned at = 8 + Next() % 52;
                mutated[at] ^= (uint8_t)Next();
            }
            Seal(mutated, false);
            break;
        case 2: /* Index byte mutations, re-sealed. */
            for (unsigned i = 0; i < 3; ++i)
            {
                unsigned at = INDEX_AT + Next() % (COUNT * CTR_PAK_ENTRY_BYTES);
                mutated[at] ^= (uint8_t)Next();
            }
            Seal(mutated, true);
            break;
        case 3: { /* Numeric edge cases, especially arithmetic overflow. */
            static const uint64_t edges[] = {0, 1, 63, 64, DATA_AT - 1, DATA_AT, FILE_BYTES - 1,
                                             FILE_BYTES, FILE_BYTES + 1, UINT32_MAX, UINT64_MAX};
            unsigned target = Next() % 7;
            uint64_t value = edges[Next() % (sizeof(edges) / sizeof(*edges))];
            uint8_t *entry = mutated + INDEX_AT + (Next() % COUNT) * CTR_PAK_ENTRY_BYTES;
            switch (target)
            {
            case 0: Put32(mutated + 36, (uint32_t)value); break;
            case 1: Put64(mutated + 40, value); break;
            case 2: Put64(mutated + 48, value); break;
            case 3: Put64(entry + 16, value); break;
            case 4: Put32(entry + 24, (uint32_t)value); break;
            case 5: Put32(entry + 28, (uint32_t)value); break;
            default: Put32(entry + 12, (uint32_t)value); break;
            }
            Seal(mutated, true);
            break;
        }
        default: /* Fully random data, sometimes with magic and a valid header CRC. */
            for (size_t i = 0; i < sizeof(mutated); ++i)
                mutated[i] = (uint8_t)Next();
            if (Next() & 1)
            {
                memcpy(mutated, base, 36);
                Seal(mutated, false);
            }
            break;
        }
        Exercise(mutated, size);
    }
    assert(accepted > 100 && rejected > 10000 && parsedIndexes > 4000);
    printf("Pack fuzz (seed 0x%08x, scale %u): %u accepted, %u rejected, %u reached index parsing\n",
           (unsigned)seed, scale, accepted, rejected, parsedIndexes);
    return 0;
}
