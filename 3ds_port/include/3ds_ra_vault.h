#ifndef CTR_RA_VAULT_H
#define CTR_RA_VAULT_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Versioned, authenticated encrypted token store. No password or game save
 * in the payload. Salt and nonce must be from the system CSPRNG on each save.
 * This is not a device keychain: the user must supply a strong passphrase. */
#define CTR_RA_VAULT_USER 65
#define CTR_RA_VAULT_TOKEN 257
#define CTR_RA_VAULT_PLAIN (CTR_RA_VAULT_USER + CTR_RA_VAULT_TOKEN)
#define CTR_RA_VAULT_BYTES (8 + 16 + 24 + 16 + CTR_RA_VAULT_PLAIN)
#define CTR_RA_VAULT_RANDOM 40
#define CTR_RA_VAULT_PASS_MIN 12
#define CTR_RA_VAULT_PASS_MAX 128
#define CTR_RA_VAULT_FILE "ra-token.vault"
#define CTR_RA_VAULT_TEMP "ra-token.vault.tmp"
#define CTR_RA_VAULT_BACKUP "ra-token.vault.bak"
typedef struct {
    char username[CTR_RA_VAULT_USER];
    char token[CTR_RA_VAULT_TOKEN];
} CtrRaCredentials;
typedef bool (*CtrRaRandom)(void *buffer, size_t length, void *userdata);
bool CtrRaVault_Seal(uint8_t out[CTR_RA_VAULT_BYTES], const CtrRaCredentials *credentials,
                     const char *passphrase, CtrRaRandom random, void *userdata);
bool CtrRaVault_Open(CtrRaCredentials *credentials, const uint8_t *file, size_t length,
                     const char *passphrase);
/* Directory includes its trailing slash. Only fixed vault filenames are
 * accessed; all file operations are on the caller/game thread. */
bool CtrRaVaultStore_Exists(const char *directory);
bool CtrRaVaultStore_Read(const char *directory, uint8_t out[CTR_RA_VAULT_BYTES]);
bool CtrRaVaultStore_VerifyPrimary(const char *directory,
                                  const uint8_t expected[CTR_RA_VAULT_BYTES]);
bool CtrRaVaultStore_Forget(const char *directory);
#endif

