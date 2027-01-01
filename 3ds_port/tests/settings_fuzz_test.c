/* Exercise the real settings file reader and line parser with generated data.
 * Only the device I/O and logging boundaries are stubbed. */
#include <assert.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "3ds_platform.h"
#include "3ds_daynight.h"
#include "3ds_save_io.h"

static uint32_t rng = 0x352acb81u;
static const unsigned char *fixture;
static size_t fixtureSize;
static unsigned opened;
static const unsigned char *stagedFixture;
static size_t stagedSize;
static const unsigned char *backupFixture;
static size_t backupSize;

static uint32_t Next(void)
{
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return rng;
}
void CtrLog_Write(CtrLogCategory category, const char *fmt, ...)
{
    (void)category; (void)fmt;
}
void CtrDayNight_Update(void) {}
bool CtrSave_Replace(const char *name, const char *temp, const char *backup,
                     const void *data, size_t size)
{
    (void)name; (void)temp; (void)backup; (void)data; (void)size;
    abort(); /* reading settings must never write */
}
unsigned CtrSave_LastError(void) { return 0; }

FILE *CtrFs_OpenData(const char *name, const char *mode)
{
    const unsigned char *data;
    size_t size;
    assert(strcmp(mode, "r") == 0);
    ++opened;
    if (strcmp(name, "settings.txt") == 0)
    {
        data = fixture;
        size = fixtureSize;
    }
    else if (strcmp(name, "settings.txt.tmp") == 0)
    {
        data = stagedFixture;
        size = stagedSize;
    }
    else
    {
        assert(strcmp(name, "settings.txt.bak") == 0);
        data = backupFixture;
        size = backupSize;
    }
    if (data == NULL)
        return NULL;
    FILE *f = tmpfile();
    assert(f && fwrite(data, 1, size, f) == size);
    rewind(f);
    return f;
}

static void Read(const unsigned char *bytes, size_t size)
{
    fixture = bytes;
    fixtureSize = size;
    stagedFixture = backupFixture = NULL;
    opened = 0;
    CtrSettings_Defaults();
    CtrSettings_Load();
    assert(opened == 1);
    fixture = NULL;
}

static void RoundTrip(void)
{
    char canonical[8192], after[8192];
    int length = CtrSettings_Text(canonical, sizeof(canonical));
    assert(length >= 0 && (size_t)length < sizeof(canonical));
    assert((size_t)length == strlen(canonical));

    /* Exact-size/truncated output allocations catch serializer overruns. */
    unsigned capacity = Next() % ((unsigned)length + 2);
    char *small = malloc(capacity ? capacity : 1);
    assert(small);
    memset(small, 0x5a, capacity ? capacity : 1);
    assert(CtrSettings_Text(small, capacity) >= 0);
    if (capacity)
    {
        unsigned prefix = capacity - 1;
        if (prefix > (unsigned)length)
            prefix = (unsigned)length;
        assert(memcmp(small, canonical, prefix) == 0 && small[prefix] == '\0');
    }
    else
        assert(small[0] == 0x5a);
    free(small);

    Read((const unsigned char *)canonical, (size_t)length);
    assert(CtrSettings_Text(after, sizeof(after)) == length);
    assert(strcmp(after, canonical) == 0);
    assert(CtrSettings_VoxelPitch() >= 34 && CtrSettings_VoxelPitch() <= 46);
    assert(CtrSettings_VoxelZoom() >= 90 && CtrSettings_VoxelZoom() <= 120);
    assert(CtrSettings_SpeedHalves() >= 2 && CtrSettings_SpeedHalves() <= 8);
}

