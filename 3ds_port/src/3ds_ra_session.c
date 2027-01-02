#include "3ds_ra_session.h"
#include "rc_error.h"
#include "rc_api_user.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

struct CtrRaSession {
    CtrRaAsync *network;
    CtrRaPreview *preview;
    const CtrRaMemory *map;
    CtrRaStatus status;
    char hash[33];
    char notice[120];
    uint64_t now, nextRetry, noticeUntil;
    unsigned retries;
    uint8_t accountPending, accountChecks;
    bool shouldLoad, haveFrame, haveGame;
    CtrRaGameContext game;
    CtrRaLocalApprentice apprentice;
    uint8_t apprenticeAvailable, apprenticeOfficialUnlocked[2];
    int error;
};

static void AccountResponse(CtrRaSession *s, const rc_api_server_response_t *server,
                            uint8_t mode)
{
    if (!s || s->status == CTR_RA_STOPPING || !s->accountPending) return;
    if (server && server->http_status_code == 200) {
        rc_api_fetch_user_unlocks_response_t response;
        if (rc_api_process_fetch_user_unlocks_server_response(&response,server) == RC_OK &&
            response.response.succeeded && response.num_achievement_ids <= 512) {
            bool valid = true;
            for (uint32_t i = 0; i < response.num_achievement_ids; ++i)
                if (!response.achievement_ids[i]) valid = false;
            if (valid) {
                s->accountChecks |= mode;
                for (uint32_t i = 0; i < response.num_achievement_ids; ++i) {
                    uint32_t id = response.achievement_ids[i];
                    CtrRaPreview_MarkEarned(s->preview,id,mode);
                    if (id == 537238 || id == 537239)
                        s->apprenticeOfficialUnlocked[id - 537238] |= mode;
                }
            }
        }
        rc_api_destroy_fetch_user_unlocks_response(&response);
    }
    if (--s->accountPending == 0) {
        s->status = CTR_RA_VIEWING;
        CtrRaPreview_PauseEvaluation(s->preview,false);
    }
}
static void RC_CCONV SoftResponse(const rc_api_server_response_t *response, void *data)
{
    AccountResponse(data,response,RC_CLIENT_ACHIEVEMENT_UNLOCKED_SOFTCORE);
}
static void RC_CCONV HardResponse(const rc_api_server_response_t *response, void *data)
{
    AccountResponse(data,response,RC_CLIENT_ACHIEVEMENT_UNLOCKED_HARDCORE);
}
static void FetchAccountHistory(CtrRaSession *s, rc_client_t *client)
{
    const rc_client_game_t *game = rc_client_get_game_info(client);
    const rc_client_user_t *user = rc_client_get_user_info(client);
    s->accountChecks = 0;
    s->accountPending = 2;
    CtrRaPreview_PauseEvaluation(s->preview,true);
    for (unsigned hard = 0; hard < 2; ++hard) {
        rc_client_server_callback_t callback = hard ? HardResponse : SoftResponse;
        if (!game || !game->id || !user || !user->username || !user->token) {
            callback(NULL,s);
            continue;
        }
        rc_api_request_t request = {0};
        rc_api_fetch_user_unlocks_request_t params = {
            .username = user->username, .api_token = user->token,
            .game_id = game->id, .hardcore = hard
        };
        if (rc_api_init_fetch_user_unlocks_request(&request,&params) == RC_OK) {
            CtrRaAsync_Request(&request,callback,s,s->network);
            /* The queue owns a private copy; wipe this transient form. */
            if (request.post_data) CtrRa_Wipe((void *)request.post_data,strlen(request.post_data));
        } else {
            callback(NULL,s);
        }
        rc_api_destroy_request(&request);
    }
}

static void RC_CCONV Loaded(int result, const char *message, rc_client_t *client, void *userdata)
{
    CtrRaSession *s = userdata;
    (void)message; (void)client; /* do not show arbitrary server error text */
    if (s->status == CTR_RA_STOPPING) return;
    s->error = result;
    if (result == RC_OK) {
        s->status = CTR_RA_LOADING;
        s->retries = 0;
        /* Spectator mode does not start a game session, so earned history
         * must come separately from the dedicated read-only endpoint. */
        s->apprenticeAvailable = 0;
        for (unsigned i = 0; i < 2; ++i) {
            const rc_client_achievement_t *a =
                rc_client_get_achievement_info(client, 537238 + i);
            s->apprenticeOfficialUnlocked[i] = 0;
            if (a) s->apprenticeAvailable |= (uint8_t)(1u << i);
        }
        FetchAccountHistory(s,client);
    } else if (result == RC_NO_RESPONSE && s->retries < 3) {
        s->status = CTR_RA_RECONNECT;
        s->nextRetry = s->now + (UINT64_C(2000) << s->retries++);
    } else {
        s->status = CTR_RA_ERROR;
    }
}

