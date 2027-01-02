/* Test the actual device controller, UI actions, native worker and vault
 * together. Only keyboard input, game memory and HTTP response are fixtures.
 * No real user account, game data, network or real save directory. */
#include <3ds.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "3ds_ra_device.h"
#include "3ds_ra_game.h"
#include "3ds_ra_compat.h"
#include "3ds_ra_http.h"
#include "3ds_ra_vault.h"
#include "3ds_platform.h"
#include "3ds_bottom.h"
#include "ra_fixture.h"

static char directory[80];
static uint8_t direct[4],pointer[4],live[4];
static unsigned login,sets,history,unexpected,passwordLogins,tokenLogins;
static unsigned prompts,clears,resumes,registered;
static bool keyboardMismatch;
static void (*shutdownHook)(void);
static const char *const inputs[]={
    NULL, /* cancel explicit sign-in */
    "Fixture","MockPassword",
    "fixture phrase one","fixture phrase two", /* reject mismatch */
    "fixture phrase one","fixture phrase one", /* save */
    "wrong fixture phrase", /* wrong vault passphrase */
    "Fixture","MockPassword", /* session-only sign-in with vault present */
    "fixture phrase one" /* unlock encrypted token */
};

SwkbdButton __wrap_swkbdInputText(SwkbdState *state,char *buf,size_t size)
{
    (void)state;
    const char *value=prompts<sizeof(inputs)/sizeof(inputs[0])?inputs[prompts]:NULL;
    if(prompts>=sizeof(inputs)/sizeof(inputs[0]))keyboardMismatch=true;
    ++prompts;
    if(!value||strlen(value)>=size){
        if(size)buf[0]=0;
        return SWKBD_BUTTON_LEFT;
    }
    memcpy(buf,value,strlen(value)+1);
    return SWKBD_BUTTON_CONFIRM;
}
void CtrInput_Clear(void){++clears;}
void CtrBottom_OnResume(void){++resumes;}
void CtrPlatform_AtShutdown(void (*stop)(void)){++registered;shutdownHook=stop;}
void CtrPlatform_SuppressHeapYield(bool suppressed){(void)suppressed;}
void CtrLog_Write(CtrLogCategory category,const char *format,...){(void)category;(void)format;}
void *__real_malloc(size_t n){return malloc(n);}
void *__real_memalign(size_t align,size_t n){return memalign(align,n);}
void CtrRaCompat_Refresh(void){}
const char *CtrRaCompat_Label(void){return "Fixture context";}
uint32_t CtrRaCompat_Observed(void){return 0;}
const char *RaHardwareVaultDirectory(void){return directory;}
FILE *CtrFs_OpenData(const char *name,const char *mode)
{
    char path[128];
    if(!directory[0]||!name||strchr(name,'/')||strchr(name,'\\')||strstr(name,".."))return NULL;
    int n=snprintf(path,sizeof(path),"%s%s",directory,name);
    return n>=0&&(size_t)n<sizeof(path)?fopen(path,mode):NULL;
}
const char *CtrRaGame_Hash(void){return fakeHash;}
bool CtrRaGame_Build(CtrRaGameMemory *m)
{
    memset(m,0,sizeof(*m));
    CtrRaMemory_Init(&m->map);
    m->trainerId[0]=1;
    m->save1Pointer[0]=1;m->save2Pointer[0]=2;m->storagePointer[0]=3;
    return CtrRaMemory_Add(&m->map,0x02000010,direct,4)&&
        CtrRaMemory_Add(&m->map,0x03000020,pointer,4)&&
        CtrRaMemory_Add(&m->map,0x0200010c,live,4)&&
        CtrRaMemory_GuestPointer(0x02000100,4,0x1000,0x100c,128,pointer);
}
int __wrap_CtrRaHttp_Post(const char *post,char **body,size_t *size,const bool *cancel,void *userdata)
{
    (void)userdata;
    if(CtrRaAsync_Cancelled(cancel))return RC_API_SERVER_RESPONSE_CLIENT_ERROR;
    const char *response=NULL;
    if(!CtrRaProtocol_PostAllowed(post))goto reject;
    if(!strcmp(post,"r=login2&u=Fixture&p=MockPassword")){
        ++login;++passwordLogins;
        response="{\"Success\":true,\"User\":\"Fixture\",\"Token\":\"FakeToken\",\"Score\":0,\"Messages\":0}";
    }else if(!strcmp(post,"r=login2&u=Fixture&t=FakeToken")){
        ++login;++tokenLogins;
        response="{\"Success\":true,\"User\":\"Fixture\",\"Token\":\"FakeToken\",\"Score\":0,\"Messages\":0}";
    }else if(!strcmp(post,"r=achievementsets&u=Fixture&t=FakeToken&m=0123456789abcdef0123456789abcdef")){
        ++sets;response=fakeSet;
    }else if(!strcmp(post,"r=unlocks&u=Fixture&t=FakeToken&g=999999&h=0")){
        ++history;response="{\"Success\":true,\"UserUnlocks\":[2]}";
    }else if(!strcmp(post,"r=unlocks&u=Fixture&t=FakeToken&g=999999&h=1")){
        ++history;response="{\"Success\":true,\"UserUnlocks\":[]}";
    }else goto reject;
    *body=strdup(response);
    if(!*body)return RC_API_SERVER_RESPONSE_CLIENT_ERROR;
    *size=strlen(*body);return 200;
reject:
    ++unexpected;return RC_API_SERVER_RESPONSE_CLIENT_ERROR;
}

