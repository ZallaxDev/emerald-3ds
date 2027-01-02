/* Standalone ARM11 test only. Connects exclusively to ephemeral localhost
 * servers created by the host runner; no game, account or public network. */
#include <3ds.h>
#include <malloc.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "3ds_ra_http.h"

int CtrRaHttp_TestLocal(const char *,const char *,char **,size_t *,const bool *,const CtrRaTls *);
void CtrPlatform_SuppressHeapYield(bool suppressed){(void)suppressed;}
void *__real_malloc(size_t size){return malloc(size);}
void *__real_memalign(size_t align,size_t size){return memalign(align,size);}

static bool ReadCA(const char *path,uint8_t *buf,size_t cap,CtrRaTls *ca)
{
    FILE *f=fopen(path,"rb");
    if(!f)return false;
    size_t n=fread(buf,1,cap,f);
    bool ok=n>0&&n<cap&&feof(f)&&!ferror(f);
    if(fclose(f)!=0)ok=false;
    if(ok){ca->rootDer=buf;ca->rootSize=(uint32_t)n;}
    return ok;
}

static bool Request(unsigned port,const CtrRaTls *ca,bool positive)
{
    char url[64],*body=NULL;
    size_t n=0;
    bool cancel=false;
    if(!port||port>65535)return false;
    int len=snprintf(url,sizeof(url),"https://localhost:%u/",port);
    if(len<=0||(size_t)len>=sizeof(url))return false;
    /* Strictly synthetic recognized read-only request, no real identifiers. */
    const char post[]="r=achievementsets&u=Fixture&t=DummyToken&m=0123456789abcdef0123456789abcdef";
    int rc=CtrRaHttp_TestLocal(url,post,&body,&n,&cancel,ca);
    bool ok=positive?(rc==200&&n==2&&body&&!memcmp(body,"ok",2)):
                     (rc==RC_API_SERVER_RESPONSE_CLIENT_ERROR&&!body&&!n);
    if(body){CtrRa_Wipe(body,n);free(body);}
    return ok;
}

int main(void)
{
    gfxInitDefault();
    unsigned ports[3]={0}; char trailing=0;
    FILE *f=fopen("sdmc:/ra-tls-fixture-ports.txt","r");
    bool ready=f&&fscanf(f,"%u %u %u %c",&ports[0],&ports[1],&ports[2],&trailing)==3;
    if(f&&fclose(f)!=0)ready=false;
    static uint8_t root[16384],other[16384];
    CtrRaTls trusted={0},untrusted={0};
    ready=ready&&ReadCA("sdmc:/ra-tls-fixture-root.pem",root,sizeof(root),&trusted)
               &&ReadCA("sdmc:/ra-tls-fixture-other.pem",other,sizeof(other),&untrusted);
    FILE *r=fopen("sdmc:/ra-native-tls-loopback.txt.tmp","wb");
    if(!r){gfxExit();return 1;}
    bool good=ready&&Request(ports[0],&trusted,true);
    bool wrong=ready&&Request(ports[1],&trusted,false);
    bool expired=ready&&Request(ports[2],&trusted,false);
    bool unknown=ready&&Request(ports[0],&untrusted,false);
    bool recovery=ready&&Request(ports[0],&trusted,true);
    bool pass=good&&wrong&&expired&&unknown&&recovery;
    fprintf(r,"RA native TLS loopback v1\nTrusted HTTPS: %s\nWrong hostname rejected: %s\nExpired certificate rejected: %s\nUnknown CA rejected: %s\nTrusted HTTPS recovery: %s\nEND %s\n",good?"PASS":"FAIL",wrong?"PASS":"FAIL",expired?"PASS":"FAIL",unknown?"PASS":"FAIL",recovery?"PASS":"FAIL",pass?"PASS":"FAIL");
    bool saved=fflush(r)==0;
    if(fclose(r)!=0)saved=false;
    if(saved)rename("sdmc:/ra-native-tls-loopback.txt.tmp","sdmc:/ra-native-tls-loopback.txt");
    while(aptMainLoop()){hidScanInput();if(hidKeysDown()&KEY_START)break;gspWaitForVBlank();}
    gfxExit();return pass&&saved?0:1;
}
