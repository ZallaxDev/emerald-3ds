/*
 * A play script (-DCTR_LINK_TEST), for two emulators that play together over
 * a local room: scripts/link_test.py writes one for each player, with the
 * game's names turned into addresses of this very ELF, starts the emulators
 * and reads their logs. sdmc:/3ds/emerald3ds/linktest.txt, a command a line,
 * numbers in any base strtoul takes:
 *
 *   w N                      wait N frames
 *   k KEYS N                 hold the keys (CtrInputSample bits) N frames
 *   u FRAMES COND            wait until COND
 *   h KEYS FRAMES COND       the keys held until COND
 *   m KEYS EVERY FRAMES COND the keys pressed every so many frames until COND
 *   f SEED KEYS FRAMES COND  the keys pressed at random until COND
 *   c ADDR [A ... H]         call a function, up to eight arguments
 *   p SIZE ADDR VALUE        write memory; pSIZE: at OFF from the pointer
 *                            there (p p1 ADDR OFF VALUE)
 *   s key=value              a setting, for this run
 *   l TEXT                   a line in the log
 *   q                        quit the app
 *
 * COND, true when it holds (a ! before it: when it does not):
 *   cb ADDR                  the main callback
 *   t ADDR                   a task with that function runs
 *   v VAR VALUE              a script variable
 *   d SIZE ADDR MASK VALUE   memory at ADDR; pSIZE as for p
 *   a N                      this line has run N frames
 *   n                        never
 *
 * A wait whose FRAMES run out says TIMEOUT and ends the script: nothing after
 * it would mean anything. The keys then rest, and the app goes on.
 */
#include "event_data.h"
#include "script.h"
#include "task.h"
#include "link.h"
#include "link_rfu.h"
#include "AgbRfu_LinkManager.h"
#include "3ds_local.h"
#include "3ds_data_paths.h"

/* stdlib.h does not go with the game's own macros. */
unsigned long strtoul(const char *text, char **end, int base);
char *strchr(const char *text, int c);

#define LINES 1024
static char *sLines[LINES];
static int sLineCount = -1, sLine;
static u32 sFrame, sLineFrames, sRandom;
static u16 sHeld;
static MainCallback sLastCallback;

static void ReadScript(void)
{
    static char text[64 * 1024];
    FILE *file = fopen(CTR_DATA_DIR "linktest.txt", "r");
    char *p = text;
    size_t got;

    sLineCount = 0;
    if (file == NULL)
        return;
    got = fread(text, 1, sizeof(text) - 1, file);
    fclose(file);
    text[got] = 0;
    while (*p && sLineCount < LINES)
    {
        char *end = strchr(p, '\n');

        sLines[sLineCount++] = p;
        if (end == NULL)
            break;
        *end = 0;
        p = end + 1;
    }
    CtrSettings_Freeze();
    CtrLog_Write(CTR_LOG_GAME, "LINK test: %d lines", sLineCount);
}

static u32 Number(char **p)
{
    return strtoul(*p, p, 0);
}

static char *Skip(char *p)
{
    while (*p == ' ')
        ++p;
    return p;
}

/* "SIZE ADDR", or "pSIZE ADDR OFF" through the pointer there; 0: it is NULL. */
static uintptr_t Place(char **p, u32 *size)
{
    bool8 through;
    uintptr_t at;

    *p = Skip(*p);
    through = **p == 'p';
    *p += through;
    *size = Number(p);
    at = Number(p);
    if (through)
    {
        u32 offset = Number(p);

        at = *(const u32 *)at;
        if (at != 0)
            at += offset;
    }
    return at;
}

static u32 Peek(u32 size, uintptr_t at)
{
    return size == 1 ? *(const u8 *)at : size == 2 ? *(const u16 *)at : *(const u32 *)at;
}

static bool8 Holds(char *p)
{
    bool8 not = FALSE, is = FALSE;

    p = Skip(p);
    if (*p == '!')
    {
        not = TRUE;
        p = Skip(p + 1);
    }
    if (p[0] == 'c')
    {
        p += 2;
        is = (uintptr_t)gMain.callback2 == Number(&p);
    }
    else if (p[0] == 't')
    {
        ++p;
        is = FuncIsActiveTask((TaskFunc)(uintptr_t)Number(&p));
    }
    else if (p[0] == 'a')
    {
        ++p;
        is = sLineFrames >= Number(&p);
    }
    else if (p[0] == 'v')
    {
        u32 var;

        ++p;
        var = Number(&p);
        is = VarGet(var) == Number(&p);
    }
    else if (p[0] == 'd')
    {
        u32 size, mask;
        uintptr_t at;

        ++p;
        at = Place(&p, &size);
        if (at == 0)
            return not;
        mask = Number(&p);
        is = (Peek(size, at) & mask) == Number(&p);
    }
    return is != not;
}

static void NextLine(void)
{
    ++sLine;
    sLineFrames = 0;
    sHeld = 0;
    if (sLine < sLineCount)
        CtrLog_Write(CTR_LOG_GAME, "LINK %lu line %d: %s", (unsigned long)sFrame, sLine + 1, sLines[sLine]);
    else
        CtrLog_Write(CTR_LOG_GAME, "LINK %lu done", (unsigned long)sFrame);
}

