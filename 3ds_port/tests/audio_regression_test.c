/* Test the actual production audio queue and worker. The hardware boundary is
 * replaced with a controlled NDSP queue, pthread events and a simulated clock.
 * Each named scenario runs in a fresh process; all PCM is synthetic. */
#define _POSIX_C_SOURCE 200809L
#include <3ds.h>
#include "3ds_audio.h"
#include "3ds_log.h"

#include <assert.h>
#include <math.h>
#include <stdatomic.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BUFFERS 8u
#define MAX_FRAMES 1024u
#define SLOT_BYTES (MAX_FRAMES * 2 * sizeof(int16_t))
#define TICKS_MS(ms) (SYSCLOCK_ARM11 * (ms) / 1000)

struct HostThread {
    pthread_t id;
    void (*entry)(void *);
    void *arg;
};

static bool dspReady, allowAlloc = true, newModel, allowCore1 = true,
            allowCore2 = true, allowCpuTime = true, allowModelCheck = true;
static unsigned initCalls, exitCalls, allocCalls, freeCalls,
                addCalls, clearCalls, cpuTimeCalls, core1Calls, core2Calls,
                callbackCalls, rateCalls, errorLogs, stallLogs, readyLogs;
static int initResult;
static float currentRate;
static void *allocation;
static size_t allocatedBytes;
static const void *flushed;
static size_t flushedBytes;
static ndspWaveBuf *waves[BUFFERS];
static void (*callbackFn)(void *);
static void *callbackArg;
static LightEvent *kickEvent, *idleEvent;
static Thread worker;
static _Atomic uint64_t ticks;
static uint64_t idleWaitTicks;
static pthread_t gameThread;
static _Atomic unsigned mixes, gameMixes, workerMixes, insideMix, cryFrames;
static bool queueOnMix;

/* Optional deliberate pause in a real worker mix: main-frame kicks must not
 * block while the worker owns the sound lock. */
static pthread_mutex_t pauseLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t pauseChanged = PTHREAD_COND_INITIALIZER;
static bool pauseMix, enteredMix, releaseMix;

void CtrLog_Write(CtrLogCategory category, const char *format, ...)
{
    if (category == CTR_LOG_ERROR)
    {
        ++errorLogs;
        if (strstr(format, "clock stands still"))
            ++stallLogs;
    }
    if (strstr(format, "NDSP ready"))
        ++readyLogs;
    /* Still exercise formatting and validate arguments, but keep stdout clean. */
    char line[512];
    va_list args;
    va_start(args, format);
    (void)vsnprintf(line, sizeof(line), format, args);
    va_end(args);
}

Result ndspInit(void)
{
    assert(!dspReady);
    ++initCalls;
    dspReady = R_SUCCEEDED(initResult);
    return initResult;
}

void ndspExit(void)
{
    assert(dspReady && !callbackFn);
    ++exitCalls;
    dspReady = false;
}

void *linearAlloc(size_t size)
{
    assert(dspReady && !allocation);
    ++allocCalls;
    assert(size == BUFFERS * SLOT_BYTES);
    if (!allowAlloc)
        return NULL;
    allocatedBytes = size;
    allocation = malloc(size);
    assert(allocation);
    /* Detect if the real initializer neglected to zero its playback pool. */
    memset(allocation, 0xAB, size);
    return allocation;
}

void linearFree(void *buffer)
{
    assert(!dspReady && allocation && buffer == allocation);
    free(buffer);
    allocation = NULL;
    allocatedBytes = 0;
    ++freeCalls;
}

