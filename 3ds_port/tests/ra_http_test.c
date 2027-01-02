/* Compile the real transport against a deterministic fake libctru service.
 * Never contacts a socket or uses a RetroAchievements account. */
#include <3ds.h>
#include "3ds_ra_http.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum Fault { OK, INIT, OPEN, SSL, ROOT, HEADER, POST, BEGIN, STATUS,
    INITIAL_SIZE, INITIAL_OVER, READ_ERROR, TRUNCATED, COUNTER_BACK, COUNTER_OVER,
    REPORTED_OVER, ALLOC, STALL, LATE_FINISH, CANCEL_DURING_READ, WRONG_LENGTH };
static struct {
    enum Fault fault;
    u32 responseStatus, length, received, advertised;
    unsigned init, open, ssl, root, headers, post, begin, reads, sizes, cancel, close, exit;
    uint64_t ticks;
    bool cancelled;
    const char *expectedPost;
} m;
static const uint8_t dummyRoot[] = {1,2,3,4};
static const CtrRaTls tls = {dummyRoot, sizeof(dummyRoot)};
static const char payload[] = "r=achievementsets&u=Fixture&t=DummyToken&m=0123456789abcdef0123456789abcdef";
#define FAIL ((Result)-1)
static void Reset(enum Fault fault, u32 code, u32 length)
{
    memset(&m, 0, sizeof(m));
    m.fault = fault; m.responseStatus = code; m.length = m.advertised = length;
    m.expectedPost = payload;
}
uint64_t svcGetSystemTick(void) { return m.ticks; }
uint64_t osGetTime(void) { return m.ticks / (SYSCLOCK_ARM11 / 1000); }
Result httpcInit(u32 bytes)
{
    assert(bytes == CTR_RA_POST_MAX); ++m.init;
    return m.fault == INIT ? FAIL : 0;
}
Result httpcOpenContext(httpcContext *c, int method, const char *url, u32 proxy)
{
    (void)c;
    assert(method == HTTPC_METHOD_POST && !strcmp(url, CTR_RA_URL) && proxy == 0);
    ++m.open; return m.fault == OPEN ? FAIL : 0;
}
Result httpcSetSSLClearOpt(httpcContext *c, u32 options)
{
    (void)c; ++m.ssl; assert(options == (SSLCOPT_DisableVerify | SSLCOPT_TLSv10));
    return m.fault == SSL ? FAIL : 0;
}
Result httpcAddTrustedRootCA(httpcContext *c, const u8 *root, u32 size)
{
    (void)c; ++m.root;
    assert(m.ssl == 1 && size == sizeof(dummyRoot) && !memcmp(root,dummyRoot,size));
    return m.fault == ROOT ? FAIL : 0;
}
Result httpcAddRequestHeaderField(httpcContext *c, const char *name, const char *value)
{
    (void)c; assert(m.root == 1);
    switch (++m.headers) {
    case 1: assert(!strcmp(name,"User-Agent") && !strcmp(value,CTR_RA_USER_AGENT)); break;
    case 2: assert(!strcmp(name,"Content-Type") && !strcmp(value,"application/x-www-form-urlencoded")); break;
    case 3: assert(!strcmp(name,"Accept-Encoding") && !strcmp(value,"identity")); break;
    default: assert(0);
    }
    return m.fault == HEADER ? FAIL : 0;
}
Result httpcAddPostDataRaw(httpcContext *c, const u32 *data, u32 size)
{
    (void)c; ++m.post;
    assert(m.root == 1 && m.headers == 3 && size == strlen(m.expectedPost) && !memcmp(data,m.expectedPost,size));
    return m.fault == POST ? FAIL : 0;
}
Result httpcBeginRequest(httpcContext *c)
{
    (void)c; ++m.begin; assert(m.post == 1);
    return m.fault == BEGIN ? FAIL : 0;
}
Result httpcGetResponseStatusCodeTimeout(httpcContext *c, u32 *code, uint64_t timeout)
{
    (void)c; assert(m.begin == 1 && timeout == UINT64_C(5000000000));
    *code = m.responseStatus; return m.fault == STATUS ? FAIL : 0;
}
Result httpcGetDownloadSizeState(httpcContext *c, u32 *now, u32 *total)
{
    (void)c; ++m.sizes;
    if (m.fault == INITIAL_SIZE && m.sizes == 1) return FAIL;
    if (m.fault == INITIAL_OVER && m.sizes == 1) m.advertised = CTR_RA_RESPONSE_MAX + 1;
    *now = m.received; *total = m.advertised;
    if (m.sizes == 2 && m.fault == COUNTER_OVER) *now += 65536;
    if (m.sizes == 3 && m.fault == COUNTER_BACK) *now = 0;
    if (m.sizes == 2 && m.fault == REPORTED_OVER) *total = CTR_RA_RESPONSE_MAX + 1;
    if (m.sizes == 2 && m.fault == WRONG_LENGTH) *total += 1;
    return 0;
}
Result httpcReceiveDataTimeout(httpcContext *c, u8 *buffer, u32 chunk, uint64_t timeout)
{
    (void)c; ++m.reads;
    assert(chunk && chunk <= 16384 && timeout == UINT64_C(5000000000));
    m.ticks += m.fault == STALL ? SYSCLOCK_ARM11 : m.fault == LATE_FINISH ? 31 * SYSCLOCK_ARM11 : SYSCLOCK_ARM11 / 1000;
    if (m.fault == STALL) return (Result)HTTPC_RESULTCODE_DOWNLOADPENDING;
    if (m.fault == READ_ERROR && m.reads == 2) return FAIL;
    u32 count = m.length - m.received;
    if (count > chunk) count = chunk;
    if (m.fault == TRUNCATED && m.reads == 2) count = 0;
    for (u32 i = 0; i < count; ++i) buffer[i] = (u8)((m.received + i) % 251);
    m.received += count;
    if (m.fault == CANCEL_DURING_READ) m.cancelled = true;
    if (m.fault == TRUNCATED && m.reads == 2) return 0;
    return m.received == m.length ? 0 : (Result)HTTPC_RESULTCODE_DOWNLOADPENDING;
}
Result httpcCancelConnection(httpcContext *c) { (void)c; ++m.cancel; return 0; }
Result httpcCloseContext(httpcContext *c) { (void)c; ++m.close; return 0; }
void httpcExit(void) { ++m.exit; }
void *__real_realloc(void *p, size_t n)
{
    assert(n <= CTR_RA_RESPONSE_MAX + 1u);
    return m.fault == ALLOC ? NULL : realloc(p,n);
}
static void Failure(enum Fault fault, u32 length)
{
    Reset(fault, 200, length);
    char *body = (char *)1; size_t size = 123;
    assert(CtrRaHttp_Post(payload,&body,&size,&m.cancelled,(void *)&tls) < 0);
    assert(!body && size == 0 && m.init == 1);
    assert(m.exit == (fault != INIT));
    assert(m.close == (fault != INIT && fault != OPEN));
    assert(m.cancel == m.close);
    if (fault == SSL || fault == ROOT || fault == HEADER) assert(!m.post && !m.begin);
    if (fault == STALL) assert(m.reads <= 30);
}
static void SuccessPost(const char *post, u32 code, u32 length, bool unknownSize)
{
    Reset(OK, code, length);
    m.expectedPost = post;
    if (unknownSize) m.advertised = 0;
    char *body = NULL; size_t size = 0;
    assert(CtrRaHttp_Post(post,&body,&size,&m.cancelled,(void *)&tls) == (int)code);
    assert(body && size == length && body[size] == 0);
    for (size_t i = 0; i < size; ++i) assert((u8)body[i] == i % 251);
    assert(m.close == 1 && m.exit == 1 && !m.cancel);
    free(body);
}
static void Success(u32 code,u32 length,bool unknownSize)
{
    SuccessPost(payload,code,length,unknownSize);
}

