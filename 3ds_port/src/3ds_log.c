#include <3ds.h>
#include <malloc.h>
#include <stdarg.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <errno.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/iosupport.h>
#include <sys/stat.h>
#include "3ds_log.h"

static PrintConsole sConsole;
static const char *const sTags[] =
{
    "BOOT", "VIDEO", "INPUT", "FS", "AUDIO", "GAME", "ERROR"
};

/*
 * The SD card is written by a thread of its own. Written from the caller, as
 * it used to be, every flush stalled whatever frame happened to log: an SD
 * write takes anything from a millisecond to half a second on real hardware
 * (the card's own housekeeping), and an error flushed at once, so a failure
 * logged every frame brought the game to a crawl by itself. Callers now only
 * copy the line into a ring; the writer drains it below the game's priority,
 * so it runs while the game waits for the display.
 *
 * Errors and lifecycle lines still reach the card promptly - the writer is
 * woken for them - and the ring is drained on close. A full ring drops lines
 * and says how many, rather than make a caller wait for the card.
 */
#define LOG_RING (32 * 1024)
#define LOG_FLUSH_MS 2000

static FILE *sFile;
/*
 * A session started from the PC with 3dslink (the Homebrew Launcher's netloader,
 * Y) sends the same lines to it as they are written, when 3dslink waits for
 * them (-s): `3dslink -s emerald3ds.3dsx -- log-host=<the PC's address>`
 * prints the log live, no debug.txt needed (the Homebrew Launcher tested did
 * not pass the PC's address itself; ufw and the like must let port 17491 in).
 * A session started any other way never opens the network.
 */
#define LINK_SOC_BYTES 0x40000
static int sLink = -1;
static u32 *sLinkSoc;
static char sRing[LOG_RING];
static unsigned sHead, sTail;   /* written at sHead, drained from sTail */
static unsigned sDropped;
static LightLock sLock;
/* Held for a whole drain, so that two threads draining inline (no writer
 * thread) never share the chunk buffer or close the file twice; and around
 * the console, which the overlay and a fatal error both draw on. */
static LightLock sDrainLock, sConsoleLock;
static LightEvent sWake;
static Thread sWriter;
static volatile bool sQuit;

static unsigned RingUsed(void)
{
    return (sHead - sTail + LOG_RING) % LOG_RING;
}

static void RingPut(const char *text, unsigned length)
{
    if (length >= LOG_RING - RingUsed())
    {
        ++sDropped;
        return;
    }
    for (unsigned i = 0; i < length; ++i)
    {
        sRing[sHead] = text[i];
        sHead = (sHead + 1) % LOG_RING;
    }
}

/*
 * perf.bin: the frame profiler's fixed-size records (3ds_prof.c), in a ring
 * of their own so that a burst of text never pushes them out, drained by the
 * same thread after the text.
 */
#define BIN_RING (64 * 1024)
static FILE *sBinFile;
static uint8_t sBinRing[BIN_RING];
static unsigned sBinHead, sBinTail, sBinDropped;
static void Drain(void);

void CtrLog_WriteBinary(const void *data, unsigned size)
{
    const uint8_t *bytes = data;

    if (sBinFile == NULL)
        return;
    LightLock_Lock(&sLock);
    if (size >= BIN_RING - (sBinHead - sBinTail + BIN_RING) % BIN_RING)
        ++sBinDropped;
    else
        for (unsigned i = 0; i < size; ++i)
        {
            sBinRing[sBinHead] = bytes[i];
            sBinHead = (sBinHead + 1) % BIN_RING;
        }
    LightLock_Unlock(&sLock);
    if (sWriter == NULL && (sBinHead - sBinTail + BIN_RING) % BIN_RING > BIN_RING / 2)
        Drain();
}

static void DrainBinary(void)
{
    static uint8_t chunk[4096];

    for (;;)
    {
        unsigned n = 0, dropped;

        LightLock_Lock(&sLock);
        while (sBinTail != sBinHead && n < sizeof(chunk))
        {
            chunk[n++] = sBinRing[sBinTail];
            sBinTail = (sBinTail + 1) % BIN_RING;
        }
        dropped = sBinDropped;
        sBinDropped = 0;
        LightLock_Unlock(&sLock);
        if (dropped != 0 && sFile != NULL)
            fprintf(sFile, "[ERROR] perf.bin ring full: %u records dropped\n", dropped);
        if (n == 0)
            break;
        if (sBinFile != NULL && fwrite(chunk, 1, n, sBinFile) != n)
        {
            fclose(sBinFile);
            sBinFile = NULL;
        }
    }
    if (sBinFile != NULL && fflush(sBinFile) != 0)
    {
        fclose(sBinFile);
        sBinFile = NULL;
    }
}

