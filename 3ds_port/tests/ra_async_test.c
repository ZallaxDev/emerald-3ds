#include "3ds_ra_session.h"
#include "ra_fixture.h"
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static pthread_t mainThread;
static unsigned callbacks, status, setCalls, loginCalls;
static bool blocking, started;
static uint64_t now;

static void Pause(void)
{
    struct timespec delay = {0, 1000000};
    nanosleep(&delay, NULL);
}
static int Http(const char *post, char **body, size_t *size, const bool *cancel, void *data)
{
    (void)data;
    assert(!pthread_equal(mainThread, pthread_self()));
    if (__atomic_load_n(&blocking, __ATOMIC_ACQUIRE)) {
        __atomic_store_n(&started, true, __ATOMIC_RELEASE);
        while (!CtrRaAsync_Cancelled(cancel)) Pause();
        return RC_API_SERVER_RESPONSE_CLIENT_ERROR;
    }
    if (!strncmp(post, "r=login2&", 9)) {
        ++loginCalls;
        *body = strdup("{\"Success\":true,\"User\":\"Fixture\",\"Token\":\"FakeToken\",\"Score\":0,\"Messages\":0}");
    } else {
        assert(!strncmp(post, "r=achievementsets&", 18));
        assert(strstr(post, fakeHash));
        if (++setCalls == 1)
            return RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR;
        *body = strdup(fakeSet);
    }
    assert(*body);
    *size = strlen(*body);
    return 200;
}
static void RC_CCONV Done(const rc_api_server_response_t *response, void *data)
{
    (void)data;
    assert(pthread_equal(mainThread, pthread_self()));
    status = response->http_status_code;
    ++callbacks;
}
static void Pump(CtrRaSession *s, unsigned steps)
{
    for (unsigned i = 0; i < steps; ++i) {
        CtrRaSession_Frame(s, now += 100);
        Pause();
    }
}
int main(void)
{
    mainThread = pthread_self();
    CtrRaAsync *q = CtrRaAsync_Create(Http, NULL);
    assert(q);
    rc_api_request_t request = {.url = CTR_RA_URL,
        .content_type = "application/x-www-form-urlencoded"};
    request.post_data = "r=awardachievement&h=0&a=1";
    CtrRaAsync_Request(&request, Done, NULL, q);
    assert(callbacks == 1 && (int)status == RC_API_SERVER_RESPONSE_CLIENT_ERROR);
    char post[] = "r=login2&u=Fixture&p=FakePassword";
    request.post_data = post;
    CtrRaAsync_Request(&request, Done, NULL, q);
    memset(post, 'x', sizeof(post) - 1);
    for (unsigned i = 0; i < 1000 && CtrRaAsync_Busy(q); ++i) {
        CtrRaAsync_Pump(q); Pause();
    }
    assert(callbacks == 2 && status == 200 && loginCalls == 1);
    assert(CtrRaAsync_Destroy(q));

    q = CtrRaAsync_Create(Http, NULL);
    request.post_data = "r=login2&u=Fixture&p=FakePassword";
    __atomic_store_n(&blocking, true, __ATOMIC_RELEASE);
    CtrRaAsync_Request(&request, Done, NULL, q);
    CtrRaAsync_Pump(q);
    for (unsigned i = 0; i < 1000 && !__atomic_load_n(&started, __ATOMIC_ACQUIRE); ++i) Pause();
    assert(__atomic_load_n(&started, __ATOMIC_ACQUIRE));
    for (unsigned i = 0; i < CTR_RA_QUEUE_MAX; ++i) CtrRaAsync_Request(&request, Done, NULL, q);
    CtrRaAsync_Request(&request, Done, NULL, q);
    assert(callbacks == 3); /* bounded queue */
    CtrRaAsync_Cancel(q);
    unsigned i;
    for (i = 0; i < 1000 && !CtrRaAsync_Destroy(q); ++i) Pause();
    assert(i < 1000 && callbacks == 3 + CTR_RA_QUEUE_MAX + 1);
    __atomic_store_n(&blocking, false, __ATOMIC_RELEASE);

    CtrRaMemory map;
    uint8_t direct[4] = {0}, live[4] = {0}, pointer[4] = {0};
    CtrRaMemory_Init(&map);
    assert(CtrRaMemory_Add(&map, 0x02000010, direct, 4));
    assert(CtrRaMemory_Add(&map, 0x03000020, pointer, 4));
    assert(CtrRaMemory_Add(&map, 0x0200010c, live, 4));
    assert(CtrRaMemory_GuestPointer(0x02000100, 4, 0x1000, 0x100c, 128, pointer));
    CtrRaSession *s = CtrRaSession_Create(&map, fakeHash, Http, NULL);
    assert(s && CtrRaSession_Status(s) == CTR_RA_SIGN_IN);
    assert(!CtrRaSession_Login(s, "", "missing", false));
    assert(CtrRaSession_Login(s, "Fixture", "FakePassword", false));
    Pump(s, 200);
    assert(setCalls >= 2 && loginCalls == 2 && CtrRaSession_Status(s) == CTR_RA_PREVIEW);
    CtrRaRow rows[3] = {0};
    assert(CtrRaSession_Rows(s, 0, rows, 3) == 3);
    assert(rows[0].title[0] && rows[1].title[0] && rows[2].title[0]);
    direct[0] = 7;
    Pump(s, 3);
    assert(CtrRaSession_Notice(s));
    Pump(s, 50);
    assert(!CtrRaSession_Notice(s));
    assert(CtrRaSession_Denied(s, NULL, 0, NULL) > 0);
    assert(CtrRaSession_Close(s));
    puts("RA async queue, recovery, cancellation and preview session passed");
    return 0;
}