void ndspSetOutputMode(unsigned mode) { assert(dspReady && mode == NDSP_OUTPUT_STEREO); }
void ndspChnReset(unsigned chan) { assert(dspReady && chan == 0); }
void ndspChnSetInterp(unsigned chan, unsigned interp)
{ assert(dspReady && chan == 0 && interp == NDSP_INTERP_LINEAR); }
void ndspChnSetRate(unsigned chan, float rate)
{
    assert(dspReady && chan == 0);
    assert(rate >= CTR_AUDIO_SAMPLE_RATE * .9899f && rate <= CTR_AUDIO_SAMPLE_RATE * 1.0101f);
    currentRate = rate;
    ++rateCalls;
}
void ndspChnSetFormat(unsigned chan, unsigned format)
{ assert(dspReady && chan == 0 && format == NDSP_FORMAT_STEREO_PCM16); }
void ndspChnSetMix(unsigned chan, float *mix)
{
    assert(dspReady && chan == 0 && mix[0] == 1.0f && mix[1] == 1.0f);
    for (unsigned i = 2; i < 12; ++i)
        assert(mix[i] == 0.0f);
}

void DSP_FlushDataCache(const void *buf, size_t size)
{
    assert(dspReady && allocation && !flushed);
    uintptr_t offset = (uintptr_t)buf - (uintptr_t)allocation;
    assert(offset < allocatedBytes && size <= allocatedBytes - offset);
    assert(offset % SLOT_BYTES == 0 && size > 0 && size <= SLOT_BYTES);
    flushed = buf;
    flushedBytes = size;
}

void ndspChnWaveBufAdd(unsigned chan, ndspWaveBuf *buf)
{
    assert(dspReady && chan == 0 && buf && flushed == buf->data_vaddr);
    assert(buf->nsamples > 0 && buf->nsamples <= MAX_FRAMES);
    assert(flushedBytes == buf->nsamples * 2 * sizeof(int16_t));
    unsigned slot = (unsigned)(((uintptr_t)buf->data_vaddr - (uintptr_t)allocation) / SLOT_BYTES);
    assert(slot == addCalls % BUFFERS);
    assert(!waves[slot] || waves[slot] == buf);
    assert(buf->status == NDSP_WBUF_FREE || buf->status == NDSP_WBUF_DONE);
    waves[slot] = buf;
    buf->status = NDSP_WBUF_QUEUED;
    flushed = NULL;
    flushedBytes = 0;
    ++addCalls;
}

void ndspChnWaveBufClear(unsigned chan)
{
    assert(dspReady && chan == 0 && !worker);
    for (unsigned i = 0; i < BUFFERS; ++i)
    {
        if (waves[i])
            waves[i]->status = NDSP_WBUF_DONE;
        waves[i] = NULL;
    }
    ++clearCalls;
}

void ndspSetCallback(void (*cb)(void *), void *arg)
{
    callbackFn = cb;
    callbackArg = arg;
    ++callbackCalls;
}

uint64_t svcGetSystemTick(void) { return atomic_load(&ticks); }
Result svcGetThreadPriority(s32 *priority, unsigned handle)
{
    assert(handle == CUR_THREAD_HANDLE);
    *priority = 0x30;
    return 0;
}
Result APT_CheckNew3DS(bool *isNew)
{
    if (!allowModelCheck)
        return -1;
    *isNew = newModel;
    return 0;
}
Result APT_SetAppCpuTimeLimit(unsigned percent)
{
    assert(percent == 50);
    ++cpuTimeCalls;
    return allowCpuTime ? 0 : -1;
}

static void *ThreadEntry(void *arg)
{
    Thread t = arg;
    t->entry(t->arg);
    return NULL;
}
Thread threadCreate(void (*entry)(void *), void *arg, size_t stack,
                    s32 priority, int core, bool detached)
{
    assert(!worker && entry && !arg && stack == 32 * 1024 && priority == 0x2f && !detached);
    assert(core == 1 || core == 2);
    if (core == 1)
    {
        ++core1Calls;
        if (!allowCore1)
            return NULL;
    }
    else
    {
        ++core2Calls;
        assert(newModel && allowModelCheck);
        if (!allowCore2)
            return NULL;
    }
    worker = calloc(1, sizeof(*worker));
    assert(worker);
    worker->entry = entry;
    worker->arg = arg;
    assert(pthread_create(&worker->id, NULL, ThreadEntry, worker) == 0);
    return worker;
}
Result threadJoin(Thread t, uint64_t timeout)
{
    assert(t == worker && timeout == UINT64_MAX);
    assert(pthread_join(t->id, NULL) == 0);
    return 0;
}
void threadFree(Thread t)
{
    assert(t == worker);
    free(t);
    worker = NULL;
}

