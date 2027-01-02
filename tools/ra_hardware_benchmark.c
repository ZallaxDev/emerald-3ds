/* Code-only Nintendo 3DS benchmark. All rules are synthetic exercises.
 * No game assets, ROM, authentication, player data, or network. */
#include "ra_hardware_benchmark.h"
#include "3ds_ra_memory.h"
#ifdef RA_BENCH_VAULT
#include "ra_hardware_vault.h"
#endif
#include <3ds.h>
#ifdef RA_BENCH_TLS
#include "ra_hardware_tls.h"
#endif
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

uint32_t RaBenchGuest(unsigned r)
{
    return r<20 ? CTR_RA_IWRAM_BASE+r*256u : CTR_RA_EWRAM_BASE+(r-20)*1024u;
}

static uint32_t Flat(unsigned r,unsigned offset)
{
    uint32_t addr=RaBenchGuest(r);
    return r<20 ? addr-CTR_RA_IWRAM_BASE+offset
        : CTR_RA_IWRAM_SIZE+addr-CTR_RA_EWRAM_BASE+offset;
}

static bool Append(char **cursor,size_t *remaining,const char *fmt,...)
{
    va_list args;va_start(args,fmt);
    int n=vsnprintf(*cursor,*remaining,fmt,args);
    va_end(args);
    if(n<0||(size_t)n>=*remaining)return false;
    *cursor+=n;*remaining-=(size_t)n;
    return true;
}

char *RaBenchMakeSet(void)
{
    /* A deliberately mixed generic workload, with overlapping reads and
     * approximately seventeen thousand condition operands. None of the
     * definitions comes from a real achievement. The first guard can never
     * be satisfied by the changing fixture, so no event should occur. */
    const unsigned bins[][2]={{73,3},{51,10},{24,30},{37,100},{5,600},{5,1800}};
    size_t remaining=512*1024;
    char *data=malloc(remaining),*cursor=data;
    if(!data)return NULL;
    if(!Append(&cursor,&remaining,"{\"Success\":true,\"GameId\":999999,\"Title\":\"Offline benchmark\",\"ConsoleId\":5,\"ImageIconUrl\":\"https://example.invalid/icon.png\",\"RichPresenceGameId\":999999,\"RichPresencePatch\":\"\",\"Sets\":[{\"AchievementSetId\":111,\"GameId\":999999,\"Title\":null,\"Type\":\"core\",\"ImageIconUrl\":\"https://example.invalid/icon.png\",\"Achievements\":["))goto fail;
    unsigned id=1000;
    for(unsigned b=0;b<sizeof(bins)/sizeof(bins[0]);++b){
        for(unsigned n=0;n<bins[b][0];++n,++id){
            if(!Append(&cursor,&remaining,"%s{\"ID\":%u,\"Title\":\"Synthetic %u\",\"Description\":\"Offline benchmark\",\"Flags\":3,\"Points\":1,\"MemAddr\":\"0xH000000=255",id==1000?"":",",id,id))goto fail;
            for(unsigned c=1;c<bins[b][1];++c){
                unsigned r=(id*13+c*17)%RA_BENCH_REGIONS;
                unsigned offset=(id+c*7)%60;
                const char *width=c%3==0?"X":c%3==1?"H":"";
                if(!Append(&cursor,&remaining,"_0x%s%06lx=%u",width,(unsigned long)Flat(r,offset),(id+c)%128))goto fail;
            }
            if(!Append(&cursor,&remaining,"\",\"Author\":\"Benchmark\",\"BadgeName\":\"00001\",\"Created\":1,\"Modified\":1}"))goto fail;
        }
    }
    if(!Append(&cursor,&remaining,"],\"Leaderboards\":[]}]}"))goto fail;
    return data;
fail:
    free(data);return NULL;
}

static void Print(FILE *file,const char *label,RaBenchResult r)
{
    char line[256];
    snprintf(line,sizeof(line),"%s: %s, rows %u/%u, frames %u\nmap %lu us, eval %lu us, total %lu us\np95 %lu us, peak %lu us\n>4/8/16 ms: %u/%u/%u\nrequests %u, events %u, denied %u\n",
             label,r.ok?"PASS":"FAIL",r.active,r.rows,r.frames,
             (unsigned long)r.mapAvgUs,(unsigned long)r.evalAvgUs,(unsigned long)r.totalAvgUs,
             (unsigned long)r.p95Us,(unsigned long)r.peakUs,r.over4ms,r.over8ms,r.over16ms,r.requests,r.events,r.denied);
    printf("%s",line);
    if(file){fputs(line,file);fflush(file);}
}

