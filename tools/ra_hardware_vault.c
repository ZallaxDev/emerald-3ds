/* Standalone hardware diagnostic. Only authored fake credentials, real
 * system RNG, standard crypto and a newly-created disposable SD directory.
 * No game, real account, network, real vault or save access. */
#include "ra_hardware_vault.h"
#include "3ds_ra_vault.h"
#include "3ds_save_io.h"
#include "monocypher.h"
#include <3ds.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static char directory[80];
static const CtrRaCredentials fixture = {"DiagnosticFixture","NeverARealToken"};
static const char pass[] = "offline diagnostic only";
typedef struct {
    uint8_t first[CTR_RA_VAULT_BYTES], second[CTR_RA_VAULT_BYTES];
    bool done, rng, seal, distinct, open, wrong, tamper;
    unsigned long sealUs, openUs;
    unsigned rngCalls;
} CryptoWork;

/* The game normally wraps malloc for its cache eviction policy. Standalone
 * homebrew uses ordinary malloc and retains the production vault code. */
void *__real_malloc(size_t size) { return malloc(size); }

const char *RaHardwareVaultDirectory(void) { return directory; }
FILE *CtrFs_OpenData(const char *name, const char *mode)
{
    char path[128];
    if (!name || !directory[0] || strchr(name,'/') || strchr(name,'\\') ||
        strstr(name,"..")) return NULL;
    int n = snprintf(path,sizeof(path),"%s%s",directory,name);
    return n >= 0 && (size_t)n < sizeof(path) ? fopen(path,mode) : NULL;
}

static unsigned long Micros(uint64_t ticks)
{
    return (unsigned long)((ticks / SYSCLOCK_ARM11) * UINT64_C(1000000)
        + (ticks % SYSCLOCK_ARM11) * UINT64_C(1000000) / SYSCLOCK_ARM11);
}
static bool Random(void *out, size_t size, void *userdata)
{
    CryptoWork *w = userdata;
    ++w->rngCalls;
    if (R_FAILED(psInit())) return false;
    Result rc = PS_GenerateRandomBytes(out,size);
    psExit();
    return R_SUCCEEDED(rc);
}
static bool Zero(const void *v, size_t size)
{
    const uint8_t *p=v;
    for (size_t i=0;i<size;++i) if(p[i]) return false;
    return true;
}
static void Worker(void *arg)
{
    CryptoWork *w=arg;
    CtrRaCredentials read;
    uint64_t start=svcGetSystemTick();
    w->seal=CtrRaVault_Seal(w->first,&fixture,pass,Random,w);
    w->sealUs=Micros(svcGetSystemTick()-start);
    if(w->seal && CtrRaVault_Seal(w->second,&fixture,pass,Random,w)) {
        w->rng=w->rngCalls==2 && !Zero(w->first+8,CTR_RA_VAULT_RANDOM) &&
            !Zero(w->second+8,CTR_RA_VAULT_RANDOM);
        w->distinct=memcmp(w->first+8,w->second+8,CTR_RA_VAULT_RANDOM)!=0;
        start=svcGetSystemTick();
        w->open=CtrRaVault_Open(&read,w->first,sizeof(w->first),pass) &&
            !strcmp(read.username,fixture.username) && !strcmp(read.token,fixture.token);
        w->openUs=Micros(svcGetSystemTick()-start);
        w->wrong=!CtrRaVault_Open(&read,w->first,sizeof(w->first),"wrong diagnostic passphrase")
            && Zero(&read,sizeof(read));
        w->first[64]^=1;
        w->tamper=!CtrRaVault_Open(&read,w->first,sizeof(w->first),pass)
            && Zero(&read,sizeof(read));
        w->first[64]^=1;
    }
    crypto_wipe(&read,sizeof(read));
    __atomic_store_n(&w->done,true,__ATOMIC_RELEASE);
}
static void Line(FILE *file,const char *label,bool ok)
{
    printf("%s: %s\n",label,ok?"PASS":"FAIL");
    if(file){fprintf(file,"%s: %s\n",label,ok?"PASS":"FAIL");fflush(file);}
}