void LightEvent_Init(LightEvent *event, ResetType type)
{
    if (event->initialized)
    {
        assert(!event->waiters);
        assert(pthread_mutex_destroy(&event->mutex) == 0);
        assert(pthread_cond_destroy(&event->changed) == 0);
    }
    assert(pthread_mutex_init(&event->mutex, NULL) == 0);
    assert(pthread_cond_init(&event->changed, NULL) == 0);
    event->type = type;
    event->signaled = false;
    event->initialized = true;
    event->waiters = 0;
    if (type == RESET_ONESHOT)
        kickEvent = event;
    else
        idleEvent = event;
}
void LightEvent_Wait(LightEvent *event)
{
    assert(event->initialized);
    assert(pthread_mutex_lock(&event->mutex) == 0);
    while (!event->signaled)
    {
        ++event->waiters;
        assert(pthread_cond_broadcast(&event->changed) == 0);
        assert(pthread_cond_wait(&event->changed, &event->mutex) == 0);
        --event->waiters;
    }
    if (event->type == RESET_ONESHOT)
        event->signaled = false;
    assert(pthread_mutex_unlock(&event->mutex) == 0);
    if (event == idleEvent && pthread_equal(gameThread, pthread_self()))
        atomic_fetch_add(&ticks, idleWaitTicks);
}
void LightEvent_Signal(LightEvent *event)
{
    assert(event->initialized);
    assert(pthread_mutex_lock(&event->mutex) == 0);
    event->signaled = true;
    assert(pthread_cond_broadcast(&event->changed) == 0);
    assert(pthread_mutex_unlock(&event->mutex) == 0);
}
void LightEvent_Clear(LightEvent *event)
{
    assert(event->initialized);
    assert(pthread_mutex_lock(&event->mutex) == 0);
    event->signaled = false;
    assert(pthread_mutex_unlock(&event->mutex) == 0);
}
void RecursiveLock_Init(RecursiveLock *lock)
{
    pthread_mutexattr_t attr;
    if (lock->initialized)
        assert(pthread_mutex_destroy(&lock->mutex) == 0);
    assert(pthread_mutexattr_init(&attr) == 0);
    assert(pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE) == 0);
    assert(pthread_mutex_init(&lock->mutex, &attr) == 0);
    assert(pthread_mutexattr_destroy(&attr) == 0);
    lock->initialized = true;
}
void RecursiveLock_Lock(RecursiveLock *lock)
{ assert(lock->initialized && pthread_mutex_lock(&lock->mutex) == 0); }
void RecursiveLock_Unlock(RecursiveLock *lock)
{ assert(lock->initialized && pthread_mutex_unlock(&lock->mutex) == 0); }
int RecursiveLock_TryLock(RecursiveLock *lock)
{ assert(lock->initialized); return pthread_mutex_trylock(&lock->mutex); }

/* Wait until the real production Worker has processed all pending signals and
 * is waiting again; never infer completion from a host wall-clock sleep. */
