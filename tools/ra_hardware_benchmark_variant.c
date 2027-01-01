/* Standalone synthetic diagnostic. No ROM, save data, account or network.
 * Compiled twice with the same evaluator and different reviewed span lookup
 * implementations. Do not link this into a release. */
#include "ra_hardware_benchmark.h"
#include "3ds_ra_preview.h"
#include "rc_error.h"
#include <3ds.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef RA_BENCH_ENTRY
#error RA_BENCH_ENTRY required
#endif

typedef struct {
    CtrRaMemory map;
    uint8_t bytes[RA_BENCH_REGIONS][64];
    uint32_t timings[RA_BENCH_FRAMES];
    const char *set;
    unsigned requests, completed, events;
    bool unexpected;
} Work;

static void Transport(const rc_api_request_t *request, rc_client_server_callback_t callback,
                      void *data, void *user)
{
    Work *w=user;
    const char *body=NULL;
    ++w->requests;
    if(request && request->post_data &&
       !strncmp(request->post_data,"r=login2&",9))
        body="{\"Success\":true,\"User\":\"Bench\",\"Token\":\"Mock\",\"Score\":0,\"Messages\":0}";
    else if(request && request->post_data &&
            !strncmp(request->post_data,"r=achievementsets&",18))
        body=w->set;
    if(!body){w->unexpected=true;body="{\"Success\":false,\"Error\":\"Offline benchmark only\"}";}
    const rc_api_server_response_t response={body,strlen(body),200};
    callback(&response,data);
}

static void RC_CCONV Done(int result,const char *message,rc_client_t *client,void *user)
{
    (void)message;(void)client;
    Work *w=user;
    if(result==RC_OK) ++w->completed;
    else w->unexpected=true;
}

static void Event(uint32_t id,const char *title,void *user)
{
    (void)id;(void)title;
    ++((Work*)user)->events;
}

static bool Build(Work *w,unsigned frame)
{
    CtrRaMemory_Init(&w->map);
    for(unsigned i=0;i<RA_BENCH_REGIONS;++i){
        unsigned r=(i*37u)%RA_BENCH_REGIONS;
        w->bytes[r][(frame+r)%63+1]=(uint8_t)((frame+i)%254u);
        if(!CtrRaMemory_Add(&w->map,RaBenchGuest(r),w->bytes[r],64))return false;
    }
    return w->map.count==RA_BENCH_REGIONS;
}

static uint32_t Us(uint64_t ticks)
{
    return (uint32_t)((ticks / SYSCLOCK_ARM11) * UINT64_C(1000000)
        + (ticks % SYSCLOCK_ARM11) * UINT64_C(1000000) / SYSCLOCK_ARM11);
}
static int Compare(const void *a,const void *b)
{
    uint32_t x=*(const uint32_t*)a,y=*(const uint32_t*)b;
    return (x>y)-(x<y);
}

RaBenchResult RA_BENCH_ENTRY(const char *set)
{
    RaBenchResult result={0};
    Work *w=calloc(1,sizeof(*w));
    CtrRaPreview *p=NULL;
    uint64_t mapTicks=0,evalTicks=0;
    if(!w)return result;
    w->set=set;
    if(!Build(w,0))goto done;
    p=CtrRaPreview_Create(&w->map,Transport,w,Event,w);
    if(!p)goto done;
    CtrRaPreview_Login(p,"Bench","Mock",Done,w);
    if(!CtrRaPreview_Load(p,"0123456789abcdef0123456789abcdef",Done,w))goto done;
    for(unsigned i=0;i<120;++i){
        if(!Build(w,i))goto done;
        CtrRaPreview_Frame(p);
    }
    rc_client_achievement_list_t *list=CtrRaPreview_List(p);
    if(list){
        for(unsigned i=0;i<list->num_buckets;++i)result.rows+=list->buckets[i].num_achievements;
        rc_client_destroy_achievement_list(list);
    }
    for(unsigned i=0;i<RA_BENCH_RULES;++i){
        CtrRaRuleStatus status;
        if(CtrRaPreview_RuleStatus(p,1000+i,&status)&&status.available)++result.active;
    }
    if(result.active!=RA_BENCH_RULES || result.rows!=RA_BENCH_RULES || w->completed!=2 || w->unexpected)goto done;
    for(unsigned i=0;i<RA_BENCH_FRAMES;++i){
        if((i%60)==0&&!aptMainLoop())goto done;
        uint64_t t0=svcGetSystemTick();
        if(!Build(w,i+120))goto done;
        uint64_t t1=svcGetSystemTick();
        CtrRaPreview_Frame(p);
        uint64_t t2=svcGetSystemTick();
        mapTicks+=t1-t0;
        evalTicks+=t2-t1;
        uint32_t us=Us(t2-t0);
        w->timings[i]=us;
        result.over4ms+=us>4000;result.over8ms+=us>8000;result.over16ms+=us>16000;
        if(us>result.peakUs)result.peakUs=us;
        ++result.frames;
    }
    qsort(w->timings,result.frames,sizeof(w->timings[0]),Compare);
    result.p95Us=w->timings[(result.frames*95+99)/100-1];
    result.mapAvgUs=Us(mapTicks/result.frames);
    result.evalAvgUs=Us(evalTicks/result.frames);
    result.totalAvgUs=Us((mapTicks+evalTicks)/result.frames);
    result.ok=true;
done:
    result.requests=w->requests;result.events=w->events;
    if(p){
        result.denied=(unsigned)CtrRaPreview_Denied(p,NULL,0,NULL);
        CtrRaPreview_Destroy(p);
    }
    result.ok=result.ok&&!w->unexpected&&result.requests==2&&result.events==0&&result.denied==0;
    free(w);
    return result;
}
