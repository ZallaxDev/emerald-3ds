#ifndef CTR_RA_SESSION_H
#define CTR_RA_SESSION_H
#include "3ds_ra_async.h"

#include "3ds_ra_ui_types.h"
typedef struct CtrRaSession CtrRaSession;
/* Reviewed scalar identity and guest pointers only. This is transient game
 * state, not an account identity; it is never persisted or logged. */
typedef struct {
    uint8_t trainer[4], save1[4], save2[4], storage[4];
} CtrRaGameContext;

/* Explicit user opt-in only. All callbacks and access are on the game thread.
 * No credentials are written to the SD card. The username/password or token
 * are consumed before returning, and may then be wiped by the caller. */
CtrRaSession *CtrRaSession_Create(const CtrRaMemory *map, const char *hash,
                                  CtrRaHttp http, void *httpData);
bool CtrRaSession_Login(CtrRaSession *session, const char *username, const char *secret, bool token);
/* Call only after building a valid, fully reviewed gameplay map. */
void CtrRaSession_ObserveGame(CtrRaSession *session, const CtrRaGameContext *context);
/* Explicit soft reset/new game boundary; preserve authenticated session,
 * fetched definitions and account metadata, but not local gameplay history. */
void CtrRaSession_GameReset(CtrRaSession *session);
void CtrRaSession_Frame(CtrRaSession *session, uint64_t nowMs);
bool CtrRaSession_Retry(CtrRaSession *session);
/* Copy returned account token for an explicit encrypted-vault operation. */
bool CtrRaSession_Credentials(CtrRaSession *session, char *user, size_t userSize, char *token, size_t tokenSize);
CtrRaStatus CtrRaSession_Status(const CtrRaSession *session);
const char *CtrRaSession_StatusText(const CtrRaSession *session);
size_t CtrRaSession_Rows(CtrRaSession *session, size_t offset, CtrRaRow *rows, size_t count);
const char *CtrRaSession_Notice(const CtrRaSession *session);
size_t CtrRaSession_Denied(const CtrRaSession *session, CtrRaDeniedRead *out,
                           size_t capacity, bool *overflow);
/* Logout/disable and wait non-blockingly for outstanding work to drain.
 * After success the pointer is invalid. Repeat until true. */
bool CtrRaSession_Close(CtrRaSession *session);
#endif