static void SyncWorker(void)
{
    assert(worker && kickEvent);
    assert(pthread_mutex_lock(&kickEvent->mutex) == 0);
    while (!kickEvent->waiters || kickEvent->signaled)
        assert(pthread_cond_wait(&kickEvent->changed, &kickEvent->mutex) == 0);
    assert(pthread_mutex_unlock(&kickEvent->mutex) == 0);
}
static void DspPulse(void)
{
    assert(dspReady && callbackFn);
    callbackFn(callbackArg);
    SyncWorker();
}
static void Consume(unsigned slot)
{
    assert(slot < BUFFERS && waves[slot]);
    assert(waves[slot]->status == NDSP_WBUF_QUEUED || waves[slot]->status == NDSP_WBUF_PLAYING);
    waves[slot]->status = NDSP_WBUF_DONE;
}
static void Mix(void)
{
    assert(atomic_fetch_add(&insideMix, 1) == 0);
    if (pthread_equal(gameThread, pthread_self()))
        ++gameMixes;
    else
        ++workerMixes;
    assert(pthread_mutex_lock(&pauseLock) == 0);
    if (pauseMix)
    {
        enteredMix = true;
        assert(pthread_cond_broadcast(&pauseChanged) == 0);
        while (!releaseMix)
            assert(pthread_cond_wait(&pauseChanged, &pauseLock) == 0);
    }
    assert(pthread_mutex_unlock(&pauseLock) == 0);
    if (queueOnMix)
    {
        const int32_t synthetic[] = {256, -512, 768, -1024};
        CtrAudio_Queue(synthetic, 2);
    }
    if (atomic_load(&cryFrames))
        --cryFrames;
    ++mixes;
    assert(atomic_fetch_sub(&insideMix, 1) == 1);
}

static void CheckRate(unsigned depth)
{
    float trim = ((float)depth - CTR_AUDIO_TARGET_DEPTH) * .0025f;
    if (trim > .01f)
        trim = .01f;
    if (trim < -.01f)
        trim = -.01f;
    assert(fabsf(currentRate - CTR_AUDIO_SAMPLE_RATE * (1 + trim)) < .02f);
    assert(CtrAudio_Stats()->rateHz == currentRate);
}

static void TestInit(void)
{
    /* Firmware/NDSP failure never advertises readiness or allocates audio. */
    initResult = -17;
    assert(!CtrAudio_Init());
    assert(initCalls == 1 && errorLogs == 1 && !dspReady && !allocation && !readyLogs);
    const int32_t data[] = { 0, 0 };
    CtrAudio_Queue(data, 1);
    CtrAudio_Shutdown();
    assert(!addCalls && !clearCalls && !exitCalls);

    /* Linear allocation failure must close NDSP and permit another try. */
    initResult = 0;
    allowAlloc = false;
    assert(!CtrAudio_Init());
    assert(initCalls == 2 && allocCalls == 1 && exitCalls == 1 && errorLogs == 2 && !allocation);
    CtrAudio_Shutdown();
    assert(exitCalls == 1);

    allowAlloc = true;
    assert(CtrAudio_Init() && CtrAudio_Init()); /* idempotent */
    assert(initCalls == 3 && allocCalls == 2 && readyLogs == 1 && dspReady);
    for (size_t i = 0; i < allocatedBytes; ++i)
        assert(((const uint8_t *)allocation)[i] == 0);
    CtrAudioStats *s = CtrAudio_Stats();
    assert(s->frames == 0 && s->drops == 0 && s->underruns == 0 && s->lowest == UINT32_MAX);
    assert(s->rateHz == CTR_AUDIO_SAMPLE_RATE);
    CtrAudio_Shutdown();
    CtrAudio_Shutdown();
    assert(exitCalls == 2 && clearCalls == 1 && freeCalls == 1 && !allocation);
}