static void RC_CCONV LoggedIn(int result, const char *message, rc_client_t *client, void *userdata)
{
    CtrRaSession *s = userdata;
    (void)message; (void)client;
    if (s->status == CTR_RA_STOPPING) return;
    s->error = result;
    if (result == RC_OK) {
        s->status = CTR_RA_LOADING;
        s->shouldLoad = true;
    } else {
        /* Never automatically retry a password or preserve it on failure. */
        s->status = CTR_RA_ERROR;
    }
}

static void Trigger(uint32_t id, const char *title, void *userdata)
{
    CtrRaSession *s = userdata;
    (void)id;
    if (s->status != CTR_RA_VIEWING) return;
    snprintf(s->notice, sizeof(s->notice), "Preview: %.106s", title);
    s->noticeUntil = s->now + 4000;
}

CtrRaSession *CtrRaSession_Create(const CtrRaMemory *map, const char *hash,
                                  CtrRaHttp http, void *httpData)
{
    CtrRaSession *s;
    if (!map || !hash || strlen(hash) != 32 ||
        strspn(hash, "0123456789abcdefABCDEF") != 32) return NULL;
    s = calloc(1, sizeof(*s));
    if (!s) return NULL;
    s->network = CtrRaAsync_Create(http, httpData);
    s->preview = CtrRaPreview_Create(map, CtrRaAsync_Request, s->network, Trigger, s);
    if (!s->network || !s->preview) {
        CtrRaPreview_Destroy(s->preview);
        CtrRaAsync_Destroy(s->network);
        free(s);
        return NULL;
    }
    s->map = map;
    memcpy(s->hash, hash, sizeof(s->hash));
    s->status = CTR_RA_SIGN_IN;
    return s;
}

bool CtrRaSession_Login(CtrRaSession *s, const char *username, const char *secret, bool token)
{
    if (!s || (s->status != CTR_RA_SIGN_IN && s->status != CTR_RA_ERROR) ||
        CtrRaPreview_User(s->preview) || CtrRaAsync_Busy(s->network) ||
        !username || !secret || !*username || !*secret ||
        strnlen(username, 65) > 64 || strnlen(secret, 257) > 256) return false;
    s->status = CTR_RA_LOADING;
    s->error = RC_OK;
    if (token) CtrRaPreview_LoginToken(s->preview, username, secret, LoggedIn, s);
    else CtrRaPreview_Login(s->preview, username, secret, LoggedIn, s);
    return true;
}

static void ResetContinuity(CtrRaSession *s)
{
    CtrRaPreview_Discontinuity(s->preview);
    CtrRaMemory_LocalApprenticeFrame(NULL, &s->apprentice);
    s->notice[0] = 0;
    s->noticeUntil = 0;
}

void CtrRaSession_GameReset(CtrRaSession *s)
{
    if (!s || s->status == CTR_RA_STOPPING) return;
    CtrRaPreview_ResetProgress(s->preview);
    memset(&s->apprentice, 0, sizeof(s->apprentice));
    s->notice[0] = 0;
    s->noticeUntil = 0;
    CtrRa_Wipe(&s->game, sizeof(s->game));
    s->haveGame = false;
}

void CtrRaSession_ObserveGame(CtrRaSession *s, const CtrRaGameContext *context)
{
    if (!s || !context || !s->map->valid || !s->map->count ||
        s->status == CTR_RA_STOPPING) return;
    if (s->haveGame) {
        if (memcmp(s->game.trainer, context->trainer, sizeof(context->trainer)))
            CtrRaSession_GameReset(s);
        else if (memcmp(s->game.save1, context->save1, sizeof(context->save1)) ||
                 memcmp(s->game.save2, context->save2, sizeof(context->save2)) ||
                 memcmp(s->game.storage, context->storage, sizeof(context->storage)))
            /* A normal relocation is not necessarily a different game.
             * Keep confirmed local candidates, discard incomplete history. */
            ResetContinuity(s);
    }
    s->game = *context;
    s->haveGame = true;
}

