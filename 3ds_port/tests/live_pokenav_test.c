#include <assert.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include "3ds_live_nav.h"
typedef uint8_t u8, bool8;
typedef uint16_t u16;
typedef uint32_t u32;
#define TRUE 1
#define FALSE 0
#define EOS 255
#define PARTY_SIZE 6
#define TOTAL_BOXES_COUNT 14
#define IN_BOX_COUNT 30
#define TRAINERS_COUNT 10
#define MC_HEADER_COUNT 3
#define REMATCH_TABLE_ENTRIES 7
#define MAPSEC_NONE 99
#define ARRAY_COUNT(a) (sizeof(a)/sizeof((a)[0]))
#define CTR_TEXT(a,...) a
enum { FLAG_ADDED_MATCH_CALL_TO_POKENAV, FLAG_SYS_RIBBON_GET };
enum { MON_DATA_SANITY_HAS_SPECIES, MON_DATA_SANITY_IS_EGG, MON_DATA_SANITY_IS_BAD_EGG,
       MON_DATA_NICKNAME, MON_DATA_COOL, MON_DATA_BEAUTY, MON_DATA_CUTE, MON_DATA_SMART,
       MON_DATA_TOUGH, MON_DATA_COOL_RIBBON, MON_DATA_BEAUTY_RIBBON, MON_DATA_CUTE_RIBBON,
       MON_DATA_SMART_RIBBON, MON_DATA_TOUGH_RIBBON, MON_DATA_RIBBON_COUNT };
