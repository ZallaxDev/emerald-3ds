/* Code-only ARM11 test of the real session and asynchronous queue.
 * Fake credentials and rules; never creates a socket or plays a game. */
#include <3ds.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "3ds_ra_session.h"
#include "ra_fixture.h"

typedef struct {
    unsigned login, sets, history, unexpected;
    bool retryFirst, blockHistory, historyStarted;
} Mock;

static int Http(const char *post,char **body,size_t *size,const bool *cancel,void *userdata)
{
    Mock *m=userdata;
    if(!CtrRaProtocol_PostAllowed(post)) { ++m->unexpected; return RC_API_SERVER_RESPONSE_CLIENT_ERROR; }
    const char *response=NULL;
    if(!strncmp(post,"r=login2&",9)) {
        ++m->login;
        response="{\"Success\":true,\"User\":\"Fixture\",\"Token\":\"FakeToken\",\"Score\":0,\"Messages\":0}";
    } else if(!strncmp(post,"r=achievementsets&",18)) {
        if(++m->sets==1&&m->retryFirst) return RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR;
        response=fakeSet;
    } else if(!strncmp(post,"r=unlocks&",10)) {
        ++m->history;
        if(m->blockHistory) {
            __atomic_store_n(&m->historyStarted,true,__ATOMIC_RELEASE);
            while(!CtrRaAsync_Cancelled(cancel)) svcSleepThread(1000000);
            return RC_API_SERVER_RESPONSE_CLIENT_ERROR;
        }
        response=post[strlen(post)-1]=='0'?"{\"Success\":true,\"UserUnlocks\":[2]}":"{\"Success\":true,\"UserUnlocks\":[]}";
    } else { ++m->unexpected; return RC_API_SERVER_RESPONSE_CLIENT_ERROR; }
    *body=strdup(response);
    if(!*body) return RC_API_SERVER_RESPONSE_CLIENT_ERROR;
    *size=strlen(*body);
    return 200;
}
static bool Frame(CtrRaSession *s,uint64_t *now)
{
    if(!aptMainLoop()) return false;
    CtrRaSession_Frame(s,*now+=100);
    gfxFlushBuffers();gfxSwapBuffers();gspWaitForVBlank();
    return true;
}
static bool Frames(CtrRaSession *s,uint64_t *now,unsigned count)
{
    for(unsigned i=0;i<count;++i) if(!Frame(s,now))return false;
    return true;
}
static bool Row(CtrRaSession *s,uint32_t id,const char *state,uint8_t unlocked)
{
    CtrRaRow rows[3];
    size_t total=CtrRaSession_Rows(s,0,rows,3);
    for(size_t i=0;i<total&&i<3;++i)
        if(rows[i].id==id) return !strcmp(rows[i].progress,state)&&rows[i].unlocked==unlocked;
    return false;
}
static bool Close(CtrRaSession *s)
{
    for(unsigned i=0;i<300;++i) {
        if(CtrRaSession_Close(s))return true;
        gfxFlushBuffers();gfxSwapBuffers();gspWaitForVBlank();
    }
    return false;
}