void CtrRaSession_Frame(CtrRaSession *s, uint64_t nowMs)
{
    if (!s || s->status == CTR_RA_STOPPING) return;
    /* A suspended app may receive no intervening frame callbacks. Do not
     * carry delta/edge/hit history over sleep, applet transitions or a
     * backwards clock adjustment. Rebaseline rather than infer a win. */
    if (s->haveFrame && (nowMs < s->now || nowMs - s->now > 1000)) {
        ResetContinuity(s);
        if (nowMs < s->now && s->status == CTR_RA_RECONNECT) {
            uint64_t remaining = s->nextRetry > s->now ? s->nextRetry - s->now : 0;
            s->nextRetry = nowMs + remaining;
        }
    }
    s->now = nowMs;
    s->haveFrame = true;
    CtrRaAsync_Pump(s->network);
    if (s->status == CTR_RA_RECONNECT && nowMs >= s->nextRetry) {
        s->status = CTR_RA_LOADING;
        s->shouldLoad = true;
    }
    if (s->status == CTR_RA_LOADING && s->shouldLoad && s->map->valid && s->map->count) {
        s->shouldLoad = false;
        if (!CtrRaPreview_Load(s->preview, s->hash, Loaded, s)) {
            s->status = CTR_RA_ERROR;
            s->error = RC_INVALID_STATE;
        }
    }
    /* No evaluation while the set is invalid or the map is unavailable.
     * Loading completion can require an actual game-thread frame. */
    if (s->status == CTR_RA_LOADING || s->status == CTR_RA_VIEWING)
        CtrRaPreview_Frame(s->preview);
    /* Independently labeled LOCAL diagnostics only. The official preview
     * notices remain guarded; nothing here touches rc_client award state
     * or the transport. A denied unrelated official read cannot affect a
     * fully bounded local semantic check. */
    if (s->status == CTR_RA_VIEWING) {
        uint8_t local = CtrRaMemory_LocalApprenticeFrame(s->map, &s->apprentice);
        local &= s->apprenticeAvailable;
        for (unsigned i = 0; i < 2; ++i)
            if (s->apprenticeOfficialUnlocked[i])
                local &= (uint8_t)~(1u << i);
        if (local) {
            const char *label = local & CTR_RA_LOCAL_APPRENTICE_DEFEATED
                ? "Defeated own Apprentice" : "Partnered with own Apprentice";
            snprintf(s->notice, sizeof(s->notice),
                     "Local only: %s (no RA credit)", label);
            s->noticeUntil = s->now + 4000;
        }
    } else {
        CtrRaMemory_LocalApprenticeFrame(NULL, &s->apprentice);
    }
    if (s->noticeUntil && nowMs >= s->noticeUntil) {
        s->notice[0] = 0;
        s->noticeUntil = 0;
    }
}

bool CtrRaSession_Retry(CtrRaSession *s)
{
    if (!s || (s->status != CTR_RA_ERROR && s->status != CTR_RA_RECONNECT) ||
        !CtrRaPreview_User(s->preview) || CtrRaAsync_Busy(s->network)) return false;
    s->retries = 0;
    s->status = CTR_RA_LOADING;
    s->shouldLoad = true;
    return true;
}

CtrRaStatus CtrRaSession_Status(const CtrRaSession *s)
{
    return s ? s->status : CTR_RA_OFF;
}

const char *CtrRaSession_StatusText(const CtrRaSession *s)
{
    if (!s) return "Preview off";
    switch (s->status) {
    case CTR_RA_SIGN_IN: return "Sign in to read-only preview";
    case CTR_RA_LOADING:
        if (s->accountPending) return "Checking prior earned achievements";
        return s->map->valid ? "Connecting / loading set" : "Waiting for game memory";
    case CTR_RA_VIEWING:
        if (!s->map->valid) return "Preview paused - memory unavailable";
        return s->accountChecks == RC_CLIENT_ACHIEVEMENT_UNLOCKED_BOTH
            ? "Preview only - no points earned" : "Preview only - earned status unknown";
    case CTR_RA_RECONNECT: return "Offline - retrying set";
    case CTR_RA_STOPPING: return "Signing out";
    case CTR_RA_ERROR:
        if (s->error == RC_INVALID_CREDENTIALS || s->error == RC_EXPIRED_TOKEN)
            return "Sign-in rejected";
        if (s->error == RC_NO_RESPONSE) return "Offline - retry manually";
        return "Preview unavailable";
    default: return "Preview off";
    }
}

