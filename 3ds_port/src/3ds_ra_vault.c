#include "3ds_ra_vault.h"
#include "monocypher.h"
#include <stdlib.h>
#include <stdio.h>
#include <errno.h>
#include <string.h>

/* Fixed parameters for format v1: changing work factor must bump version.
 * On a memory-constrained 3DS, fail if allocation is not possible rather than
 * falling back to a weaker KDF. Argon2id + XChaCha20-Poly1305, from Monocypher. */
#ifdef __3DS__
/* Do not evict active game caches from the crypto worker to obtain its
 * large workspace. Fail closed and allow ordinary session-only login. */
extern void *__real_malloc(size_t);
#define VAULT_MALLOC __real_malloc
#else
#define VAULT_MALLOC malloc
#endif
#define BLOCKS 19456u /* 19 MiB */
#define HEADER_BYTES 48u
#define MAC_OFFSET 48u
#define CIPHER_OFFSET 64u
static const uint8_t magic[8] = {'E','3','D','S','R','A','V',1};

static bool Key(uint8_t key[32], const char *pass, const uint8_t salt[16])
{
    void *work;
    size_t length;
    if (!pass || (length = strnlen(pass, CTR_RA_VAULT_PASS_MAX + 1)) < CTR_RA_VAULT_PASS_MIN ||
        length > CTR_RA_VAULT_PASS_MAX)
        return false;
    work = VAULT_MALLOC((size_t)BLOCKS * 1024u);
    if (!work) return false;
    const crypto_argon2_config config = {CRYPTO_ARGON2_ID, BLOCKS, 3, 1};
    const crypto_argon2_inputs inputs = {(const uint8_t *)pass, salt, (uint32_t)length, 16};
    crypto_argon2(key, 32, work, config, inputs, crypto_argon2_no_extras);
    crypto_wipe(work, (size_t)BLOCKS * 1024u);
    free(work);
    return true;
}

static bool Valid(const CtrRaCredentials *c)
{
    return c && c->username[0] && c->token[0] &&
           memchr(c->username, 0, sizeof(c->username)) &&
           memchr(c->token, 0, sizeof(c->token));
}

bool CtrRaVault_Seal(uint8_t out[CTR_RA_VAULT_BYTES], const CtrRaCredentials *c,
                     const char *passphrase, CtrRaRandom random, void *userdata)
{
    uint8_t key[32], plain[CTR_RA_VAULT_PLAIN] = {0};
    bool success = false;
    if (!out) return false;
    memset(out, 0, CTR_RA_VAULT_BYTES);
    if (!Valid(c) || !random) goto done;
    memcpy(out, magic, sizeof(magic));
    if (!random(out + 8, CTR_RA_VAULT_RANDOM, userdata) ||
        !Key(key, passphrase, out + 8)) goto done;
    memcpy(plain, c->username, strlen(c->username));
    memcpy(plain + CTR_RA_VAULT_USER, c->token, strlen(c->token));
    crypto_aead_lock(out + CIPHER_OFFSET, out + MAC_OFFSET, key, out + 24,
                     out, HEADER_BYTES, plain, sizeof(plain));
    success = true;
done:
    crypto_wipe(key, sizeof(key));
    crypto_wipe(plain, sizeof(plain));
    if (!success) crypto_wipe(out, CTR_RA_VAULT_BYTES);
    return success;
}

bool CtrRaVault_Open(CtrRaCredentials *c, const uint8_t *file, size_t length,
                     const char *passphrase)
{
    uint8_t key[32], plain[CTR_RA_VAULT_PLAIN];
    bool success = false;
    if (!c) return false;
    crypto_wipe(c, sizeof(*c));
    if (!file || length != CTR_RA_VAULT_BYTES || memcmp(file, magic, sizeof(magic)) ||
        !Key(key, passphrase, file + 8)) goto done;
    if (crypto_aead_unlock(plain, file + MAC_OFFSET, key, file + 24,
                           file, HEADER_BYTES, file + CIPHER_OFFSET, sizeof(plain))) goto done;
    memcpy(c->username, plain, sizeof(c->username));
    memcpy(c->token, plain + CTR_RA_VAULT_USER, sizeof(c->token));
    success = Valid(c);
done:
    if (!success) crypto_wipe(c, sizeof(*c));
    crypto_wipe(key, sizeof(key));
    crypto_wipe(plain, sizeof(plain));
    return success;
}


