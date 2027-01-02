/* Synthetic settings only. No game, save file, credentials or server. */
#include "3ds_ra_compat.h"
#include "3ds_extras.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static int split, exp, randomWild, help, demo;
static unsigned reads;
const CtrExtra gCtrExtras[] = {
    {.key="voxel_sprite_filter",.count=3},
    {.key="field_zoom",.count=2,.fallback=1},
    {.key="boot_seed",.count=2,.fallback=1},
    {.key="wild_chase",.count=3,.fallback=1},
    {.key="move_split",.count=2},
    {.key="exp_share",.count=3},
    {.key="rand_wild",.count=2},
    {.key="map_encounters",.count=2},
    {.key="dex_hoenn",.count=0},
    {.key="give_open",.count=0},
};
const unsigned gCtrExtraCount = sizeof(gCtrExtras)/sizeof(gCtrExtras[0]);

int CtrExtras_Value(const CtrExtra *e)
{
    ++reads;
    if(!strcmp(e->key,"move_split"))return split;
    if(!strcmp(e->key,"exp_share"))return exp;
    if(!strcmp(e->key,"rand_wild"))return randomWild;
    if(!strcmp(e->key,"map_encounters"))return help;
    return e->fallback;
}
int CtrSettings_GetInt(const char *key,int fallback)
{
    ++reads;
    return !strcmp(key,"fly_demo")?demo:fallback;
}
int main(void)
{
    assert(CtrRaCompat_Active()==0 && CtrRaCompat_Observed()==0);
    assert(!strcmp(CtrRaCompat_Label(),"SAVE HISTORY UNKNOWN"));
    const unsigned initial=reads;
    for(unsigned i=0;i<10000;++i) {
        CtrRaCompat_Refresh();
        assert(CtrRaCompat_Active()==0 && CtrRaCompat_Observed()==0);
    }
    assert(reads==initial); /* hot path never scans unchanged settings */
    CtrRaCompat_Action("give_open");
    CtrRaCompat_SettingChanged("cheats_tab",1);
    CtrRaCompat_SettingChanged("rand_seed",12345);
    CtrRaCompat_SettingChanged("battle_speed",8);
    CtrRaCompat_SettingChanged("field_zoom",1);
    assert(CtrRaCompat_Classify("field_zoom")==CTR_RA_COMPAT_NEUTRAL);
    assert(CtrRaCompat_Observed()==0); /* navigation, inert seed and speed */
    help=1; CtrRaCompat_SettingChanged("map_encounters",1);
    assert(CtrRaCompat_Active()==CTR_RA_COMPAT_REVIEW);
    assert(!strcmp(CtrRaCompat_Label(),"ASSISTS/REVIEW"));
    help=0; CtrRaCompat_SettingChanged("map_encounters",0);
    assert(CtrRaCompat_Active()==0 && CtrRaCompat_Observed()==CTR_RA_COMPAT_REVIEW);
    /* Select and disable a new battle rule within the same frame. History
     * must remain visible even if active options show original settings. */
    CtrRaCompat_SettingChanged("move_split",1);
    CtrRaCompat_SettingChanged("move_split",0);
    assert(!CtrRaCompat_Active() && (CtrRaCompat_Observed()&CTR_RA_COMPAT_MECHANICS));
    assert(!strcmp(CtrRaCompat_Label(),"MODIFIED RULES SEEN"));
    exp=2; CtrRaCompat_SettingChanged("exp_share",2);
    assert(CtrRaCompat_Active()==CTR_RA_COMPAT_MECHANICS);
    randomWild=1; CtrRaCompat_SettingChanged("rand_wild",1);
    assert(CtrRaCompat_Active()==(CTR_RA_COMPAT_MECHANICS|CTR_RA_COMPAT_RANDOMIZER));
    assert(!strcmp(CtrRaCompat_Label(),"RANDOMIZER SEEN"));
    randomWild=0; exp=0; CtrRaCompat_Invalidate();
    assert(!CtrRaCompat_Active() && (CtrRaCompat_Observed()&CTR_RA_COMPAT_RANDOMIZER));
    /* One-shot action leaves no active setting, but retains its warning. */
    CtrRaCompat_Action("dex_hoenn");
    assert(!CtrRaCompat_Active() && (CtrRaCompat_Observed()&CTR_RA_COMPAT_CHEAT));
    assert(!strcmp(CtrRaCompat_Label(),"CHEAT OPTION SEEN"));
    demo=1; CtrRaCompat_Invalidate();
    assert(CtrRaCompat_Active()==CTR_RA_COMPAT_CHEAT);
    demo=0; CtrRaCompat_Invalidate();
    assert(!CtrRaCompat_Active() && (CtrRaCompat_Observed()&CTR_RA_COMPAT_CHEAT));
    CtrRaCompat_SettingChanged("some_future_unclassified_option",0);
    assert(CtrRaCompat_Observed()&CTR_RA_COMPAT_UNREVIEWED);
    assert(!strcmp(CtrRaCompat_Label(),"UNREVIEWED OPTIONS"));
    assert(CtrRaCompat_Classify(NULL)==CTR_RA_COMPAT_UNREVIEWED);
    puts("RA option review: active/observed latching, one-shots, unknown defaults and no hot-path rescans passed");
    return 0;
}
