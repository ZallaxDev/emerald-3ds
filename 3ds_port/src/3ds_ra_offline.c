/* Developer-only local offline replay. No networking, credentials, account or award
 * code; input is an explicitly supplied authentic rule file on isolated SD. */
#include "3ds_data_paths.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <stdbool.h>
#include "rc_runtime_types.h"
#include "3ds_ra_game.h"
#include "3ds_log.h"

#define MAX_RULES 512
#define MAX_RULE_LINE 65580
#define MAX_RULE_MEM (6u * 1024u * 1024u)
typedef struct {
    uint32_t id, first, deniedFrames, deniedCount, deniedAddress, deniedWidth;
    void *mem;
    rc_trigger_t *trigger;
} OfflineRule;
static OfflineRule rules[MAX_RULES];
static unsigned count,frames;
static bool initialized,ready;
typedef struct {
    const CtrRaMemory *map;
    uint32_t denied, address, width;
} ReadContext;

static uint32_t Peek(uint32_t address,uint32_t width,void *ud)
{
    ReadContext *ctx=ud;
    uint8_t bytes[4];
    if (!width || width>4 || CtrRaMemory_Read(ctx->map,address,bytes,width)!=width) {
        if (!ctx->denied) {ctx->address=address;ctx->width=width;}
        ++ctx->denied;
        return 0;
    }
    uint32_t value=0;
    for (uint32_t i=0;i<width;++i) value|=(uint32_t)bytes[i]<<(i*8);
    return value;
}

static bool Load(void)
{
    /* A single explicit input; no account state or credential file. */
    FILE *f=fopen(CTR_DATA_DIR "ra-offline-rules.txt","rb");
    if(!f)return false;
    char *line=malloc(MAX_RULE_LINE);
    if(!line){fclose(f);return false;}
    bool ok=fgets(line,MAX_RULE_LINE,f)&&!strcmp(line,"RA_RULES 1\n");
    size_t total=0;
    while(ok&&fgets(line,MAX_RULE_LINE,f)){
        size_t len=strlen(line);
        if(!len||line[len-1]!='\n'||count==MAX_RULES){ok=false;break;}
        line[--len]=0;
        char *tab=strchr(line,'\t'),*end;
        if(!tab){ok=false;break;}
        *tab++=0;
        if (!*line || strspn(line,"0123456789")!=strlen(line)) {ok=false;break;}
        unsigned long id=strtoul(line,&end,10);
        if(*end||!id||id>UINT32_MAX||!*tab){ok=false;break;}
        for(unsigned i=0;i<count;++i)if(rules[i].id==id)ok=false;
        int size=rc_trigger_size(tab);
        if(!ok||size<=0||(size_t)size>MAX_RULE_MEM-total){ok=false;break;}
        void *memory=malloc((size_t)size);
        if(!memory){ok=false;break;}
        rc_trigger_t *trigger=rc_parse_trigger(memory,tab,NULL,0);
        if(!trigger){free(memory);ok=false;break;}
        rules[count++]=(OfflineRule){.id=(uint32_t)id,.mem=memory,.trigger=trigger};
        total+=(size_t)size;
    }
    ok=ok&&!ferror(f)&&count>0;
    fclose(f);free(line);
    if(!ok){for(unsigned i=0;i<count;++i)free(rules[i].mem);count=0;return false;}
    CtrLog_Write(CTR_LOG_GAME,"RA offline replay: %u rules, %lu bytes; no network", count,(unsigned long)total);
    return true;
}
static void Report(void)
{
    const char *path=CTR_DATA_DIR "ra-offline-result.txt";
    const char *tmp=CTR_DATA_DIR "ra-offline-result.tmp";
    FILE *f=fopen(tmp,"wb");if(!f)return;
    bool ok=fprintf(f,"RA_OFFLINE_RESULT 1 %u %u\n",frames,count)>0;
    for(unsigned i=0;ok&&i<count;++i){
        OfflineRule *r=&rules[i];
        ok=fprintf(f,"R %lu %lu %lu %lu %08lx %lu\n",(unsigned long)r->id,
          (unsigned long)r->first,(unsigned long)r->deniedFrames,(unsigned long)r->deniedCount,
          (unsigned long)r->deniedAddress,(unsigned long)r->deniedWidth)>0;
    }
    if(ok)ok=fprintf(f,"END %u %u\n",frames,count)>0&&fflush(f)==0&&!ferror(f);
    if(fclose(f))ok=false;
    if(!ok||rename(tmp,path)!=0)remove(tmp);
}
void CtrRaOffline_Frame(void)
{
    if(!initialized){initialized=true;ready=Load();}
    if(!ready)return;
    CtrRaGameMemory memory;
    if(!CtrRaGame_Build(&memory))return;
    ++frames;
    bool changed=false;
    for(unsigned i=0;i<count;++i){
        OfflineRule *r=&rules[i];
        if(r->first)continue;
        ReadContext ctx={.map=&memory.map};
        int state=rc_evaluate_trigger(r->trigger,Peek,&ctx,NULL);
        if(ctx.denied){
            if(!r->deniedFrames){r->deniedAddress=ctx.address;r->deniedWidth=ctx.width;}
            ++r->deniedFrames;r->deniedCount+=ctx.denied;
        }
        if(state==RC_TRIGGER_STATE_TRIGGERED) {
            r->first=frames;
            /* Local report only; a denied read is never a validated result. */
            CtrLog_Write(CTR_LOG_GAME,"RA offline candidate ID %lu at frame %u; denied frames %lu",
                         (unsigned long)r->id,frames,(unsigned long)r->deniedFrames);
            changed=true;
        }
    }
    if(changed||frames==1||frames%240==0)Report();
}