static void TestQueue(void)
{
    assert(CtrAudio_Init());
    int32_t pcm[MAX_FRAMES * 2];
    uint32_t random = 0x361380u;
    for (unsigned i = 0; i < MAX_FRAMES * 2; ++i)
    {
        random = random * 1664525u + 1013904223u;
        /* Alternate unrestricted int32_t values and near-saturation values. */
        int64_t wide = random;
        if (wide > INT32_MAX)
            wide -= INT64_C(4294967296);
        pcm[i] = i % 2 ? (int32_t)(random % 16778240u) - 8389120 : (int32_t)wide;
    }
    /* Signed fixed-point rounding and saturation on both stereo channels. */
    const int32_t edges[] = {0, 127, 128, -128, -129, 256, -256, 8388608,
                             -8388864, 8388352, -8388608, 255, INT32_MAX, INT32_MIN};
    const int16_t expected[] = {0, 0, 1, 0, -1, 1, -1, 32767,
                                -32768, 32767, -32768, 1, 32767, -32768};
    memcpy(pcm, edges, sizeof(edges));
    CtrAudio_Queue(NULL, 701);
    CtrAudio_Queue(pcm, 0);
    CtrAudio_Queue(pcm, -1);
    assert(!addCalls);
    CtrAudio_Queue(pcm, MAX_FRAMES + 1);
    assert(errorLogs == 1 && waves[0]->nsamples == MAX_FRAMES && addCalls == 1);
    assert(!memcmp(waves[0]->data_vaddr, expected, sizeof(expected)));
    for (unsigned i = 0; i < MAX_FRAMES * 2; ++i)
    {
        int64_t rounded = ((int64_t)pcm[i] + 128) >> 8;
        int16_t want = rounded > INT16_MAX ? INT16_MAX :
                       rounded < INT16_MIN ? INT16_MIN : (int16_t)rounded;
        assert(((const int16_t *)waves[0]->data_vaddr)[i] == want);
    }
    CheckRate(1);
    unsigned errors = errorLogs;
    for (unsigned i = 1; i < BUFFERS; ++i)
    {
        CtrAudio_Queue(pcm, i == 1 ? MAX_FRAMES + 1 : 701);
        CheckRate(i + 1);
    }
    assert(errorLogs == errors); /* warning once */
    assert(addCalls == BUFFERS && rateCalls > 1);
    CtrAudioStats *s = CtrAudio_Stats();
    assert(s->frames == BUFFERS && s->drops == 0 && s->underruns == 0 && s->lowest == 0);

    /* An outstanding PLAYING/QUEUED buffer must never be overwritten. */
    int16_t snapshot[MAX_FRAMES * 2];
    memcpy(snapshot, waves[0]->data_vaddr, sizeof(snapshot));
    waves[0]->status = NDSP_WBUF_PLAYING;
    memset(pcm, 0, sizeof(pcm));
    CtrAudio_Queue(pcm, MAX_FRAMES);
    waves[0]->status = NDSP_WBUF_QUEUED;
    CtrAudio_Queue(pcm, MAX_FRAMES);
    assert(s->drops == 2 && addCalls == BUFFERS);
    assert(!memcmp(snapshot, waves[0]->data_vaddr, sizeof(snapshot)));
    CheckRate(BUFFERS);

    /* Queue drained: count one underrun and recycle in ring order. */
    for (unsigned i = 0; i < BUFFERS; ++i)
        Consume(i);
    CtrAudio_Queue(pcm, 701);
    assert(s->underruns == 1 && s->frames == BUFFERS + 1 && addCalls == BUFFERS + 1);
    CheckRate(1);
    for (unsigned i = 0; i < 701 * 2; ++i)
        assert(((const int16_t *)waves[0]->data_vaddr)[i] == 0);
    CtrAudio_Shutdown();
    assert(freeCalls == 1 && clearCalls == 1 && exitCalls == 1);
}

