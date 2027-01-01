#include <3ds.h>
#include <string.h>
#include <stdio.h>
#include <errno.h>
#ifdef CTR_RA_VAULT
#include "3ds_ra_vault.h"
#include "3ds_save_io.h"
#include "3ds_data.h"
#endif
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
static uint64_t sErrorUntil;
static const char *sPriorError;
static size_t sReported;

#ifdef CTR_RA_VAULT
#define VAULT_FILE "ra-token.vault"
#define VAULT_TEMP "ra-token.vault.tmp"
#define VAULT_BACKUP "ra-token.vault.bak"
static const char *const sVaultNames[] = {VAULT_FILE, VAULT_TEMP, VAULT_BACKUP};
static struct {
    Thread worker;
    bool done, success, saving;
    char pass[CTR_RA_VAULT_PASS_MAX + 1];
    uint8_t file[CTR_RA_VAULT_BYTES];
    CtrRaCredentials credentials;
} sVault;
static bool sVaultChecked, sVaultExists;

static bool VaultExists(void)
{
    if (!sVaultChecked) {
        for (size_t i = 0; i < sizeof(sVaultNames)/sizeof(sVaultNames[0]); ++i) {
            FILE *f = CtrFs_OpenData(sVaultNames[i], "rb");
            if (f) { fclose(f); sVaultExists = true; break; }
            if (errno != ENOENT) { sVaultExists = true; break; }
        }
        sVaultChecked = true;
    }
    return sVaultExists;
}
static bool VaultRead(void)
{
    for (size_t i = 0; i < sizeof(sVaultNames)/sizeof(sVaultNames[0]); ++i) {
        FILE *f = CtrFs_OpenData(sVaultNames[i], "rb");
        if (!f) { if (errno == ENOENT) continue; return false; }
        bool ok = fread(sVault.file, 1, sizeof(sVault.file), f) == sizeof(sVault.file) &&
                  fgetc(f) == EOF && !ferror(f);
        if (fclose(f) != 0) ok = false;
        return ok; /* do not fall back to an older credential if main is corrupt */
    }
    return false;
}
static bool VaultRandom(void *out, size_t size, void *userdata)
{
    (void)userdata;
    if (R_FAILED(psInit())) return false;
    Result result = PS_GenerateRandomBytes(out, size);
    psExit();
    return R_SUCCEEDED(result);
}
static void VaultWorker(void *arg)
{
    (void)arg;
    if (sVault.saving)
        sVault.success = CtrRaVault_Seal(sVault.file, &sVault.credentials, sVault.pass, VaultRandom, NULL);
    else
        sVault.success = CtrRaVault_Open(&sVault.credentials, sVault.file, sizeof(sVault.file), sVault.pass);
    CtrRa_Wipe(sVault.pass, sizeof(sVault.pass));
    __atomic_store_n(&sVault.done, true, __ATOMIC_RELEASE);
}
static bool VaultStart(bool saving)
{
    s32 priority;
    if (R_FAILED(svcGetThreadPriority(&priority, CUR_THREAD_HANDLE))) return false;
    if (priority < 0x3f) ++priority;
    sVault.saving = saving;
    __atomic_store_n(&sVault.done, false, __ATOMIC_RELAXED);
    sVault.worker = threadCreate(VaultWorker, NULL, 32 * 1024, priority, -2, false);
    return sVault.worker != NULL;
}
static void VaultClear(void)
{
    CtrRa_Wipe(&sVault, sizeof(sVault));
}
#endif

static bool Begin(const char *user, const char *secret, bool token)
{
    CtrRaGame_Build(&sMemory);
    sSession = CtrRaSession_Create(&sMemory.map, CtrRaGame_Hash(), CtrRaHttp_Post, (void *)&sTls);
    if (!sSession) { sLocalError = "Preview allocation failed"; return false; }
    sReported = 0;
    if (!CtrRaSession_Login(sSession, user, secret, token)) {
        sClosing = true;
        return false;
    }
    return true;
}


static void Stop(void)
{
    sClosing = true;
#ifdef CTR_RA_VAULT
    if (sVault.worker && R_SUCCEEDED(threadJoin(sVault.worker, UINT64_C(2000000000)))) {
        threadFree(sVault.worker);
        VaultClear();
    }
#endif
    /* Normal gameplay polls non-blockingly. At process exit wait only a
     * bounded time. If HTTPC is stuck, keep its objects alive for OS cleanup. */
    const uint64_t until = osGetTime() + 2000;
    while (sSession) {
        if (CtrRaSession_Close(sSession)) { sSession = NULL; break; }
        if (osGetTime() >= until) break;
        svcSleepThread(10000000);
    }
}

static void RegisterStop(void)
{
    if (!sRegistered) { CtrPlatform_AtShutdown(Stop); sRegistered = true; }
}

bool CtrRaDevice_Available(void)
{
    return CtrRaGame_Hash() != NULL;
}

