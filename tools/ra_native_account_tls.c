/* ROM-free native session integration. The only transport endpoint is a
 * disposable loopback HTTPS server with synthetic credentials and rules. */
#include <3ds.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "3ds_ra_session.h"
#include "3ds_ra_http.h"
static const char fakeHash[]="0123456789abcdef0123456789abcdef";

int CtrRaHttp_TestLocal(const char *,const char *,char **,size_t *,const bool *,const CtrRaTls *);
void CtrPlatform_SuppressHeapYield(bool suppressed){(void)suppressed;}
void *__real_malloc(size_t size){return malloc(size);}
void *__real_memalign(size_t align,size_t size){return memalign(align,size);}

static const char *marker="sdmc:/ra-account-history-inflight";
typedef struct {
    char url[64];
    CtrRaTls tls;
    unsigned login,sets,history,unexpected;
} Fixture;

static bool Configure(Fixture *f)
{
    unsigned port=0;char trailing=0;
    FILE *p=fopen("sdmc:/ra-account-fixture-port.txt","r");
    bool ok=p&&fscanf(p,"%u %c",&port,&trailing)==1&&port>0&&port<=65535;
    if(p&&fclose(p)!=0)ok=false;
    if(!ok)return false;
    int n=snprintf(f->url,sizeof(f->url),"https://localhost:%u/",port);
    if(n<=0||(size_t)n>=sizeof(f->url))return false;
    static uint8_t root[16384];
    p=fopen("sdmc:/ra-account-fixture-root.pem","rb");
    if(!p)return false;
    size_t size=fread(root,1,sizeof(root),p);
    ok=size>0&&size<sizeof(root)&&feof(p)&&!ferror(p);
    if(fclose(p)!=0)ok=false;
    f->tls.rootDer=root;f->tls.rootSize=(uint32_t)size;
    return ok;
}
static int Http(const char *post,char **body,size_t *size,const bool *cancel,void *userdata)
{
    Fixture *f=userdata;
    if(!CtrRaProtocol_PostAllowed(post)){
        ++f->unexpected;return RC_API_SERVER_RESPONSE_CLIENT_ERROR;
    }
    if(!strncmp(post,"r=login2&",9))++f->login;
    else if(!strncmp(post,"r=achievementsets&",18))++f->sets;
    else if(!strncmp(post,"r=unlocks&",10))++f->history;
    else {++f->unexpected;return RC_API_SERVER_RESPONSE_CLIENT_ERROR;}
    return CtrRaHttp_TestLocal(f->url,post,body,size,cancel,&f->tls);
}
static bool Frame(CtrRaSession *s,uint64_t *now)
{
    if(!aptMainLoop())return false;
    CtrRaSession_Frame(s,*now+=100);
    gfxFlushBuffers();gfxSwapBuffers();gspWaitForVBlank();
    return true;
}
static bool Wait(CtrRaSession *s,uint64_t *now,CtrRaStatus status)
{
    for(unsigned i=0;i<1800&&CtrRaSession_Status(s)!=status;++i){
        if(CtrRaSession_Status(s)==CTR_RA_ERROR&&status!=CTR_RA_ERROR)return false;
        if(!Frame(s,now))return false;
    }
    return CtrRaSession_Status(s)==status;
}
static bool Close(CtrRaSession *s)
{
    for(unsigned i=0;i<600;++i){
        if(CtrRaSession_Close(s))return true;
        gfxFlushBuffers();gfxSwapBuffers();gspWaitForVBlank();
    }
    return false;
}
static bool Row(CtrRaSession *s,uint32_t id,const char *state,uint8_t unlocked)
{
    CtrRaRow rows[3];
    size_t total=CtrRaSession_Rows(s,0,rows,3);
    for(size_t i=0;i<total&&i<3;++i)
        if(rows[i].id==id)return !strcmp(rows[i].progress,state)&&rows[i].unlocked==unlocked;
    return false;
}
static bool HasMarker(void)
{
    FILE *m=fopen(marker,"rb");
    if(!m)return false;
    fclose(m);return true;
}
static bool Credentials(CtrRaSession *s)
{
    char user[65]={0},token[257]={0};
    bool ok=CtrRaSession_Credentials(s,user,sizeof(user),token,sizeof(token))&&
        !strcmp(user,"Fixture")&&!strcmp(token,"FakeToken");
    CtrRa_Wipe(user,sizeof(user));CtrRa_Wipe(token,sizeof(token));
    return ok;
}