static void Recovery(void)
{
    static const unsigned char valid[] = "voxel=1\ncustom=42\n#end\n";
    static const unsigned char incomplete[] = "voxel=1\ncustom=42\n";
    static const unsigned char backup[] = "voxel=0\ncustom=7\n";
    fixture = NULL;
    stagedFixture = valid; stagedSize = sizeof(valid) - 1;
    backupFixture = backup; backupSize = sizeof(backup) - 1;
    CtrSettings_Defaults();
    CtrSettings_Load();
    assert(CtrSettings_Voxel() && CtrSettings_GetInt("custom", -1) == 42);
    stagedFixture = incomplete; stagedSize = sizeof(incomplete) - 1;
    CtrSettings_Defaults();
    CtrSettings_Load();
    assert(!CtrSettings_Voxel() && CtrSettings_GetInt("custom", -1) == 7);
    stagedFixture = backupFixture = NULL;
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
    /* Known valid and invalid numeric boundaries, including unsafe casts. */
    static const unsigned char boundaries[] =
        "voxel=1\nvoxel=9\nvoxel_pitch=46\nvoxel_pitch=99999\n"
        "speed=3\nspeed=2.5\nspeed=nan\nspeed=inf\nspeed=1e300\nspeed=2junk\n"
        "extra_min=-2147483648\nextra_max=2147483647\nextra_max=2147483648\n";
    Read(boundaries, sizeof(boundaries) - 1);
    assert(CtrSettings_Voxel() && CtrSettings_VoxelPitch() == 46);
    /* 2.5 is not an enabled speed step; the invalid writes keep the valid 3x. */
    assert(CtrSettings_SpeedHalves() == 6);
    assert(CtrSettings_GetInt("extra_min", 0) == INT_MIN);
    assert(CtrSettings_GetInt("extra_max", 0) == INT_MAX);
    RoundTrip();
    Recovery();

    /* A long or binary-garbled physical line must never be split into an
     * apparent setting by the reader's bounded buffer. */
    unsigned char overlong[80];
    memset(overlong, 'x', 63);
    memcpy(overlong + 63, "voxel=1\n", 8);
    Read(overlong, 71);
    assert(!CtrSettings_Voxel());
    static const unsigned char binary[] = "voxel=1\0garbled\n";
    Read(binary, sizeof(binary) - 1);
    assert(!CtrSettings_Voxel());
    static const unsigned char validLast[] = "voxel=1";
    Read(validLast, sizeof(validLast) - 1);
    assert(CtrSettings_Voxel());

    /* A marker in the tail of an overlong line isn't the terminator of a
     * complete staged settings file. */
    static const unsigned char stagedHead[] = "voxel=1\n";
    unsigned char badStage[80];
    memcpy(badStage, stagedHead, sizeof(stagedHead) - 1);
    memset(badStage + sizeof(stagedHead) - 1, 'x', 63);
    memcpy(badStage + sizeof(stagedHead) - 1 + 63, "#end\n", 5);
    static const unsigned char backup[] = "voxel=0\n";
    stagedFixture = badStage; stagedSize = sizeof(stagedHead) - 1 + 63 + 5;
    backupFixture = backup; backupSize = sizeof(backup) - 1;
    CtrSettings_Defaults();
    CtrSettings_Load();
    assert(!CtrSettings_Voxel());
    stagedFixture = backupFixture = NULL;

    static const char *const keys[] = {"voxel", "voxel_pitch", "voxel_zoom", "voxel_blur",
        "voxel_battle", "fps", "run", "speed", "custom", "a_very_long_extra_key_123456789"};
    static const char *const values[] = {"-2147483649", "-2147483648", "2147483647", "2147483648",
        "0", "1", "-1", "34", "90", "120", "100", "1.5", "2", "3", "4", "1e300", "nan",
        "-inf", "", "0junk", "9.99999999999999", "+0", " 2 ", "3e-50"};

    for (unsigned turn = 0; turn < 15000 * scale; ++turn)
    {
        size_t n = Next() % 256;
        char *line = malloc(n + 1);
        assert(line);
        if (turn % 3 == 0)
        {
            const char *key = keys[Next() % (sizeof(keys) / sizeof(*keys))];
            const char *value = values[Next() % (sizeof(values) / sizeof(*values))];
            snprintf(line, n + 1, "%s=%s", key, value);
        }
        else
        {
            static const char alphabet[] = "abcdefghijklmnopqrstuvwxyz_0123456789= +-\t\r\n";
            for (size_t i = 0; i < n; ++i)
                line[i] = turn % 3 == 1 ? alphabet[Next() % (sizeof(alphabet) - 1)] : (char)Next();
            line[n] = '\0';
        }
        CtrSettings_ApplyLine(line);
        free(line);
        if (turn % 50 == 0)
            RoundTrip();
        if (turn % 100 == 0)
            CtrSettings_Defaults();
    }

    unsigned char bytes[1024];
    for (unsigned turn = 0; turn < 500 * scale; ++turn)
    {
        size_t n = Next() % sizeof(bytes);
        for (size_t i = 0; i < n; ++i)
            bytes[i] = (unsigned char)Next();
        Read(bytes, n);
        RoundTrip();
    }
    printf("Settings fuzz (seed 0x%08x, scale %u): %u generated lines, %u files, %u serialization round trips and recovery fixtures\n",
           (unsigned)seed, scale, 15000 * scale, 500 * scale, 800 * scale + 1);
    return 0;
}
