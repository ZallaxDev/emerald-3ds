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
};

static uint32_t RC_CCONV Read(uint32_t address, uint8_t *buffer, uint32_t size, rc_client_t *client)
{
    const CtrRaPreview *preview = rc_client_get_userdata(client);
    return CtrRaMemory_Read(preview->map, address, buffer, size);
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
    const CtrRaPreview *preview = rc_client_get_userdata(client);
    if (preview->event && event->type == RC_CLIENT_EVENT_ACHIEVEMENT_TRIGGERED &&
        event->achievement)
        preview->event(event->achievement->id, event->achievement->title, preview->userdata);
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
    if (preview->map->valid && preview->map->count)
        rc_client_do_frame(preview->client);
    else
        rc_client_idle(preview->client);
}
