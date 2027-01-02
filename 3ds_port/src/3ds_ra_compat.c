/* Conservative review classification for existing options, NOT a claim
 * that casual RetroAchievements forbids all assists. A future award gate
 * needs separate approval/verification and reliable save provenance. */
#include "3ds_ra_compat.h"
#include "3ds_extras.h"
#include "3ds_platform.h"
#include <stdbool.h>
#include <string.h>

#define N CTR_RA_COMPAT_NEUTRAL
#define R CTR_RA_COMPAT_REVIEW
#define M CTR_RA_COMPAT_MECHANICS
#define C CTR_RA_COMPAT_CHEAT
#define Z CTR_RA_COMPAT_RANDOMIZER
#define U CTR_RA_COMPAT_UNREVIEWED
static const struct { const char *key; uint32_t flags; } rules[] = {
    /* Presentation, navigation and inert controls. Normal RNG boot timing
     * and fast forward are not evidence of an unmodified original save. */
    {"ra_preview",N}, {"ra_vault",N},
    /* 2D zoom magnifies/crops the rendered world; it does not change gameplay. */
    {"field_zoom",N}, {"voxel_stereo",N}, {"voxel_depth",N}, {"voxel_shadows",N}, {"voxel_sprite_filter",N},
    {"battle_taunt",N}, {"battle_slow_faint",N}, {"battle_speed_fx",N}, {"battle_mon_3d",N},
    {"boot_seed",N}, {"speed",N}, {"battle_speed",N}, {"audio_clock",N}, {"cheats_tab",N},
    {"give_open",N}, {"give_back",N}, {"give_pocket",N}, {"give_item",N}, {"give_count",N},
    {"rand_open",N}, {"rand_back",N}, {"rand_seed",N}, {"rand_new_seed",N},
    /* Chase is subordinate to visible_wild, which is itself classified. */
    {"wild_chase",N}, {"show_clock",N}, {"classic_menus",N},
    {"nuzlocke_open",N}, {"nuzlocke_back",N}, {"nuzlocke_area",N}, {"nuzlocke_status",N},
    {"nuzlocke_choice",N}, {"nuzlocke_record",N}, {"nuzlocke_slot",N}, {"nuzlocke_fallen",N},
    {"nuzlocke_fainted",N}, {"nuzlocke_cap",N}, {"nuzlocke_totals",N}, {"nuzlocke_link",N},
    /* Information/convenience: flag for set-specific review, not cheats. */
    {"npc_names",R}, {"ivs_evs",R}, {"repel_prompt",R}, {"run_indoors",R},
    {"bag_sort",R}, {"more_registered",R}, {"rename_mon",R}, {"catch_swap",R},
    {"move_item",R}, {"pickup_notice",R}, {"berry_list",R}, {"no_match_calls",R},
    {"move_effect",R}, {"stat_changes",R}, {"battle_turns",R}, {"day_night",R},
    {"clock_sync",R}, {"live_party",R}, {"live_bag",R}, {"follower",R}, {"fly_enhanced",R},
    {"nuzlocke",R}, {"map_encounters",R}, {"repel_steps",R}, {"clock_notice",R},
    /* Original game state/mechanics materially changed. */
    {"exp_catch",M}, {"exp_share",M}, {"trade_evo",M}, {"field_hms",M},
    {"visible_wild",M}, {"infinite_tms",M}, {"relearn_moves",M}, {"forget_hms",M},
    {"relearn_more",M}, {"remote_pc",M}, {"no_field_poison",M}, {"release_item",M},
    {"move_split",M}, {"status_immunity",M}, {"clock_speed",M}, {"timed_encounters",M},
    /* Explicit cheat actions or settings, plus hidden autonomous debug mode. */
    {"encounter_rate",C}, {"shiny_odds",C}, {"always_catch",C}, {"instant_victory",C},
    {"fast_eggs",C}, {"infinite_money",C}, {"dex_hoenn",C},
    {"dex_national_on",C}, {"dex_national",C}, {"give_now",C}, {"fly_demo",C},
    {"rand_wild",Z}, {"rand_starters",Z}, {"rand_trainers",Z}
};
#undef N
#undef R
#undef M
#undef C
#undef Z
#undef U

static bool dirty = true;
static uint32_t active, observed;

uint32_t CtrRaCompat_Classify(const char *key)
{
    if (key)
        for (size_t i=0;i<sizeof(rules)/sizeof(rules[0]);++i)
            if (!strcmp(key,rules[i].key)) return rules[i].flags;
    return CTR_RA_COMPAT_UNREVIEWED;
}

void CtrRaCompat_Invalidate(void) { dirty = true; }

void CtrRaCompat_SettingChanged(const char *key,int value)
{
    dirty = true;
    uint32_t flags = CtrRaCompat_Classify(key);
    /* Record the selected nonbaseline value immediately, even when it is
     * switched back before the next game frame. This is an observation of
     * configuration, not proof that a particular cheat was actually used. */
    if (value || flags == CTR_RA_COMPAT_UNREVIEWED) observed |= flags;
}

void CtrRaCompat_Action(const char *key)
{
    /* Includes attempted one-shot actions; no claim that they succeeded. */
    observed |= CtrRaCompat_Classify(key);
    dirty = true;
}

void CtrRaCompat_Refresh(void)
{
    if (!dirty) return;
    dirty = false;
    uint32_t flags = 0;
    for (unsigned i=0;i<gCtrExtraCount;++i) {
        const CtrExtra *extra=&gCtrExtras[i];
        uint32_t kind=CtrRaCompat_Classify(extra->key);
        if (kind == CTR_RA_COMPAT_UNREVIEWED) flags |= kind;
        else if (kind && extra->count && CtrExtras_Value(extra)!=0) flags |= kind;
    }
    /* The automated Fly demo is a hidden configuration, not a menu row. */
    if (CtrSettings_GetInt("fly_demo",0)!=0) flags |= CTR_RA_COMPAT_CHEAT;
    active = flags;
    observed |= flags;
}

uint32_t CtrRaCompat_Active(void) { CtrRaCompat_Refresh(); return active; }
uint32_t CtrRaCompat_Observed(void) { CtrRaCompat_Refresh(); return observed; }

const char *CtrRaCompat_Label(void)
{
    uint32_t flags=CtrRaCompat_Observed();
    if (flags&CTR_RA_COMPAT_UNREVIEWED) return "UNREVIEWED OPTIONS";
    if (flags&CTR_RA_COMPAT_CHEAT) return "CHEAT OPTION SEEN";
    if (flags&CTR_RA_COMPAT_RANDOMIZER) return "RANDOMIZER SEEN";
    if (flags&CTR_RA_COMPAT_MECHANICS) return active&CTR_RA_COMPAT_MECHANICS
        ? "MODIFIED RULES" : "MODIFIED RULES SEEN";
    if (flags&CTR_RA_COMPAT_REVIEW) return active&CTR_RA_COMPAT_REVIEW
        ? "ASSISTS/REVIEW" : "ASSISTS OBSERVED";
    return "SAVE HISTORY UNKNOWN";
}
