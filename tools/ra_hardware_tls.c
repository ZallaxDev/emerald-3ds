/* Optional public TLS smoke for a physical hardware diagnostic only.
 * This is not an achievement API request. There are no credentials,
 * redirects, uploads, account reads or writes. */
#include <3ds.h>
#include <stdio.h>
#include "ra_hardware_tls.h"
#include "ra_tls_roots.h"

static bool Check(FILE *file)
{
    static const char url[]="https://retroachievements.org/";
    if (R_FAILED(httpcInit(0))) {
        if(file)fputs("TLS optional: HTTP service unavailable\n",file);
        return false;
    }
    bool ok=false;
    for(size_t i=0;i<sizeof(roots)/sizeof(roots[0]);++i){
        httpcContext ctx;
        Result result=httpcOpenContext(&ctx,HTTPC_METHOD_HEAD,url,0);
        u32 status=0;
        if(R_SUCCEEDED(result)){
            result=httpcSetSSLClearOpt(&ctx,SSLCOPT_DisableVerify | SSLCOPT_TLSv10);
            if(R_SUCCEEDED(result))
                result=httpcAddTrustedRootCA(&ctx,roots[i].der,roots[i].size);
            if(R_SUCCEEDED(result))
                result=httpcAddRequestHeaderField(&ctx,"User-Agent","Emerald3DS/0.1.0-preview.1 (Nintendo 3DS) diagnostic/3");
            if(R_SUCCEEDED(result)) result=httpcBeginRequest(&ctx);
            if(R_SUCCEEDED(result))
                result=httpcGetResponseStatusCodeTimeout(&ctx,&status,UINT64_C(5000000000));
            if(R_FAILED(result)) httpcCancelConnection(&ctx);
            httpcCloseContext(&ctx);
        }
        if(file){
            fprintf(file,"TLS root %s: result=%08lx status=%lu\n",roots[i].name,
                    (unsigned long)(u32)result,(unsigned long)status);
            fflush(file);
        }
        if(R_SUCCEEDED(result)&&status>=100&&status<=599){ok=true;break;}
    }
    httpcExit();
    return ok;
}

void RaHardwareTls_Offer(FILE *file)
{
    printf("\nOptional network smoke:\nA: public RetroAchievements TLS HEAD\nB: skip (or wait 15 sec)\nNo account or game data sent.\n");
    bool tryNetwork=false;
    for(unsigned i=0;i<900 && aptMainLoop();++i){
        hidScanInput();
        u32 keys=hidKeysDown();
        if(keys&KEY_B)break;
        if(keys&KEY_A){tryNetwork=true;break;}
        gfxFlushBuffers();gfxSwapBuffers();gspWaitForVBlank();
    }
    if(!tryNetwork){
        if(file){fputs("TLS optional: SKIPPED\n",file);fflush(file);}
        printf("TLS skipped.\n");return;
    }
    printf("Checking public HTTPS response...\n");gfxFlushBuffers();gfxSwapBuffers();
    bool ok=Check(file);
    if(file){fprintf(file,"TLS optional: %s\n",ok?"PASS":"NOT VERIFIED");fflush(file);}
    printf("TLS optional: %s\n",ok?"PASS":"NOT VERIFIED");
}
