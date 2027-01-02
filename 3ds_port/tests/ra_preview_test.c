/* Local synthetic definitions only; no account/network/real achievements. */
#include "3ds_ra_preview.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static unsigned loginCalls, setCalls, completed, triggered, unexpected, triggerCounts[3];
#include "ra_fixture.h"

static void Transport(const rc_api_request_t *req, rc_client_server_callback_t done, void *cbData, void *data)
{
    const char *body = NULL;
    assert(!strcmp(req->url, "https://retroachievements.org/dorequest.php"));
    if (!strncmp(req->post_data, "r=login2&", 9)) {
        ++loginCalls;
        body = "{\"Success\":true,\"User\":\"Fixture\",\"Token\":\"FakeToken\",\"Score\":0,\"Messages\":0}";
    } else if (!strncmp(req->post_data, "r=achievementsets&", 18)) {
        ++setCalls;
        assert(strstr(req->post_data, fakeHash) != NULL);
        body = data ? (const char *)data : fakeSet;
    } else {
        ++unexpected;
        assert(!"No real session, ping or award may leave preview");
    }
    const rc_api_server_response_t response = {body, strlen(body), 200};
    done(&response, cbData);
}

static void RC_CCONV Done(int result, const char *error, rc_client_t *client, void *userdata)
{
    (void)userdata;
    if (result != RC_OK) fprintf(stderr, "rc_client failure %d: %s\n", result, error ? error : "");
    assert(result == RC_OK);
    assert(!rc_client_get_hardcore_enabled(client));
    assert(rc_client_get_spectator_mode_enabled(client));
    if (completed == 1) {
        const rc_client_achievement_t *unknown = rc_client_get_achievement_info(client, 3);
        assert(unknown && unknown->state == RC_CLIENT_ACHIEVEMENT_STATE_DISABLED);
    }
    ++completed;
}
static void Trigger(uint32_t id, const char *title, void *userdata)
{
    (void)userdata;
    assert(id == 1 || id == 2);
    assert(title && *title);
    triggered |= 1u << id;
    ++triggerCounts[id];
}


/* Independent valid rule + invalid pointer-chain rule. The upstream client
 * may skip the read callback entirely for an out-of-range indirect read.
 * Neither an unmapped read nor that silent zero may mask the valid rule or
 * become a visible candidate. All definitions here are synthetic. */
static const char isolationSet[] =
    "{\"Success\":true,\"GameId\":999999,\"Title\":\"Fixture\",\"ConsoleId\":5,"
    "\"ImageIconUrl\":\"https://example.invalid/icon.png\","
    "\"RichPresenceGameId\":999999,\"RichPresencePatch\":\"\",\"Sets\":[{"
    "\"AchievementSetId\":111,\"GameId\":999999,\"Title\":null,\"Type\":\"core\","
    "\"ImageIconUrl\":\"https://example.invalid/icon.png\",\"Achievements\":["
    "{\"ID\":1,\"Title\":\"Independent fixture\",\"Description\":\"Test\",\"Flags\":3,\"Points\":1,"
    "\"MemAddr\":\"0xH008010=7\",\"Author\":\"Fixture\",\"BadgeName\":\"00001\",\"Created\":1,\"Modified\":1},"
    "{\"ID\":2,\"Title\":\"Pointer fixture\",\"Description\":\"Test\",\"Flags\":3,\"Points\":1,"
    "\"MemAddr\":\"I:0xX000020-33521664_0xH000000=0\",\"Author\":\"Fixture\",\"BadgeName\":\"00002\",\"Created\":1,\"Modified\":1}],"
    "\"Leaderboards\":[]}]}";

