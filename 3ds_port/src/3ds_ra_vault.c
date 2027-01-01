#include "3ds_ra_vault.h"
#include "monocypher.h"
#include <stdlib.h>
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