static void TestCoreSelection(const char *mode)
{
    if (!strcmp(mode, "new"))
        newModel = true;
    else if (!strcmp(mode, "new-fallback"))
        newModel = true, allowCore2 = false;
    else if (!strcmp(mode, "old"))
        newModel = false;
    else if (!strcmp(mode, "unknown"))
        newModel = true, allowModelCheck = false;
    else if (!strcmp(mode, "no-core"))
        allowCpuTime = false;
    else if (!strcmp(mode, "refused"))
        allowCore1 = false;
    else
        assert(!"bad mode");

    assert(CtrAudio_Init());
    bool shouldStart = strcmp(mode, "no-core") && strcmp(mode, "refused");
    assert(CtrAudio_StartWorker(Mix) == shouldStart);
    assert(core2Calls == (unsigned)(newModel && allowModelCheck));
    assert(cpuTimeCalls == (unsigned)(strcmp(mode, "new") != 0));
    assert(core1Calls == (unsigned)(strcmp(mode, "new") && allowCpuTime));
    if (shouldStart)
    {
        SyncWorker();
        unsigned creates = core1Calls + core2Calls;
        assert(CtrAudio_StartWorker(Mix));
        assert(core1Calls + core2Calls == creates && callbackCalls == 1);
        CtrAudio_LockSound();
        CtrAudio_LockSound(); /* actual API is recursive */
        CtrAudio_UnlockSound();
        CtrAudio_UnlockSound();
        queueOnMix = true;
        for (unsigned i = 0; i < 5; ++i)
        {
            assert(CtrAudio_Kick());
            SyncWorker();
            assert(mixes == i + 1 && workerMixes == mixes && gameMixes == 0);
        }
    }
    else
        assert(!callbackFn && !worker && !mixes);
    CtrAudio_Shutdown();
    assert(!worker && !callbackFn && !allocation && !dspReady);
}

static void TestNoDsp(void)
{
    /* Firmware absent, but the game sequencer still must advance on shown
     * frames (e.g. after requesting a cry completion). */
    initResult = -5;
    assert(!CtrAudio_Init());
    CtrAudio_SetClock(true);
    assert(CtrAudio_StartWorker(Mix));
    SyncWorker();
    queueOnMix = true; /* real queue function must return safely */
    cryFrames = 4;
    for (unsigned i = 1; i <= 8; ++i)
    {
        assert(CtrAudio_Kick());
        SyncWorker();
        assert(mixes == i && workerMixes == i);
    }
    assert(cryFrames == 0 && !addCalls && !allocation && !dspReady);
    CtrAudio_Shutdown();
    assert(!worker && !callbackFn && !exitCalls);
}

static void TestDspClock(void)
{
    assert(CtrAudio_Init());
    CtrAudio_SetClock(true);
    assert(CtrAudio_StartWorker(Mix));
    SyncWorker();
    queueOnMix = true;
    for (unsigned i = 1; i <= CTR_AUDIO_TARGET_DEPTH; ++i)
    {
        DspPulse();
        assert(mixes == i && addCalls == i && gameMixes == 0);
    }
    for (unsigned i = 0; i < 10; ++i)
        DspPulse(); /* now at target: callbacks must not overfill */
    assert(mixes == CTR_AUDIO_TARGET_DEPTH);
    Consume(0);
    DspPulse();
    assert(addCalls == CTR_AUDIO_TARGET_DEPTH + 1 && workerMixes == addCalls);

    /* No outstanding DSP wake-up may be treated as a game-frame request. */
    CtrAudio_SetClock(false);
    DspPulse();
    assert(mixes == CTR_AUDIO_TARGET_DEPTH + 1);
    assert(CtrAudio_Kick());
    SyncWorker();
    assert(mixes == CTR_AUDIO_TARGET_DEPTH + 2);

    /* A game request queued just before changing clock is retired instead
     * of causing the first subsequent frame's idle wait to hang. */
    CtrAudio_LockSound();
    assert(CtrAudio_Kick());
    CtrAudio_SetClock(true);
    CtrAudio_UnlockSound();
    SyncWorker();
    unsigned before = mixes;
    CtrAudio_SetClock(false);
    assert(CtrAudio_Kick());
    SyncWorker();
    assert(mixes == before + 1);
    CtrAudio_Shutdown();
    assert(!worker && !callbackFn && !allocation);
}