static bool Frame(bool gameplay)
{
    if(!aptMainLoop())return false;
    CtrRaDevice_Frame(gameplay);
    gfxFlushBuffers();gfxSwapBuffers();gspWaitForVBlank();return true;
}
static bool WaitRows(void)
{
    for(unsigned i=0;i<1200;++i){
        if(!Frame(true))return false;
        if(CtrRaDevice_Rows(0,NULL,0)==3)
            return !strcmp(CtrRaDevice_Status(),"Preview only - no points earned");
    }
    return false;
}
static bool WaitAction(const char *action,bool vault)
{
    for(unsigned i=0;i<3600;++i){
        if(!Frame(true))return false;
        if(!strcmp(vault?CtrRaDevice_VaultAction():CtrRaDevice_Action(),action))return true;
    }
    return false;
}
static bool Row(uint32_t id,const char *progress,uint8_t unlocked)
{
    CtrRaRow rows[3];
    size_t n=CtrRaDevice_Rows(0,rows,3);
    for(size_t i=0;i<n&&i<3;++i)
        if(rows[i].id==id)return !strcmp(rows[i].progress,progress)&&rows[i].unlocked==unlocked;
    return false;
}
static bool SameVault(const uint8_t expected[CTR_RA_VAULT_BYTES])
{
    return CtrRaVaultStore_VerifyPrimary(directory,expected);
}
static bool SignOut(const char *expected)
{
    CtrRaDevice_Account();
    return WaitAction(expected,false)&&!CtrRaDevice_Rows(0,NULL,0)&&!CtrRaDevice_Notice();
}
static bool NoPlaintext(const uint8_t *bytes,size_t count,const char *needle)
{
    size_t n=strlen(needle);
    for(size_t i=0;i+n<=count;++i)if(!memcmp(bytes+i,needle,n))return false;
    return true;
}
int main(void)
{
    gfxInitDefault();consoleInit(GFX_TOP,NULL);
    char scratch[80];
    int n=snprintf(scratch,sizeof(scratch),"sdmc:/ra-device-test-%llu",
                   (unsigned long long)svcGetSystemTick());
    bool made=n>0&&(size_t)n<sizeof(scratch)-1&&mkdir(scratch,0700)==0;
    if(made){memcpy(directory,scratch,(size_t)n);directory[n]='/';directory[n+1]=0;}
    bool initial=made&&CtrRaDevice_Available()&&CtrRaDevice_VaultAvailable()&&
        !strcmp(CtrRaDevice_Action(),"SIGN IN")&&!strcmp(CtrRaDevice_VaultAction(),"SAVE");
    if(initial)CtrRaDevice_Account();
    bool cancel=initial&&prompts==1&&!strcmp(CtrRaDevice_Action(),"SIGN IN")&&!login;
    if(cancel)CtrRaDevice_Account();
    bool signin=cancel&&WaitRows()&&Row(2,"Earned",RC_CLIENT_ACHIEVEMENT_UNLOCKED_SOFTCORE);
    if(signin){direct[0]=7;live[0]=9;}
    bool candidate=signin;
    for(unsigned i=0;candidate&&i<4;++i)candidate=Frame(true);
    candidate=candidate&&Row(1,"Preview met",0)&&CtrRaDevice_Notice();
    bool paused=candidate&&Frame(false)&&!strcmp(CtrRaDevice_Status(),"Preview paused - memory unavailable");
    if(paused){CtrRaDevice_GameReset();direct[0]=0;live[0]=0;paused=Frame(true)&&!Row(1,"Preview met",0)&&Row(2,"Earned",RC_CLIENT_ACHIEVEMENT_UNLOCKED_SOFTCORE);}
    if(paused)CtrRaDevice_Vault();
    bool mismatch=paused&&!CtrRaVaultStore_Exists(directory)&&
        !strcmp(CtrRaDevice_Status(),"Vault passphrase not confirmed");
    if(mismatch)CtrRaDevice_Vault();
    uint8_t encrypted[CTR_RA_VAULT_BYTES]={0};
    bool save=mismatch&&WaitAction("FORGET",true)&&CtrRaVaultStore_Read(directory,encrypted)&&
        NoPlaintext(encrypted,sizeof(encrypted),"MockPassword")&&NoPlaintext(encrypted,sizeof(encrypted),"FakeToken")&&
        NoPlaintext(encrypted,sizeof(encrypted),"Fixture")&&SameVault(encrypted);
    bool signedout=save&&SignOut("UNLOCK")&&CtrRaDevice_CanSessionLogin();
    if(signedout)CtrRaDevice_Account();
    bool wrong=signedout&&WaitAction("UNLOCK",false)&&!CtrRaDevice_Rows(0,NULL,0)&&
        !strcmp(CtrRaDevice_Status(),"Vault locked or memory unavailable")&&SameVault(encrypted)&&login==1;
    if(wrong)CtrRaDevice_SessionLogin();
    bool sessiononly=wrong&&WaitRows()&&SameVault(encrypted)&&SignOut("UNLOCK");
    if(sessiononly)CtrRaDevice_Account();
    bool unlocked=sessiononly&&WaitRows()&&Row(2,"Earned",RC_CLIENT_ACHIEVEMENT_UNLOCKED_SOFTCORE)&&
        SameVault(encrypted)&&SignOut("UNLOCK");
    if(unlocked)CtrRaDevice_Vault();
    bool forgot=unlocked&&!CtrRaVaultStore_Exists(directory)&&
        !strcmp(CtrRaDevice_Action(),"SIGN IN")&&!strcmp(CtrRaDevice_VaultAction(),"SAVE");
    bool cleanup=made&&forgot&&rmdir(scratch)==0;
    bool counters=login==3&&passwordLogins==2&&tokenLogins==1&&sets==3&&history==6&&!unexpected&&
        prompts==11&&clears==prompts&&resumes==prompts&&!keyboardMismatch&&registered==1&&shutdownHook;
    if(shutdownHook)shutdownHook();
    CtrRa_Wipe(encrypted,sizeof(encrypted));
    bool pass=initial&&cancel&&signin&&candidate&&paused&&mismatch&&save&&signedout&&wrong&&sessiononly&&unlocked&&forgot&&cleanup&&counters;
    FILE *r=fopen("sdmc:/ra-native-device-probe.txt.tmp","wb");
    if(r){
        fprintf(r,"RA native device integration v1\ninitial=%s cancel=%s signin=%s candidate=%s paused_reset=%s\n"
                  "mismatch=%s encrypted_save=%s signed_out=%s wrong_passphrase=%s session_only=%s token_unlock=%s forget=%s cleanup=%s\n"
                  "requests login=%u password=%u token=%u definitions=%u history=%u unexpected=%u prompts=%u\nEND %s\n",
                  initial?"PASS":"FAIL",cancel?"PASS":"FAIL",signin?"PASS":"FAIL",candidate?"PASS":"FAIL",paused?"PASS":"FAIL",
                  mismatch?"PASS":"FAIL",save?"PASS":"FAIL",signedout?"PASS":"FAIL",wrong?"PASS":"FAIL",sessiononly?"PASS":"FAIL",
                  unlocked?"PASS":"FAIL",forgot?"PASS":"FAIL",cleanup?"PASS":"FAIL",login,passwordLogins,tokenLogins,sets,history,unexpected,prompts,
                  pass?"PASS":"FAIL");
        bool written=fflush(r)==0&&!ferror(r);
        if(fclose(r)!=0)written=false;
        if(written)written=rename("sdmc:/ra-native-device-probe.txt.tmp","sdmc:/ra-native-device-probe.txt")==0;
        pass=pass&&written;
    }else pass=false;
    printf("Native device integration: %s\n",pass?"PASS":"FAIL");
    while(aptMainLoop()){hidScanInput();if(hidKeysDown()&KEY_START)break;gspWaitForVBlank();}
    gfxExit();return pass?0:1;
}
