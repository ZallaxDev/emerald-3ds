/*
 * Part of 3ds_video.c. The GPU no longer answering: seen by the hang watch
 * (CtrLog_OnStall), told to the card and mended. An Old 3DS stopped for good
 * every few thousand frames, most of all with SHADOW QUALITY on HIGH, which
 * draws the world's geometry twice, but in LOW too: where a plain draw came
 * before an indexed one, as far as its images tell. Every draw is indexed now
 * (video/draw_indexed.h). The game waited for it for ever.
 *
 * Seen twice on the same command half a second apart (no list takes a tenth
 * of that): the service is first asked to look at its commands again, in case
 * one was only left lying; then the GPU is reset, the frame's other lists
 * are dropped - they build on a state that is gone - and its copies and
 * transfers kept, and the frame ends. The next one sends the whole state
 * again, as Citro3D does back from the HOME menu (GpuResetMend), and what lay
 * in VRAM is made again (VramLostManage). Some seconds of standing still and
 * the world built anew, instead of the end.
 *
 * Without that last part it did not hold (2026-12-29 and -30): the frames
 * after the reset took the GPU two seconds each, in LOW too, and the console
 * went dark. HIGH is left for LOW after one (CtrVoxel_GpuWasReset). With it
 * the game went on, but on black screens (StallScreensOn, seen to work on the
 * console the same day). The voxel world is seen to go and come back: that is
 * its VRAM being made again.
 */
#include "3ds_data_paths.h"
#define STALL_DIR CTR_DATA_DIR
#define STALL_MAGIC 0x474E4148u /* "HANG" */
#define STALL_FILES 6u

/* A file: this header, the queue's entries, then the list. */
typedef struct
{
    uint32_t magic, version;
    uint32_t entries, entrySize, done, submitted;
    uint32_t stage, frame;
    uint32_t listAddress, listSize;
    uint32_t chunkAddress, chunkSize;
} StallHeader;

static volatile bool sGpuWasReset;
static unsigned sGpuResets;
static bool sSurfacesLost; /* the 2D surfaces in VRAM, with a reset (VramLostManage) */

static void StallFile(const StallHeader *head, const void *entries, const void *list)
{
    char path[64];
    FILE *file;

    snprintf(path, sizeof(path), STALL_DIR "gpu_hang%u.bin", sGpuResets % STALL_FILES);
    file = fopen(path, "wb");
    if (file == NULL) return;
    fwrite(head, sizeof(*head), 1, file);
    fwrite(entries, head->entrySize, head->entries, file);
    if (head->listSize != 0) fwrite(list, 1, head->listSize, file);
    fclose(file);
}

/*
 * The picture as far as the GPU got with it, its depth and the shadow map, to
 * gpu_hang_view.bin: the draw it stopped in is the first one missing. The
 * first hang's alone. VRAM read by the CPU, which a hung GPU left alone
 * before (its registers it did not), through a buffer of its own: the card's
 * driver is not asked to read VRAM. Magic, then address and size of each,
 * then the three.
 */
static void StallView(void)
{
    static uint8_t bounce[16 * 1024];
    unsigned shadowBytes;
    const void *shadow = CtrVoxel_ShadowMemory(&shadowBytes);
    const struct { const void *at; uint32_t bytes; } part[3] = {
        {sSurface.data, 512u * 256u * 4u}, {sLogical->frameBuf.depthBuf, 512u * 256u * 2u}, {shadow, shadowBytes},
    };
    uint32_t head[8] = {0x57454956u /* "VIEW" */, 1};
    FILE *file = fopen(STALL_DIR "gpu_hang_view.bin", "wb");
    bool ok;

    if (file == NULL) return;
    setvbuf(file, NULL, _IONBF, 0);
    for (unsigned i = 0; i < 3; ++i)
    {
        head[2 + i * 2] = (uint32_t)(uintptr_t)part[i].at;
        head[3 + i * 2] = part[i].bytes;
    }
    ok = fwrite(head, 1, sizeof(head), file) == sizeof(head);
    for (unsigned i = 0; i < 3; ++i)
        for (uint32_t at = 0; ok && at < part[i].bytes; at += sizeof(bounce))
        {
            memcpy(bounce, (const uint8_t *)part[i].at + at, sizeof(bounce));
            ok = fwrite(bounce, 1, sizeof(bounce), file) == sizeof(bounce);
        }
    fclose(file);
    CtrLog_Write(CTR_LOG_ERROR, "STALL picture so far %s", ok ? "written" : "cut short");
}