void CtrRaDevice_Frame(bool gameplay)
{
    if (sLocalError != sPriorError) {
        sPriorError = sLocalError;
        sErrorUntil = osGetTime() + 8000;
    } else if (sLocalError && osGetTime() >= sErrorUntil) {
        sLocalError = sPriorError = NULL;
    }
#ifdef CTR_RA_VAULT
    if (sVault.worker && __atomic_load_n(&sVault.done, __ATOMIC_ACQUIRE)) {
        threadJoin(sVault.worker, U64_MAX);
        threadFree(sVault.worker);
        sVault.worker = NULL;
        if (!sVault.success) sLocalError = "Vault locked or memory unavailable";
        else if (sVault.saving) {
            if (CtrSave_Replace(VAULT_FILE, VAULT_TEMP, VAULT_BACKUP, sVault.file, sizeof(sVault.file))) {
                sVaultExists = sVaultChecked = true;
                sLocalError = "Encrypted token saved";
            } else {
                sVaultChecked = false;
                sLocalError = "Token vault write failed";
            }
        } else {
            Begin(sVault.credentials.username, sVault.credentials.token, true);
        }
        VaultClear();
    }
#endif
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
#ifdef CTR_RA_VAULT
    if (sVault.worker) return;
#endif
    sLocalError = NULL;
    if (sSession) {
        /* The action is labelled SIGN OUT when a session is present. */
        sClosing = true;
        if (CtrRaSession_Close(sSession)) { sSession = NULL; sClosing = false; }
        return;
    }
    /* A visible account action is the only opt-in. No auto login or
     * password files, and never award to a real account. */
    RegisterStop();
#ifdef CTR_RA_VAULT
    if (VaultExists()) {
        if (VaultRead() && Prompt(sVault.pass, sizeof(sVault.pass), "Unlock RA token vault", true)
            && VaultStart(false)) return;
        VaultClear();
        sLocalError = "Vault not unlocked";
        return;
    }
#endif
    if (!Prompt(user, sizeof(user), "RA preview username", false) ||
        !Prompt(password, sizeof(password), "RA password (not stored)", true)) goto done;
    Begin(user, password, false);
done:
    CtrRa_Wipe(password, sizeof(password));
    CtrRa_Wipe(user, sizeof(user));
}

const char *CtrRaDevice_Status(void)
{
#ifdef CTR_RA_VAULT
    if (sVault.worker) return sVault.saving ? "Encrypting token..." : "Unlocking token...";
#endif
    return sLocalError ? sLocalError : CtrRaSession_StatusText(sSession);
}
const char *CtrRaDevice_Action(void)
{
#ifdef CTR_RA_VAULT
    if (sVault.worker) return "WAIT";
    if (!sSession && VaultExists()) return "UNLOCK";
#endif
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

bool CtrRaDevice_VaultAvailable(void)
{
#ifdef CTR_RA_VAULT
    return CtrRaDevice_Available();
#else
    return false;
#endif
}
const char *CtrRaDevice_VaultAction(void)
{
#ifdef CTR_RA_VAULT
    if (sVault.worker) return "WAIT";
    return VaultExists() ? "FORGET" : "SAVE";
#else
    return "";
#endif
}
void CtrRaDevice_Vault(void)
{
#ifdef CTR_RA_VAULT
    char repeat[CTR_RA_VAULT_PASS_MAX + 1] = {0};
    if (sVault.worker || sClosing) return;
    sLocalError = NULL;
    if (VaultExists()) {
        /* Explicit Forget action removes all encrypted recovery candidates.
         * Never remove game saves or revoke a remote account. */
        for (size_t i = 0; i < sizeof(sVaultNames)/sizeof(sVaultNames[0]); ++i) {
            char path[128];
            snprintf(path, sizeof(path), "%s%s", CTR_DATA_DIR, sVaultNames[i]);
            if (remove(path) != 0 && errno != ENOENT) sLocalError = "Could not forget token";
        }
        sVaultExists = sVaultChecked = false;
        if (!sLocalError) sLocalError = "Saved token forgotten";
        return;
    }
    if (!CtrRaSession_Credentials(sSession, sVault.credentials.username, sizeof(sVault.credentials.username),
                                  sVault.credentials.token, sizeof(sVault.credentials.token))) {
        sLocalError = "Sign in before saving a token";
        goto done;
    }
    if (!Prompt(sVault.pass, sizeof(sVault.pass), "Vault passphrase (12+ characters)", true) ||
        strlen(sVault.pass) < CTR_RA_VAULT_PASS_MIN ||
        !Prompt(repeat, sizeof(repeat), "Confirm vault passphrase", true) ||
        strcmp(sVault.pass, repeat)) {
        sLocalError = "Vault passphrase not confirmed";
        goto done;
    }
    CtrRa_Wipe(repeat, sizeof(repeat));
    RegisterStop();
    if (VaultStart(true)) return;
    sLocalError = "Could not start vault encryption";
done:
    CtrRa_Wipe(repeat, sizeof(repeat));
    VaultClear();
#endif
}