int main(void)
{
    gfxInitDefault();consoleInit(GFX_TOP,NULL);
    uint8_t direct[4]={0},pointer[4]={0},live[4]={0};
    CtrRaMemory map;CtrRaMemory_Init(&map);
    Fixture f={0};
    bool configured=Configure(&f)&&CtrRaMemory_Add(&map,0x02000010,direct,4)&&
        CtrRaMemory_Add(&map,0x03000020,pointer,4)&&
        CtrRaMemory_Add(&map,0x0200010c,live,4)&&
        CtrRaMemory_GuestPointer(0x02000100,4,0x1000,0x100c,128,pointer);
    uint64_t now=0;
    CtrRaGameContext ctx={{1,2,3,4},{1,0,0,2},{2,0,0,2},{3,0,0,2}};
    CtrRaSession *s=configured?CtrRaSession_Create(&map,fakeHash,Http,&f):NULL;
    bool bad=false,login=false,earned=false,candidate=false,closed=false,cancelled=false,recovered=false;
    if(s){
        CtrRaSession_ObserveGame(s,&ctx);
        bad=CtrRaSession_Login(s,"Fixture","WrongPassword",false)&&
            Wait(s,&now,CTR_RA_ERROR)&&!CtrRaSession_Rows(s,0,NULL,0);
        /* A failed password must not be automatically resubmitted. */
        for(unsigned i=0;bad&&i<60;++i)bad=Frame(s,&now);
        bad=bad&&f.login==1&&f.sets==0&&f.history==0;
        login=bad&&CtrRaSession_Login(s,"Fixture","MockPassword",false)&&
            Wait(s,&now,CTR_RA_VIEWING)&&Credentials(s)&&f.login==2&&f.sets==2&&f.history==2;
        earned=login&&Row(s,2,"Earned",RC_CLIENT_ACHIEVEMENT_UNLOCKED_SOFTCORE);
        direct[0]=7;live[0]=9;
        candidate=earned;
        for(unsigned i=0;candidate&&i<4;++i)candidate=Frame(s,&now);
        candidate=candidate&&Row(s,1,"Preview met",0)&&CtrRaSession_Notice(s);
        closed=Close(s);
    }
    if(closed&&candidate){
        direct[0]=0;live[0]=0;now=0;
        s=CtrRaSession_Create(&map,fakeHash,Http,&f);
        if(s&&CtrRaSession_Login(s,"Fixture","FakeToken",true)){
            CtrRaSession_ObserveGame(s,&ctx);
            /* The server creates this marker only after receiving the
             * history POST and starting a deliberately incomplete response. */
            bool pending=false;
            for(unsigned i=0;i<1800;++i){
                if(!Frame(s,&now))break;
                if(HasMarker()){
                    pending=CtrRaSession_Status(s)==CTR_RA_LOADING&&!CtrRaSession_Rows(s,0,NULL,0);
                    break;
                }
                if(CtrRaSession_Status(s)==CTR_RA_ERROR)break;
            }
            cancelled=Close(s)&&pending&&f.login==3&&f.sets==3&&f.history==3;
        } else if(s)Close(s);
    }
    if(cancelled){
        now=0;
        s=CtrRaSession_Create(&map,fakeHash,Http,&f);
        if(s&&CtrRaSession_Login(s,"Fixture","FakeToken",true)){
            CtrRaSession_ObserveGame(s,&ctx);
            recovered=Wait(s,&now,CTR_RA_VIEWING)&&Credentials(s)&&
                Row(s,2,"Earned",RC_CLIENT_ACHIEVEMENT_UNLOCKED_SOFTCORE)&&
                !Row(s,1,"Preview met",0)&&!CtrRaSession_Notice(s);
            recovered=Close(s)&&recovered;
        } else if(s)Close(s);
    }
    bool ok=bad&&login&&earned&&candidate&&closed&&cancelled&&recovered&&
        f.login==4&&f.sets==4&&f.history==5&&!f.unexpected;
    FILE *r=fopen("sdmc:/ra-native-account-tls.txt.tmp","wb");
    if(r){
        fprintf(r,"RA native account TLS v1\nbad_password=%s login_retry=%s earned=%s preview_only=%s close=%s in_flight_cancel=%s token_recovery=%s\n",
                bad?"PASS":"FAIL",login?"PASS":"FAIL",earned?"PASS":"FAIL",candidate?"PASS":"FAIL",
                closed?"PASS":"FAIL",cancelled?"PASS":"FAIL",recovered?"PASS":"FAIL");
        fprintf(r,"requests login=%u definitions=%u history=%u unexpected=%u\nEND %s\n",
                f.login,f.sets,f.history,f.unexpected,ok?"PASS":"FAIL");
        bool saved=fflush(r)==0&&!ferror(r);
        if(fclose(r)!=0)saved=false;
        if(saved)saved=rename("sdmc:/ra-native-account-tls.txt.tmp","sdmc:/ra-native-account-tls.txt")==0;
        ok=ok&&saved;
    }else ok=false;
    printf("Native account TLS: %s\n",ok?"PASS":"FAIL");
    while(aptMainLoop()){hidScanInput();if(hidKeysDown()&KEY_START)break;gspWaitForVBlank();}
    gfxExit();return ok?0:1;
}