/* The queue and the command it is on, in port.log and a file. */
static void StallTell(const gxCmdQueue_s *queue)
{
    const gxCmdEntry_s *entry = &queue->entries[queue->lastEntry];
    StallHeader head = {.magic = STALL_MAGIC, .version = 2};
    const void *list = NULL;

    CtrLog_Write(CTR_LOG_ERROR, "STALL queue: %u done, %u submitted, %u in all, stage %u; on %08lx %08lx %08lx %08lx "
                 "%08lx %08lx %08lx %08lx", queue->lastEntry, queue->curEntry, queue->numEntries, sGpuStage,
                 (unsigned long)entry->data[0], (unsigned long)entry->data[1], (unsigned long)entry->data[2],
                 (unsigned long)entry->data[3], (unsigned long)entry->data[4], (unsigned long)entry->data[5],
                 (unsigned long)entry->data[6], (unsigned long)entry->data[7]);
    head.entries = queue->numEntries;
    head.entrySize = sizeof(*entry);
    head.done = queue->lastEntry;
    head.submitted = queue->curEntry;
    head.stage = sGpuStage;
    head.frame = sStats.frames;
    if ((entry->data[0] & 0xFFu) == 1u) /* a command list: its address, its size */
    {
        list = (const void *)(uintptr_t)entry->data[1];
        head.listAddress = entry->data[1];
        head.listSize = entry->data[2];
        if (head.listSize > 1024u * 1024u) head.listSize = 0;
    }
    StallFile(&head, queue->entries, list);
    CtrLog_Wake(); /* (what is told so far, before VRAM is touched) */
    if (sGpuResets == 0) StallView();
}

/*
 * The screens' timings, which the reset may take with it: noted at the first
 * picture, with the GPU well - reading a hung one's registers once took the
 * console with it. Not where the pictures lie nor their format: the next
 * swap sets those. The word at 0x40 of each screen's is left out: it moves by
 * itself (a counter), and every reset "put back" an old value into it.
 */
static const struct { uint32_t at; unsigned count; } sStallKept[] = {
    {0x400004u, 1}, {0x400050u, 2},
    {0x400400u, 16}, {0x400444u, 3}, {0x40045Cu, 3}, {0x40049Cu, 1},
    {0x400500u, 16}, {0x400544u, 3}, {0x40055Cu, 3}, {0x40059Cu, 1},
    {0x400474u, 1}, {0x400574u, 1}, /* the screens' own clocks, as gspInit starts them */
};
#define STALL_KEPT (sizeof(sStallKept) / sizeof(sStallKept[0]))

static u32 sStallWas[STALL_KEPT][20];
static bool sStallNoted;

static void StallNote(void)
{
    if (sStallNoted) return;
    sStallNoted = true;
    for (unsigned r = 0; r < STALL_KEPT; ++r)
        if (R_FAILED(GSPGPU_ReadHWRegs(sStallKept[r].at, sStallWas[r], (u8)(sStallKept[r].count * 4u))))
            sStallNoted = false;
}

/*
 * The service's own list of commands, in the memory it shares with the game:
 * up to three of the queue's are there at a time. Those behind the command it
 * stood on are lists of the frame being dropped, and the service would run
 * them on the GPU just reset, which knows nothing of their state: the console
 * went dark for good at the first stall with three of them (2026-12-29).
 * libctru keeps the address to itself; it is read where its
 * gspSubmitGxCommand loads it from, once the code is seen to be that one.
 */
static volatile u32 *StallServiceList(void)
{
    const u32 *code = (const u32 *)(uintptr_t)gspSubmitGxCommand;
    const u8 *thread;
    u8 *const *shared;

    if (code[0] != 0xE3A03B02u || code[2] != 0xE59F210Cu || code[3] != 0xE59F110Cu)
        return NULL;
    thread = (const u8 *)(uintptr_t)code[71];
    shared = (u8 *const *)(uintptr_t)code[72];
    return *shared == NULL ? NULL : (volatile u32 *)(void *)(*shared + 0x800u + *thread * 0x200u);
}

/* Its header: byte 0 the command it is at, 1 how many wait, 2 and 3 its state. */
static void StallServiceCut(void)
{
    volatile u32 *head = StallServiceList();
    u32 was = 0;

    if (head != NULL)
        do was = __ldrex((s32 *)(uintptr_t)head);
        while (__strex((s32 *)(uintptr_t)head, (s32)(was & ~0xFF00u)));
    CtrLog_Write(CTR_LOG_ERROR, "STALL service list %08lx (%s)", (unsigned long)was, head != NULL ? "cut" : "not known");
}

static void StallReset(void)
{
    static u32 now[20];
    static const struct { uint32_t at; u32 value; } start[] = { /* gspInit's, for the drawing engine */
        {0x401000u, 0}, {0x401080u, 0x12345678u}, {0x4010C0u, 0xFFFFFFF0u}, {0x4010D0u, 1}, {0x401914u, 1},
    };
    unsigned put = 0;
    Result reset;

    reset = GSPGPU_ResetGpuCore();
    svcSleepThread(20 * 1000000ll);
    for (unsigned i = 0; i < sizeof(start) / sizeof(start[0]); ++i)
        GSPGPU_WriteHWRegs(start[i].at, &start[i].value, 4);
    for (unsigned r = 0; sStallNoted && r < STALL_KEPT; ++r)
    {
        if (R_FAILED(GSPGPU_ReadHWRegs(sStallKept[r].at, now, (u8)(sStallKept[r].count * 4u))))
            continue;
        for (unsigned i = 0; i < sStallKept[r].count; ++i)
            if (now[i] != sStallWas[r][i])
            {
                GSPGPU_WriteHWRegs(sStallKept[r].at + i * 4u, &sStallWas[r][i], 4);
                if (put < 6)
                    CtrLog_Write(CTR_LOG_ERROR, "STALL screen register %06lx: %08lx, was %08lx",
                                 (unsigned long)(sStallKept[r].at + i * 4u), (unsigned long)now[i],
                                 (unsigned long)sStallWas[r][i]);
                ++put;
            }
    }
    CtrLog_Write(CTR_LOG_ERROR, "STALL GPU reset (%08lx), %u screen registers put back", (unsigned long)reset, put);
}

