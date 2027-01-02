/* Exercise production allowlist and actual libcurl against local HTTPS. */
#include "3ds_ra_http.h"
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <pthread.h>
#include <unistd.h>
int CtrRaHttp_TestLocal(const char *,const char *,char **,size_t *,const bool *,const CtrRaTls *);
static const char payload[] = "r=achievementsets&u=Fixture&t=DummyToken&m=0123456789abcdef0123456789abcdef";
static void Protocol(void)
{
    static const char *const disallowed[] = {
        "r=awardachievement&a=1", "r=startsession&u=Fixture&t=DummyToken&g=123",
        "r=ping&u=Fixture&t=DummyToken&g=123", "r=submitlbentry&u=Fixture&t=DummyToken",
        "r=login2&u=Fixture&p=FakePassword&r=awardachievement",
        "r=login2&u=Fixture&p=FakePassword&%72=awardachievement",
        "r=login2&u=Fixture&p=FakePassword;r=awardachievement",
        "r=login2&u=Fixture&p=FakePassword&t=Extra",
        "r=login2&u=Fixture&u=Duplicate&p=FakePassword",
        "r=login2&u=Fixture&p=",
        "r=login2&u=Fixture&p=%",
        "r=login2&u=Fixture&p=%0",
        "r=login2&u=Fixture&p=%00",
        "r=login2&u=Fixture&p=%zz",
        "r=achievementsets&u=Fixture&t=DummyToken&m=0123456789abcdef0123456789abcdef&r=awardachievement",
        "r=achievementsets&u=Fixture&t=DummyToken&g=1&r=awardachievement",
        "r=achievementsets&u=Fixture&t=DummyToken&g=1&g=2",
        "r=achievementsets&u=Fixture&t=DummyToken&m=short",
        "r=achievementsets&u=Fixture&t=DummyToken&g=",
        "r=achievementsets&u=Fixture&t=DummyToken&g=-1",
        "r=unlocks&u=Fixture&t=DummyToken&g=123&h=0&r=awardachievement",
        "r=unlocks&u=Fixture&t=DummyToken&g=123&h=0&h=1",
        "r=unlocks&u=Fixture&t=DummyToken&g=123&h=2",
        "r=unlocks&u=Fixture&t=DummyToken&g=0&h=0",
        "r=unlocks&u=Fixture&t=DummyToken&g=4294967296&h=0",
        "r=unlocks&u=Fixture&p=DummyPassword&g=123&h=0", ""
    };

    static const uint8_t bogus[]={1,2,3,4};
    const CtrRaTls ca={bogus,sizeof(bogus)};
    bool cancel=false;char*body=NULL;size_t size=0;
    for(size_t i=0;i<sizeof(disallowed)/sizeof(disallowed[0]);++i){
        assert(!CtrRaProtocol_PostAllowed(disallowed[i]));
        assert(CtrRaHttp_Post(disallowed[i],&body,&size,&cancel,(void*)&ca)<0);
        assert(!body&&!size);
    }
    assert(CtrRaProtocol_PostAllowed("r=login2&u=Some+User&p=Complex%26r%3dPassword%3b%25"));
    assert(CtrRaProtocol_PostAllowed("r=login2&u=Fixture&t=DummyToken"));
    assert(CtrRaProtocol_PostAllowed(payload));
    assert(CtrRaProtocol_PostAllowed("r=achievementsets&u=Fixture&t=DummyToken&g=1"));
    assert(CtrRaProtocol_PostAllowed("r=unlocks&u=Fixture&t=DummyToken&g=123&h=0"));
    assert(CtrRaProtocol_PostAllowed("r=unlocks&u=Fixture&t=DummyToken&g=123&h=1"));
    assert(CtrRaHttp_Post(payload,&body,&size,&cancel,NULL)<0&&!body&&!size);
}
static void *Cancel(void *arg){
    usleep(150000);__atomic_store_n((bool*)arg,true,__ATOMIC_RELEASE);return NULL;
}
int main(int argc,char **argv)
{
    Protocol();
    if(argc==1){puts("Protocol guard passed");return 0;}
    assert(argc==6);
    FILE *f=fopen(argv[2],"rb");assert(f);
    assert(!fseek(f,0,SEEK_END));long n=ftell(f);
    assert(n>0&&n<=256*1024);rewind(f);
    uint8_t *ca=malloc((size_t)n);assert(ca);
    assert(fread(ca,1,(size_t)n,f)==(size_t)n);fclose(f);
    CtrRaTls tls={ca,(uint32_t)n};
    bool cancel=false;pthread_t thread;
    bool cancelling=!strcmp(argv[5],"cancel");
    if(cancelling)assert(!pthread_create(&thread,NULL,Cancel,&cancel));
    char *body=NULL;size_t size=0;
    int status=CtrRaHttp_TestLocal(argv[1],payload,&body,&size,&cancel,&tls);
    if(cancelling)assert(!pthread_join(thread,NULL));
    int wanted=atoi(argv[3]);size_t expected=(size_t)strtoul(argv[4],NULL,10);
    if(status!=wanted||size!=expected) fprintf(stderr,"got status %d size %zu expected %d/%zu\n",status,size,wanted,expected);
    assert(status==wanted&&size==expected);
    if(status<0)assert(!body);
    if(status>=0){assert(body&&body[size]==0);for(size_t i=0;i<size;++i)assert(body[i]=='x');}
    if(body){CtrRa_Wipe(body,size);free(body);}free(ca);
    return 0;
}
