/* Standalone opt-in public HTTPS HEAD, no game or account. */
#include <3ds.h>
#include <curl/curl.h>
#include <malloc.h>
#include <stdlib.h>
#include <stdio.h>
#include "3ds_ra_http.h"
#include RA_TLS_CA_HEADER
static const CtrRaTls tls={sRaRootDer,sizeof(sRaRootDer)};
int CtrRaHttp_ProbePublic(const CtrRaTls *,const bool *);
void CtrPlatform_SuppressHeapYield(bool suppressed){(void)suppressed;}
void *__real_malloc(size_t size){return malloc(size);}
void *__real_memalign(size_t align,size_t size){return memalign(align,size);}
int main(void)
{
    gfxInitDefault();consoleInit(GFX_TOP,NULL);
    printf("RA modern TLS diagnostic\nNo account/ROM/awards.\nA: verify public HTTPS\nB: exit without network.\n");
    bool run=false,chosen=false;
    while(aptMainLoop()){
        hidScanInput();u32 key=hidKeysDown();
        if(key&KEY_A){run=true;chosen=true;break;}
        if(key&KEY_B){chosen=true;break;}
        gfxFlushBuffers();gfxSwapBuffers();gspWaitForVBlank();
    }
    FILE *f=fopen("sdmc:/ra-modern-tls.txt.tmp","wb");
    if(!f){printf("Cannot write SD report.\n");goto end;}
    const curl_version_info_data *v=curl_version_info(CURLVERSION_NOW);
    fprintf(f,"RA modern TLS hardware v2\nBackend: %s / %s\n",v&&v->version?v->version:"unknown",v&&v->ssl_version?v->ssl_version:"unknown");
    if(run){
        printf("Connecting to public homepage...\n");gfxFlushBuffers();gfxSwapBuffers();
        bool cancel=false;
        int result=CtrRaHttp_ProbePublic(&tls,&cancel);
        fprintf(f,"Public unauthenticated HEAD: %s\nHTTP result: %d\n",
                result>=200&&result<=599?"PASS":"NOT VERIFIED",result);
        printf("HTTPS: %s (%d)\n",result>=200&&result<=599?"PASS":"NOT VERIFIED",result);
    }else fprintf(f,"Public unauthenticated HEAD: SKIPPED\n");
    fputs("END\n",f);
    bool saved=fflush(f)==0;
    if(fclose(f)!=0)saved=false;
    if(saved)rename("sdmc:/ra-modern-tls.txt.tmp","sdmc:/ra-modern-tls.txt");
    else printf("Report write failed.\n");
end:
    if(chosen){
        printf("Send ra-modern-tls.txt\nPress START to exit.\n");
        while(aptMainLoop()){hidScanInput();if(hidKeysDown()&KEY_START)break;gspWaitForVBlank();}
    }
    gfxExit();return 0;
}