static void TestIdleClock(void)
{
    assert(CtrAudio_Init());
    CtrAudio_SetClock(true);
    assert(CtrAudio_StartWorker(Mix));
    SyncWorker();
    queueOnMix = false; /* engine DMA off: no output to queue */
    DspPulse();
    assert(mixes == 1 && !addCalls);
    for (unsigned i = 0; i < 100; ++i)
        DspPulse();
    assert(mixes == 1);
    atomic_fetch_add(&ticks, TICKS_MS(17));
    DspPulse();
    assert(mixes == 2 && !addCalls);
    CtrAudio_Shutdown();
}

/*
 * Shown frames until the game thread has mixed `count` in a stall. The kick
 * wakes the worker too, which holds the lock for a moment: the game thread
 * only tries it, and leaves that frame's mix to the next one (StalledClock).
 */
static void KickUntilGameMixes(unsigned count)
{
    for (unsigned frame = 0; gameMixes < count; ++frame)
    {
        assert(frame < 1000);
        assert(CtrAudio_Kick());
        SyncWorker();
    }
}

static void TestStalledClock(void)
{
    assert(CtrAudio_Init());
    const int32_t sample[] = {0, 0};
    for (unsigned i = 0; i < BUFFERS; ++i)
        CtrAudio_Queue(sample, 1); /* DSP queue is stuck full */
    CtrAudio_SetClock(true);
    assert(CtrAudio_StartWorker(Mix));
    SyncWorker();
    queueOnMix = true;
    cryFrames = 5;
    for (unsigned i = 0; i < 30; ++i)
    {
        assert(CtrAudio_Kick());
        SyncWorker();
        assert(!mixes); /* don't fall back prematurely */
    }
    assert(!stallLogs);
    for (unsigned i = 0; i < 5; ++i)
    {
        KickUntilGameMixes(i + 1);
        assert(gameMixes == i + 1 && !workerMixes);
    }
    assert(cryFrames == 0 && stallLogs == 1 && addCalls == BUFFERS);
    assert(CtrAudio_Stats()->drops == 5);
    /* Once the DSP works again, callback-driven mixing takes over. */
    for (unsigned i = 0; i < BUFFERS; ++i)
        Consume(i);
    DspPulse();
    assert(workerMixes == 1 && addCalls == BUFFERS + 1);
    assert(CtrAudio_Kick());
    SyncWorker();
    assert(gameMixes == 5 && stallLogs == 1);
    CtrAudio_Shutdown(); /* DSP clock shutdown never waits for a callback */
    assert(!worker && !allocation);
}

static void TestClockResume(void)
{
    assert(CtrAudio_Init());
    const int32_t sample[] = {0, 0};
    for (unsigned i = 0; i < BUFFERS; ++i)
        CtrAudio_Queue(sample, 1);
    CtrAudio_SetClock(true);
    assert(CtrAudio_StartWorker(Mix));
    SyncWorker();
    /* Nearly reach the DSP fallback threshold, change to game-clock, then
     * change back. The newly resumed DSP gets its own full grace period. */
    for (unsigned i = 0; i < 30; ++i)
    {
        assert(CtrAudio_Kick());
        SyncWorker();
    }
    assert(!mixes && !stallLogs);
    CtrAudio_SetClock(false);
    assert(CtrAudio_Kick());
    SyncWorker();
    assert(workerMixes == 1);
    CtrAudio_SetClock(true);
    for (unsigned i = 0; i < 30; ++i)
    {
        assert(CtrAudio_Kick());
        SyncWorker();
        assert(!gameMixes);
    }
    assert(!stallLogs);
    KickUntilGameMixes(1);
    assert(gameMixes == 1 && stallLogs == 1);
    CtrAudio_Shutdown();
}

