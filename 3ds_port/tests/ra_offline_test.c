/* Synthetic actual-rcheevos regression for the local-only replay. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "3ds_ra_game.h"
#include "3ds_log.h"
void CtrRaOffline_Frame(void);
static uint8_t changing,already=1;
bool CtrRaGame_Build(CtrRaGameMemory *m) {
    CtrRaMemory_Init(&m->map);
    return CtrRaMemory_Add(&m->map,0x03000000,&changing,1)
        && CtrRaMemory_Add(&m->map,0x03000002,&already,1);
}
void CtrLog_Write(CtrLogCategory category,const char *fmt,...) {
    (void)category;(void)fmt;
}
int main(void) {
    char path[]="/tmp/ra-offline-test-XXXXXX";
    assert(mkdtemp(path));assert(chdir(path)==0);
    assert(mkdir("sdmc:",0700)==0);
    assert(mkdir("sdmc:/3ds",0700)==0);
    assert(mkdir("sdmc:/3ds/emerald3ds",0700)==0);
    FILE *f=fopen("sdmc:/3ds/emerald3ds/ra-offline-rules.txt","wb");assert(f);
    /* These deliberately synthetic definitions exercise only the runtime.
     * Positive transition, denied address, and already-true load. */
    fputs("RA_RULES 1\n1\t0xH000000=1\n2\t0xH000001=0\n3\t0xH000002=1\n",f);assert(fclose(f)==0);
    CtrRaOffline_Frame();changing=1;
    for(unsigned i=1;i<240;++i)CtrRaOffline_Frame();
    f=fopen("sdmc:/3ds/emerald3ds/ra-offline-result.txt","rb");assert(f);
    unsigned frames,count;assert(fscanf(f,"RA_OFFLINE_RESULT 1 %u %u\n",&frames,&count)==2);
    assert(frames==240&&count==3);
    for(unsigned id=1;id<=3;id++){
        unsigned actual,first,denied,reads,address,width;
        assert(fscanf(f,"R %u %u %u %u %x %u\n",&actual,&first,&denied,&reads,&address,&width)==6);
        assert(actual==id);
        if(id==1)assert(first>0&&denied==0);
        if(id==2)assert(denied==240&&reads>=240&&address==1&&width==1);
        if(id==3)assert(first==0&&denied==0);
    }
    assert(fscanf(f,"END %u %u",&frames,&count)==2&&frames==240&&count==3);
    assert(fclose(f)==0);
    assert(unlink("sdmc:/3ds/emerald3ds/ra-offline-rules.txt")==0);
    assert(unlink("sdmc:/3ds/emerald3ds/ra-offline-result.txt")==0);
    assert(rmdir("sdmc:/3ds/emerald3ds")==0);assert(rmdir("sdmc:/3ds")==0);
    assert(rmdir("sdmc:")==0);assert(chdir("/tmp")==0);assert(rmdir(path)==0);
    puts("Offline replay: positive, denied, and already-true load passed");
    return 0;
}
