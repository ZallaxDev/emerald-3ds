#ifndef CTR_FOLLOWER_TEXT_H
#define CTR_FOLLOWER_TEXT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The Portuguese build's own follower messages (src/3ds_follower_ptbr.inc).
 * Writes message `id` in the game's character set, its names as the game's
 * placeholders (STR_VAR_1 the Pokemon's, PLAYER, STR_VAR_2 the item's), as
 * the other languages' files have them. False, and an empty text, if there
 * is no such message or it does not fit. */
bool CtrFollowerPtBr_Message(unsigned id, uint8_t *out, size_t size);

#endif