static void TestBusyWorker(void)
{
    assert(CtrAudio_Init());
    CtrAudio_SetClock(true);
    assert(CtrAudio_StartWorker(Mix));
    SyncWorker();
    queueOnMix = true;
    pauseMix = true;
    callbackFn(callbackArg);
    assert(pthread_mutex_lock(&pauseLock) == 0);
    while (!enteredMix)
        assert(pthread_cond_wait(&pauseChanged, &pauseLock) == 0);
    assert(pthread_mutex_unlock(&pauseLock) == 0);
    /* Even past the stall threshold, the game thread must not wait on the
     * worker's lock nor call the mix concurrently. An outer timeout catches
     * a regression that would hang here. */
    for (unsigned i = 0; i < 50; ++i)
    {
        assert(CtrAudio_Kick());
        assert(insideMix == 1 && gameMixes == 0);
    }
    assert(stallLogs == 0);
    assert(pthread_mutex_lock(&pauseLock) == 0);
    pauseMix = false;
    releaseMix = true;
    assert(pthread_cond_broadcast(&pauseChanged) == 0);
    assert(pthread_mutex_unlock(&pauseLock) == 0);
    SyncWorker();
    assert(!insideMix && workerMixes >= 1 && !gameMixes);
    CtrAudio_Shutdown();
}

static void TestRestart(void)
{
    assert(CtrAudio_Init());
    assert(CtrAudio_StartWorker(Mix));
    SyncWorker();
    queueOnMix = true;
    assert(CtrAudio_Kick());
    SyncWorker();
    assert(mixes == 1);
    CtrAudio_Shutdown();
    assert(!worker && !allocation && !callbackFn);
    /* A reopened audio lifecycle must not inherit the quit flag or a
     * pending game request from the destroyed worker. */
    addCalls = 0; /* mock's ring counter follows the new queue */
    assert(CtrAudio_Init());
    assert(CtrAudio_StartWorker(Mix));
    SyncWorker();
    assert(CtrAudio_Kick());
    SyncWorker();
    assert(mixes == 2 && workerMixes == 2 && addCalls == 1);
    CtrAudio_Shutdown();
    assert(!worker && !allocation && !callbackFn && exitCalls == 2);
}

static void TestSlowCore(void)
{
    assert(CtrAudio_Init());
    assert(CtrAudio_StartWorker(Mix)); /* old model's system core */
    SyncWorker();
    idleWaitTicks = TICKS_MS(2); /* deterministically exceed budget */
    for (unsigned i = 0; i < 119; ++i)
    {
        assert(CtrAudio_Kick());
        SyncWorker();
    }
    assert(!CtrAudio_Kick()); /* 120-frame average triggers inline fallback */
    assert(workerMixes == 119 && !gameMixes);
    CtrAudio_SetClock(true);
    DspPulse(); /* relinquished worker must not resume mixing */
    assert(!CtrAudio_Kick());
    assert(workerMixes == 119);
    CtrAudio_Shutdown();
    assert(!worker && !allocation);
    /* The CPU budget fallback only belongs to that worker session. */
    idleWaitTicks = 0;
    CtrAudio_SetClock(false);
    assert(CtrAudio_Init());
    assert(CtrAudio_StartWorker(Mix));
    SyncWorker();
    assert(CtrAudio_Kick());
    SyncWorker();
    assert(workerMixes == 120);
    CtrAudio_Shutdown();
    assert(!worker && !allocation);
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    gameThread = pthread_self();
    const char *test = argv[1];
    if (!strcmp(test, "init")) TestInit();
    else if (!strcmp(test, "queue")) TestQueue();
    else if (!strcmp(test, "no-dsp")) TestNoDsp();
    else if (!strcmp(test, "dsp-clock")) TestDspClock();
    else if (!strcmp(test, "idle-clock")) TestIdleClock();
    else if (!strcmp(test, "stalled-clock")) TestStalledClock();
    else if (!strcmp(test, "busy-worker")) TestBusyWorker();
    else if (!strcmp(test, "clock-resume")) TestClockResume();
    else if (!strcmp(test, "slow-core")) TestSlowCore();
    else if (!strcmp(test, "restart")) TestRestart();
    else TestCoreSelection(test);
    printf("Audio regression PASS: %s\n", test);
    return 0;
}