size_t CtrRaSession_Rows(CtrRaSession *s, size_t offset, CtrRaRow *rows, size_t count)
{
    rc_client_achievement_list_t *list;
    size_t total = 0, written = 0;
    if (!s || s->status != CTR_RA_VIEWING) return 0;
    list = CtrRaPreview_List(s->preview);
    if (!list) return 0;
    for (uint32_t b = 0; b < list->num_buckets; ++b) {
        const rc_client_achievement_bucket_t *bucket = &list->buckets[b];
        for (uint32_t i = 0; i < bucket->num_achievements; ++i, ++total) {
            const rc_client_achievement_t *a = bucket->achievements[i];
            if (total < offset || !rows || written == count) continue;
            CtrRaRow *row = &rows[written++];
            memset(row, 0, sizeof(*row));
            row->id = a->id; row->points = a->points;
            CtrRaRuleStatus verified;
            bool accountKnown = CtrRaPreview_RuleStatus(s->preview, a->id, &verified);
            row->unlocked = accountKnown ? verified.accountUnlocked : 0;
            row->unsupported = !accountKnown || (!row->unlocked && !verified.available);
            snprintf(row->title, sizeof(row->title), "%s", a->title ? a->title : "");
            if (accountKnown) {
                if (row->unlocked) snprintf(row->progress, sizeof(row->progress), "Earned");
                else if (verified.verified) snprintf(row->progress, sizeof(row->progress), "Preview met");
                else if (verified.progress[0]) snprintf(row->progress, sizeof(row->progress), "%s", verified.progress);
                else if (s->accountChecks != RC_CLIENT_ACHIEVEMENT_UNLOCKED_BOTH)
                    snprintf(row->progress, sizeof(row->progress), "Account unknown");
            }
            if (a->id == 537238 || a->id == 537239) {
                unsigned localMask = a->id == 537238
                    ? CTR_RA_LOCAL_APPRENTICE_DEFEATED
                    : CTR_RA_LOCAL_APPRENTICE_PARTNERED;
                /* Official candidate remains blocked. An actual history
                 * response can independently identify prior earned credit. */
                row->unlocked = s->apprenticeOfficialUnlocked[a->id - 537238];
                row->unsupported = !row->unlocked;
                if (row->unlocked) {
                    snprintf(row->progress,sizeof(row->progress),"Earned");
                } else {
                    snprintf(row->title, sizeof(row->title), "[Local] %.86s",
                             a->title ? a->title : "");
                    snprintf(row->progress, sizeof(row->progress), "%s",
                             (s->apprentice.seen & localMask)
                             ? "Local met; no credit" : "No RA credit");
                }
            }
        }
    }
    rc_client_destroy_achievement_list(list);
    return total;
}

const char *CtrRaSession_Notice(const CtrRaSession *s)
{
    return s && s->notice[0] ? s->notice : NULL;
}
size_t CtrRaSession_Denied(const CtrRaSession *s, CtrRaDeniedRead *out, size_t capacity, bool *overflow)
{
    return CtrRaPreview_Denied(s ? s->preview : NULL, out, capacity, overflow);
}

bool CtrRaSession_Close(CtrRaSession *s)
{
    if (!s) return true;
    s->status = CTR_RA_STOPPING;
    if (!CtrRaAsync_Destroy(s->network)) return false;
    CtrRaPreview_Destroy(s->preview);
    CtrRa_Wipe(s, sizeof(*s));
    free(s);
    return true;
}

bool CtrRaSession_Credentials(CtrRaSession *s, char *user, size_t userSize, char *token, size_t tokenSize)
{
    const rc_client_user_t *account = s ? CtrRaPreview_User(s->preview) : NULL;
    if (user && userSize) CtrRa_Wipe(user, userSize);
    if (token && tokenSize) CtrRa_Wipe(token, tokenSize);
    if (!account || !account->username || !account->token || !user || !token ||
        strlen(account->username) >= userSize || strlen(account->token) >= tokenSize)
        return false;
    memcpy(user, account->username, strlen(account->username) + 1);
    memcpy(token, account->token, strlen(account->token) + 1);
    return true;
}


