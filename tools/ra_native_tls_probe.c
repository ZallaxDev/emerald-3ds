/* ROM-free ARM11 test. No socket, public website, account or real award
 * request. Link the exact modern TLS portlibs and verify that checked
 * platform entropy, failure, recovery, and policy are enforced. */
#include <3ds.h>
#include <psa/crypto.h>
#include <psa/crypto_extra.h>
#include <mbedtls/platform_time.h>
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
    unsigned char bytes[32]={0};
    psa_status_t result=psa_crypto_init();
    if(result==PSA_SUCCESS)result=psa_generate_random(bytes,sizeof(bytes));
    mbedtls_psa_crypto_free();
    bool ok=fail?result!=PSA_SUCCESS:result==PSA_SUCCESS;
    return rngCalls>0&&ok;
}
int main(void)
{
    gfxInitDefault();
    FILE *f=fopen("sdmc:/ra-native-tls-probe.txt.tmp","wb");
    if(!f){gfxExit();return 1;}
    bool ok=true;
    const curl_version_info_data *v=curl_version_info(CURLVERSION_NOW);
    bool tls=v&&(v->features&CURL_VERSION_SSL)&&v->ssl_version&&strstr(v->ssl_version,"mbedTLS/4.3.0")&&strcmp(v->version,"8.24.0")==0;
    fprintf(f,"RA native TLS probe v2\nlibcurl Mbed TLS backend: %s\n",tls?"PASS":"FAIL");ok &= tls;
    bool real=Entropy(false),failed=Entropy(true);
    fprintf(f,"System RNG through linked Mbed TLS: %s\nRNG failure propagated: %s\n",real?"PASS":"FAIL",failed?"PASS":"FAIL");ok&=real&&failed;
    forceFailure=true; rngCalls=0;
    CURLcode init=curl_global_init(CURL_GLOBAL_DEFAULT);
    bool initFail=init!=CURLE_OK && rngCalls>0;
    if(init==CURLE_OK)curl_global_cleanup();
    forceFailure=false; rngCalls=0;
    init=curl_global_init(CURL_GLOBAL_DEFAULT);
    unsigned char sample[32]={0};
    bool recovery=init==CURLE_OK && rngCalls>0 && psa_generate_random(sample,sizeof(sample))==PSA_SUCCESS;
    CURL *easy=init==CURLE_OK?curl_easy_init():NULL;
    CURLcode proxy=easy?curl_easy_setopt(easy,CURLOPT_PROXY,"http://127.0.0.1:1"):CURLE_OK;
    CURLcode netrc=easy?curl_easy_setopt(easy,CURLOPT_NETRC,(long)CURL_NETRC_REQUIRED):CURLE_OK;
    bool stripped=easy&&(proxy==CURLE_UNKNOWN_OPTION||proxy==CURLE_NOT_BUILT_IN)
                      &&(netrc==CURLE_UNKNOWN_OPTION||netrc==CURLE_NOT_BUILT_IN);
    if(easy)curl_easy_cleanup(easy);
    if(init==CURLE_OK)curl_global_cleanup();
    fprintf(f,"Curl init rejects RNG failure: %s\nCurl init recovery: %s\nProxy/netrc compiled out: %s\n",
            initFail?"PASS":"FAIL",recovery?"PASS":"FAIL",stripped?"PASS":"FAIL");
    ok &= stripped;
    ok &= initFail && recovery;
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
