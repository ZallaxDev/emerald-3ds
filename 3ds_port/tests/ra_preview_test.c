/* Local synthetic definitions only; no account/network/real achievements. */
#include "3ds_ra_preview.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static unsigned loginCalls, setCalls, completed, triggered, unexpected;
static const char fakeHash[] = "0123456789abcdef0123456789abcdef";
static const char fakeSet[] =
    "{\"Success\":true,\"GameId\":999999,\"Title\":\"Fixture\",\"ConsoleId\":5,"
    "\"ImageIconUrl\":\"https://example.invalid/icon.png\","
    "\"RichPresenceGameId\":999999,\"RichPresencePatch\":\"\",\"Sets\":[{"
    "\"AchievementSetId\":111,\"GameId\":999999,\"Title\":null,\"Type\":\"core\","
    "\"ImageIconUrl\":\"https://example.invalid/icon.png\",\"Achievements\":["
    "{\"ID\":1,\"Title\":\"Direct fixture\",\"Description\":\"Test\",\"Flags\":3,\"Points\":1,"
    "\"MemAddr\":\"0xH008010=7\",\"Author\":\"Fixture\",\"BadgeName\":\"00001\",\"Created\":1,\"Modified\":1},"
    "{\"ID\":2,\"Title\":\"Pointer fixture\",\"Description\":\"Test\",\"Flags\":3,\"Points\":1,"
    "\"MemAddr\":\"I:0xX000020-33521664_0xH000000=9\",\"Author\":\"Fixture\",\"BadgeName\":\"00002\",\"Created\":1,\"Modified\":1},"
    "{\"ID\":3,\"Title\":\"Unknown fixture\",\"Description\":\"Test\",\"Flags\":3,\"Points\":1,"
    "\"MemAddr\":\"0xH048000=0\",\"Author\":\"Fixture\",\"BadgeName\":\"00003\",\"Created\":1,\"Modified\":1}],"
    "\"Leaderboards\":[]}]}";

static void Transport(const rc_api_request_t *req, rc_client_server_callback_t done, void *cbData, void *data)
{
    const char *body = NULL;
    (void)data;
    assert(!strcmp(req->url, "https://retroachievements.org/dorequest.php"));
    if (!strncmp(req->post_data, "r=login2&", 9)) {
        ++loginCalls;
        body = "{\"Success\":true,\"User\":\"Fixture\",\"Token\":\"FakeToken\",\"Score\":0,\"Messages\":0}";
    } else if (!strncmp(req->post_data, "r=achievementsets&", 18)) {
        ++setCalls;
        assert(strstr(req->post_data, fakeHash) != NULL);
        body = fakeSet;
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
    assert(setCalls == 1 && completed == 2);
    for (unsigned i = 0; i < 3; ++i) CtrRaPreview_Frame(preview);
    assert(triggered == 0);
    direct[0] = 7;
    live[0] = 9;
    map.valid = false;
    CtrRaPreview_Frame(preview);
    assert(triggered == 0);
    map.valid = true;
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
    puts("Real rcheevos preview evaluated direct and dynamic pointer conditions; no awards/session submitted");
    return 0;
}
