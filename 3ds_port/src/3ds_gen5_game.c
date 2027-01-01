/* Game-side matching at the exact point that the sprite writes its OAM.
 * No battle logic or sprite callback is replaced. */
#include "global.h"
#include "main.h"
#include "battle.h"
#include "battle_anim.h"
#include "pokemon.h"
#include "pokemon_icon.h"
#include "data.h"
#include "sprite.h"
#include "palette.h"
#include "constants/battle.h"
#include "constants/species.h"
#include "3ds_platform.h"
#include "3ds_gen5.h"
#include <string.h>

static bool sMarkEnabled;

void CtrGen5_BeginOam(void)
{
    CtrGen5_ClearMarks();
    sMarkEnabled = gMain.inBattle && CtrSettings_GetInt(CTR_GEN5_KEY, 0) == 1;
}

void CtrGen5_MarkSprite(unsigned id, unsigned first, unsigned end)
{
    if (!sMarkEnabled || end != first + 1 || first >= 128 || id >= MAX_SPRITES
        || !gBattleSpritesDataPtr || !gBattleSpritesDataPtr->battlerData)
        return;
    for (unsigned b = 0; b < gBattlersCount && b < MAX_BATTLERS_COUNT; ++b)
    {
        const struct Sprite *sprite = &gSprites[id];
        const struct BattlePokemon *mon = &gBattleMons[b];
        bool back, shiny, frozen;
        unsigned national, form;
        uint16_t attrs[3];
        uint32_t value;
        if (gBattlerSpriteIds[b] != id || (gAbsentBattlerFlags & (1u << b))
            || !sprite->inUse || sprite->invisible || !mon->hp
            || mon->species == SPECIES_NONE || mon->species >= NUM_SPECIES
            || (gStatuses3[b] & STATUS3_SEMI_INVULNERABLE)
            || gBattleSpritesDataPtr->battlerData[b].behindSubstitute
            || gBattleSpritesDataPtr->battlerData[b].transformSpecies != SPECIES_NONE)
            continue;
        back = GetBattlerSide(b) == B_SIDE_PLAYER;
        /* Trainer, Substitute, complex send-out/recall/faint callbacks and
         * other temporary pictures must retain their original appearance. */
        if (sprite->callback != SpriteCallbackDummy
            || (back ? sprite->anims != gAnims_MonPic
                     : sprite->anims != gMonFrontAnimsPtrTable[mon->species]))
            continue;
        national = SpeciesToNationalPokedexNum(mon->species);
        if (!national || national > 386) continue;
        form = gBattleMonForms[b];
        if (mon->species == SPECIES_UNOWN)
            form = GetUnownLetterByPersonality(mon->personality);
        value = mon->personality ^ (mon->personality >> 16) ^ mon->otId ^ (mon->otId >> 16);
        shiny = (value & 0xffff) < 8;
        frozen = (mon->status1 & (STATUS1_SLEEP | STATUS1_FREEZE)) != 0;
        memcpy(attrs, &gMain.oamBuffer[first], sizeof(attrs));
        /* Sprite palettes differ for all sorts of scripted effects. Save
         * the unfaded palette, and compare it to VRAM at present. */
        if ((attrs[0] >> 14) != 0 || (attrs[1] >> 14) != 3
            || (attrs[0] & 0x2c00) != 0) continue;
        CtrGen5_Mark(b, first, national, form, mon->personality, back, shiny, frozen, attrs,
                     &gPlttBufferUnfaded[256 + ((attrs[2] >> 12) * 16)]);
        return;
    }
}