/* Everything in the ring, out to the card: by the writer, by the closer, or
 * inline by every caller when there is no writer thread. */
static volatile uint64_t sDrainStart, sDrainEnd;

void CtrLog_LastDrain(float *ms, float *agoMs)
{
    uint64_t start = sDrainStart, end = sDrainEnd, now = svcGetSystemTick();

    /* One still under way: its time so far, ended no time ago. */
    if (start > end)
    {
        *ms = (float)(now - start) * 1000.0f / SYSCLOCK_ARM11;
        *agoMs = 0.0f;
        return;
    }
    *ms = (float)(end - start) * 1000.0f / SYSCLOCK_ARM11;
    *agoMs = end != 0 ? (float)(now - end) * 1000.0f / SYSCLOCK_ARM11 : 1.0e6f;
}

static void Drain(void)
{
    static char chunk[4096];

    LightLock_Lock(&sDrainLock);
    sDrainStart = svcGetSystemTick();
    for (;;)
    {
        unsigned n = 0, dropped;

        LightLock_Lock(&sLock);
        while (sTail != sHead && n < sizeof(chunk))
        {
            chunk[n++] = sRing[sTail];
            sTail = (sTail + 1) % LOG_RING;
        }
        dropped = sDropped;
        sDropped = 0;
        LightLock_Unlock(&sLock);
        if (dropped != 0 && sFile != NULL)
            fprintf(sFile, "[ERROR] log ring full: %u lines dropped\n", dropped);
        if (n == 0)
            break;
        if (sFile != NULL && fwrite(chunk, 1, n, sFile) != n)
        {
            fclose(sFile);
            sFile = NULL;
        }
        for (unsigned sent = 0; sLink >= 0 && sent < n;)
        {
            /* Never waits: a line the network cannot take now is lost
             * rather than the writer (and the SD file with it) held. */
            ssize_t done = send(sLink, chunk + sent, n - sent, MSG_DONTWAIT);

            if (done < 0 && errno == EAGAIN)
                break;
            if (done <= 0)
            {
                /* The PC went away: the file, if any, goes on alone. */
                close(sLink);
                sLink = -1;
                break;
            }
            sent += (unsigned)done;
        }
    }
    if (sFile != NULL && fflush(sFile) != 0)
    {
        fclose(sFile);
        sFile = NULL;
    }
    DrainBinary();
    sDrainEnd = svcGetSystemTick();
    LightLock_Unlock(&sDrainLock);
}

static void Writer(void *arg)
{
    (void)arg;
    while (!sQuit)
    {
        LightEvent_WaitTimeout(&sWake, (s64)LOG_FLUSH_MS * 1000000);
        Drain();
    }
}

/*
 * The hang watch (3ds_log.h). The beat and the mark are single words written
 * by the main thread and read here: no lock, a torn pair only names the mark
 * next to the one meant.
 */
#define WATCH_PERIOD_MS 500
#define WATCH_STALL_MS 3000
#define WATCH_AGAIN_MS 15000
#define WATCH_HOOK_MS 1000 /* the stall hook's first call */

static Thread sWatch;
static volatile uint32_t sBeat;
static const char *volatile sMark = "start-up";
static const char *volatile sMarkBefore = "";
static s32 sMainPriority = 0x30;
static void (*volatile sStallHook)(unsigned stalledMs);

void CtrLog_OnStall(void (*hook)(unsigned stalledMs))
{
    sStallHook = hook;
}

void CtrLog_Beat(void)
{
    ++sBeat;
}

void CtrLog_Mark(const char *where)
{
    sMarkBefore = sMark;
    sMark = where;
}

void CtrLog_Wake(void)
{
    LightEvent_Signal(&sWake);
}

