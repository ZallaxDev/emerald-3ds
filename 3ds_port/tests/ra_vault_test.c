#include "3ds_ra_vault.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>
#include <string.h>

static bool FixtureRandom(void *buffer, size_t length, void *data)
{
    unsigned *counter = data;
    for (size_t i = 0; i < length; ++i) ((uint8_t *)buffer)[i] = (uint8_t)(*counter)++;
    return true;
}
static bool NoRandom(void *buffer, size_t length, void *data)
{
    (void)data;
    memset(buffer, 0xa5, length); /* partial RNG output must be wiped */
    return false;
}
static bool Zero(const void *bytes, size_t size)
{
    const uint8_t *p = bytes;
    for (size_t i = 0; i < size; ++i) if (p[i]) return false;
    return true;
}

static void Path(char out[128], const char *dir, const char *name)
{
    int n = snprintf(out,128,"%s%s",dir,name);
    assert(n >= 0 && n < 128);
}

static void Write(const char *dir, const char *name, const uint8_t *bytes, size_t size)
{
    char path[128]; Path(path,dir,name);
    FILE *f = fopen(path,"wb");
    assert(f && fwrite(bytes,1,size,f) == size && fclose(f) == 0);
}

static void Remove(const char *dir, const char *name)
{
    char path[128]; Path(path,dir,name);
    assert(remove(path) == 0);
}

static void StorageTests(const uint8_t *sealed, const uint8_t *other)
{
    char base[] = "/tmp/ra-vault-fixture-XXXXXX", dir[128], path[128], child[128];
    assert(mkdtemp(base));
    int n = snprintf(dir,sizeof(dir),"%s/",base);
    assert(n > 0 && n < (int)sizeof(dir));
    uint8_t read[CTR_RA_VAULT_BYTES];
    assert(!CtrRaVaultStore_Exists(dir));
    memset(read,0xa5,sizeof(read));
    assert(!CtrRaVaultStore_Read(dir,read) && Zero(read,sizeof(read)));
    assert(!CtrRaVaultStore_VerifyPrimary(dir,sealed));
    assert(CtrRaVaultStore_Forget(dir));

    /* Interrupted write phases: backup only, temp before rename, then
     * primary. An existing newer candidate never silently revives older
     * credentials even when incomplete or unauthenticatable. */
    Write(dir,CTR_RA_VAULT_BACKUP,other,sizeof(read));
    assert(CtrRaVaultStore_Exists(dir));
    assert(CtrRaVaultStore_Read(dir,read) && !memcmp(read,other,sizeof(read)));
    Write(dir,CTR_RA_VAULT_TEMP,sealed,17);
    memset(read,0xa5,sizeof(read));
    assert(!CtrRaVaultStore_Read(dir,read) && Zero(read,sizeof(read)));
    Write(dir,CTR_RA_VAULT_TEMP,sealed,sizeof(read));
    assert(CtrRaVaultStore_Read(dir,read) && !memcmp(read,sealed,sizeof(read)));
    assert(!CtrRaVaultStore_VerifyPrimary(dir,sealed));
    Write(dir,CTR_RA_VAULT_FILE,other,sizeof(read));
    assert(CtrRaVaultStore_Read(dir,read) && !memcmp(read,other,sizeof(read)));
    assert(CtrRaVaultStore_VerifyPrimary(dir,other));
    assert(!CtrRaVaultStore_VerifyPrimary(dir,sealed));
    for (size_t len = 0; len < sizeof(read); ++len) {
        Write(dir,CTR_RA_VAULT_FILE,sealed,len);
        memset(read,0xa5,sizeof(read));
        assert(!CtrRaVaultStore_Read(dir,read) && Zero(read,sizeof(read)));
        assert(!CtrRaVaultStore_VerifyPrimary(dir,sealed));
    }
    uint8_t extra[CTR_RA_VAULT_BYTES + 1];
    memcpy(extra,sealed,sizeof(read)); extra[sizeof(read)] = 0;
    Write(dir,CTR_RA_VAULT_FILE,extra,sizeof(extra));
    assert(!CtrRaVaultStore_Read(dir,read) && Zero(read,sizeof(read)));
    assert(!CtrRaVaultStore_VerifyPrimary(dir,sealed));
    Write(dir,CTR_RA_VAULT_FILE,sealed,sizeof(read));
    assert(CtrRaVaultStore_VerifyPrimary(dir,sealed));
    /* A same-length damaged primary is returned for authentication, NOT
     * replaced with the old file, and cannot verify as the saved bytes. */
    extra[64] ^= 1;
    Write(dir,CTR_RA_VAULT_FILE,extra,sizeof(read));
    assert(CtrRaVaultStore_Read(dir,read) && !memcmp(read,extra,sizeof(read)));
    CtrRaCredentials creds;
    assert(!CtrRaVault_Open(&creds,read,sizeof(read),"test fixture only"));
    assert(Zero(&creds,sizeof(creds)));
    assert(!CtrRaVaultStore_VerifyPrimary(dir,sealed));

    Write(dir,CTR_RA_VAULT_FILE,sealed,sizeof(read));
    Write(dir,"unrelated-save.sav",other,17);
    /* Inject failed removal with a nonempty directory at a recovery
     * filename. The primary must survive a partial Forget. */
    Remove(dir,CTR_RA_VAULT_BACKUP);
    Path(path,dir,CTR_RA_VAULT_BACKUP);
    assert(mkdir(path,0700) == 0);
    n = snprintf(child,sizeof(child),"%s/keep",path);
    assert(n > 0 && n < (int)sizeof(child));
    FILE *f = fopen(child,"wb"); assert(f && fclose(f) == 0);
    assert(!CtrRaVaultStore_Forget(dir));
    assert(CtrRaVaultStore_VerifyPrimary(dir,sealed));
    assert(remove(child) == 0 && rmdir(path) == 0);
    assert(CtrRaVaultStore_Forget(dir));
    assert(!CtrRaVaultStore_Exists(dir));
    assert(CtrRaVaultStore_Forget(dir)); /* safe/idempotent */
    Path(path,dir,"unrelated-save.sav");
    f = fopen(path,"rb"); assert(f);
    uint8_t unrelated[17]; assert(fread(unrelated,1,17,f) == 17 && fgetc(f) == EOF && fclose(f) == 0);
    assert(!memcmp(unrelated,other,17));
    Remove(dir,"unrelated-save.sav");
    assert(rmdir(base) == 0);
    assert(CtrRaVaultStore_Exists("invalid-path-without-slash")); /* fail closed */
    assert(!CtrRaVaultStore_Forget("invalid-path-without-slash"));
}

