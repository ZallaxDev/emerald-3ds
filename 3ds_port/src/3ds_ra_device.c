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
#include "3ds_ra_compat.h"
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

#if CTR_RA_PROFILE
/* Developer-only aggregate samples. No rule definitions, save data,
 * login data or per-frame file I/O. Work excludes the renderer. */
static struct {
    uint64_t mapTicks, sessionTicks, peakTicks;
    unsigned frames, invalid, over2, over4, over8, over16;
} sProfile;

static unsigned long ProfileUs(uint64_t ticks)
{
    return (unsigned long)((ticks / SYSCLOCK_ARM11) * UINT64_C(1000000)
        + (ticks % SYSCLOCK_ARM11) * UINT64_C(1000000) / SYSCLOCK_ARM11);
}

static void ProfileFlush(void)
{
    if (sProfile.frames || sProfile.invalid) {
        unsigned count = sProfile.frames ? sProfile.frames : 1;
        CtrLog_Write(CTR_LOG_GAME,
            "RA profile: valid=%u invalid=%u map_avg_us=%lu session_avg_us=%lu peak_total_us=%lu over2ms=%u over4ms=%u over8ms=%u over16ms=%u",
            sProfile.frames, sProfile.invalid, ProfileUs(sProfile.mapTicks / count),
            ProfileUs(sProfile.sessionTicks / count), ProfileUs(sProfile.peakTicks),
            sProfile.over2, sProfile.over4, sProfile.over8, sProfile.over16);
    }
    memset(&sProfile, 0, sizeof(sProfile));
}

static void ProfileFrame(bool valid, uint64_t mapTicks, uint64_t sessionTicks)
{
    if (valid) {
        uint64_t total = mapTicks + sessionTicks;
        ++sProfile.frames;
        sProfile.mapTicks += mapTicks;
        sProfile.sessionTicks += sessionTicks;
        if(total > sProfile.peakTicks) sProfile.peakTicks = total;
        sProfile.over2 += total > (uint64_t)SYSCLOCK_ARM11 * 2 / 1000;
        sProfile.over4 += total > (uint64_t)SYSCLOCK_ARM11 * 4 / 1000;
        sProfile.over8 += total > (uint64_t)SYSCLOCK_ARM11 * 8 / 1000;
        sProfile.over16 += total > (uint64_t)SYSCLOCK_ARM11 * 16 / 1000;
    } else ++sProfile.invalid;
    if (sProfile.frames + sProfile.invalid >= 600) ProfileFlush();
}
#endif


#ifdef CTR_RA_VAULT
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
        sVaultExists = CtrRaVaultStore_Exists(CTR_DATA_DIR);
        sVaultChecked = true;
    }
    return sVaultExists;
}

static bool VaultRead(void)
{
    return CtrRaVaultStore_Read(CTR_DATA_DIR, sVault.file);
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
#if CTR_RA_PROFILE
    memset(&sProfile, 0, sizeof(sProfile));
    bool new3ds = false;
    Result model = APT_CheckNew3DS(&new3ds);
    CtrLog_Write(CTR_LOG_GAME, "RA profile: aggregate-only, model=%s",
                 R_FAILED(model) ? "unknown" : new3ds ? "New 3DS" : "Old 3DS");
#endif
    if (!CtrRaSession_Login(sSession, user, secret, token)) {
        sClosing = true;
        return false;
    }
    return true;
}


static void Stop(void)
{
#if CTR_RA_PROFILE
    ProfileFlush();
#endif
    sClosing = true;
#ifdef CTR_RA_VAULT
    if (sVault.worker && R_SUCCEEDED(threadJoin(sVault.worker, UINT64_C(2000000000)))) {
        threadFree(sVault.worker);
        VaultClear();
    }
#endif
    /* Normal gameplay polls non-blockingly. At process exit wait only a
     * bounded time. If a native network call is stuck, keep its objects alive for OS cleanup. */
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

void CtrRaDevice_GameReset(void)
{
    /* Called before native game RAM is restored/reinitialized. */
    sMemory.map.valid = false;
    CtrRa_Wipe(sMemory.trainerId, sizeof(sMemory.trainerId));
    if (!sClosing) CtrRaSession_GameReset(sSession);
}

void CtrRaDevice_Frame(bool gameplay)
{
    /* Developer builds observe settings even before opting in to login.
     * Refresh is a single dirty check except after actual option changes. */
    CtrRaCompat_Refresh();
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
            /* The SD may have changed while the crypto worker was busy.
             * Never replace a newly appeared credential, and only claim
             * success when the exact encrypted primary reads back. */
            if (CtrRaVaultStore_Exists(CTR_DATA_DIR)) {
                sLocalError = "Vault already exists; not overwritten";
            } else if (CtrSave_Replace(CTR_RA_VAULT_FILE, CTR_RA_VAULT_TEMP,
                                       CTR_RA_VAULT_BACKUP, sVault.file, sizeof(sVault.file)) &&
                       CtrRaVaultStore_VerifyPrimary(CTR_DATA_DIR, sVault.file)) {
                sLocalError = "Encrypted token saved";
            } else {
                sLocalError = "Token vault write not verified";
            }
            sVaultChecked = false;
        } else {
            Begin(sVault.credentials.username, sVault.credentials.token, true);
        }
        VaultClear();
    }
