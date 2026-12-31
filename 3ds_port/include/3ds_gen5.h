#ifndef CTR_GEN5_H
#define CTR_GEN5_H
#include <stdbool.h>
#include <stdint.h>

#define CTR_GEN5_KEY "gen5_sprites"
#define CTR_GEN5_SLOTS 4u

/* Called at OAM construction, not inferred later from shared tile numbers.
 * The renderer checks all three latched attributes before replacing an entry. */
void CtrGen5_ClearMarks(void);
void CtrGen5_BeginOam(void);
void CtrGen5_MarkSprite(unsigned sprite, unsigned first, unsigned end);
void CtrGen5_Mark(unsigned battler, unsigned oam, unsigned national, unsigned form, uint32_t identity,
                  bool back, bool shiny, bool frozen, const uint16_t attrs[3], const uint16_t palette[16]);
#endif
