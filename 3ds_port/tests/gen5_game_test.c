#include <assert.h>
#include <stddef.h>
#include "game_fixture.h"
#include "3ds_gen5.h"

int setting = 1;
struct Main gMain;
struct Sprite gSprites[MAX_SPRITES];
struct BattlePokemon gBattleMons[MAX_BATTLERS_COUNT];
u8 gBattlerSpriteIds[MAX_BATTLERS_COUNT], gBattleMonForms[MAX_BATTLERS_COUNT], gAbsentBattlerFlags, gBattlersCount;
u32 gStatuses3[MAX_BATTLERS_COUNT];
static struct BattlerData sBattlers[MAX_BATTLERS_COUNT];
static struct BattleSpriteData sBattle = {sBattlers};
struct BattleSpriteData *gBattleSpritesDataPtr = &sBattle;
const union AnimCmd *const gAnims_MonPic[] = {NULL};
static const union AnimCmd *const sFront[] = {NULL};
const union AnimCmd *const *const gMonFrontAnimsPtrTable[NUM_SPECIES] = {[1] = sFront};
u16 gPlttBufferUnfaded[512];
void SpriteCallbackDummy(struct Sprite *s) { (void)s; }
static unsigned marks, lastBattler, lastEntry, lastSpecies, lastForm;
static uint32_t lastId;
static bool lastBack, lastShiny, lastFrozen;
void CtrGen5_Mark(unsigned b, unsigned entry, unsigned species, unsigned form, uint32_t identity,
                  bool back, bool shiny, bool frozen, const uint16_t attrs[3], const uint16_t palette[16])
{
    ++marks;
    lastBattler=b; lastEntry=entry; lastSpecies=species; lastForm=form;
    lastId=identity; lastBack=back; lastShiny=shiny; lastFrozen=frozen;
    assert(attrs[1] == 0xc000 && palette == &gPlttBufferUnfaded[256]);
}
void CtrGen5_ClearMarks(void) {}
static void Set(unsigned b, unsigned id, unsigned entry)
{
    gBattlerSpriteIds[b] = id;
    gBattleMons[b].species = 1; gBattleMons[b].hp = 2;
    gSprites[id].inUse = true;
    gSprites[id].anims = b & 1 ? sFront : gAnims_MonPic;
    gSprites[id].callback = SpriteCallbackDummy;
    gMain.oamBuffer[entry].words[1] = 0xc000;
}
int main(void)
{
    gMain.inBattle = true; gBattlersCount = 2;
    Set(0, 10, 5); Set(1, 11, 6);
    CtrGen5_BeginOam();
    gBattleMons[0].personality = 0x12345678;
    gBattleMons[0].otId = 0x12345678;
    gBattleMonForms[0] = 2;
    CtrGen5_MarkSprite(10, 5, 6);
    assert(marks == 1 && lastBattler == 0 && lastEntry == 5 && lastSpecies == 1
           && lastForm == 2 && lastId == 0x12345678 && lastBack && lastShiny);
    gBattleMons[1].status1 = STATUS1_FREEZE;
    CtrGen5_MarkSprite(11, 6, 7);
    assert(marks == 2 && lastBattler == 1 && !lastBack && lastFrozen);
    sBattlers[1].behindSubstitute = true;
    CtrGen5_MarkSprite(11, 6, 7); assert(marks == 2);
    sBattlers[1].behindSubstitute = false;
    sBattlers[1].transformSpecies = 2;
    CtrGen5_MarkSprite(11, 6, 7); assert(marks == 2);
    sBattlers[1].transformSpecies = 0;
    gSprites[11].anims = gAnims_MonPic;
    CtrGen5_MarkSprite(11, 6, 7); assert(marks == 2);
    gSprites[11].anims = sFront;
    gBattleMons[1].hp = 0;
    CtrGen5_MarkSprite(11, 6, 7); assert(marks == 2);
    gBattleMons[1].hp = 2;
    CtrGen5_MarkSprite(11, 6, 8); assert(marks == 2);
    CtrGen5_MarkSprite(12, 7, 8); assert(marks == 2);
    setting = 0;
    CtrGen5_BeginOam();
    CtrGen5_MarkSprite(11, 6, 7); assert(marks == 2);
}