int main(void)
{
    gfxInitDefault();consoleInit(GFX_TOP,NULL);
    const char *temp="sdmc:/ra-native-session-probe.tmp";
    const char *final="sdmc:/ra-native-session-probe.txt";
    FILE *f=fopen(temp,"wb");
    if(f){fprintf(f,"RA native synthetic session probe v1\n");fflush(f);}
    uint8_t direct[4]={0},pointer[4]={0},live[4]={0};
    CtrRaMemory map;CtrRaMemory_Init(&map);
    bool valid=CtrRaMemory_Add(&map,0x02000010,direct,4)&&
        CtrRaMemory_Add(&map,0x03000020,pointer,4)&&
        CtrRaMemory_Add(&map,0x0200010c,live,4)&&
        CtrRaMemory_GuestPointer(0x02000100,4,0x1000,0x100c,128,pointer);
    Mock m={.retryFirst=true};
    CtrRaSession *s=valid?CtrRaSession_Create(&map,fakeHash,Http,&m):NULL;
    uint64_t now=0;
    bool ready=false, earned=false, candidate=false, reset=false, newGame=false, relocated=false, closed=false;
    if(s&&CtrRaSession_Login(s,"Fixture","MockPassword",false)) {
        CtrRaGameContext ctx={{1,2,3,4},{1,0,0,2},{2,0,0,2},{3,0,0,2}};
        CtrRaSession_ObserveGame(s,&ctx);
        for(unsigned i=0;i<300&&CtrRaSession_Status(s)!=CTR_RA_VIEWING;++i)if(!Frame(s,&now))break;
        ready=CtrRaSession_Status(s)==CTR_RA_VIEWING&&m.login==1&&m.sets==2&&m.history==2&&!m.unexpected;
        earned=ready&&Row(s,2,"Earned",RC_CLIENT_ACHIEVEMENT_UNLOCKED_SOFTCORE);
        direct[0]=7;live[0]=9;
        candidate=ready&&Frames(s,&now,4)&&Row(s,1,"Preview met",0)&&
            CtrRaSession_Notice(s)&&Row(s,2,"Earned",RC_CLIENT_ACHIEVEMENT_UNLOCKED_SOFTCORE);
        CtrRaSession_GameReset(s);CtrRaSession_ObserveGame(s,&ctx);
        reset=Frames(s,&now,4)&&!Row(s,1,"Preview met",0)&&!CtrRaSession_Notice(s)&&
            Row(s,2,"Earned",RC_CLIENT_ACHIEVEMENT_UNLOCKED_SOFTCORE);
        direct[0]=0;Frames(s,&now,2);direct[0]=7;Frames(s,&now,2);
        reset=reset&&Row(s,1,"Preview met",0);
        ctx.trainer[0]=9;CtrRaSession_ObserveGame(s,&ctx);
        newGame=Frames(s,&now,4)&&!Row(s,1,"Preview met",0)&&!CtrRaSession_Notice(s);
        direct[0]=0;Frames(s,&now,2);direct[0]=7;ctx.storage[0]=8;CtrRaSession_ObserveGame(s,&ctx);
        relocated=Frames(s,&now,4)&&!Row(s,1,"Preview met",0)&&!CtrRaSession_Notice(s);
    }
    if(s)closed=Close(s);
    Mock blocked={.blockHistory=true};
    bool cancellation=false;
    if(closed) {
        direct[0]=0;live[0]=0;now=0;
        s=CtrRaSession_Create(&map,fakeHash,Http,&blocked);
        if(s&&CtrRaSession_Login(s,"Fixture","FakeToken",true)) {
            for(unsigned i=0;i<300&&!__atomic_load_n(&blocked.historyStarted,__ATOMIC_ACQUIRE);++i)
                if(!Frame(s,&now))break;
            bool pending=__atomic_load_n(&blocked.historyStarted,__ATOMIC_ACQUIRE)&&
                CtrRaSession_Status(s)==CTR_RA_LOADING&&!CtrRaSession_Rows(s,0,NULL,0);
            cancellation=Close(s)&&pending&&blocked.login==1&&blocked.sets==1&&blocked.history==1&&!blocked.unexpected;
        } else if(s)Close(s);
    }
    bool ok=ready&&earned&&candidate&&reset&&newGame&&relocated&&closed&&cancellation;
    if(f){
        fprintf(f,"initial/retry=%s earned=%s candidate=%s reset=%s new_game=%s relocation=%s closed=%s cancelled=%s\n",
                ready?"PASS":"FAIL",earned?"PASS":"FAIL",candidate?"PASS":"FAIL",reset?"PASS":"FAIL",
                newGame?"PASS":"FAIL",relocated?"PASS":"FAIL",closed?"PASS":"FAIL",cancellation?"PASS":"FAIL");
        fprintf(f,"requests login=%u definitions=%u history=%u unexpected=%u\n",m.login,m.sets,m.history,m.unexpected);
        fprintf(f,"cancel requests login=%u definitions=%u history=%u unexpected=%u\n",
                blocked.login,blocked.sets,blocked.history,blocked.unexpected);
        bool written=fprintf(f,"END %s\n",ok?"PASS":"FAIL")>0 && fflush(f)==0 && !ferror(f);
        if(fclose(f)!=0)written=false;
        if(written)written=rename(temp,final)==0;
        if(!written)remove(temp);
        ok=ok&&written;
    } else ok=false;
    printf("Native session probe: %s\n",ok?"PASS":"FAIL");
    while(aptMainLoop()){
        hidScanInput();if(hidKeysDown()&KEY_START)break;
        gfxFlushBuffers();gfxSwapBuffers();gspWaitForVBlank();
    }
    gfxExit();return ok?0:1;
}