int main(void)
{
    static const enum Fault faults[] = { INIT, OPEN, SSL, ROOT, HEADER, POST, BEGIN, STATUS,
        INITIAL_SIZE, INITIAL_OVER, READ_ERROR, TRUNCATED, COUNTER_BACK, COUNTER_OVER, REPORTED_OVER,
        ALLOC, STALL, LATE_FINISH, CANCEL_DURING_READ, WRONG_LENGTH };
    for (size_t i = 0; i < sizeof(faults)/sizeof(faults[0]); ++i)
        Failure(faults[i], (faults[i] == CANCEL_DURING_READ || faults[i] == LATE_FINISH) ? 10 : 40000);
    /* Repeat after all failures; a fresh request must always recover. */
    Success(200, 0, false);
    Success(200, 1, false);
    Success(200, 40000, true);
    Success(200, 40000, false);
    Success(200, CTR_RA_RESPONSE_MAX, false);
    Success(401, 123, false);
    Success(429, 123, false);
    Success(503, 123, false);
    SuccessPost("r=unlocks&u=Fixture&t=DummyToken&g=123&h=0",200,123,false);
    SuccessPost("r=unlocks&u=Fixture&t=DummyToken&g=123&h=1",200,123,false);
    for (u32 code = 300; code < 400; ++code) {
        Reset(OK,code,10); char *body = NULL; size_t size = 0;
        assert(CtrRaHttp_Post(payload,&body,&size,&m.cancelled,(void *)&tls) < 0);
        assert(!body && !size && !m.reads && m.cancel == 1 && m.close == 1 && m.exit == 1);
    }
    Reset(OK,200,10);
    char *body = NULL; size_t size = 0;
    static const char *const disallowed[] = {
        "r=awardachievement&a=1", "r=startsession&u=Fixture&t=DummyToken&g=123",
        "r=ping&u=Fixture&t=DummyToken&g=123", "r=submitlbentry&u=Fixture&t=DummyToken",
        "r=login2&u=Fixture&p=FakePassword&r=awardachievement",
        "r=login2&u=Fixture&p=FakePassword&%72=awardachievement",
        "r=login2&u=Fixture&p=FakePassword;r=awardachievement",
        "r=login2&u=Fixture&p=FakePassword&t=Extra",
        "r=login2&u=Fixture&u=Duplicate&p=FakePassword",
        "r=login2&u=Fixture&p=",
        "r=login2&u=Fixture&p=%",
        "r=login2&u=Fixture&p=%0",
        "r=login2&u=Fixture&p=%00",
        "r=login2&u=Fixture&p=%zz",
        "r=achievementsets&u=Fixture&t=DummyToken&m=0123456789abcdef0123456789abcdef&r=awardachievement",
        "r=achievementsets&u=Fixture&t=DummyToken&g=1&r=awardachievement",
        "r=achievementsets&u=Fixture&t=DummyToken&g=1&g=2",
        "r=achievementsets&u=Fixture&t=DummyToken&m=short",
        "r=achievementsets&u=Fixture&t=DummyToken&g=",
        "r=achievementsets&u=Fixture&t=DummyToken&g=-1",
        "r=unlocks&u=Fixture&t=DummyToken&g=123&h=0&r=awardachievement",
        "r=unlocks&u=Fixture&t=DummyToken&g=123&h=0&h=1",
        "r=unlocks&u=Fixture&t=DummyToken&g=123&h=2",
        "r=unlocks&u=Fixture&t=DummyToken&g=0&h=0",
        "r=unlocks&u=Fixture&t=DummyToken&g=4294967296&h=0",
        "r=unlocks&u=Fixture&p=DummyPassword&g=123&h=0", ""
    };
    for (size_t i = 0; i < sizeof(disallowed)/sizeof(disallowed[0]); ++i) {
        assert(!CtrRaProtocol_PostAllowed(disallowed[i]));
        assert(CtrRaHttp_Post(disallowed[i],&body,&size,&m.cancelled,(void *)&tls) < 0);
        assert(!m.init && !body && !size);
    }
    assert(CtrRaProtocol_PostAllowed("r=login2&u=Some+User&p=Complex%26r%3dPassword%3b%25"));
    assert(CtrRaProtocol_PostAllowed("r=login2&u=Fixture&t=DummyToken"));
    assert(CtrRaProtocol_PostAllowed(payload));
    assert(CtrRaProtocol_PostAllowed("r=achievementsets&u=Fixture&t=DummyToken&g=1"));
    assert(CtrRaProtocol_PostAllowed("r=unlocks&u=Fixture&t=DummyToken&g=123&h=0"));
    assert(CtrRaProtocol_PostAllowed("r=unlocks&u=Fixture&t=DummyToken&g=123&h=1"));
    assert(CtrRaHttp_Post(payload,&body,&size,&m.cancelled,NULL) < 0 && !m.init);
    m.cancelled = true;
    assert(CtrRaHttp_Post(payload,&body,&size,&m.cancelled,(void *)&tls) < 0 && !m.init);
    puts("RA real HTTP transport: interruption, TLS setup, cancellation, redirects, bounds, recovery passed");
}