static void RC_CCONV DoneIsolation(int result, const char *error, rc_client_t *client, void *userdata)
{
    (void)error; (void)client; (void)userdata;
    assert(result == RC_OK);
    ++completed;
}
static void Put32(uint8_t *b, uint32_t v)
{
    for (unsigned i = 0; i < 4; ++i) b[i] = (uint8_t)(v >> (8*i));
}
static void TestIsolation(uint32_t invalid)
{
    CtrRaMemory map;
    uint8_t direct[4] = {0}, pointer[4], live[4] = {1};
    CtrRaRuleStatus rule;
    CtrRaMemory_Init(&map);
    Put32(pointer, 0x0200010c);
    assert(CtrRaMemory_Add(&map, 0x02000010, direct, 4));
    assert(CtrRaMemory_Add(&map, 0x03000020, pointer, 4));
    assert(CtrRaMemory_Add(&map, 0x0200010c, live, 4));
    CtrRaPreview *p = CtrRaPreview_Create(&map, Transport, (void *)isolationSet, Trigger, NULL);
    assert(p);
    completed = triggered = 0;
    memset(triggerCounts, 0, sizeof(triggerCounts));
    CtrRaPreview_Login(p, "Fixture", "FakePassword", DoneIsolation, NULL);
    assert(CtrRaPreview_Load(p, fakeHash, DoneIsolation, NULL));
    for (unsigned i = 0; i < 30; ++i) CtrRaPreview_Frame(p);
    assert(completed == 2 && triggered == 0);
    direct[0] = 7; Put32(pointer, invalid);
    for (unsigned i = 0; i < 4; ++i) CtrRaPreview_Frame(p);
    assert(triggered == (1u << 1) && triggerCounts[1] == 1);
    assert(CtrRaPreview_Denied(p, NULL, 0, NULL) > 0);
    assert(CtrRaPreview_RuleStatus(p, 1, &rule) && rule.verified && !rule.accountUnlocked);
    assert(CtrRaPreview_RuleStatus(p, 2, &rule) && !rule.verified && !rule.accountUnlocked);
    /* Recovery with the rule's condition already true is not a transition
     * from verified history and must remain quiet. */
    Put32(pointer, 0x0200010c); live[0] = 0;
    for (unsigned i = 0; i < 4; ++i) CtrRaPreview_Frame(p);
    assert(triggerCounts[2] == 0);
    /* Once the recovered rule has a fresh clean baseline it may trigger. */
    live[0] = 1; CtrRaPreview_Frame(p);
    live[0] = 0; CtrRaPreview_Frame(p);
    assert(triggered == ((1u << 1) | (1u << 2)));
    assert(triggerCounts[1] == 1 && triggerCounts[2] == 1);
    assert(CtrRaPreview_RuleStatus(p, 2, &rule) && rule.verified && !rule.accountUnlocked);
    for (unsigned i = 0; i < 8; ++i) CtrRaPreview_Frame(p);
    assert(triggerCounts[1] == 1 && triggerCounts[2] == 1);
    CtrRaPreview_Destroy(p);
}

static const char pageSet[] =
    "{\"Success\":true,\"GameId\":999999,\"Title\":\"Fixture\",\"ConsoleId\":5,"
    "\"ImageIconUrl\":\"https://example.invalid/icon.png\","
    "\"RichPresenceGameId\":999999,\"RichPresencePatch\":\"\",\"Sets\":[{"
    "\"AchievementSetId\":111,\"GameId\":999999,\"Title\":null,\"Type\":\"core\","
    "\"ImageIconUrl\":\"https://example.invalid/icon.png\",\"Achievements\":["
    "{\"ID\":1,\"Title\":\"Cross-page fixture\",\"Description\":\"Test\",\"Flags\":3,\"Points\":1,"
    "\"MemAddr\":\"0xX0080fe=67305985\",\"Author\":\"Fixture\",\"BadgeName\":\"00001\",\"Created\":1,\"Modified\":1},"
    "{\"ID\":2,\"Title\":\"Unaligned fixture\",\"Description\":\"Test\",\"Flags\":3,\"Points\":1,"
    "\"MemAddr\":\"0xX008201=67305985\",\"Author\":\"Fixture\",\"BadgeName\":\"00001\",\"Created\":1,\"Modified\":1}],"
    "\"Leaderboards\":[]}]}";

static void PageMap(CtrRaMemory *map, uint8_t *first, uint8_t *next, uint8_t *direct, bool gap)
{
    CtrRaMemory_Init(map);
    assert(CtrRaMemory_Add(map, 0x020000f0, first, 16));
    assert(CtrRaMemory_Add(map, gap ? 0x02000101 : 0x02000100, next, 4));
    /* The second cross-page span forces a complex page; the direct
     * unaligned read stays in a single approved region. */
    assert(CtrRaMemory_Add(map, 0x02000180, next, 4));
    assert(CtrRaMemory_Add(map, 0x02000200, direct, 8));
}