static void Watch(void *arg)
{
    uint32_t seen = sBeat;
    unsigned stalledMs = 0, saidAt = 0;
    bool boosted = false;

    (void)arg;
    while (!sQuit)
    {
        const char *mark, *before;

        svcSleepThread((s64)WATCH_PERIOD_MS * 1000000);
        mark = sMark;
        before = sMarkBefore;
        if (sBeat != seen || mark == NULL)
        {
            if (saidAt != 0 && sBeat != seen)
                CtrLog_Write(CTR_LOG_ERROR, "WATCH: the main loop turns again after %u ms", stalledMs);
            seen = sBeat;
            stalledMs = saidAt = 0;
            continue;
        }
        stalledMs += WATCH_PERIOD_MS;
        if (stalledMs >= WATCH_HOOK_MS && sStallHook != NULL)
        {
            sStallHook(stalledMs);
            LightEvent_Signal(&sWake);
        }
        if (stalledMs < WATCH_STALL_MS || (saidAt != 0 && stalledMs - saidAt < WATCH_AGAIN_MS))
            continue;
        saidAt = stalledMs;
        CtrLog_Write(CTR_LOG_ERROR, "WATCH: no frame for %u ms, main thread at \"%s\" (before it \"%s\"), beat %lu",
                     stalledMs, mark, before != NULL ? before : "apt", (unsigned long)seen);
        /* A spinning main thread never lets the writer run, and the line
         * would stay in the ring: the writer goes above it, for good (the
         * game is not coming back to care). */
        if (!boosted && sWriter != NULL)
        {
            svcSetThreadPriority(threadGetHandle(sWriter), sMainPriority - 1 >= 0x18 ? sMainPriority - 1 : 0x18);
            boosted = true;
        }
        LightEvent_Signal(&sWake);
    }
}

/*
 * The bottom screen belongs to the game's own features, so no console is made
 * there. What the game and the platform layer print to stdout/stderr (bios.c
 * reports bad pointers with printf, for one) goes into the log a line at a time
 * instead of onto a screen. A console is only made for a fatal error, or for
 * the diagnostic overlay if it is ever turned back on.
 */
static bool sConsoleReady;
static char sStdLine[256];
static unsigned sStdLength;
static LightLock sStdLock;

static ssize_t StdWrite(struct _reent *r, void *fd, const char *ptr, size_t len)
{
    (void)r; (void)fd;
    LightLock_Lock(&sStdLock);
    for (size_t i = 0; i < len; ++i)
    {
        char c = ptr[i];
        if (c != '\n' && c != '\r' && sStdLength < sizeof(sStdLine) - 1)
            sStdLine[sStdLength++] = c;
        if ((c == '\n' || sStdLength == sizeof(sStdLine) - 1) && sStdLength != 0)
        {
            sStdLine[sStdLength] = 0;
            sStdLength = 0;
            CtrLog_Write(CTR_LOG_GAME, "%s", sStdLine);
        }
    }
    LightLock_Unlock(&sStdLock);
    return (ssize_t)len;
}

static const devoptab_t sStdLog = { .name = "log", .write_r = StdWrite };

static void EnsureConsole(void)
{
    if (sConsoleReady) return;
    consoleInit(GFX_BOTTOM, &sConsole);
    sConsoleReady = true;
}

/* Nothing draws the bottom screen until a feature does: leave it black. */
static void ClearBottomScreen(void)
{
    gfxSetScreenFormat(GFX_BOTTOM, GSP_RGB565_OES);
    gfxSetDoubleBuffering(GFX_BOTTOM, false);
    memset(gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, NULL, NULL), 0, 320 * 240 * 2);
    gfxFlushBuffers();
    gfxSwapBuffers();
    gspWaitForVBlank();
}

/* The host is libctru's __3dslink_host, or "log-host=a.b.c.d" among the
 * arguments (`3dslink -s emerald3ds.3dsx -- log-host=192.168.1.143`) for a
 * launcher that does not pass it. A session started by 3dslink leaves what it
 * found in sdmc:/3ds/emerald3ds/3dslink.txt, the only way to see why no line
 * came. */
extern int __system_argc;
extern char **__system_argv;

