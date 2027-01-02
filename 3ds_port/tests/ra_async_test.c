#include "3ds_ra_session.h"
#include "ra_fixture.h"
#include "rc_api_user.h"
#include "rc_api_runtime.h"
#include "rc_error.h"
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static pthread_t mainThread;
static unsigned callbacks, status, setCalls, loginCalls, unlockCalls;
static bool blocking, started;
static uint64_t now;
/* Deliberately synthetic definitions with the locally guarded IDs.
 * They would trigger on bare outcome/partner bytes without the guard.
 * The mock transport cannot perform any network request or award. */
static const char localSet[] =
    "{\"Success\":true,\"GameId\":999999,\"Title\":\"Fixture\",\"ConsoleId\":5,"
    "\"ImageIconUrl\":\"https://example.invalid/icon.png\","
    "\"RichPresenceGameId\":999999,\"RichPresencePatch\":\"\",\"Sets\":[{"
    "\"AchievementSetId\":111,\"GameId\":999999,\"Title\":null,\"Type\":\"core\","
    "\"ImageIconUrl\":\"https://example.invalid/icon.png\",\"Achievements\":["
    "{\"ID\":537238,\"Title\":\"Fixture battle\",\"Description\":\"Test\",\"Flags\":3,\"Points\":1,"
    "\"MemAddr\":\"0xH02c33a=1\",\"Author\":\"Fixture\",\"BadgeName\":\"00001\",\"Created\":1,\"Modified\":1},"
    "{\"ID\":537239,\"Title\":\"Fixture partner\",\"Description\":\"Test\",\"Flags\":3,\"Points\":1,"
    "\"MemAddr\":\"0x 28cd6=400\",\"Author\":\"Fixture\",\"BadgeName\":\"00002\",\"Created\":1,\"Modified\":1}],"
    "\"Leaderboards\":[]}]}";