static void TestPageIndex(void)
{
    CtrRaMemory map;
    uint8_t first[16] = {0}, next[4] = {0}, direct[8] = {0}, relocated[8] = {0};
    PageMap(&map, first, next, direct, false);
    completed = triggered = 0;
    memset(triggerCounts, 0, sizeof(triggerCounts));
    CtrRaPreview *p = CtrRaPreview_Create(&map, Transport, (void *)pageSet, Trigger, NULL);
    assert(p);
    CtrRaPreview_Login(p, "Fixture", "FakePassword", DoneIsolation, NULL);
    assert(CtrRaPreview_Load(p, fakeHash, DoneIsolation, NULL));
    for (unsigned i=0;i<5;++i) CtrRaPreview_Frame(p);
    assert(completed==2 && !triggered);
    first[14]=1;first[15]=2;next[0]=3;next[1]=4;
    PageMap(&map, first, next, relocated, true);
    Put32(relocated+1,67305985);
    CtrRaPreview_Frame(p);
    assert(triggerCounts[1]==0 && triggerCounts[2]==1);
    assert(CtrRaPreview_Denied(p,NULL,0,NULL)>0);
    /* A newly readable cross-page value is not a valid trigger history. */
    PageMap(&map, first, next, relocated, false);
    for (unsigned i=0;i<3;++i) CtrRaPreview_Frame(p);
    assert(triggerCounts[1]==0);
    first[14]=0; CtrRaPreview_Frame(p);
    first[14]=1; CtrRaPreview_Frame(p);
    assert(triggerCounts[1]==1 && triggerCounts[2]==1);
    CtrRaPreview_Destroy(p);
}

int main(void)
{
    uint8_t direct[4] = {0}, live[4] = {0}, pointer[4] = {0};
    CtrRaMemory map;
    CtrRaMemory_Init(&map);
    assert(CtrRaMemory_Add(&map, 0x02000010, direct, 4));
    assert(CtrRaMemory_Add(&map, 0x03000020, pointer, 4));
    assert(CtrRaMemory_Add(&map, 0x0200010c, live, 4));
    assert(CtrRaMemory_GuestPointer(0x02000100, 4, 0x1000, 0x100c, 128, pointer));
    CtrRaPreview *preview = CtrRaPreview_Create(&map, Transport, NULL, Trigger, NULL);
    assert(preview);
    assert(!CtrRaPreview_Load(preview, "invalid", Done, NULL));
    CtrRaPreview_Login(preview, "Fixture", "FakePassword", Done, NULL);
    assert(loginCalls == 1 && completed == 1);
    assert(CtrRaPreview_Load(preview, fakeHash, Done, NULL));
    assert(setCalls == 1);
    for (unsigned i = 0; i < 3; ++i) CtrRaPreview_Frame(preview);
    assert(completed == 2);
    CtrRaDeniedRead denied[8];
    assert(CtrRaPreview_Denied(preview, denied, 8, NULL) >= 1);
    assert(triggered == 0);
    direct[0] = 7;
    live[0] = 9;
    map.valid = false;
    CtrRaPreview_Frame(preview);
    assert(triggered == 0);
    map.valid = true;
    for (unsigned i = 0; i < 3; ++i) CtrRaPreview_Frame(preview);
    assert(triggered == 0); /* transition happened during an invalid frame */
    direct[0] = 0; live[0] = 0;
    CtrRaPreview_Frame(preview);
    direct[0] = 7; live[0] = 9;
    for (unsigned i = 0; i < 3; ++i) CtrRaPreview_Frame(preview);
    assert(triggered == ((1u << 1) | (1u << 2)));
    assert(!unexpected);
    CtrRaPreview_Destroy(preview);
    completed = 0;
    preview = CtrRaPreview_Create(&map, Transport, NULL, Trigger, NULL);
    assert(preview);
    CtrRaPreview_LoginToken(preview, "Fixture", "FakeToken", Done, NULL);
    assert(loginCalls == 2 && completed == 1);
    CtrRaPreview_Destroy(preview);
    TestIsolation(0x02001000); /* inside GBA RAM but not a reviewed span */
    TestPageIndex();
    TestIsolation(0x50000000); /* outside the RA client max valid address */
    assert(!unexpected);
    puts("Actual rcheevos preview, per-rule invalid-read isolation and no award/session submission passed");
    return 0;
}