/* What of the queue is still to be run once the drawing lists are dropped:
 * everything after the command it stood on that is not one. */
static void StallQueueCut(gxCmdQueue_s *queue)
{
    unsigned kept = queue->lastEntry + 1u;

    for (unsigned i = kept; i < queue->numEntries; ++i)
        if ((queue->entries[i].data[0] & 0xFFu) != 1u)
        {
            if (i != kept) queue->entries[kept] = queue->entries[i];
            ++kept;
        }
    queue->curEntry = queue->lastEntry + 1u;
    queue->numEntries = (u16)kept;
}

/* (libctru's, called by its own event thread) */
void gxCmdQueueInterrupt(GSPGPU_Event irq);

static void GpuStalled(unsigned stalledMs)
{
    static unsigned onDone, onFrame, tries;
    static uint32_t onFor;
    gxCmdQueue_s *queue = sFrameQueue;
    unsigned done;

    /* Only a command given to the GPU and not answered: a queue not started
     * yet, or empty, is a frame held up elsewhere (a load). */
    if (queue == NULL || queue->curEntry <= queue->lastEntry || queue->lastEntry >= queue->numEntries)
    {
        onFor = 0;
        return;
    }
    done = queue->lastEntry;
    if (onFor == 0 || onFrame != sStats.frames || onDone != done || stalledMs <= onFor)
    {
        if (onFor == 0 || onFrame != sStats.frames || stalledMs <= onFor)
            tries = 0;
        onDone = done;
        onFrame = sStats.frames;
        onFor = stalledMs;
        return;
    }
    onFor = stalledMs;
    if (tries == 0)
    {
        StallTell(queue);
        GSPGPU_TriggerCmdReqQueue();
        svcSleepThread(100 * 1000000ll);
        if (queue->lastEntry != done || sStats.frames != onFrame)
        {
            CtrLog_Write(CTR_LOG_ERROR, "STALL the command had been left lying: it goes on");
            return;
        }
    }
    if (tries >= 4)
        return;
    ++tries;
    if (tries == 1)
    {
        ++sGpuResets;
        /* (what is told so far reaches the card first: the watch's caller
         * wakes the log's writer, and the reset is not proven) */
        CtrLog_Wake();
        svcSleepThread(300 * 1000000ll);
        StallServiceCut();
        StallReset();
        StallQueueCut(queue);
    }
    else /* what was kept of it does not come back either: none of it */
    {
        queue->numEntries = queue->curEntry = (u16)(done + 1u);
        CtrLog_Write(CTR_LOG_ERROR, "STALL still: the rest of the frame dropped too");
    }
    sGpuWasReset = true;
    __dsb();
    gxCmdQueueInterrupt(GSPGPU_EVENT_P3D);
}

/*
 * The screens lit again. After the reset the game went on, drawing at its
 * usual pace, with both of them black until the HOME menu had been opened and
 * left (2026-12-30, twice): so what that way back does, without the menu - the
 * GPU's right given up and taken again - then the screens told not to be
 * black, as gfxInit does. No command of the game's is with the GPU here.
 */
static void StallScreensOn(void)
{
    u32 top = 0, bottom = 0;
    Result save, release, acquire, restore, light;

    GSPGPU_ReadHWRegs(0x400474u, &top, 4);
    GSPGPU_ReadHWRegs(0x400574u, &bottom, 4);
    save = GSPGPU_SaveVramSysArea();
    release = GSPGPU_ReleaseRight();
    acquire = GSPGPU_AcquireRight(0);
    restore = GSPGPU_RestoreVramSysArea();
    light = GSPGPU_SetLcdForceBlack(0);
    CtrLog_Write(CTR_LOG_ERROR, "STALL screens on again: clocks %08lx %08lx; save %08lx release %08lx acquire %08lx "
                 "restore %08lx light %08lx", (unsigned long)top, (unsigned long)bottom, (unsigned long)save,
                 (unsigned long)release, (unsigned long)acquire, (unsigned long)restore, (unsigned long)light);
}

/* A frame begun, after a reset: the GPU knows nothing of what it was told. */
static void GpuResetMend(void)
{
    StallNote();
    if (!sGpuWasReset) return;
    sGpuWasReset = false;
    StallScreensOn();
    CtrVideo_GpuStateUnknown();
    CtrVoxel_GpuWasReset();
    sSurfacesLost = true;
    sBloomBlack = false;
    CtrLog_Write(CTR_LOG_ERROR, "STALL mended: drawing again, %u so far", sGpuResets);
}