static bool8 TimedOut(u32 frames)
{
    if (sLineFrames < frames)
        return FALSE;
    CtrLog_Write(CTR_LOG_ERROR, "LINK %lu TIMEOUT at line %d, callback %p", (unsigned long)sFrame, sLine + 1,
                 (void *)gMain.callback2);
    sHeld = 0;
    sLine = sLineCount;
    return TRUE;
}

/* One line's work this frame; TRUE when it is done and the next may start. */
static bool8 RunLine(void)
{
    char *p = Skip(sLines[sLine]);
    char what = *p ? *p++ : '#';

    switch (what)
    {
    case 'w':
        return sLineFrames >= Number(&p);
    case 'k':
        sHeld = Number(&p);
        return sLineFrames >= Number(&p);
    case 'u':
    {
        u32 frames = Number(&p);

        return Holds(p) || (TimedOut(frames), FALSE);
    }
    case 'h':
    {
        u32 keys = Number(&p), frames = Number(&p);

        sHeld = keys;
        return Holds(p) || (TimedOut(frames), FALSE);
    }
    case 'm':
    {
        u32 keys = Number(&p), every = Number(&p), frames = Number(&p);

        sHeld = sLineFrames % every < 3 ? keys : 0;
        return Holds(p) || (TimedOut(frames), FALSE);
    }
    case 'f':
    {
        u32 seed = Number(&p), keys = Number(&p), frames = Number(&p);

        if (sLineFrames == 0)
            sRandom = seed;
        if (sLineFrames % 6 == 0)
        {
            sRandom = sRandom * 1103515245u + 12345u;
            /* A, if it is one of them, half the time; else any, or none. */
            sHeld = (sRandom >> 16 & 1) ? keys & A_BUTTON : keys & (1u << (sRandom >> 20) % 10);
        }
        else if (sLineFrames % 6 == 3)
        {
            sHeld = 0;
        }
        return Holds(p) || (TimedOut(frames), FALSE);
    }
    case 'c':
    {
        uintptr_t at = Number(&p);
        u32 a[8];

        for (unsigned i = 0; i < 8; ++i)
            a[i] = Number(&p);
        ((void (*)(u32, u32, u32, u32, u32, u32, u32, u32))at)(a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7]);
        return TRUE;
    }
    case 'p':
    {
        u32 size, value;
        uintptr_t at = Place(&p, &size);

        value = Number(&p);
        if (at == 0)
            return TRUE;
        if (size == 1) *(u8 *)at = value;
        else if (size == 2) *(u16 *)at = value;
        else *(u32 *)at = value;
        return TRUE;
    }
    case 's':
        CtrSettings_ApplyLine(Skip(p));
        return TRUE;
    case 'q':
        CtrPlatform_RequestExit();
        sLine = sLineCount;
        return FALSE;
    default:
        return TRUE;
    }
}

/* Who hears whom: what the other consoles advertise and what the game's link
 * manager made of it. */
static void LogPeers(void)
{
    struct LocalPeer peers[LOCAL_MAX_PEERS];
    int n = LocalLink_GetPeers(peers, LOCAL_MAX_PEERS);

    if (n == 0)
        return;
    CtrLog_Write(CTR_LOG_GAME, "LINK lman state %u active %u mode %u switch %u, %u hosts found, %u connected",
                 lman.state, lman.active, lman.parent_child, lman.pcswitch_flag,
                 gRfuLinkStatus->findParentCount, gRfuLinkStatus->connCount);
    for (int i = 0; i < n; ++i)
        CtrLog_Write(CTR_LOG_GAME, "LINK peer %u hosting %u, %lu ms ago, advert %u serial %02X%02X game %02X%02X%02X%02X%02X%02X, partner %d serial %04X",
                     peers[i].id, peers[i].hosting, (unsigned long)peers[i].hostedAgoMs, peers[i].hasAdvert,
                     peers[i].advert[1], peers[i].advert[0], peers[i].advert[2], peers[i].advert[3], peers[i].advert[4],
                     peers[i].advert[5], peers[i].advert[6], peers[i].advert[7],
                     i, i < RFU_CHILD_MAX ? gRfuLinkStatus->partner[i].serialNo : 0);
}

void CtrCycle_Frame(void)
{
    ++sFrame;
    if (sLineCount < 0)
    {
        ReadScript();
        sLine = -1;
        NextLine();
    }
    if (gMain.callback2 != sLastCallback)
    {
        sLastCallback = gMain.callback2;
        CtrLog_Write(CTR_LOG_GAME, "LINK %lu callback %p", (unsigned long)sFrame, (void *)sLastCallback);
    }
    if (sFrame % 1800 == 0)
        CtrLog_Write(CTR_LOG_GAME, "LINK %lu alive, line %d", (unsigned long)sFrame, sLine + 1);
    if (sFrame % 300 == 0)
        LogPeers();
    /* Lines that take no time run together. */
    for (int i = 0; i < 64 && sLine < sLineCount; ++i)
    {
        if (!RunLine())
        {
            ++sLineFrames;
            break;
        }
        NextLine();
    }
}

void CtrCycle_Input(CtrInputSample *sample)
{
    sample->buttons |= sHeld;
}