int main(void)
{
    const CtrRaCredentials original = {"FixtureUser", "FixtureSecretToken"};
    const char pass[] = "test fixture only";
    CtrRaCredentials read;
    unsigned counter = 1;
    uint8_t file[CTR_RA_VAULT_BYTES], other[CTR_RA_VAULT_BYTES];
    assert(!CtrRaVault_Seal(file, &original, pass, NoRandom, NULL) && Zero(file,sizeof(file)));
    assert(!CtrRaVault_Seal(file, &original, "short", FixtureRandom, &counter) && Zero(file,sizeof(file)));
    CtrRaCredentials invalid;
    memset(&invalid,'x',sizeof(invalid));
    assert(!CtrRaVault_Seal(file,&invalid,pass,FixtureRandom,&counter) && Zero(file,sizeof(file)));
    char tooLong[CTR_RA_VAULT_PASS_MAX + 2];
    memset(tooLong,'x',sizeof(tooLong)); tooLong[sizeof(tooLong)-1] = 0;
    assert(!CtrRaVault_Seal(file,&original,tooLong,FixtureRandom,&counter) && Zero(file,sizeof(file)));
    assert(CtrRaVault_Seal(file, &original, pass, FixtureRandom, &counter));
    assert(CtrRaVault_Seal(other, &original, pass, FixtureRandom, &counter));
    assert(memcmp(file, other, sizeof(file)));
    assert(CtrRaVault_Open(&read, file, sizeof(file), pass));
    assert(!strcmp(read.username, original.username) && !strcmp(read.token, original.token));
    assert(!CtrRaVault_Open(&read, file, sizeof(file), "incorrect passphrase"));
    assert(!read.username[0] && !read.token[0]);
    for (size_t len = 0; len < sizeof(file); ++len) {
        memset(&read,0xa5,sizeof(read));
        assert(!CtrRaVault_Open(&read,file,len,pass) && Zero(&read,sizeof(read)));
    }
    assert(!CtrRaVault_Open(&read,file,sizeof(file)+1,pass) && Zero(&read,sizeof(read)));
    file[64] ^= 1;
    assert(!CtrRaVault_Open(&read, file, sizeof(file), pass));
    assert(!read.username[0] && !read.token[0]);
    file[64] ^= 1;
    file[9] ^= 1;
    assert(!CtrRaVault_Open(&read, file, sizeof(file), pass));
    file[9] ^= 1;
    file[7] = 2;
    assert(!CtrRaVault_Open(&read, file, sizeof(file), pass));
    file[7] = 1;
    const size_t tamper[] = {24,47,48,63,sizeof(file)-1};
    for (size_t i = 0; i < sizeof(tamper)/sizeof(tamper[0]); ++i) {
        file[tamper[i]] ^= 1;
        assert(!CtrRaVault_Open(&read,file,sizeof(file),pass) && Zero(&read,sizeof(read)));
        file[tamper[i]] ^= 1;
    }
    StorageTests(file,other);
    puts("Encrypted RA token roundtrip, tampering, all truncations, interrupted storage, readback and safe Forget passed");
    return 0;
}

