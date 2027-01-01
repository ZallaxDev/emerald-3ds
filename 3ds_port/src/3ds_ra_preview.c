#include "3ds_ra_preview.h"
#include <stdlib.h>
#include <string.h>

struct CtrRaPreview {
    rc_client_t *client;
    const CtrRaMemory *map;
    CtrRaTransport transport;
    void *transportData;
    CtrRaPreviewEvent event;
    void *userdata;
    CtrRaDeniedRead denied[128];
    size_t numDenied;
    bool deniedOverflow;
    bool frameDenied;
    struct { uint32_t id; const char *title; } frameEvents[32];
    size_t frameEventCount;
};

static uint32_t RC_CCONV Read(uint32_t address, uint8_t *buffer, uint32_t size, rc_client_t *client)
{
    CtrRaPreview *preview = rc_client_get_userdata(client);
    uint32_t read = CtrRaMemory_Read(preview->map, address, buffer, size);
    if (read != size) {
        preview->frameDenied = true;
        for (size_t i = 0; i < preview->numDenied; ++i)
            if (preview->denied[i].address == address && preview->denied[i].size == size)
                return read;
        if (preview->numDenied == sizeof(preview->denied) / sizeof(preview->denied[0]))
            preview->deniedOverflow = true;
        else
            preview->denied[preview->numDenied++] = (CtrRaDeniedRead){address, size};
    }
    return read;
}

static bool Allowed(const rc_api_request_t *request)
{
    /* Defense in depth: this stage cannot submit awards, scores, or even
     * start a session. Only credential exchange and definition retrieval.
     * No generic URLs, redirects or GET parameter fallbacks. */
    if (!request || !request->url || !request->post_data ||
        strcmp(request->url, "https://retroachievements.org/dorequest.php"))
        return false;
    return !strncmp(request->post_data, "r=login2&", 9) ||
           !strncmp(request->post_data, "r=achievementsets&", 18);
}

static void RC_CCONV Server(const rc_api_request_t *request, rc_client_server_callback_t callback,
                           void *callbackData, rc_client_t *client)
{
    const CtrRaPreview *preview = rc_client_get_userdata(client);
    if (Allowed(request)) {
        preview->transport(request, callback, callbackData, preview->transportData);
    } else {
        const rc_api_server_response_t denied = {"Preview request disallowed", sizeof("Preview request disallowed") - 1,
                                                RC_API_SERVER_RESPONSE_CLIENT_ERROR};
        callback(&denied, callbackData);
    }
}

static void RC_CCONV Event(const rc_client_event_t *event, rc_client_t *client)
{
    CtrRaPreview *preview = rc_client_get_userdata(client);
    if (event->type == RC_CLIENT_EVENT_ACHIEVEMENT_TRIGGERED && event->achievement &&
        preview->frameEventCount < sizeof(preview->frameEvents) / sizeof(preview->frameEvents[0])) {
        size_t n = preview->frameEventCount++;
        preview->frameEvents[n].id = event->achievement->id;
        preview->frameEvents[n].title = event->achievement->title;
    }
}

CtrRaPreview *CtrRaPreview_Create(const CtrRaMemory *map, CtrRaTransport transport,
                                 void *transportData, CtrRaPreviewEvent event, void *userdata)
{
    CtrRaPreview *preview;
    if (!map || !transport)
        return NULL;
    preview = calloc(1, sizeof(*preview));
    if (!preview)
        return NULL;
    preview->client = rc_client_create(Read, Server);
    if (!preview->client) {
        free(preview);
        return NULL;
    }
    /* RA defaults to hardcore: set casual immediately, never offer hardcore.
     * Spectator mode is locked when a game loads. The server whitelist is an
     * independent guard even if client configuration changes upstream. */
    rc_client_set_hardcore_enabled(preview->client, 0);
    rc_client_set_spectator_mode_enabled(preview->client, 1);
    preview->map = map;
    preview->transport = transport;
    preview->transportData = transportData;
    preview->event = event;
    preview->userdata = userdata;
    rc_client_set_userdata(preview->client, preview);
    rc_client_set_event_handler(preview->client, Event);
    rc_client_set_allow_background_memory_reads(preview->client, 0);
    return preview;
}

void CtrRaPreview_Destroy(CtrRaPreview *preview)
{
    if (preview) {
        rc_client_destroy(preview->client);
        free(preview);
    }
}

void CtrRaPreview_Login(CtrRaPreview *preview, const char *username, const char *password,
                       rc_client_callback_t completed, void *userdata)
{
    if (preview)
        rc_client_begin_login_with_password(preview->client, username, password, completed, userdata);
}

void CtrRaPreview_LoginToken(CtrRaPreview *preview, const char *username, const char *token,
                            rc_client_callback_t completed, void *userdata)
{
    if (preview)
        rc_client_begin_login_with_token(preview->client, username, token, completed, userdata);
}

bool CtrRaPreview_Load(CtrRaPreview *preview, const char *hash,
                       rc_client_callback_t completed, void *userdata)
{
    if (!preview || !preview->map->valid || !preview->map->count || !hash ||
        strlen(hash) != 32 || strspn(hash, "0123456789abcdefABCDEF") != 32)
        return false;
    rc_client_begin_load_game(preview->client, hash, completed, userdata);
    return true;
}

void CtrRaPreview_Frame(CtrRaPreview *preview)
{
    if (!preview)
        return;
    preview->frameDenied = false;
    preview->frameEventCount = 0;
    if (preview->map->valid && preview->map->count) {
        rc_client_do_frame(preview->client);
        /* A dynamic indirect operand can become unmapped after loading.
         * Never announce a preview candidate from an incomplete frame. */
        if (!preview->frameDenied && preview->event)
            for (size_t i = 0; i < preview->frameEventCount; ++i)
                if (CtrRaMemory_PreviewNoticeAllowed(preview->map, preview->frameEvents[i].id))
                    preview->event(preview->frameEvents[i].id, preview->frameEvents[i].title, preview->userdata);
    } else
        rc_client_idle(preview->client);
}

const rc_client_user_t *CtrRaPreview_User(const CtrRaPreview *preview)
{
    return preview ? rc_client_get_user_info(preview->client) : NULL;
}

rc_client_achievement_list_t *CtrRaPreview_List(CtrRaPreview *preview)
{
    return preview ? rc_client_create_achievement_list(preview->client,
        RC_CLIENT_ACHIEVEMENT_CATEGORY_CORE, RC_CLIENT_ACHIEVEMENT_LIST_GROUPING_PROGRESS) : NULL;
}

size_t CtrRaPreview_Denied(const CtrRaPreview *preview, CtrRaDeniedRead *out,
                           size_t capacity, bool *overflow)
{
    if (overflow) *overflow = preview && preview->deniedOverflow;
    if (!preview) return 0;
    if (out && capacity) {
        size_t n = preview->numDenied < capacity ? preview->numDenied : capacity;
        memcpy(out, preview->denied, n * sizeof(*out));
    }
    return preview->numDenied;
}
