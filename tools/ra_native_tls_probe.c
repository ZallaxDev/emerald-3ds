/* ROM-free ARM11 test. No socket, public website, account or real award
 * request. Link the actual modern TLS portlibs and verify that the
 * entropy archive's checked strong replacement is used. */
#include <3ds.h>
#include <mbedtls/entropy.h>
#include <curl/curl.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <malloc.h>
#include "3ds_ra_http.h"

static bool forceFailure;
static unsigned rngCalls;
Result __real_PS_GenerateRandomBytes(void *data,size_t size);
Result __wrap_PS_GenerateRandomBytes(void *data,size_t size)
{
    ++rngCalls;
    if(forceFailure)return (Result)-1;
    return __real_PS_GenerateRandomBytes(data,size);
}
void CtrPlatform_SuppressHeapYield(bool suppressed){(void)suppressed;}
void *__real_malloc(size_t size){return malloc(size);}
void *__real_memalign(size_t align,size_t size){return memalign(align,size);}
static bool Entropy(bool fail)
{
    forceFailure=fail;rngCalls=0;
    mbedtls_entropy_context ctx;
    mbedtls_entropy_init(&ctx);
    unsigned char bytes[32]={0};
    int result=mbedtls_entropy_func(&ctx,bytes,sizeof(bytes));
    mbedtls_entropy_free(&ctx);
    bool ok=fail?result!=0:result==0;
    return rngCalls>0&&ok;
}
int main(void)
{
    gfxInitDefault();
    FILE *f=fopen("sdmc:/ra-native-tls-probe.txt.tmp","wb");
    if(!f){gfxExit();return 1;}
    bool ok=true;
    const curl_version_info_data *v=curl_version_info(CURLVERSION_NOW);
    bool tls=v&&(v->features&CURL_VERSION_SSL)&&v->ssl_version&&strstr(v->ssl_version,"mbedTLS");
    fprintf(f,"RA native TLS probe v1\nlibcurl Mbed TLS backend: %s\n",tls?"PASS":"FAIL");ok &= tls;
    bool real=Entropy(false),failed=Entropy(true);
    fprintf(f,"System RNG through linked Mbed TLS: %s\nRNG failure propagated: %s\n",real?"PASS":"FAIL",failed?"PASS":"FAIL");ok&=real&&failed;
    static const uint8_t dummy[]={1,2,3,4};
    CtrRaTls ca={dummy,sizeof(dummy)};
    char *body=NULL;size_t n=0;bool cancel=false;
    int status=CtrRaHttp_Post("r=awardachievement&a=1",&body,&n,&cancel,&ca);
    bool blocked=status==RC_API_SERVER_RESPONSE_CLIENT_ERROR&&!body&&!n;
    fprintf(f,"Award rejected before network: %s\n",blocked?"PASS":"FAIL");ok&=blocked;
    fprintf(f,"END %s\n",ok?"PASS":"FAIL");
    bool saved=fflush(f)==0;
    if(fclose(f)!=0)saved=false;
    if(saved)rename("sdmc:/ra-native-tls-probe.txt.tmp","sdmc:/ra-native-tls-probe.txt");
    while(aptMainLoop()){hidScanInput();if(hidKeysDown()&KEY_START)break;gspWaitForVBlank();}
    gfxExit();return ok&&saved?0:1;
}
