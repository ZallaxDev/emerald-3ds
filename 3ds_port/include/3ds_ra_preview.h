#ifndef CTR_RA_PREVIEW_H
#define CTR_RA_PREVIEW_H
/* Experimental read-only rc_client integration. Not part of the shipped
 * game until real achievement compatibility, transport and UX are tested. */
#include "3ds_ra_memory.h"
#include "rc_client.h"

typedef struct CtrRaPreview CtrRaPreview;
/* A synchronous transport is sufficient for mock tests. An eventual device
 * transport must marshal completion onto the game thread, keep request data
 * private, and cancel/drain before Destroy. It must validate TLS. */
typedef void (*CtrRaTransport)(const rc_api_request_t *request,
    rc_client_server_callback_t callback, void *callbackData, void *transportData);
typedef void (*CtrRaPreviewEvent)(uint32_t id, const char *title, void *userdata);

CtrRaPreview *CtrRaPreview_Create(const CtrRaMemory *map, CtrRaTransport transport,
                                 void *transportData, CtrRaPreviewEvent event, void *userdata);
void CtrRaPreview_Destroy(CtrRaPreview *preview);
void CtrRaPreview_Login(CtrRaPreview *preview, const char *username, const char *password,
                       rc_client_callback_t completed, void *userdata);
void CtrRaPreview_LoginToken(CtrRaPreview *preview, const char *username, const char *token,
                            rc_client_callback_t completed, void *userdata);
bool CtrRaPreview_Load(CtrRaPreview *preview, const char *hash,
                       rc_client_callback_t completed, void *userdata);
/* Invalidate unobserved gameplay history before the next readable frame.
 * Already verified preview candidates and account state remain unchanged. */
void CtrRaPreview_Discontinuity(CtrRaPreview *preview);
void CtrRaPreview_Frame(CtrRaPreview *preview);
const rc_client_user_t *CtrRaPreview_User(const CtrRaPreview *preview);
rc_client_achievement_list_t *CtrRaPreview_List(CtrRaPreview *preview);
/* Fetched account state is separate from independently verified preview
 * candidates. No unvalidated rc_client candidate changes this snapshot. */
typedef struct {
    uint8_t accountUnlocked;
    bool available, verified;
    char progress[24];
} CtrRaRuleStatus;
bool CtrRaPreview_RuleStatus(CtrRaPreview *preview, uint32_t id, CtrRaRuleStatus *out);
/* Unique denied read locations (address/size only; no save data). Report
 * these during replay alongside the unsupported achievement list. */
typedef struct { uint32_t address, size; } CtrRaDeniedRead;
size_t CtrRaPreview_Denied(const CtrRaPreview *preview, CtrRaDeniedRead *out,
                           size_t capacity, bool *overflow);

#endif