typedef struct { unsigned fields[MON_DATA_RIBBON_COUNT+1]; u8 name[16]; } Mon;
static Mon gPlayerParty[PARTY_SIZE], boxes[TOTAL_BOXES_COUNT][IN_BOX_COUNT];
static unsigned gPlayerPartyCount, storageReads, partyReads;
static void *gPokemonStoragePtr = boxes;
static bool8 flags[2];
static bool8 FlagGet(unsigned flag) { return flags[flag]; }
static u32 GetMonData(Mon *m, int field, ...) {
    if (field == MON_DATA_SANITY_HAS_SPECIES) ++partyReads;
    if (field == MON_DATA_NICKNAME) {
        va_list ap; va_start(ap, field); memcpy(va_arg(ap,u8*),m->name,16); va_end(ap);
    }
    return m->fields[field];
}
static u32 GetBoxMonDataAt(u8 box,u8 slot,int field) {
    assert(box<TOTAL_BOXES_COUNT && slot<IN_BOX_COUNT);
    if (field == MON_DATA_SANITY_HAS_SPECIES) ++storageReads;
    return boxes[box][slot].fields[field];
}
static void GetBoxMonNickAt(u8 box,u8 slot,u8 *dest) { memcpy(dest,boxes[box][slot].name,16); }
static const u8 *Ascii(const char *a) {
    static u8 buf[64]; size_t n=strlen(a); assert(n<sizeof(buf));
    memcpy(buf,a,n);buf[n]=EOS;return buf;
}
static const u8 *GetBoxNamePtr(u8 box) { assert(box<TOTAL_BOXES_COUNT); return Ascii("BOX"); }
static void CopyText(u8 *dst, size_t size, const u8 *src) {
    size_t i=0; if(src) while(i+1<size && src[i]!=EOS) {dst[i]=src[i]; ++i;} dst[i]=EOS;
}
static struct { u8 trainerName[8], trainerClass; } gTrainers[TRAINERS_COUNT];
static const u8 gTrainerClassNames[][8]={{'C',EOS}};
static struct { u8 trainerRematches[REMATCH_TABLE_ENTRIES]; } save, *gSaveBlock1Ptr=&save;
static bool8 MatchCall_GetEnabled(u16 id) { return id==0; }
static void MatchCall_GetNameAndDesc(u16 id,const u8 **desc,const u8 **name) {
    static const u8 d[]={'D',EOS}, n[]={'A',EOS};assert(id==0);*desc=d;*name=n;
}
static u8 MatchCall_GetMapSec(u16 id) { return id; }
static u16 MatchCall_GetRematchTableIdx(u16 id) { return id; }
static bool8 MatchCall_HasRematchId(u16 id) { return id==0; }
static bool8 IsRematchEntryRegistered(u16 id) { return id==0 || id==1; }
static u32 GetTrainerIdxByRematchIdx(u16 id) { return id; }
static u8 GetMatchTableMapSectionId(u16 id) { return id; }
static void GetMapName(u8 *dst,u8 id,u8 unused) { (void)id;(void)unused;CopyText(dst,32,Ascii("MAP")); }
static CtrLiveNav sLiveNav;
static u8 sLiveNavHandoff;
static u16 sLiveNavHandoffFrames;
typedef struct {
    struct {
        u8 page, filter, rows, selectedRow, loading, pending, match, ribbons;
        u16 total, scroll;
        struct { u8 name[24], desc[18], value, ready; } row[LIVE_NAV_ROWS];
        u8 name[24], location[32], stats[5], ranks[5], ribbonCount, contactReady;
    } liveNav;
} ViewState;
#include "../src/3ds_bottom_live_nav.inc"
static void mon(Mon *m, unsigned val, unsigned ribbon, char name) {
    m->fields[MON_DATA_SANITY_HAS_SPECIES]=1;
    m->fields[MON_DATA_COOL]=val;
    m->fields[MON_DATA_RIBBON_COUNT]=ribbon;
    m->name[0]=name;m->name[1]=EOS;
}
static ViewState snap(void) { ViewState s={0}; SnapshotLiveNav(&s); return s; }
int main(void) {
    CtrLiveNav_Enter(&sLiveNav);
    CtrLiveNav_Request(&sLiveNav);
    assert(CtrLiveNav_Tick(&sLiveNav,true,true,false)==LIVE_NAV_STAY && sLiveNav.pending);
    assert(CtrLiveNav_Tick(&sLiveNav,true,true,true)==LIVE_NAV_OPEN);
    assert(CtrLiveNav_Tick(&sLiveNav,false,true,true)==LIVE_NAV_CANCEL && !sLiveNav.active);
    CtrLiveNav_Enter(&sLiveNav);CtrLiveNav_Request(&sLiveNav);
    for(int i=0;i<LIVE_NAV_ACTION_TIMEOUT;++i) assert(CtrLiveNav_Tick(&sLiveNav,true,true,false)==LIVE_NAV_STAY);
    assert(!sLiveNav.pending);
    assert(CtrLiveNav_Tick(&sLiveNav,true,false,true)==LIVE_NAV_CANCEL);
    assert(CtrLiveNav_MainRow(LIVE_NAV_CONDITION,false,false,3)==1);
    assert(CtrLiveNav_MainRow(LIVE_NAV_CONTACTS,true,false,4)==2);
    assert(CtrLiveNav_MainRow(LIVE_NAV_RIBBONS,true,true,5)==3);
    assert(CtrLiveNav_MainRow(LIVE_NAV_RIBBONS,true,true,4)==-1);
    assert(CtrLiveNav_MainRow(LIVE_NAV_CONTACTS,false,false,4)==-1);
    CtrLiveNav_Enter(&sLiveNav);CtrLiveNav_Move(&sLiveNav,426,INT_MAX);
    assert(sLiveNav.selected==425 && sLiveNav.scroll==421);
    CtrLiveNav_Move(&sLiveNav,426,INT_MIN);assert(!sLiveNav.selected && !sLiveNav.scroll);
    CtrLiveNav_Move(&sLiveNav,0,1);assert(!sLiveNav.selected);
    gPlayerPartyCount=3;
    mon(&gPlayerParty[0],42,3,'P');mon(&gPlayerParty[1],100,0,'Q');
    mon(&gPlayerParty[2],255,99,'E');gPlayerParty[2].fields[MON_DATA_SANITY_IS_EGG]=1;
    mon(&boxes[0][0],100,4,'B');mon(&boxes[13][29],200,1,'Z');
    mon(&boxes[0][1],255,15,'X');boxes[0][1].fields[MON_DATA_SANITY_IS_BAD_EGG]=1;
    LiveNavReset();CtrLiveNav_Enter(&sLiveNav);
    assert(!snap().liveNav.total && !storageReads && !partyReads);
    CtrLiveNav_OpenPage(&sLiveNav,LIVE_NAV_CONDITION);
    ViewState s=snap();assert(s.liveNav.total==2 && s.liveNav.name[0]=='P' && partyReads==3 && !storageReads);
    sLiveNav.filter=LIVE_NAV_COOL;
    unsigned frames=0;
    do { unsigned before=storageReads; s=snap();assert(storageReads-before<=LIVE_NAV_SCAN_STEP); ++frames; assert(frames<=71); } while(s.liveNav.loading);
    assert(storageReads==420 && s.liveNav.total==4 && s.liveNav.name[0]=='Z');
    assert(s.liveNav.row[1].name[0]=='Q' && s.liveNav.row[2].name[0]=='B');
    s=snap();assert(storageReads==420 && partyReads==3);
    CtrLiveNav_OpenPage(&sLiveNav,LIVE_NAV_RIBBONS);
    assert(!snap().liveNav.total);
    flags[0]=flags[1]=1;
    s=snap();assert(s.liveNav.total==3 && s.liveNav.name[0]=='B');
    CtrLiveNav_OpenPage(&sLiveNav,LIVE_NAV_CONTACTS);
    gTrainers[1].trainerName[0]='T';gTrainers[1].trainerName[1]=EOS;
    assert(snap().liveNav.loading);
    s=snap();assert(s.liveNav.total==2 && s.liveNav.name[0]=='A' && s.liveNav.row[1].name[0]=='T');
    assert(!s.liveNav.contactReady);save.trainerRematches[0]=1;assert(snap().liveNav.contactReady);
    LiveNavReset();assert(!sLiveNav.active && !sLiveNavCache.contactCount && !sLiveNavCache.monsCount);
    puts("live PokéNav controller and actual incremental snapshot fixture passed");
}
