#ifndef CTR_RA_ASYNC_H
#define CTR_RA_ASYNC_H
/* The game thread owns the client and queue; the worker owns only a copied
 * HTTP request and its response. Never invoke rcheevos from the worker. */
#include "3ds_ra_preview.h"
#define CTR_RA_POST_MAX 8192u
#define CTR_RA_RESPONSE_MAX (4u * 1024u * 1024u)
#define CTR_RA_QUEUE_MAX 8u
#define CTR_RA_URL "https://retroachievements.org/dorequest.php"
#define CTR_RA_USER_AGENT "Emerald3DS/0.1.0-preview.1 (Nintendo 3DS) rcheevos/12.5.0"
typedef struct CtrRaAsync CtrRaAsync;
/* Return a malloc-owned response or NULL. No credential logging. A negative
 * result is a client error; retryable failures use the rc_api constant. */
typedef int (*CtrRaHttp)(const char *post, char **body, size_t *size,
                         const bool *cancel, void *userdata);
CtrRaAsync *CtrRaAsync_Create(CtrRaHttp http, void *userdata);
void CtrRaAsync_Request(const rc_api_request_t *request,
    rc_client_server_callback_t callback, void *callbackData, void *transportData);
void CtrRaAsync_Pump(CtrRaAsync *queue);
bool CtrRaAsync_Busy(const CtrRaAsync *queue);
/* Stops accepting requests and drains callbacks on the game thread. If the
 * worker has not stopped yet, retain the queue and client and pump again. */
void CtrRaAsync_Cancel(CtrRaAsync *queue);
bool CtrRaAsync_Destroy(CtrRaAsync *queue);
bool CtrRaAsync_Cancelled(const bool *cancel);
void CtrRa_Wipe(void *memory, size_t length);
#endif
