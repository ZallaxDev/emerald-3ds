/* Host-only libctru boundary for 3ds_audio.c. No DSP firmware or game assets. */
#ifndef CTR_TEST_AUDIO_HOST_3DS_H
#define CTR_TEST_AUDIO_HOST_3DS_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <pthread.h>

typedef int32_t Result;
typedef int32_t s32;
typedef uint32_t u32;
#define R_FAILED(r) ((r) < 0)
#define R_SUCCEEDED(r) ((r) >= 0)
#define CUR_THREAD_HANDLE 0
#define U64_MAX UINT64_MAX
#define SYSCLOCK_ARM11 UINT64_C(268111856)
enum { NDSP_WBUF_FREE, NDSP_WBUF_QUEUED, NDSP_WBUF_PLAYING, NDSP_WBUF_DONE };
enum { NDSP_OUTPUT_STEREO = 1, NDSP_INTERP_LINEAR = 2, NDSP_FORMAT_STEREO_PCM16 = 3 };
typedef struct {
    const void *data_vaddr;
    u32 nsamples;
    volatile unsigned status;
} ndspWaveBuf;

typedef enum { RESET_ONESHOT, RESET_STICKY } ResetType;
typedef struct {
    pthread_mutex_t mutex;
    pthread_cond_t changed;
    ResetType type;
    bool signaled, initialized;
    unsigned waiters;
} LightEvent;
typedef struct { pthread_mutex_t mutex; bool initialized; } RecursiveLock;
typedef struct HostThread *Thread;

Result ndspInit(void);
void ndspExit(void);
void *linearAlloc(size_t size);
void linearFree(void *buffer);
void ndspSetOutputMode(unsigned mode);
void ndspChnReset(unsigned chan);
void ndspChnSetInterp(unsigned chan, unsigned interp);
void ndspChnSetRate(unsigned chan, float rate);
void ndspChnSetFormat(unsigned chan, unsigned format);
void ndspChnSetMix(unsigned chan, float *mix);
void ndspChnWaveBufAdd(unsigned chan, ndspWaveBuf *buf);
void ndspChnWaveBufClear(unsigned chan);
void DSP_FlushDataCache(const void *buf, size_t size);
void ndspSetCallback(void (*callback)(void *), void *arg);
uint64_t svcGetSystemTick(void);
Result svcGetThreadPriority(s32 *priority, unsigned handle);
Result APT_CheckNew3DS(bool *isNew);
Result APT_SetAppCpuTimeLimit(unsigned percent);
Thread threadCreate(void (*entry)(void *), void *arg, size_t stack,
                    s32 priority, int core, bool detached);
Result threadJoin(Thread thread, uint64_t timeout);
void threadFree(Thread thread);
void LightEvent_Init(LightEvent *event, ResetType type);
void LightEvent_Wait(LightEvent *event);
void LightEvent_Signal(LightEvent *event);
void LightEvent_Clear(LightEvent *event);
void RecursiveLock_Init(RecursiveLock *lock);
void RecursiveLock_Lock(RecursiveLock *lock);
void RecursiveLock_Unlock(RecursiveLock *lock);
int RecursiveLock_TryLock(RecursiveLock *lock);
#endif