/* Separate the encrypted file's lifecycle from crypto and the device UI.
 * A readable corrupt primary is not permission to revive an older token.
 * Only a genuinely absent newer candidate allows recovery from the next. */
static const char *const vaultNames[] = {
    CTR_RA_VAULT_FILE, CTR_RA_VAULT_TEMP, CTR_RA_VAULT_BACKUP
};
enum VaultFileState { VAULT_MISSING, VAULT_COMPLETE, VAULT_UNREADABLE };

static bool VaultPath(char path[128], const char *directory, const char *name)
{
    if (!directory || !*directory || directory[strlen(directory)-1] != '/') return false;
    int length = snprintf(path, 128, "%s%s", directory, name);
    return length >= 0 && length < 128;
}

static enum VaultFileState VaultFile(const char *directory, const char *name,
                                    uint8_t *out)
{
    char path[128];
    if (!VaultPath(path, directory, name)) return VAULT_UNREADABLE;
    FILE *f = fopen(path, "rb");
    if (!f) return errno == ENOENT ? VAULT_MISSING : VAULT_UNREADABLE;
    bool ok = !out || (fread(out, 1, CTR_RA_VAULT_BYTES, f) == CTR_RA_VAULT_BYTES &&
                       fgetc(f) == EOF && !ferror(f));
    if (fclose(f) != 0) ok = false;
    return ok ? VAULT_COMPLETE : VAULT_UNREADABLE;
}

bool CtrRaVaultStore_Exists(const char *directory)
{
    for (size_t i = 0; i < sizeof(vaultNames)/sizeof(vaultNames[0]); ++i)
        if (VaultFile(directory, vaultNames[i], NULL) != VAULT_MISSING) return true;
    return false;
}

bool CtrRaVaultStore_Read(const char *directory, uint8_t out[CTR_RA_VAULT_BYTES])
{
    if (!out) return false;
    crypto_wipe(out, CTR_RA_VAULT_BYTES);
    for (size_t i = 0; i < sizeof(vaultNames)/sizeof(vaultNames[0]); ++i) {
        enum VaultFileState state = VaultFile(directory, vaultNames[i], out);
        if (state == VAULT_MISSING) continue;
        if (state == VAULT_COMPLETE) return true;
        break;
    }
    crypto_wipe(out, CTR_RA_VAULT_BYTES);
    return false;
}

bool CtrRaVaultStore_VerifyPrimary(const char *directory,
                                  const uint8_t expected[CTR_RA_VAULT_BYTES])
{
    uint8_t actual[CTR_RA_VAULT_BYTES];
    bool ok = expected && VaultFile(directory, CTR_RA_VAULT_FILE, actual) == VAULT_COMPLETE &&
              !memcmp(actual, expected, sizeof(actual));
    crypto_wipe(actual, sizeof(actual));
    return ok;
}

bool CtrRaVaultStore_Forget(const char *directory)
{
    bool ok = true;
    char path[128];
    /* Delete older recovery candidates FIRST. If removal fails, leave the
     * authoritative primary alone so a later unlock cannot silently
     * select an older token after a partially successful Forget. */
    for (size_t i = sizeof(vaultNames)/sizeof(vaultNames[0]); i > 1; --i) {
        if (!VaultPath(path, directory, vaultNames[i-1]) ||
            (remove(path) != 0 && errno != ENOENT)) ok = false;
    }
    if (!ok) return false;
    if (!VaultPath(path, directory, vaultNames[0]) ||
        (remove(path) != 0 && errno != ENOENT)) return false;
    return !CtrRaVaultStore_Exists(directory);
}