#endif
    if (!sSession) return;
    if (sClosing) {
#if CTR_RA_PROFILE
        ProfileFlush();
#endif
        if (CtrRaSession_Close(sSession)) { sSession = NULL; sClosing = false; }
        return;
    }
#if CTR_RA_PROFILE
    bool sample = gameplay && CtrRaSession_Status(sSession) == CTR_RA_VIEWING;
    uint64_t t0 = sample ? svcGetSystemTick() : 0;
#endif
    if (gameplay && CtrRaGame_Build(&sMemory)) {
        CtrRaGameContext context;
        memcpy(context.trainer, sMemory.trainerId, sizeof(context.trainer));
        memcpy(context.save1, sMemory.save1Pointer, sizeof(context.save1));
        memcpy(context.save2, sMemory.save2Pointer, sizeof(context.save2));
        memcpy(context.storage, sMemory.storagePointer, sizeof(context.storage));
        CtrRaSession_ObserveGame(sSession, &context);
        CtrRa_Wipe(&context, sizeof(context));
    } else sMemory.map.valid = false;
#if CTR_RA_PROFILE
    uint64_t t1 = sample ? svcGetSystemTick() : 0;
#endif
    CtrRaSession_Frame(sSession, osGetTime());
#if CTR_RA_PROFILE
    if (sample && CtrRaSession_Status(sSession) == CTR_RA_VIEWING)
        ProfileFrame(sMemory.map.valid, t1-t0, svcGetSystemTick()-t1);
#endif
    bool overflow;
    size_t n = CtrRaSession_Denied(sSession, NULL, 0, &overflow);
    /* Copy only when there is a new unmapped address to report. An audit
     * log contains only unknown guest addresses, never values, credentials
     * or server response data. All operations are on the game thread. */
    if (sReported < n && sReported < 128) {
        CtrRaDeniedRead denied[128];
        n = CtrRaSession_Denied(sSession, denied, 128, &overflow);
        while (sReported < n && sReported < 128) {
            const CtrRaDeniedRead *r = &denied[sReported++];
            CtrLog_Write(CTR_LOG_GAME, "RA preview unmapped: %08lx size %lu",
                         (unsigned long)r->address, (unsigned long)r->size);
        }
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

static void PasswordLogin(void)
{
    char user[65] = {0}, password[257] = {0};
    RegisterStop();
    if (Prompt(user, sizeof(user), "RA preview username", false) &&
        Prompt(password, sizeof(password), "RA password (not stored)", true))
        Begin(user, password, false);
    CtrRa_Wipe(password, sizeof(password));
    CtrRa_Wipe(user, sizeof(user));
}

bool CtrRaDevice_CanSessionLogin(void)
{
#ifdef CTR_RA_VAULT
    return CtrRaDevice_Available() && !sSession && !sClosing && !sVault.worker && VaultExists();
#else
    return false;
#endif
}

void CtrRaDevice_SessionLogin(void)
{
    /* Explicit alternative when the encrypted vault cannot be unlocked.
     * This does not delete or overwrite any saved token. */
    if (!CtrRaDevice_CanSessionLogin()) return;
    sLocalError = NULL;
    PasswordLogin();
}

void CtrRaDevice_Account(void)
{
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
    sVaultChecked = false; /* explicit action: refresh after SD changes */
    if (VaultExists()) {
        if (VaultRead() && Prompt(sVault.pass, sizeof(sVault.pass), "Unlock RA token vault", true)
            && VaultStart(false)) return;
        VaultClear();
        sLocalError = "Vault not unlocked";
        return;
    }
#endif
    PasswordLogin();
}

const char *CtrRaDevice_Compatibility(void) { return CtrRaCompat_Label(); }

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
    const char *notice = sClosing ? NULL : CtrRaSession_Notice(sSession);
    if (!notice || strncmp(notice,"Preview: ",9)) return notice;
    uint32_t flags = CtrRaCompat_Observed();
    if (!flags) return notice;
    /* This is still a local-only observation. Preserve the warning on
     * transient gameplay banners as well as in the list popup. */
    static char marked[120];
    const char *prefix = flags & (CTR_RA_COMPAT_MECHANICS|CTR_RA_COMPAT_CHEAT|
                                CTR_RA_COMPAT_RANDOMIZER|CTR_RA_COMPAT_UNREVIEWED)
        ? "Modified preview" : "Assist preview";
    snprintf(marked,sizeof(marked),"%s: %.96s",prefix,notice+9);
    return marked;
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
    /* Respect what the button showed when tapped, not an unexpected new
     * state after SD changes. Re-evaluate before doing a destructive action. */
    bool wasPresent = VaultExists();
    sVaultChecked = false;
    bool present = VaultExists();
    if (wasPresent != present) {
        sLocalError = "Vault changed; check action and try again";
        return;
    }
    if (present) {
        /* Explicit Forget removes recovery files before the primary.
         * Never remove game saves or revoke a remote account. */
        bool forgotten = CtrRaVaultStore_Forget(CTR_DATA_DIR);
        sVaultChecked = false;
        sLocalError = forgotten ? "Saved token forgotten" : "Could not forget token";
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