bool RaHardwareVault_Run(FILE *report)
{
    CryptoWork w={0};
    printf("Testing device crypto and SD...\n");
    s32 priority;
    Thread worker=NULL;
    unsigned mainPolls=0;
    if(R_SUCCEEDED(svcGetThreadPriority(&priority,CUR_THREAD_HANDLE))) {
        if(priority<0x3f)++priority;
        worker=threadCreate(Worker,&w,32*1024,priority,-2,false);
    }
    bool started=worker!=NULL;
    if(started) {
        /* Same off-main-thread crypto arrangement as the real preview.
         * Keep graphics/APT responsive without changing clock mode. */
        while(!__atomic_load_n(&w.done,__ATOMIC_ACQUIRE)) {
            ++mainPolls;
            if(!aptMainLoop())break;
            gfxFlushBuffers();gfxSwapBuffers();gspWaitForVBlank();
        }
        threadJoin(worker,U64_MAX);
        threadFree(worker);
    }
    Line(report,"Worker",started);
    Line(report,"System RNG smoke",w.rng&&w.distinct);
    Line(report,"Argon2id seal",w.seal);
    Line(report,"Authenticated open",w.open);
    Line(report,"Wrong passphrase rejected",w.wrong);
    Line(report,"Tampering rejected",w.tamper);
    if(report){fprintf(report,"seal_us=%lu open_us=%lu main_polls=%u rng_calls=%u\n",
                      w.sealUs,w.openUs,mainPolls,w.rngCalls);fflush(report);}
    bool cryptoOk=started&&w.rng&&w.distinct&&w.seal&&w.open&&w.wrong&&w.tamper;
    bool created=false,saved=false,replaced=false,readback=false,forgot=false,clean=false;
    if(!cryptoOk) {
        /* An emulator or device may deny PS or KDF allocation. Keep the
         * actual SD service test independent; these are only test bytes,
         * never a vault or a fallback in the real preview. */
        memset(w.first,0xa5,sizeof(w.first));
        memset(w.second,0x5a,sizeof(w.second));
    }
    if(report){fprintf(report,"SD data: %s\n",cryptoOk?"encrypted synthetic fixture":"synthetic bytes (crypto failed)");fflush(report);}
    {
        /* A unique folder, never fall back to an existing directory.
         * No actual game or account file is opened, even on failure. */
        char path[80];
        uint64_t ticks=svcGetSystemTick();
        int n=snprintf(path,sizeof(path),"sdmc:/ra-vault-test-%08lx%08lx",
                       (unsigned long)(ticks>>32),(unsigned long)ticks);
        if(n>0&&(size_t)n+1<sizeof(path)&&mkdir(path,0700)==0) {
            created=true;
            memcpy(directory,path,(size_t)n);
            directory[n]='/';
            directory[n+1]=0;
            saved=CtrSave_Replace(CTR_RA_VAULT_FILE,CTR_RA_VAULT_TEMP,CTR_RA_VAULT_BACKUP,
                                  w.first,sizeof(w.first)) &&
                CtrRaVaultStore_VerifyPrimary(directory,w.first);
            if(saved) {
                replaced=CtrSave_Replace(CTR_RA_VAULT_FILE,CTR_RA_VAULT_TEMP,CTR_RA_VAULT_BACKUP,
                                         w.second,sizeof(w.second)) &&
                    CtrRaVaultStore_VerifyPrimary(directory,w.second);
                uint8_t read[CTR_RA_VAULT_BYTES];
                readback=replaced&&CtrRaVaultStore_Read(directory,read)&&
                    !memcmp(read,w.second,sizeof(read));
                crypto_wipe(read,sizeof(read));
            }
            forgot=CtrRaVaultStore_Forget(directory)&&!CtrRaVaultStore_Exists(directory);
            clean=rmdir(path)==0;
            directory[0]=0;
        }
    }
    Line(report,"New isolated SD folder",created);
    Line(report,"Save and exact primary readback",saved);
    Line(report,"Replace and exact primary readback",replaced);
    Line(report,"Read saved ciphertext",readback);
    Line(report,"Forget all synthetic files",forgot);
    Line(report,"Remove isolated test folder",clean);

    bool ok=cryptoOk&&created&&saved&&replaced&&readback&&forgot&&clean;
    crypto_wipe(&w,sizeof(w));
    Line(report,"Vault hardware smoke",ok);
    return ok;
}
