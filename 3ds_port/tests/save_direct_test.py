"""The save written with nothing taken from the heap: the production
3ds_save_io.c as the console builds it, over a file service made of a host
file, with every fopen failing as on an Old 3DS whose heap is full. And the C
library's way still there when the service refuses."""
import argparse
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]

CTRU = r'''
#include <stdint.h>
#include <stdbool.h>
typedef uint32_t u32; typedef uint64_t u64; typedef int32_t s32; typedef s32 Result; typedef int Handle;
typedef struct { int type; const char *data; } FS_Path;
enum { ARCHIVE_SDMC = 9, PATH_EMPTY = 1, PATH_ASCII = 3 };
enum { FS_OPEN_READ = 1, FS_OPEN_WRITE = 2, FS_OPEN_CREATE = 4 };
enum { FS_WRITE_FLUSH = 1, FS_WRITE_UPDATE_TIME = 0x100 };
#define R_FAILED(rc) ((rc) < 0)
#define R_SUCCEEDED(rc) ((rc) >= 0)
static inline FS_Path fsMakePath(int type, const char *path) { return (FS_Path){type, path}; }
Result FSUSER_OpenFileDirectly(Handle *out, int archive, FS_Path root, FS_Path path, u32 flags, u32 attributes);
Result FSFILE_GetSize(Handle file, u64 *size);
Result FSFILE_SetSize(Handle file, u64 size);
Result FSFILE_Write(Handle file, u32 *written, u64 offset, const void *data, u32 size, u32 flags);
Result FSFILE_Close(Handle file);
'''

TEST = r'''
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <3ds.h>
#include "3ds_save_io.h"
#undef fopen
#undef rename
int rename(const char *, const char *);
FILE *fopen(const char *, const char *);
static bool noHeap = true, refuse, failWrite;
static int opens, closes, flushed;
/* "sdmc:/..." names in the working directory, for both ways. */
static const char *Host(const char *path) { return strncmp(path, "sdmc:", 5) == 0 ? strrchr(path, '/') + 1 : path; }
FILE *CtrTestOpen(const char *path, const char *mode) { if (noHeap) { errno = ENOMEM; return NULL; } return fopen(Host(path), mode); }
FILE *CtrFs_OpenData(const char *name, const char *mode) { return CtrTestOpen(name, mode); }
int CtrTestRename(const char *from, const char *to)
{
    /* The console's file service refuses a name already taken. */
    if (access(Host(to), F_OK) == 0) { errno = EEXIST; return -1; }
    return rename(Host(from), Host(to));
}
int CtrTestRemove(const char *path) { return unlink(Host(path)); }
Result FSUSER_OpenFileDirectly(Handle *out, int archive, FS_Path root, FS_Path path, u32 flags, u32 attributes)
{
    assert(archive == ARCHIVE_SDMC && root.type == PATH_EMPTY && path.type == PATH_ASCII && path.data[0] == '/' && !attributes);
    if (refuse) return -5;
    *out = open(strrchr(path.data, '/') + 1, (flags & FS_OPEN_WRITE ? O_RDWR : O_RDONLY) | (flags & FS_OPEN_CREATE ? O_CREAT : 0), 0600);
    if (*out < 0) return -4;
    ++opens;
    return 0;
}
Result FSFILE_GetSize(Handle file, u64 *size) { struct stat s; assert(fstat(file, &s) == 0); *size = s.st_size; return 0; }
Result FSFILE_SetSize(Handle file, u64 size) { return ftruncate(file, size); }
Result FSFILE_Write(Handle file, u32 *written, u64 offset, const void *data, u32 size, u32 flags)
{
    flushed += (flags & FS_WRITE_FLUSH) != 0;
    if (failWrite) { *written = 0; return -7; }
    *written = pwrite(file, data, size, offset);
    return 0;
}
Result FSFILE_Close(Handle file) { ++closes; return close(file); }

static size_t Read(const char *name, void *to, size_t size)
{
    FILE *file = fopen(name, "rb");
    size_t got = file ? fread(to, 1, size, file) : 0;
    if (file) fclose(file);
    return got;
}

int main(void)
{
    static const char path[] = "sdmc:/3ds/emerald3ds/test.sav";
    unsigned char flash[64], disk[128];
    FILE *file;

    /* None yet: made whole from the mirror, the range in it. */
    memset(flash, 0xFF, sizeof(flash));
    assert(CtrFlash_WriteRange(path, flash, sizeof(flash), 8, 16, "sector", 6));
    assert(Read("test.sav", disk, sizeof(disk)) == sizeof(flash) && memcmp(disk, flash, sizeof(flash)) == 0);
    assert(memcmp(disk + 16, "sector", 6) == 0 && opens == closes && flushed == 2);
    /* One with a trailer after the flash, which stays. */
    file = fopen("test.sav", "ab"); fwrite("CLOCK", 1, 5, file); fclose(file);
    assert(CtrFlash_WriteRange(path, flash, sizeof(flash), 8, 58, "ending", 6));
    assert(Read("test.sav", disk, sizeof(disk)) == sizeof(flash) + 5);
    assert(memcmp(disk + 58, "endingCLOCK", 11) == 0 && memcmp(flash + 58, "ending", 6) == 0);
    /* Longer than any save: not written. */
    assert(!CtrFlash_WriteRange(path, flash, sizeof(flash), 4, 0, "no", 2) && flash[0] == 0xFF);
    /* A write that fails leaves the mirror as it was, and the file closed. */
    failWrite = true;
    assert(!CtrFlash_WriteRange(path, flash, sizeof(flash), 8, 0, "no", 2) && flash[0] == 0xFF && opens == closes);
    assert(CtrSave_LastError() == (unsigned)-7);
    failWrite = false;
    /* The service refusing: the C library's way, if there is memory for it. */
    refuse = true;
    assert(!CtrFlash_WriteRange(path, flash, sizeof(flash), 8, 0, "C", 1));
    noHeap = false;
    assert(CtrFlash_WriteRange(path, flash, sizeof(flash), 8, 0, "C", 1) && flash[0] == 'C');
    refuse = false; noHeap = true;
    /* The small stores, new, over one there, and over a longer temp left behind. */
    assert(CtrSave_Replace("a", "a.tmp", "a.bak", "first one", 9));
    assert(Read("a", disk, sizeof(disk)) == 9);
    file = fopen("a.tmp", "wb"); fwrite("longer than the next", 1, 20, file); fclose(file);
    assert(CtrSave_Replace("a", "a.tmp", "a.bak", "second", 6));
    assert(Read("a", disk, sizeof(disk)) == 6 && memcmp(disk, "second", 6) == 0 && access("a.tmp", F_OK) != 0);
    assert(opens == closes);
    puts("PASS save writes: no heap needed, trailer kept, failures leave the mirror, the C library as the way out");
    return 0;
}
'''


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cc", default="cc")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="save-direct-") as directory:
        work = Path(directory)
        (work / "3ds.h").write_text(CTRU)
        (work / "test.c").write_text(TEST)
        subprocess.run([args.cc, "-std=gnu99", "-O1", "-Wall", "-Wextra", "-Werror", "-D__3DS__", "-Dfopen=CtrTestOpen",
                        "-Drename=CtrTestRename", "-Dremove=CtrTestRemove", "-include", "stdio.h",
                        "-I", str(work), "-I", str(ROOT / "include"),
                        str(work / "test.c"), str(ROOT / "src/3ds_save_io.c"), "-o", str(work / "test")], check=True)
        subprocess.run([str(work / "test")], check=True, cwd=work)


if __name__ == "__main__":
    main()