static void LinkOpen(void)
{
    struct sockaddr_in host = { .sin_family = AF_INET, .sin_port = htons(LINK3DS_COMM_PORT) };
    bool fromLink = __system_argc > 0 && __system_argv[0] != NULL && strncmp(__system_argv[0], "3dslink:", 8) == 0;
    Result soc = -1;
    int connected = -1, err = 0;
    FILE *note;

    host.sin_addr = __3dslink_host;
    for (int i = 1; i < __system_argc; i++)
        if (__system_argv[i] != NULL && strncmp(__system_argv[i], "log-host=", 9) == 0)
            inet_aton(__system_argv[i] + 9, &host.sin_addr);
    if (host.sin_addr.s_addr == 0 && !fromLink)
        return;
    if (host.sin_addr.s_addr != 0)
    {
        sLinkSoc = memalign(0x1000, LINK_SOC_BYTES);
        soc = sLinkSoc != NULL ? socInit(sLinkSoc, LINK_SOC_BYTES) : -2;
        if (R_SUCCEEDED(soc))
        {
            sLink = socket(AF_INET, SOCK_STREAM, 0);
            if (sLink >= 0)
                connected = connect(sLink, (struct sockaddr *)&host, sizeof(host));
            err = errno;
            if (connected != 0 && sLink >= 0)
            {
                close(sLink);
                sLink = -1;
            }
        }
        if (sLink < 0)
        {
            if (R_SUCCEEDED(soc))
                socExit();
            free(sLinkSoc);
            sLinkSoc = NULL;
        }
    }
    note = fopen("sdmc:/3ds/emerald3ds/3dslink.txt", "w");
    if (note != NULL)
    {
        fprintf(note, "argc %d\n", __system_argc);
        for (int i = 0; i < __system_argc; i++)
            fprintf(note, "argv[%d] %s\n", i, __system_argv[i] != NULL ? __system_argv[i] : "(null)");
        fprintf(note, "libctru host %s\n", inet_ntoa(__3dslink_host));
        fprintf(note, "host %s\nsocInit %08lx\nconnect %d errno %d\n", inet_ntoa(host.sin_addr),
                (unsigned long)soc, connected, err);
        fclose(note);
    }
}

void CtrLog_Init(void)
{
    s32 priority = 0x30;

    LightLock_Init(&sStdLock);
    ClearBottomScreen();
    devoptab_list[STD_OUT] = &sStdLog;
    devoptab_list[STD_ERR] = &sStdLog;
    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);
    mkdir("sdmc:/3ds", 0777);
    mkdir("sdmc:/3ds/emerald3ds", 0777);
    LightLock_Init(&sLock);
    LightLock_Init(&sDrainLock);
    LightLock_Init(&sConsoleLock);
    LightEvent_Init(&sWake, RESET_ONESHOT);
    sHead = sTail = sDropped = 0;
    sQuit = false;
    /* One session per file: the last one is kept as port-prev.log, so the log
     * never grows without bound and a crash is still readable after relaunch. */
    /* No log file unless sdmc:/3ds/emerald3ds/debug.txt exists: players never
     * pay for SD writes; to diagnose, create that file (any content). */
    sFile = NULL;
    {
        FILE *marker = fopen("sdmc:/3ds/emerald3ds/debug.txt", "r");

        if (marker != NULL)
        {
            fclose(marker);
            remove("sdmc:/3ds/emerald3ds/port-prev.log");
            rename("sdmc:/3ds/emerald3ds/port.log", "sdmc:/3ds/emerald3ds/port-prev.log");
            sFile = fopen("sdmc:/3ds/emerald3ds/port.log", "w");
            remove("sdmc:/3ds/emerald3ds/perf-prev.bin");
            rename("sdmc:/3ds/emerald3ds/perf.bin", "sdmc:/3ds/emerald3ds/perf-prev.bin");
            sBinFile = sFile != NULL ? fopen("sdmc:/3ds/emerald3ds/perf.bin", "wb") : NULL;
        }
    }
    LinkOpen();
    sBinHead = sBinTail = sBinDropped = 0;
    if (sBinFile)
        setvbuf(sBinFile, NULL, _IONBF, 0);
    if (sFile)
        /* The ring already batches; a second buffer would only copy twice. */
        setvbuf(sFile, NULL, _IONBF, 0);
    if (sFile || sLink >= 0)
    {
        svcGetThreadPriority(&priority, CUR_THREAD_HANDLE);
        sWriter = threadCreate(Writer, NULL, 8 * 1024,
                               priority + 2 <= 0x3F ? priority + 2 : 0x3F, -2, false);
        sMainPriority = priority;
        sWatch = threadCreate(Watch, NULL, 16 * 1024, priority - 1 >= 0x18 ? priority - 1 : 0x18, -2, false);
    }
    CtrLog_Write(CTR_LOG_BOOT, "--- new session ---");
    CtrLog_Write(CTR_LOG_FS, "SD log %s", sFile == NULL ? "disabled (no debug.txt) or unavailable"
                                         : sWriter != NULL ? "ready" : "ready, written inline");
    if (sLink >= 0)
        CtrLog_Write(CTR_LOG_FS, "log sent to 3dslink");
}

