#include "3ds_ra_vault.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static bool FixtureRandom(void *buffer, size_t length, void *data)
{
    unsigned *counter = data;
    for (size_t i = 0; i < length; ++i) ((uint8_t *)buffer)[i] = (uint8_t)(*counter)++;
    return true;
}
static bool NoRandom(void *buffer, size_t length, void *data)
{
    (void)buffer; (void)length; (void)data;
    return false;
}
int main(void)
{
    const CtrRaCredentials original = {"FixtureUser", "FixtureSecretToken"};
    const char pass[] = "test fixture only";
    CtrRaCredentials read;
    unsigned counter = 1;
    uint8_t file[CTR_RA_VAULT_BYTES], other[CTR_RA_VAULT_BYTES];
    assert(!CtrRaVault_Seal(file, &original, pass, NoRandom, NULL));
    assert(!CtrRaVault_Seal(file, &original, "short", FixtureRandom, &counter));
    assert(CtrRaVault_Seal(file, &original, pass, FixtureRandom, &counter));
    assert(CtrRaVault_Seal(other, &original, pass, FixtureRandom, &counter));
    assert(memcmp(file, other, sizeof(file)));
    assert(CtrRaVault_Open(&read, file, sizeof(file), pass));
    assert(!strcmp(read.username, original.username) && !strcmp(read.token, original.token));
    assert(!CtrRaVault_Open(&read, file, sizeof(file), "incorrect passphrase"));
    assert(!read.username[0] && !read.token[0]);
    assert(!CtrRaVault_Open(&read, file, sizeof(file)-1, pass));
    file[64] ^= 1;
    assert(!CtrRaVault_Open(&read, file, sizeof(file), pass));
    assert(!read.username[0] && !read.token[0]);
    file[64] ^= 1;
    file[9] ^= 1;
    assert(!CtrRaVault_Open(&read, file, sizeof(file), pass));
    file[9] ^= 1;
    file[7] = 2;
    assert(!CtrRaVault_Open(&read, file, sizeof(file), pass));
    puts("Encrypted RA token roundtrip, randomization, wrong passphrase, truncation and tampering verified");
    return 0;
}
