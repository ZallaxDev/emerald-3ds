#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

#include "3ds_data.h"
#include "3ds_platform.h"
#include "3ds_save_io.h"

#ifdef __3DS__
#include <3ds.h>

/*
 * The writes go straight to the file service, with nothing taken from the
 * heap. The C library's take their FILE and handle from it (and from inside
 * newlib, past the wrapped malloc that has the caches give way): with an Old
 * 3DS's heap full - 0.2 MB were left on one, riding the voxel world - every
 * fopen failed, and with it the League's save and any other after it. They
 * stay as the way out when the service refuses.
 */
static unsigned sLastError;

unsigned CtrSave_LastError(void) { return sLastError; }

static bool SdOk(Result rc)
{
    if (R_FAILED(rc))
        sLastError = (unsigned)rc;
    return R_SUCCEEDED(rc);
}

static bool SdOpen(Handle *file, const char *path, u32 flags)
{
    return strncmp(path, "sdmc:", 5) == 0
        && SdOk(FSUSER_OpenFileDirectly(file, ARCHIVE_SDMC, fsMakePath(PATH_EMPTY, ""),
                                        fsMakePath(PATH_ASCII, path + 5), flags, 0));
}

static bool SdWrite(Handle file, u64 offset, const void *data, size_t size)
{
    u32 written = 0;

    return size == 0 || (SdOk(FSFILE_Write(file, &written, offset, data, size, FS_WRITE_FLUSH | FS_WRITE_UPDATE_TIME))
                         && written == size);
}

static bool SdClose(Handle file, bool ok)
{
    return SdOk(FSFILE_Close(file)) && ok;
}

/* A whole file anew. */
static bool SdWriteWhole(const char *path, const void *data, size_t size)
{
    Handle file;

    return SdOpen(&file, path, FS_OPEN_WRITE | FS_OPEN_CREATE)
        && SdClose(file, SdOk(FSFILE_SetSize(file, size)) && SdWrite(file, 0, data, size));
}

static bool SdExists(const char *path)
{
    Handle file;

    return SdOpen(&file, path, FS_OPEN_READ) && SdClose(file, true);
}

/* CtrFlash_WriteRange's file: made or completed from the mirror, then the range. */
static bool SdWriteFlash(const char *path, const unsigned char *mirror, size_t flashSize, size_t trailerMax,
                         size_t offset, const void *data, size_t size)
{
    Handle file;
    u64 fileSize = 0;
    bool ok;

    if (!SdOpen(&file, path, FS_OPEN_READ | FS_OPEN_WRITE | FS_OPEN_CREATE))
        return false;
    ok = SdOk(FSFILE_GetSize(file, &fileSize)) && fileSize <= (u64)flashSize + trailerMax;
    if (ok && fileSize < flashSize)
        ok = SdWrite(file, fileSize, mirror + fileSize, flashSize - (size_t)fileSize);
    return SdClose(file, ok && SdWrite(file, offset, data, size));
}
#else
unsigned CtrSave_LastError(void) { return 0; }
static bool SdWriteWhole(const char *path, const void *data, size_t size) { (void)path; (void)data; (void)size; return false; }
static bool SdExists(const char *path) { (void)path; return false; }
static bool SdWriteFlash(const char *path, const unsigned char *mirror, size_t flashSize, size_t trailerMax,
                         size_t offset, const void *data, size_t size)
{
    (void)path; (void)mirror; (void)flashSize; (void)trailerMax; (void)offset; (void)data; (void)size;
    return false;
}
#endif

static bool DataPath(char *path, size_t size, const char *name)
{
    int length = snprintf(path, size, "%s%s", CTR_DATA_DIR, name);
    return length >= 0 && (size_t)length < size;
}

bool CtrSave_Replace(const char *name, const char *temp, const char *backup,
                     const void *data, size_t size)
{
    char targetPath[128], tempPath[128], backupPath[128];
    FILE *file;
    bool ok;

    if (!DataPath(targetPath, sizeof(targetPath), name)
     || !DataPath(tempPath, sizeof(tempPath), temp)
     || !DataPath(backupPath, sizeof(backupPath), backup))
        return false;

    ok = SdWriteWhole(tempPath, data, size);
    if (!ok)
    {
        file = CtrFs_OpenData(temp, "wb");
        if (file == NULL)
            return false;
        ok = fwrite(data, 1, size, file) == size && fflush(file) == 0;
        if (fclose(file) != 0)
            ok = false;
    }
    if (!ok)
    {
        remove(tempPath);
        return false;
    }
    if (rename(tempPath, targetPath) == 0)
        return true;

    /* Some FAT implementations refuse to replace an existing destination. */
    if (!SdExists(targetPath))
    {
        file = CtrFs_OpenData(name, "rb");
        if (file == NULL)
            return false;  /* a complete temp file remains available for recovery */
        fclose(file);
    }
    remove(backupPath);
    if (rename(targetPath, backupPath) == 0)
    {
        if (rename(tempPath, targetPath) == 0)
            return true;
        if (rename(backupPath, targetPath) != 0)
            return false;  /* preserve both recovery candidates */
    }
    remove(tempPath);
    return false;
}

bool CtrFlash_WriteRange(const char *path, void *flash, size_t flashSize, size_t trailerMax,
                        size_t offset, const void *data, size_t size)
{
    unsigned char *mirror = flash;
    FILE *file;
    long fileSize;
    bool ok;

    if (path == NULL || flash == NULL || data == NULL || offset > LONG_MAX || offset > flashSize || size > flashSize - offset)
        return false;
    if (SdWriteFlash(path, mirror, flashSize, trailerMax, offset, data, size))
    {
        memmove(mirror + offset, data, size);
        return true;
    }
    file = fopen(path, "r+b");
    if (file == NULL && errno == ENOENT)
        file = fopen(path, "w+b");
    if (file == NULL)
        return false;

    fileSize = fseek(file, 0, SEEK_END) == 0 ? ftell(file) : -1;
    ok = fileSize >= 0 && ((size_t)fileSize <= flashSize
                         || (size_t)fileSize - flashSize <= trailerMax);
    if (ok && (size_t)fileSize < flashSize)
    {
        size_t remaining = flashSize - (size_t)fileSize;
        ok = fwrite(mirror + fileSize, 1, remaining, file) == remaining;
    }
    if (ok)
        ok = fseek(file, (long)offset, SEEK_SET) == 0 && fwrite(data, 1, size, file) == size;
    if (ok)
        ok = fflush(file) == 0;
    if (fclose(file) != 0)
        ok = false;
    if (ok)
        memmove(mirror + offset, data, size);
    return ok;
}