bool CtrLog_Enabled(void)
{
    return sFile != NULL || sLink >= 0;
}

void CtrLog_Write(CtrLogCategory category, const char *format, ...)
{
    char message[384];
    char line[416];
    va_list args;
    unsigned tag = (unsigned)category;
    int length;
    /* Without debug.txt there is nowhere for the line to go: a player's
     * console skips the formatting (floats through vfprintf are slow on the
     * ARM11) and the debug-output SVC altogether. */
    if (sFile == NULL && sLink < 0)
        return;
    if (tag >= sizeof(sTags) / sizeof(sTags[0]))
        tag = CTR_LOG_ERROR;
    va_start(args, format);
    vsnprintf(message, sizeof(message), format, args);
    va_end(args);
    length = snprintf(line, sizeof(line), "[%s] %s\n", sTags[tag], message);
    if (length < 0)
        return;
    if (length >= (int)sizeof(line))
    {
        /* Truncated: still a line of its own in port.log. */
        length = sizeof(line) - 1;
        line[length - 1] = '\n';
    }
    /* The bottom screen no longer mirrors the log: only the debug output and
     * the SD file receive it, and the screen is left to the overlay. */
    svcOutputDebugString(line, length);
    LightLock_Lock(&sLock);
    RingPut(line, (unsigned)length);
    LightLock_Unlock(&sLock);
    if (sWriter == NULL)
    {
        /* No thread: write inline, but in batches, not one SD write per line. */
        if (tag == CTR_LOG_BOOT || tag == CTR_LOG_ERROR || RingUsed() > LOG_RING / 2)
            Drain();
    }
    else if (tag == CTR_LOG_BOOT || tag == CTR_LOG_ERROR)
    {
        /* Prompt, but an error logged every frame must not keep the card busy. */
        static uint64_t sLastWake;
        uint64_t now = svcGetSystemTick();

        if (tag == CTR_LOG_BOOT || now - sLastWake > SYSCLOCK_ARM11 / 4)
        {
            sLastWake = now;
            LightEvent_Signal(&sWake);
        }
    }
}

void CtrLog_Close(void)
{
    if (sWatch != NULL)
    {
        sQuit = true;
        threadJoin(sWatch, U64_MAX);
        threadFree(sWatch);
        sWatch = NULL;
    }
    if (sWriter != NULL)
    {
        sQuit = true;
        LightEvent_Signal(&sWake);
        threadJoin(sWriter, U64_MAX);
        threadFree(sWriter);
        sWriter = NULL;
    }
    Drain();
    if (sFile)
        fclose(sFile);
    sFile = NULL;
    if (sBinFile)
        fclose(sBinFile);
    sBinFile = NULL;
    if (sLink >= 0)
        close(sLink);
    sLink = -1;
    if (sLinkSoc != NULL)
    {
        socExit();
        free(sLinkSoc);
        sLinkSoc = NULL;
    }
}

/* With the log off the screen, a fatal error would otherwise leave it blank. */
void CtrLog_ShowFatal(const char *reason)
{
    LightLock_Lock(&sConsoleLock);
    EnsureConsole();
    consoleSelect(&sConsole);
    consoleSetWindow(&sConsole, 0, 0, 40, 30);
    consoleClear();
    printf("\x1b[1;1HFATAL: %.32s", reason);
    printf("\x1b[3;1HLog (if debug.txt exists): port.log");
    printf("\x1b[5;1HSTART: exit");
    LightLock_Unlock(&sConsoleLock);
}
