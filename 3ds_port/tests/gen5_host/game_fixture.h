#ifndef GEN5_GAME_FIXTURE_H
#define GEN5_GAME_FIXTURE_H
#include <stdbool.h>
#include <stdint.h>
typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
#define MAX_SPRITES 64
#define MAX_BATTLERS_COUNT 4
#define B_SIDE_PLAYER 0
#define SPECIES_NONE 0
#define SPECIES_UNOWN 201
#define NUM_SPECIES 412
#define STATUS1_SLEEP 7
#define STATUS1_FREEZE 32
#define STATUS3_SEMI_INVULNERABLE 0x40000
union AnimCmd { unsigned word; };
struct Sprite { bool inUse, invisible; const union AnimCmd *const *anims; void (*callback)(struct Sprite *); };
struct BattlePokemon { u16 species, hp; u32 personality, otId, status1; };
struct BattlerData { bool behindSubstitute; u16 transformSpecies; };
struct BattleSpriteData { struct BattlerData *battlerData; };
struct OamData { u16 words[4]; };
extern struct Main { bool inBattle; struct OamData oamBuffer[128]; } gMain;
extern struct Sprite gSprites[MAX_SPRITES];
extern struct BattlePokemon gBattleMons[MAX_BATTLERS_COUNT];
extern u8 gBattlerSpriteIds[MAX_BATTLERS_COUNT], gBattleMonForms[MAX_BATTLERS_COUNT], gAbsentBattlerFlags, gBattlersCount;
extern u32 gStatuses3[MAX_BATTLERS_COUNT];
extern struct BattleSpriteData *gBattleSpritesDataPtr;
extern const union AnimCmd *const gAnims_MonPic[];
extern const union AnimCmd *const *const gMonFrontAnimsPtrTable[];
extern u16 gPlttBufferUnfaded[512];
static inline unsigned GetBattlerSide(unsigned battler) { return battler & 1; }
static inline u16 SpeciesToNationalPokedexNum(u16 species) { return species; }
static inline u16 GetUnownLetterByPersonality(u32 personality) { return (u16)(personality % 28); }
void SpriteCallbackDummy(struct Sprite *);
#endif