int main(void)
{
    gfxInitDefault();
    consoleInit(GFX_TOP,NULL);
    bool newer=false;
    Result model=APT_CheckNew3DS(&newer);
    const char *name=R_FAILED(model)?"unknown":newer?"New 3DS":"Old 3DS";
    printf("RA stress benchmark\nModel: %s\nNo ROM or account.\nFour phases may take minutes.\n",name);
#ifdef RA_BENCH_VAULT
    const char *reportName="ra-hardware-validation.txt";
#ifdef RA_BENCH_V3
    const unsigned version=3;
#else
    const unsigned version=2;
#endif
#else
    const char *reportName="ra-hardware-benchmark.txt";
    const unsigned version=1;
#endif
    char reportPath[64];
    snprintf(reportPath,sizeof(reportPath),"sdmc:/%s",reportName);
    FILE *file=fopen(reportPath,"wb");
    if(file){fprintf(file,"RA offline synthetic benchmark v%u; %s\n",version,name);fflush(file);}
    char *set=RaBenchMakeSet();
    bool ok=false;
    if(set){
#ifdef RA_BENCH_V3
        /* Request the same normal/fast modes on New 3DS as libctru and
         * production use. This API does not measure actual clock speed. */
        if (newer && R_SUCCEEDED(model)) osSetSpeedupEnable(false);
        printf("Normal CPU: previous build...\n");gfxFlushBuffers();gfxSwapBuffers();
        RaBenchResult a=RaBenchBaseline(set);Print(file,"Normal previous",a);
        printf("Normal CPU: page index...\n");gfxFlushBuffers();gfxSwapBuffers();
        RaBenchResult b=RaBenchOptimized(set);Print(file,"Normal optimized",b);
        if (newer && R_SUCCEEDED(model)) osSetSpeedupEnable(true);
        if (file) { fprintf(file,"Second CPU mode: %s\n",newer&&R_SUCCEEDED(model)?"New 3DS speedup requested":"normal (Old 3DS or unknown)"); fflush(file); }
        printf("Second mode: page index...\n");gfxFlushBuffers();gfxSwapBuffers();
        RaBenchResult c=RaBenchOptimized(set);Print(file,"Second optimized",c);
        printf("Second mode: previous build...\n");gfxFlushBuffers();gfxSwapBuffers();
        RaBenchResult d=RaBenchBaseline(set);Print(file,"Second previous",d);
        ok=a.ok&&b.ok&&c.ok&&d.ok;
        consoleClear();
        printf("RA safety checks: %s\n%s\nNormal: %lu -> %lu us\nSecond: %lu -> %lu us\n",
               ok?"PASS":"FAIL",name,(unsigned long)a.totalAvgUs,(unsigned long)b.totalAvgUs,
               (unsigned long)d.totalAvgUs,(unsigned long)c.totalAvgUs);
#else
        /* Counterbalance run order. No clock mode changes or background
         * network; each variant gets the identical deterministic workload. */
        printf("Baseline 1 running...\n");gfxFlushBuffers();gfxSwapBuffers();
        RaBenchResult a=RaBenchBaseline(set);Print(file,"Baseline 1",a);
        printf("Optimized 1 running...\n");gfxFlushBuffers();gfxSwapBuffers();
        RaBenchResult b=RaBenchOptimized(set);Print(file,"Optimized 1",b);
        printf("Optimized 2 running...\n");gfxFlushBuffers();gfxSwapBuffers();
        RaBenchResult c=RaBenchOptimized(set);Print(file,"Optimized 2",c);
        printf("Baseline 2 running...\n");gfxFlushBuffers();gfxSwapBuffers();
        RaBenchResult d=RaBenchBaseline(set);Print(file,"Baseline 2",d);
        ok=a.ok&&b.ok&&c.ok&&d.ok;
        consoleClear();
        printf("RA safety checks: %s\n%s\nBaseline avg %lu us\nOptimized avg %lu us\n",
               ok?"PASS":"FAIL",name,(unsigned long)((a.totalAvgUs+d.totalAvgUs)/2),
               (unsigned long)((b.totalAvgUs+c.totalAvgUs)/2));
#endif
    }else printf("Could not allocate fixture.\n");
    free(set);
#ifdef RA_BENCH_VAULT
    if(file){fprintf(file,"Memory benchmark: %s\n",ok?"PASS":"FAIL");fflush(file);}
    bool vaultOk=RaHardwareVault_Run(file);
    ok=ok&&vaultOk;
#endif
#ifdef RA_BENCH_TLS
    RaHardwareTls_Offer(file);
#endif
#ifdef RA_BENCH_V3
    if (newer && R_SUCCEEDED(model)) osSetSpeedupEnable(false);
#endif
    if(file){fprintf(file,"END %s\n",ok?"PASS":"FAIL");fclose(file);}
    printf("\n%s\nPress START to exit.\n",file?reportName:"SD report unavailable.");
    while(aptMainLoop()){
        hidScanInput();
        if(hidKeysDown()&KEY_START)break;
        gfxFlushBuffers();gfxSwapBuffers();gspWaitForVBlank();
    }
    gfxExit();return ok?0:1;
}

