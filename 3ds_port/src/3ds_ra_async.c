#include "3ds_ra_async.h"
#include <stdlib.h>
#include <string.h>
#ifdef __3DS__
#include <3ds.h>
#else
#include <pthread.h>
#endif

typedef struct {
    char *post;
    rc_client_server_callback_t callback;
    void *data;
} Job;

struct CtrRaAsync {
    CtrRaHttp http;
    void *userdata;
    Job queued[CTR_RA_QUEUE_MAX], active;
    unsigned count;
    bool running, finished, cancelled;
    char *body;
    size_t size;
    int status;
#ifdef __3DS__
    Thread thread;
#else
    pthread_t thread;
#endif
};

void CtrRa_Wipe(void *memory, size_t length)
{
    volatile unsigned char *p = memory;
    while (length--) *p++ = 0;
}

bool CtrRaAsync_Cancelled(const bool *cancel)
{
    return __atomic_load_n(cancel, __ATOMIC_ACQUIRE);
}

static void FreeJob(Job *job)
{
    if (job->post) {
        CtrRa_Wipe(job->post, strlen(job->post));
        free(job->post);
    }
    memset(job, 0, sizeof(*job));
}

static void Complete(Job *job, int status, const char *body, size_t size)
{
    rc_api_server_response_t response = {body ? body : "", body ? size : 0, status};
    job->callback(&response, job->data);
    FreeJob(job);
}

static void Reject(rc_client_server_callback_t callback, void *data, const char *message, int code)
{
    rc_api_server_response_t response = {message, strlen(message), code};
    callback(&response, data);
}

CtrRaAsync *CtrRaAsync_Create(CtrRaHttp http, void *userdata)
{
    CtrRaAsync *queue;
    if (!http) return NULL;
    queue = calloc(1, sizeof(*queue));
    if (queue) {
        queue->http = http;
        queue->userdata = userdata;
    }
    return queue;
}

void CtrRaAsync_Request(const rc_api_request_t *req, rc_client_server_callback_t callback,
                        void *data, void *transportData)
{
    CtrRaAsync *q = transportData;
    size_t length;
    Job *job;
    if (!callback) return;
    /* Independent deny-by-default boundary even when transport is used
     * outside the spectator wrapper. No redirect or award endpoint. */
    if (!q || !req || !req->url || strcmp(req->url, CTR_RA_URL) ||
        !req->post_data || !(length = strnlen(req->post_data, CTR_RA_POST_MAX + 1)) ||
        length > CTR_RA_POST_MAX || !req->content_type ||
        strcmp(req->content_type, "application/x-www-form-urlencoded") ||
        (strncmp(req->post_data, "r=login2&", 9) &&
         strncmp(req->post_data, "r=achievementsets&", 18))) {
        Reject(callback, data, "Preview request disallowed", RC_API_SERVER_RESPONSE_CLIENT_ERROR);
        return;
    }
    if (CtrRaAsync_Cancelled(&q->cancelled) || q->count == CTR_RA_QUEUE_MAX) {
        Reject(callback, data, "Preview transport unavailable", RC_API_SERVER_RESPONSE_CLIENT_ERROR);
        return;
    }
    job = &q->queued[q->count];
    job->post = malloc(length + 1);
    if (!job->post) {
        Reject(callback, data, "Preview allocation failed", RC_API_SERVER_RESPONSE_CLIENT_ERROR);
        return;
    }
    memcpy(job->post, req->post_data, length + 1);
    job->callback = callback;
    job->data = data;
    ++q->count;
}

static void Run(CtrRaAsync *q)
{
    if (!CtrRaAsync_Cancelled(&q->cancelled))
        q->status = q->http(q->active.post, &q->body, &q->size,
                            &q->cancelled, q->userdata);
    else
        q->status = RC_API_SERVER_RESPONSE_CLIENT_ERROR;
    __atomic_store_n(&q->finished, true, __ATOMIC_RELEASE);
}
#ifdef __3DS__
static void Worker(void *arg) { Run(arg); }
#else
static void *Worker(void *arg) { Run(arg); return NULL; }
#endif

static bool Start(CtrRaAsync *q)
{
#ifdef __3DS__
    s32 priority;
    if (R_FAILED(svcGetThreadPriority(&priority, CUR_THREAD_HANDLE))) return false;
    if (priority < 0x3f) ++priority;
    q->thread = threadCreate(Worker, q, 32 * 1024, priority, -2, false);
    return q->thread != NULL;
#else
    return pthread_create(&q->thread, NULL, Worker, q) == 0;
#endif
}

static void Join(CtrRaAsync *q)
{
#ifdef __3DS__
    threadJoin(q->thread, U64_MAX);
    threadFree(q->thread);
#else
    pthread_join(q->thread, NULL);
#endif
}

void CtrRaAsync_Pump(CtrRaAsync *q)
{
    if (!q) return;
    if (q->running && __atomic_load_n(&q->finished, __ATOMIC_ACQUIRE)) {
        Join(q);
        q->running = false;
        if (CtrRaAsync_Cancelled(&q->cancelled) ||
            q->size > CTR_RA_RESPONSE_MAX || (!q->body && q->size))
            Complete(&q->active, RC_API_SERVER_RESPONSE_CLIENT_ERROR, NULL, 0);
        else
            Complete(&q->active, q->status, q->body, q->size);
        if (q->body) {
            /* A successful login response may contain the account token. */
            if (q->size <= CTR_RA_RESPONSE_MAX) CtrRa_Wipe(q->body, q->size);
            free(q->body);
        }
        q->body = NULL;
        q->size = 0;
    }
    if (!q->running && q->count && !CtrRaAsync_Cancelled(&q->cancelled)) {
        q->active = q->queued[0];
        --q->count;
        memmove(q->queued, q->queued + 1, q->count * sizeof(Job));
        memset(&q->queued[q->count], 0, sizeof(Job));
        q->status = RC_API_SERVER_RESPONSE_CLIENT_ERROR;
        __atomic_store_n(&q->finished, false, __ATOMIC_RELAXED);
        q->running = Start(q);
        if (!q->running)
            Complete(&q->active, RC_API_SERVER_RESPONSE_CLIENT_ERROR, NULL, 0);
    }
}

bool CtrRaAsync_Busy(const CtrRaAsync *q)
{
    return q && (q->running || q->count);
}

void CtrRaAsync_Cancel(CtrRaAsync *q)
{
    if (!q) return;
    __atomic_store_n(&q->cancelled, true, __ATOMIC_RELEASE);
    while (q->count) {
        Job job = q->queued[--q->count];
        memset(&q->queued[q->count], 0, sizeof(Job));
        Complete(&job, RC_API_SERVER_RESPONSE_CLIENT_ERROR, NULL, 0);
    }
}

bool CtrRaAsync_Destroy(CtrRaAsync *q)
{
    if (!q) return true;
    CtrRaAsync_Cancel(q);
    CtrRaAsync_Pump(q);
    if (q->running) return false;
    free(q);
    return true;
}
