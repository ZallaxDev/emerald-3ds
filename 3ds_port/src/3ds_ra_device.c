#include <3ds.h>
#include <string.h>
#include "3ds_ra_device.h"
#include "3ds_ra_game.h"
#include "3ds_ra_session.h"
#include "3ds_ra_http.h"
#include "3ds_platform.h"
#include "3ds_input.h"
#include "3ds_bottom.h"
#include "3ds_log.h"

#include CTR_RA_ROOT_HEADER

static CtrRaGameMemory sMemory;
static CtrRaSession *sSession;
static const CtrRaTls sTls = {sRaRootDer, sizeof(sRaRootDer)};
static bool sClosing, sRegistered;
static const char *sLocalError;
static size_t sReported;

static void Stop(void)
{
    sClosing = true;
    /* Normal gameplay polls non-blockingly. At process exit wait only a
     * bounded time. If HTTPC is stuck, keep its objects alive for OS cleanup. */
    const uint64_t until = osGetTime() + 2000;
    while (sSession) {
        if (CtrRaSession_Close(sSession)) { sSession = NULL; break; }
        if (osGetTime() >= until) break;
        svcSleepThread(10000000);
    }
}

bool CtrRaDevice_Available(void)
{
    return CtrRaGame_Hash() != NULL;
}

void CtrRaDevice_Frame(bool gameplay)
{
    if (!sSession) return;
    if (sClosing) {
        if (CtrRaSession_Close(sSession)) { sSession = NULL; sClosing = false; }
        return;
    }
    if (gameplay) CtrRaGame_Build(&sMemory);
    else sMemory.map.valid = false;
    CtrRaSession_Frame(sSession, osGetTime());
    CtrRaDeniedRead denied[128];
    bool overflow;
    size_t n = CtrRaSession_Denied(sSession, denied, 128, &overflow);
    /* An audit log contains only unknown guest addresses, never values,
     * credentials or server response data. */
    while (sReported < n && sReported < 128) {
        const CtrRaDeniedRead *r = &denied[sReported++];
        CtrLog_Write(CTR_LOG_GAME, "RA preview unmapped: %08lx size %lu",
                     (unsigned long)r->address, (unsigned long)r->size);
    }
    if (overflow && sReported == 128) {
        ++sReported;
        CtrLog_Write(CTR_LOG_GAME, "RA preview coverage report saturated");
    }
}

static bool Prompt(char *out, size_t size, const char *hint, bool password)
{
    SwkbdState keyboard;
    SwkbdButton button;
    swkbdInit(&keyboard, SWKBD_TYPE_NORMAL, 2, (int)size - 1);
    if (password) swkbdSetPasswordMode(&keyboard, SWKBD_PASSWORD_HIDE);
    swkbdSetHintText(&keyboard, hint);
    button = swkbdInputText(&keyboard, out, size);
    CtrRa_Wipe(&keyboard, sizeof(keyboard));
    CtrInput_Clear();
    CtrBottom_OnResume();
    return button == SWKBD_BUTTON_CONFIRM && *out;
}

void CtrRaDevice_Account(void)
{
    char user[65] = {0}, password[257] = {0};
    if (!CtrRaDevice_Available() || sClosing) return;
    sLocalError = NULL;
    if (sSession) {
        /* The action is labelled SIGN OUT when a session is present. */
        sClosing = true;
        if (CtrRaSession_Close(sSession)) { sSession = NULL; sClosing = false; }
        return;
    }
    /* A visible account action is the only opt-in. No auto login, passwords
     * or tokens written to disk, and never award to a real account. */
    if (!Prompt(user, sizeof(user), "RA preview username", false) ||
        !Prompt(password, sizeof(password), "RA password (not stored)", true)) goto done;
    CtrRaGame_Build(&sMemory);
    sSession = CtrRaSession_Create(&sMemory.map, CtrRaGame_Hash(), CtrRaHttp_Post, (void *)&sTls);
    if (sSession) {
        if (!sRegistered) {
            CtrPlatform_AtShutdown(Stop);
            sRegistered = true;
        }
        sReported = 0;
        if (!CtrRaSession_Login(sSession, user, password, false)) sClosing = true;
    } else sLocalError = "Preview allocation failed";
done:
    CtrRa_Wipe(password, sizeof(password));
    CtrRa_Wipe(user, sizeof(user));
}

const char *CtrRaDevice_Status(void)
{
    return sLocalError ? sLocalError : CtrRaSession_StatusText(sSession);
}
const char *CtrRaDevice_Action(void)
{
    if (sClosing) return "WAIT";
    if (!sSession) return "SIGN IN";
    return "SIGN OUT";
}
const char *CtrRaDevice_Notice(void)
{
    return sClosing ? NULL : CtrRaSession_Notice(sSession);
}
size_t CtrRaDevice_Rows(size_t offset, CtrRaRow *rows, size_t count)
{
    return sClosing ? 0 : CtrRaSession_Rows(sSession, offset, rows, count);
}

bool CtrRaDevice_Retry(void) { return !sClosing && CtrRaSession_Retry(sSession); }