static void Pause(void)
{
    struct timespec delay = {0, 1000000};
    nanosleep(&delay, NULL);
}
static int Http(const char *post, char **body, size_t *size, const bool *cancel, void *data)
{
    assert(!pthread_equal(mainThread, pthread_self()));
    if (__atomic_load_n(&blocking, __ATOMIC_ACQUIRE)) {
        __atomic_store_n(&started, true, __ATOMIC_RELEASE);
        while (!CtrRaAsync_Cancelled(cancel)) Pause();
        return RC_API_SERVER_RESPONSE_CLIENT_ERROR;
    }
    if (!strncmp(post, "r=login2&", 9)) {
        ++loginCalls;
        *body = strdup("{\"Success\":true,\"User\":\"Fixture\",\"Token\":\"FakeToken\",\"Score\":0,\"Messages\":0}");
    } else if (!strncmp(post,"r=unlocks&",10)) {
        ++unlockCalls;
        assert(strstr(post,"&t=FakeToken&g=999999&h="));
        *body = strdup("{\"Success\":true,\"UserUnlocks\":[]}");
    } else {
        assert(!strncmp(post, "r=achievementsets&", 18));
        assert(strstr(post, fakeHash));
        if (++setCalls == 1)
            return RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR;
        *body = strdup(data ? localSet : fakeSet);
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
typedef struct {
    unsigned loginCalls, setCalls, unlockCalls;
    bool failLogin, failSet, holdSet, setStarted, releaseSet;
    bool earned, malformedSoft, failHard, holdUnlock, unlockStarted;
} Recovery;

static int RecoveryHttp(const char *post, char **body, size_t *size,
                        const bool *cancel, void *data)
{
    Recovery *r = data;
    assert(!pthread_equal(mainThread, pthread_self()));
    assert(CtrRaProtocol_PostAllowed(post));
    if (!strncmp(post, "r=login2&", 9)) {
        ++r->loginCalls;
        if (r->failLogin) return RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR;
        *body = strdup("{\"Success\":true,\"User\":\"Fixture\",\"Token\":\"FakeToken\",\"Score\":0,\"Messages\":0}");
    } else if (!strncmp(post,"r=unlocks&",10)) {
        ++r->unlockCalls;
        assert(strstr(post,"&t=FakeToken&g=999999&h=") && !strstr(post,"FakePassword"));
        bool hard = post[strlen(post)-1] == '1';
        if (r->holdUnlock) {
            __atomic_store_n(&r->unlockStarted,true,__ATOMIC_RELEASE);
            while (!CtrRaAsync_Cancelled(cancel)) Pause();
            return RC_API_SERVER_RESPONSE_CLIENT_ERROR;
        }
        if (hard && r->failHard) return RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR;
        if (!hard && r->malformedSoft) *body = strdup("{\"Success\":true}");
        else if (r->earned) *body = strdup(hard
            ? "{\"Success\":true,\"UserUnlocks\":[2,987654]}"
            : "{\"Success\":true,\"UserUnlocks\":[1,1]}");
        else *body = strdup("{\"Success\":true,\"UserUnlocks\":[]}");
    } else {
        assert(!strncmp(post, "r=achievementsets&", 18));
        assert(strstr(post,"&t=FakeToken&") && !strstr(post,"FakePassword"));
        ++r->setCalls;
        if (r->holdSet) {
            __atomic_store_n(&r->setStarted, true, __ATOMIC_RELEASE);
            while (!__atomic_load_n(&r->releaseSet, __ATOMIC_ACQUIRE)) {
                if (CtrRaAsync_Cancelled(cancel)) return RC_API_SERVER_RESPONSE_CLIENT_ERROR;
                Pause();
            }
        }
        if (r->failSet) return RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR;
        *body = strdup(fakeSet);
    }
    assert(*body);
    *size = strlen(*body);
    return 200;
}

static void WaitStatus(CtrRaSession *s, CtrRaStatus expected)
{
    for (unsigned i = 0; i < 300 && CtrRaSession_Status(s) != expected; ++i) Pump(s,1);
    assert(CtrRaSession_Status(s) == expected);
}

static void RecoveryTests(CtrRaMemory *map)
{
    Recovery r = {.failLogin = true};
    CtrRaSession *s = CtrRaSession_Create(map,fakeHash,RecoveryHttp,&r);
    assert(s && CtrRaSession_Login(s,"Fixture","FakePassword",false));
    WaitStatus(s,CTR_RA_ERROR);
    now += 60000; Pump(s,50);
    assert(r.loginCalls == 1 && r.setCalls == 0);
    assert(!CtrRaSession_Retry(s)); /* password not retained or retried */
    r.failLogin = false; r.failSet = true;
    assert(CtrRaSession_Login(s,"Fixture","FakePassword",false));
    WaitStatus(s,CTR_RA_RECONNECT);
    assert(r.loginCalls == 2 && r.setCalls == 1 && !CtrRaSession_Rows(s,0,NULL,0));
    /* A clock rollback must rebase the pending backoff instead of
     * leaving the session stuck until wall time catches up. */
    now = 100; Pump(s,5);
    assert(CtrRaSession_Status(s) == CTR_RA_RECONNECT && r.setCalls == 1);
    WaitStatus(s,CTR_RA_ERROR); /* 3 bounded retries, then manual action */
    assert(r.setCalls == 4 && r.loginCalls == 2);
    now += 60000; Pump(s,10);
    assert(r.setCalls == 4);
    r.failSet = false; r.holdSet = true;
    assert(CtrRaSession_Retry(s));
    for (unsigned i = 0; i < 300 && !__atomic_load_n(&r.setStarted,__ATOMIC_ACQUIRE); ++i)
        Pump(s,1);
    assert(__atomic_load_n(&r.setStarted,__ATOMIC_ACQUIRE));
    map->valid = false;
    __atomic_store_n(&r.releaseSet,true,__ATOMIC_RELEASE);
    Pump(s,20);
    assert(CtrRaSession_Status(s) == CTR_RA_LOADING);
    assert(!CtrRaSession_Rows(s,0,NULL,0) && !CtrRaSession_Notice(s));
    map->valid = true;
    WaitStatus(s,CTR_RA_VIEWING);
    CtrRaRow rows[3] = {0};
    assert(r.setCalls == 5 && r.loginCalls == 2 && r.unlockCalls == 2 && CtrRaSession_Rows(s,0,rows,3) == 3);
    bool directAvailable = false;
    for (unsigned i = 0; i < 3; ++i)
        if (rows[i].id == 1) directAvailable = !rows[i].unsupported && !rows[i].unlocked;
    assert(directAvailable && !CtrRaSession_Notice(s) && CtrRaSession_Close(s));

    /* Sign out while a valid set response is still blocked. The closed
     * session must never publish a late callback or retain its account. */
    memset(&r,0,sizeof(r)); r.holdSet = true;
    s = CtrRaSession_Create(map,fakeHash,RecoveryHttp,&r);
    assert(s && CtrRaSession_Login(s,"Fixture","FakeToken",true));
    for (unsigned i = 0; i < 300 && !__atomic_load_n(&r.setStarted,__ATOMIC_ACQUIRE); ++i)
        Pump(s,1);
    assert(__atomic_load_n(&r.setStarted,__ATOMIC_ACQUIRE));
    unsigned n;
    for (n = 0; n < 300 && !CtrRaSession_Close(s); ++n) Pause();
    assert(n < 300 && r.loginCalls == 1 && r.setCalls == 1 && r.unlockCalls == 0);
}

static void ProtocolTests(void)
{
    /* Exercise the actual pinned encoder, including every possible non-NUL
     * byte, for both password and token forms. No requests are dispatched. */
    for (unsigned i = 1; i < 256; ++i) {
        char secret[] = {'x',(char)i,'y',0};
        rc_api_request_t request;
        rc_api_login_request_t login = {.username = "Fixture", .password = secret};
        assert(rc_api_init_login_request(&request,&login) == RC_OK);
        assert(CtrRaProtocol_PostAllowed(request.post_data));
        rc_api_destroy_request(&request);
        login.password = NULL; login.api_token = secret;
        assert(rc_api_init_login_request(&request,&login) == RC_OK);
        assert(CtrRaProtocol_PostAllowed(request.post_data));
        rc_api_destroy_request(&request);
    }
    rc_api_request_t request;
    rc_api_fetch_game_sets_request_t set = {.username = "Fixture", .api_token = "DummyToken", .game_hash = fakeHash};
    assert(rc_api_init_fetch_game_sets_request(&request,&set) == RC_OK);
    assert(CtrRaProtocol_PostAllowed(request.post_data));
    rc_api_destroy_request(&request);
    set.game_id = 123;
    assert(rc_api_init_fetch_game_sets_request(&request,&set) == RC_OK);
    assert(CtrRaProtocol_PostAllowed(request.post_data));
    rc_api_destroy_request(&request);
    rc_api_fetch_user_unlocks_request_t unlocks = {.username="Fixture",.api_token="DummyToken",.game_id=123};
    for (unsigned mode=0;mode<2;++mode) {
        unlocks.hardcore=mode;
        assert(rc_api_init_fetch_user_unlocks_request(&request,&unlocks)==RC_OK);
        assert(CtrRaProtocol_PostAllowed(request.post_data));
        rc_api_destroy_request(&request);
    }
    assert(!CtrRaProtocol_PostAllowed("r=unlocks&u=Fixture&t=DummyToken&g=123&h=1&r=awardachievement"));
    assert(!CtrRaProtocol_PostAllowed("r=unlocks&u=Fixture&t=DummyToken&g=123&h=2"));
    assert(!CtrRaProtocol_PostAllowed("r=unlocks&u=Fixture&t=DummyToken&g=4294967296&h=0"));
}

static void AccountSnapshotTests(CtrRaMemory *map,uint8_t *direct)
{
    Recovery r={.earned=true};
    CtrRaSession *s=CtrRaSession_Create(map,fakeHash,RecoveryHttp,&r);
    assert(s && CtrRaSession_Login(s,"Fixture","FakePassword",false));
    WaitStatus(s,CTR_RA_VIEWING);
    assert(r.loginCalls==1 && r.setCalls==1 && r.unlockCalls==2);
    CtrRaRow rows[3];
    assert(CtrRaSession_Rows(s,0,rows,3)==3);
    for (unsigned i=0;i<3;++i) {
        if(rows[i].id==1) assert(rows[i].unlocked==RC_CLIENT_ACHIEVEMENT_UNLOCKED_SOFTCORE && !strcmp(rows[i].progress,"Earned"));
        if(rows[i].id==2) assert(rows[i].unlocked==RC_CLIENT_ACHIEVEMENT_UNLOCKED_HARDCORE && !strcmp(rows[i].progress,"Earned"));
        if(rows[i].id==3) assert(!rows[i].unlocked);
    }
    *direct=0; Pump(s,2); *direct=7; Pump(s,2);
    assert(!CtrRaSession_Notice(s)); /* already earned, not a candidate */
    CtrRaSession_GameReset(s); Pump(s,3);
    assert(CtrRaSession_Rows(s,0,rows,3)==3);
    for (unsigned i=0;i<3;++i)
        if(rows[i].id==1 || rows[i].id==2) assert(rows[i].unlocked && !strcmp(rows[i].progress,"Earned"));
    assert(r.unlockCalls==2 && r.loginCalls==1 && r.setCalls==1);
    assert(CtrRaSession_Close(s));

    *direct=0;
    memset(&r,0,sizeof(r)); r.earned=true; r.failHard=true;
    s=CtrRaSession_Create(map,fakeHash,RecoveryHttp,&r);
    assert(s && CtrRaSession_Login(s,"Fixture","FakePassword",false));
    WaitStatus(s,CTR_RA_VIEWING);
    assert(strstr(CtrRaSession_StatusText(s),"unknown"));
    assert(CtrRaSession_Rows(s,0,rows,3)==3);
    for(unsigned i=0;i<3;++i) {
        if(rows[i].id==1) assert(rows[i].unlocked && !strcmp(rows[i].progress,"Earned"));
        if(rows[i].id==2) assert(!rows[i].unlocked && !strcmp(rows[i].progress,"Account unknown"));
    }
    assert(CtrRaSession_Close(s));

    memset(&r,0,sizeof(r)); r.malformedSoft=true; r.failHard=true;
    s=CtrRaSession_Create(map,fakeHash,RecoveryHttp,&r);
    assert(s && CtrRaSession_Login(s,"Fixture","FakePassword",false));
    WaitStatus(s,CTR_RA_VIEWING);
    assert(strstr(CtrRaSession_StatusText(s),"unknown"));
    assert(CtrRaSession_Rows(s,0,rows,3)==3);
    for(unsigned i=0;i<3;++i) assert(!rows[i].unlocked);
    *direct=7; Pump(s,2); /* an actual future transition still previews */
    assert(CtrRaSession_Notice(s));
    assert(CtrRaSession_Close(s));
    *direct=0;

    memset(&r,0,sizeof(r)); r.holdUnlock=true;
    s=CtrRaSession_Create(map,fakeHash,RecoveryHttp,&r);
    assert(s && CtrRaSession_Login(s,"Fixture","FakeToken",true));
    for(unsigned i=0;i<300&&!__atomic_load_n(&r.unlockStarted,__ATOMIC_ACQUIRE);++i) Pump(s,1);
    assert(__atomic_load_n(&r.unlockStarted,__ATOMIC_ACQUIRE));
    assert(CtrRaSession_Status(s)==CTR_RA_LOADING && !CtrRaSession_Rows(s,0,NULL,0));
    *direct=7; Pump(s,10); assert(!CtrRaSession_Notice(s));
    unsigned n;
    for(n=0;n<300&&!CtrRaSession_Close(s);++n) Pause();
    assert(n<300 && r.unlockCalls==1); /* queued second read canceled */
    *direct=0;
}

static bool PreviewMet(CtrRaSession *s, uint32_t id)
{
    CtrRaRow rows[3];
    size_t count = CtrRaSession_Rows(s,0,rows,3);
    for (size_t i = 0; i < count && i < 3; ++i)
        if (rows[i].id == id) return !strcmp(rows[i].progress,"Preview met");
    assert(!"missing synthetic row");
    return false;
}

static void ContextTests(CtrRaSession *s, CtrRaMemory *map, uint8_t *direct)
{
    CtrRaGameContext game = {{1,2,3,4},{1,0,0,2},{2,0,0,2},{3,0,0,2}};
    const unsigned networkLogin = loginCalls, networkSets = setCalls, networkUnlocks = unlockCalls;
    char user[65], token[257];
    assert(CtrRaSession_Credentials(s,user,sizeof(user),token,sizeof(token)));
    assert(!strcmp(user,"Fixture") && !strcmp(token,"FakeToken"));
    CtrRaSession_ObserveGame(s,&game);
    assert(PreviewMet(s,1));

    /* Ordinary menus/unreadable frames and relocation do not erase a
     * completed preview, but must discard unfinished condition history. */
    map->valid=false; Pump(s,3); map->valid=true;
    CtrRaSession_ObserveGame(s,&game); Pump(s,1);
    assert(PreviewMet(s,1));
    game.save1[0]=8;
    CtrRaSession_ObserveGame(s,&game); Pump(s,1);
    assert(PreviewMet(s,1) && !CtrRaSession_Notice(s));

    /* Explicit reset before memory replacement, same identity and value:
     * old "Preview met" disappears, no immediate synthetic candidate. */
    CtrRaSession_GameReset(s);
    assert(!PreviewMet(s,1));
    CtrRaSession_ObserveGame(s,&game); Pump(s,4);
    assert(!PreviewMet(s,1) && !CtrRaSession_Notice(s));
    *direct=0; Pump(s,2); *direct=7; Pump(s,2);
    assert(PreviewMet(s,1) && CtrRaSession_Notice(s));

    /* Different game identity at identical addresses clears local
     * progress even if the new save has the same condition bytes. */
    game.trainer[0]=9;
    CtrRaSession_ObserveGame(s,&game); Pump(s,3);
    assert(!PreviewMet(s,1) && !CtrRaSession_Notice(s));

    /* A change occurring during pointer relocation (or invalid memory)
     * cannot be inferred as a new achievement transition. */
    *direct=0; Pump(s,2);
    game.storage[0]=7; *direct=7;
    CtrRaSession_ObserveGame(s,&game); Pump(s,3);
    assert(!PreviewMet(s,1) && !CtrRaSession_Notice(s));
    *direct=0; Pump(s,2); *direct=7; Pump(s,3);
    assert(PreviewMet(s,1) && CtrRaSession_Notice(s));

    map->valid=false;
    CtrRaGameContext foreign=game; foreign.trainer[0]=11;
    CtrRaSession_ObserveGame(s,&foreign); /* ignore unreviewed context */
    map->valid=true;
    CtrRaSession_ObserveGame(s,&game); Pump(s,1);
    assert(PreviewMet(s,1));
    assert(loginCalls==networkLogin && setCalls==networkSets && unlockCalls==networkUnlocks);
    assert(CtrRaSession_Credentials(s,user,sizeof(user),token,sizeof(token)));
    assert(!strcmp(user,"Fixture") && !strcmp(token,"FakeToken"));
    CtrRa_Wipe(user,sizeof(user)); CtrRa_Wipe(token,sizeof(token));
}

int main(void)
{
    ProtocolTests();
    mainThread = pthread_self();
    CtrRaAsync *q = CtrRaAsync_Create(Http, NULL);
    assert(q);
    rc_api_request_t request = {.url = CTR_RA_URL,
        .content_type = "application/x-www-form-urlencoded"};
    request.post_data = "r=awardachievement&h=0&a=1";
    CtrRaAsync_Request(&request, Done, NULL, q);
    assert(callbacks == 1 && (int)status == RC_API_SERVER_RESPONSE_CLIENT_ERROR);
    request.post_data = "r=login2&u=Fixture&p=FakePassword&r=awardachievement";
    CtrRaAsync_Request(&request,Done,NULL,q);
    assert(callbacks == 2 && (int)status == RC_API_SERVER_RESPONSE_CLIENT_ERROR && !CtrRaAsync_Busy(q));
    callbacks = 1; /* preserve remaining test's callback accounting */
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
    assert(setCalls >= 2 && loginCalls == 2 && CtrRaSession_Status(s) == CTR_RA_VIEWING);
    CtrRaRow rows[3] = {0};
    assert(CtrRaSession_Rows(s, 0, rows, 3) == 3);
    assert(rows[0].title[0] && rows[1].title[0] && rows[2].title[0]);
    /* A value that changed while no frames were observed may not yield a
     * preview notice on resume. A new observed transition still can. */
    direct[0] = 7;
    now += 60000;
    Pump(s, 1);
    assert(!CtrRaSession_Notice(s));
    Pump(s, 3);
    assert(!CtrRaSession_Notice(s));
    direct[0] = 0;
    Pump(s, 2);
    direct[0] = 7;
    Pump(s, 3);
    assert(CtrRaSession_Notice(s));
    Pump(s, 50);
    assert(!CtrRaSession_Notice(s));
    assert(CtrRaSession_Denied(s, NULL, 0, NULL) > 0);
    ContextTests(s,&map,direct);
    assert(CtrRaSession_Close(s));
    direct[0] = 0;
    RecoveryTests(&map);
    AccountSnapshotTests(&map,direct);
    /* A valid, checksum-correct local record may yield a clearly labeled
     * local observation. The synthetic official rule deliberately triggers
     * even without ownership, so verify that an unrelated record stays quiet
     * and its server/account unlock status isn't promoted. */
    uint8_t play = 1, p1[4] = {0,0,1,2}, p2[4] = {0,0,2,2};
    uint8_t loc[2] = {26,8}, owner[4] = {1,0,0,0};
    uint8_t records[272] = {0}, ids[40] = {0}, opponent[2] = {0x90,1}, outcome = 0;
    CtrRaMemory_Init(&map);
    assert(CtrRaMemory_Add(&map, 0x03000E08, &play, 1));
    assert(CtrRaMemory_Add(&map, 0x03005D8C, p1, 4));
    assert(CtrRaMemory_Add(&map, 0x03005D90, p2, 4));
    assert(CtrRaMemory_Add(&map, 0x02010004, loc, 2));
    assert(CtrRaMemory_Add(&map, 0x0202000A, owner, 4));
    assert(CtrRaMemory_Add(&map, 0x020200DC, records, sizeof(records)));
    assert(CtrRaMemory_Add(&map, 0x02020CB4, ids, sizeof(ids)));
    assert(CtrRaMemory_Add(&map, 0x02038BCA, opponent, 2));
    assert(CtrRaMemory_Add(&map, 0x0202433A, &outcome, 1));
    records[0] = 0x21; records[0x34] = 2; records[0x40] = 0x23; /* foreign */
    s = CtrRaSession_Create(&map, fakeHash, Http, (void *)localSet);
    assert(s && CtrRaSession_Login(s, "Fixture", "FakePassword", false));
    Pump(s, 100);
    assert(CtrRaSession_Status(s) == CTR_RA_VIEWING);
    outcome = 1; Pump(s, 1);
    assert(!CtrRaSession_Notice(s));
    assert(CtrRaSession_Rows(s, 0, rows, 3) == 2);
    for (unsigned k = 0; k < 2; ++k) {
        assert(rows[k].unsupported && !rows[k].unlocked);
        assert(!strncmp(rows[k].title, "[Local]", 7));
        assert(!strcmp(rows[k].progress, "No RA credit"));
    }
    /* Now a separate genuine local transition with a correct owner. */
    outcome = 0; records[0x34] = 1; records[0x40] = 0x22;
    Pump(s, 25);
    outcome = 1; now += 60000; Pump(s, 1);
    assert(!CtrRaSession_Notice(s));
    outcome = 0; Pump(s, 25); outcome = 1; Pump(s, 1);
    const char *notice = CtrRaSession_Notice(s);
    assert(notice && strstr(notice, "Local only: Defeated own Apprentice"));
    assert(CtrRaSession_Rows(s, 0, rows, 3) == 2);
    for (unsigned k = 0; k < 2; ++k)
        if (rows[k].id == 537238)
            assert(!rows[k].unlocked && !strcmp(rows[k].progress, "Local met; no credit"));
    loc[1] = 15; ids[12] = 0x90; ids[13] = 1; outcome = 0; Pump(s, 25);
    ids[34] = 0x90; ids[35] = 1; ids[12] = 10; ids[13] = 0;
    Pump(s, 1);
    notice = CtrRaSession_Notice(s);
    assert(notice && strstr(notice, "Local only: Partnered with own Apprentice"));
    assert(CtrRaSession_Rows(s, 0, rows, 3) == 2);
    for (unsigned k = 0; k < 2; ++k)
        assert(!rows[k].unlocked && !strcmp(rows[k].progress, "Local met; no credit"));
    /* A genuine game reset also clears the two local-only observations,
     * without changing fetched account metadata or triggering on recovery. */
    CtrRaSession_GameReset(s);
    Pump(s,25);
    assert(!CtrRaSession_Notice(s));
    assert(CtrRaSession_Rows(s,0,rows,3)==2);
    for (unsigned i=0;i<2;++i)
        assert(!rows[i].unlocked && !strcmp(rows[i].progress,"No RA credit"));
    assert(CtrRaSession_Close(s));
    puts("RA async queue, protocol, reconnect/backoff, suspended activation, cancellation, game context, read-only earned history and local Apprentice reset passed");
    return 0;
}


