#!/usr/bin/env python3
"""Run actual split override code on every audited original data set."""
import argparse
import os
from pathlib import Path
import subprocess
import sys
import tempfile


def main():
    p=argparse.ArgumentParser()
    p.add_argument("--tree",type=Path,required=True)
    p.add_argument("--cc",default="cc")
    p.add_argument("--sanitize",action="store_true")
    a=p.parse_args()
    tree=a.tree.resolve()
    marker=tree/".emerald3ds-locale"
    # The reproducibility audit applies to the pinned English templates;
    # localization may intentionally replace the underlying tables.
    if marker.is_file() and marker.read_text(encoding="utf-8").strip() in {
        "BPES experimental","BPEF experimental","BPEI experimental",
        "BPED experimental","BPEJ experimental","PT-BR",
    }:
        print("SKIP English source audit on localized tree; native code is still compiled")
        return
    sys.path.insert(0,str(tree/"tools"))
    from audit_split_trainers import Audit, DOMAIN_ORDER
    audit=Audit(tree).audit()
    assert (tree/"src/data/split_trainer_moves.h").read_text()==audit.render()
    changes={(d,k):(sp,old,new) for d,k,sp,old,new,_ in audit.changes}
    summary=audit.summary()
    assert summary["npc"]["updated_sets"]==81 and summary["npc"]["updated_moves"]==81
    assert summary["frontier"]["updated_sets"]==750
    assert sum(summary[d]["updated_sets"] for d in ("slateport","verdanturf","fallarbor"))==136
    assert summary["brain"]["updated_sets"]==36
    assert sum(x["updated_sets"] for x in summary.values())==1081
    assert sum(x["updated_moves"] for x in summary.values())==1140
    whole_keys={(d,k) for d,k,*_ in audit.whole_changes}
    assert len(whole_keys)>=225
    assert summary["npc"]["whole_set_moves"]==0
    role_keys={(d,k) for d,k,*_ in audit.role_changes}
    assert len(role_keys)>=130 and not role_keys & whole_keys
    assert all(d!="npc" for d,k,*_ in audit.role_changes)
    role_sets={(d,name) for d,k,sp,old,new,name in audit.role_changes}
    assert len(role_sets)==len(role_keys)
    assert not role_sets & {(d,name) for d,k,sp,old,new,name in audit.changes if (d,k) not in role_keys}
    final_keys={(d,k) for d,k,*_ in audit.final_changes}
    assert len(final_keys)==223 and not final_keys & (whole_keys | role_keys)
    assert all(d not in ("npc","hill") for d,k,*_ in audit.final_changes)
    final_sets={(d,name) for d,k,sp,old,new,name in audit.final_changes}
    assert len(final_sets)==len(final_keys)
    alternate_keys={(d,k) for d,k,*_ in audit.alternate_changes}
    alternate_sets={(d,name) for d,k,sp,old,new,name in audit.alternate_changes}
    assert len(alternate_keys)==222 and len(alternate_sets)==222
    assert not alternate_keys & (whole_keys | role_keys | final_keys)
    assert sum(d=="frontier" for d,k,*_ in audit.alternate_changes)==206
    assert sum(d in ("slateport","verdanturf","fallarbor") for d,k,*_ in audit.alternate_changes)==16
    assert not final_sets & {(d,name) for d,k,sp,old,new,name in audit.changes if (d,k) not in final_keys}
    assert not alternate_sets & {(d,name) for d,k,sp,old,new,name in audit.changes if (d,k) not in alternate_keys}
    assert all(improvement>0 for _,_,_,improvement,_ in audit.whole_metrics)
    by_name={(s.domain,s.name):s for s in audit.sets}
    # Named examples from the second competitive pass. Keep early story
    # tuning unchanged; later sets account for setup and lost coverage.
    for domain,name,old,new in [
        ("frontier","FRONTIER_MON_GENGAR_5","MOVE_FIRE_PUNCH","MOVE_SLUDGE_BOMB"),
        ("frontier","FRONTIER_MON_SCIZOR_2","MOVE_SILVER_WIND","MOVE_AERIAL_ACE"),
        ("frontier","FRONTIER_MON_AERODACTYL_2","MOVE_HYPER_BEAM","MOVE_DOUBLE_EDGE"),
        ("brain","PYRAMID_0_0","MOVE_ANCIENT_POWER","MOVE_ROCK_SLIDE"),
        ("hill","Expert_3_1_2","MOVE_HYPER_BEAM","MOVE_WATERFALL"),
        ("slateport","SLATEPORT_TENT_MON_LOUDRED","MOVE_UPROAR","MOVE_STOMP"),
        ("brain","DOME_1_0","MOVE_ICE_BEAM","MOVE_ICE_PUNCH"),
        ("slateport","SLATEPORT_TENT_MON_LINOONE","MOVE_HEADBUTT","MOVE_BODY_SLAM"),
        ("frontier","FRONTIER_MON_HOUNDOOM_1","MOVE_SHADOW_BALL","MOVE_CRUNCH"),
        ("frontier","FRONTIER_MON_TEDDIURSA","MOVE_FAINT_ATTACK","MOVE_CRUNCH"),
        ("brain","PIKE_1_2","MOVE_RETURN","MOVE_WATERFALL"),
        ("brain","DOME_1_1","MOVE_PSYCHIC","MOVE_ICE_PUNCH"),
        ("slateport","SLATEPORT_TENT_MON_BRELOOM","MOVE_TACKLE","MOVE_MACH_PUNCH"),
        ("slateport","SLATEPORT_TENT_MON_ZIGZAGOON_1","MOVE_ODOR_SLEUTH","MOVE_DIG"),
        ("slateport","SLATEPORT_TENT_MON_NINJASK_1","MOVE_DOUBLE_TEAM","MOVE_AERIAL_ACE"),
        ("verdanturf","VERDANTURF_TENT_MON_MIGHTYENA","MOVE_ODOR_SLEUTH","MOVE_BITE"),
        ("frontier","FRONTIER_MON_GYARADOS_4","MOVE_RETURN","MOVE_WATERFALL"),
        ("frontier","FRONTIER_MON_SALAMENCE_4","MOVE_DOUBLE_EDGE","MOVE_DRAGON_CLAW"),
        ("frontier","FRONTIER_MON_VENUSAUR_3","MOVE_SLUDGE_BOMB","MOVE_RAZOR_LEAF"),
        ("brain","PIKE_1_1","MOVE_SCREECH","MOVE_IRON_TAIL"),
        ("brain","DOME_0_1","MOVE_BRICK_BREAK","MOVE_DRAGON_DANCE"),
        ("slateport","SLATEPORT_TENT_MON_LOTAD","MOVE_SYNTHESIS","MOVE_WATER_PULSE"),
        ("verdanturf","VERDANTURF_TENT_MON_BARBOACH","MOVE_WATER_GUN","MOVE_WATERFALL"),
        ("frontier","FRONTIER_MON_SNEASEL_1","MOVE_ICY_WIND","MOVE_ICE_PUNCH"),
        ("frontier","FRONTIER_MON_KINGDRA_3","MOVE_HYDRO_PUMP","MOVE_WATERFALL"),
        ("frontier","FRONTIER_MON_TYRANITAR_10","MOVE_DOUBLE_EDGE","MOVE_CRUNCH"),
        ("frontier","FRONTIER_MON_RAIKOU_6","MOVE_SUBSTITUTE","MOVE_SWIFT"),
        ("slateport","SLATEPORT_TENT_MON_TRAPINCH_2","MOVE_FAINT_ATTACK","MOVE_ROCK_TOMB"),
        ("fallarbor","FALLARBOR_TENT_MON_NUZLEAF","MOVE_SWAGGER","MOVE_GIGA_DRAIN"),
    ]:
        s=by_name[domain,name]
        assert changes[domain,s.key+s.moves.index(old)]==(s.species,old,new)
    houndoom=by_name["frontier","FRONTIER_MON_HOUNDOOM_1"]
    assert "MOVE_CRUNCH" not in audit.legal(houndoom)
    assert "MOVE_CRUNCH" in audit.lineage_moves(houndoom.species,houndoom.level)
    teddiursa=by_name["frontier","FRONTIER_MON_TEDDIURSA"]
    assert "MOVE_CRUNCH" not in audit.lineage_moves(teddiursa.species,teddiursa.level)
    assert "MOVE_CRUNCH" in audit.facility_eggs(teddiursa)
    ralts=by_name["slateport","SLATEPORT_TENT_MON_RALTS"]
    assert ("slateport",ralts.key+ralts.moves.index("MOVE_PSYCHIC")) not in changes
    # The Japanese floors' second trainer starts at slot 3, after placeholders.
    assert changes["hill",4*192+1*24+3*4][0]=="SPECIES_WINGULL"
    assert changes["hill",4*192+1*24+4*4+2][0]=="SPECIES_NUMEL"
    # No unreviewed or illegal new moves; no duplicated moves, status move
    # replacements or changes to a species/item/level/EV/nature/party size.
    cases=[]
    for s in audit.sets:
        expected=s.moves.copy()
        for i,old in enumerate(s.moves):
            row=changes.get((s.domain,s.key+i))
            if row:
                sp,was,new=row
                assert sp==s.species and was==old and new in audit.legal(s,extended=s.domain!="npc")
                assert new not in s.moves and old!="MOVE_NONE" and new!="MOVE_NONE"
                key=(s.domain,s.key+i)
                if key in role_keys | final_keys | alternate_keys:
                    assert s.domain!="npc"
                    if key in final_keys:
                        assert s.domain!="hill"
                        assert old not in {"MOVE_QUICK_ATTACK","MOVE_MACH_PUNCH","MOVE_EXTREME_SPEED","MOVE_TRIPLE_KICK"}
                        assert not (old in {"MOVE_SWAGGER","MOVE_FLATTER"} and "MOVE_PSYCH_UP" in s.moves)
                    if s.item and s.item.endswith("CHOICE_BAND"):
                        assert audit.moves[new].category=="PHYSICAL"
                else:
                    assert audit.moves[old].category!="STATUS"
                    if key in whole_keys:
                        assert s.domain!="npc" and audit.moves[new].category in ("PHYSICAL","SPECIAL")
                    else:
                        assert audit.moves[old].category!=audit.moves[old].old_category
                expected[i]=new
        assert len(set(m for m in expected if m!="MOVE_NONE"))==sum(m!="MOVE_NONE" for m in expected)
        if s.domain in ("frontier","slateport"):
            # Factory converts Return to Frustration in its actual party
            # construction; a split override must never duplicate that slot.
            rental=["MOVE_FRUSTRATION" if x=="MOVE_RETURN" else x for x in expected if x!="MOVE_NONE"]
            assert len(rental)==len(set(rental)),s.name
        if s.domain!="npc":
            non_egg=audit.lineage_moves(s.species,s.level)
            egg_added=[new for i,new in enumerate(expected)
                       if (s.domain,s.key+i) in (whole_keys | role_keys | final_keys | alternate_keys) and new not in non_egg]
            if egg_added:
                assert len(egg_added)==1 and egg_added[0] in audit.facility_eggs(s)
                assert all(m=="MOVE_NONE" or m in non_egg for m in s.moves)
        d=DOMAIN_ORDER.index(s.domain)
        cases.append(f"{{{d},{s.key},{s.species},{{{','.join(s.moves)}}},{{{','.join(expected)}}}}},")
    source=(tree/"src/split_trainer_moves.c").read_text()
    implementation=source[source.index("/* Sparse immutable"):source.rindex("#endif")]
    prefix=r'''
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "constants/moves.h"
#include "constants/species.h"
#include "constants/battle_frontier_mons.h"
#include "constants/battle_tent_mons.h"
#define NUM_FRONTIER_FACILITIES 7
#define VAR_FRONTIER_FACILITY 1
#define VAR_FRONTIER_BATTLE_MODE 2
#define FRONTIER_FACILITY_TOWER 0
#define FRONTIER_MODE_LINK_MULTIS 3
static unsigned facility,mode;
static unsigned VarGet(unsigned key) { return key==VAR_FRONTIER_FACILITY?facility:mode; }
#define MAX_MON_MOVES 4
#define PARTY_SIZE 6
#define TRUE 1
#define FALSE 0
#define ARRAY_COUNT(a) (sizeof(a)/sizeof((a)[0]))
#define BATTLE_TYPE_LINK (1u<<1)
#define BATTLE_TYPE_RECORDED (1u<<24)
#define BATTLE_TYPE_RECORDED_LINK (1u<<25)
typedef uint16_t u16;
typedef uint8_t u8;
typedef uint8_t bool8;
static struct { bool inBattle; } gMain;
static uint32_t gBattleTypeFlags;
static bool enabled;
static bool8 MoveSplitEnabled(void) { return enabled; }
enum SplitFacilityPool { SPLIT_POOL_FRONTIER,SPLIT_POOL_SLATEPORT,SPLIT_POOL_VERDANTURF,SPLIT_POOL_FALLARBOR };
enum { MON_DATA_SPECIES, MON_DATA_MOVE1, MON_DATA_MOVE2, MON_DATA_MOVE3, MON_DATA_MOVE4, MON_DATA_PP_BONUSES };
struct Pokemon { u16 species, moves[4]; u8 bonuses; unsigned writes; };
static u16 GetMonData(struct Pokemon *m,int field)
{
    if(field==MON_DATA_SPECIES) return m->species;
    if(field==MON_DATA_PP_BONUSES) return m->bonuses;
    return m->moves[field-MON_DATA_MOVE1];
}
static void SetMonData(struct Pokemon *m,int field,const u8 *value)
{
    if(field!=MON_DATA_PP_BONUSES) abort();
    m->bonuses=*value;
}
static void SetMonMoveSlot(struct Pokemon *m,u16 move,u8 slot)
{
    m->moves[slot]=move;
    ++m->writes;
}
#define CHECK(x) do {if(!(x)){fprintf(stderr,"line %u case %u: %s\n",__LINE__,current,#x);exit(1);}}while(0)
static unsigned current;
'''
    suffix=r'''
struct Case { unsigned domain,base;u16 species,old[4],expected[4]; };
static const struct Case cases[] = {
'''+"\n".join(cases)+r'''
};
static void verifyCase(const struct Case *c,bool on,bool recorded)
{
    struct Pokemon mon={c->species,{0},255,0};
    memcpy(mon.moves,c->old,sizeof(mon.moves));
    enabled=on; gMain.inBattle=recorded; gBattleTypeFlags=recorded?BATTLE_TYPE_RECORDED:0;
    if(c->domain<=SPLIT_POOL_FALLARBOR)
    {
        for(unsigned i=0;i<4;i++)
            mon.moves[i]=SplitMoves_Facility(c->domain,c->base/4,i,c->species,c->old);
    }
    else if(c->domain==4)
    {
        unsigned k=c->base/4;
        for(unsigned i=0;i<4;i++)
            mon.moves[i]=SplitMoves_Brain(k/6,k/3%2,k%3,i,c->species,c->old);
    }
    else if(c->domain==5)
        SplitMoves_Npc(&mon,c->base/32,c->base%32/4);
    else
        SplitMoves_Hill(&mon,c->base/192,c->base%192/48,c->base%48/24,c->base%24/4);
    const u16 *expected=on&&!recorded?c->expected:c->old;
    CHECK(!memcmp(mon.moves,expected,sizeof(mon.moves)));
    if(c->domain>=5)
    {
        unsigned writes=0; u8 bonus=255;
        for(unsigned i=0;i<4;i++)
            if(expected[i]!=c->old[i]) {++writes;bonus&=~(3u<<(2*i));}
        CHECK(mon.writes==writes && mon.bonuses==bonus);
    }
}
int main(void)
{
    for(current=0;current<ARRAY_COUNT(cases);current++)
    {
        verifyCase(&cases[current],false,false);
        verifyCase(&cases[current],true,false);
        verifyCase(&cases[current],true,true);
    }
    current=ARRAY_COUNT(cases);
    enabled=true;gMain.inBattle=false;gBattleTypeFlags=0;
    // Alakazam's three physical punches, exact original coverage and
    // expected Gen III special replacements.
    u16 punches[]={MOVE_THUNDER_PUNCH,MOVE_FIRE_PUNCH,MOVE_ICE_PUNCH,MOVE_THUNDER_WAVE};
    CHECK(SplitMoves_Facility(SPLIT_POOL_FRONTIER,FRONTIER_MON_ALAKAZAM_1,0,SPECIES_ALAKAZAM,punches)==MOVE_PSYCHIC);
    CHECK(SplitMoves_Facility(SPLIT_POOL_FRONTIER,FRONTIER_MON_ALAKAZAM_1,0,SPECIES_RATTATA,punches)==MOVE_THUNDER_PUNCH);
    punches[0]=MOVE_TACKLE;
    CHECK(SplitMoves_Facility(SPLIT_POOL_FRONTIER,FRONTIER_MON_ALAKAZAM_1,0,SPECIES_ALAKAZAM,punches)==MOVE_TACKLE);
    punches[0]=MOVE_THUNDER_PUNCH;punches[3]=MOVE_PSYCHIC;
    CHECK(SplitMoves_Facility(SPLIT_POOL_FRONTIER,FRONTIER_MON_ALAKAZAM_1,0,SPECIES_ALAKAZAM,punches)==MOVE_THUNDER_PUNCH);
    // Reconcile an existing rented Alakazam on split setting changes,
    // without constructing a different mon or modifying an unrelated one.
    punches[3]=MOVE_THUNDER_WAVE;
    struct Pokemon rental={SPECIES_ALAKAZAM,{MOVE_THUNDER_PUNCH,MOVE_FIRE_PUNCH,MOVE_ICE_PUNCH,MOVE_THUNDER_WAVE},255,0};
    SplitMoves_Rental(SPLIT_POOL_FRONTIER,FRONTIER_MON_ALAKAZAM_1,&rental,SPECIES_ALAKAZAM,punches);
    CHECK(rental.moves[0]==MOVE_PSYCHIC && rental.moves[1]==MOVE_SHADOW_BALL && rental.moves[2]==MOVE_SHOCK_WAVE);
    enabled=false;
    SplitMoves_Rental(SPLIT_POOL_FRONTIER,FRONTIER_MON_ALAKAZAM_1,&rental,SPECIES_ALAKAZAM,punches);
    CHECK(!memcmp(rental.moves,punches,sizeof(punches)));
    enabled=true;rental.moves[0]=MOVE_TACKLE;
    unsigned previousWrites=rental.writes;
    SplitMoves_Rental(SPLIT_POOL_FRONTIER,FRONTIER_MON_ALAKAZAM_1,&rental,SPECIES_ALAKAZAM,punches);
    CHECK(rental.writes==previousWrites && rental.moves[0]==MOVE_TACKLE);
    gMain.inBattle=true;gBattleTypeFlags=BATTLE_TYPE_LINK;
    CHECK(SplitMoves_Facility(SPLIT_POOL_FRONTIER,FRONTIER_MON_ALAKAZAM_1,1,SPECIES_ALAKAZAM,punches)==MOVE_FIRE_PUNCH);
    gMain.inBattle=false;gBattleTypeFlags=0;facility=FRONTIER_FACILITY_TOWER;mode=FRONTIER_MODE_LINK_MULTIS;
    CHECK(SplitMoves_Facility(SPLIT_POOL_FRONTIER,FRONTIER_MON_ALAKAZAM_1,1,SPECIES_ALAKAZAM,punches)==MOVE_FIRE_PUNCH);
    facility=4;
    CHECK(SplitMoves_Facility(SPLIT_POOL_FRONTIER,FRONTIER_MON_ALAKAZAM_1,1,SPECIES_ALAKAZAM,punches)==MOVE_SHADOW_BALL);
    printf("PASS split balance: %zu static sets, split-off/on and recorded playback, mismatch and duplicate guards\n",ARRAY_COUNT(cases));
    return 0;
}
'''
    # Every FacilityMon move read must use the single accessor so previews,
    # AI forecasts and actual party generation match.
    for name in ("battle_factory.c","battle_factory_screen.c","battle_dome.c","battle_tower.c"):
        text=(tree/"src"/name).read_text()
        if name=="battle_tower.c":
            start=text.index("u16 GetFacilityTrainerMove(")
            end=text.index("\n}",start)+2
            text=text[:start]+text[end:]
        assert not __import__("re").search(r"gFacilityTrainerMons\[[^\n]*?\]\.moves",text),name
    assert "SplitMoves_Npc(&party[i], trainerNum, i);" in (tree/"src/battle_main.c").read_text()
    assert "GetFrontierBrainMonMove(i, j)" in (tree/"src/frontier_util.c").read_text()
    assert "SplitMoves_Hill(" in (tree/"src/trainer_hill.c").read_text()
    with tempfile.TemporaryDirectory() as tmp:
        h=Path(tmp)/"harness.c"; exe=Path(tmp)/("harness.exe" if os.name=="nt" else "harness")
        h.write_text(prefix+implementation+suffix)
        flags=["-fsanitize=address,undefined","-fno-omit-frame-pointer","-no-pie"] if a.sanitize else []
        subprocess.run([a.cc,"-std=c99","-O2","-Wall","-Wextra","-Werror",*flags,"-I",str(tree/"include"),
                        "-I",str(tree/"src"),str(h),"-o",str(exe)],check=True)
        subprocess.run([str(exe)],check=True)


if __name__=="__main__":
    main()
