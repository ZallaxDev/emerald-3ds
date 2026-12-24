#ifndef CTR_NPC_NAMES_H
#define CTR_NPC_NAMES_H
/* Who says each page of a field message (3ds_npc_names.c). */
#include "global.h"

#define CTR_NPC_NAME_MAX 15
#define CTR_NPC_NAMES 6     /* speakers a message */
#define CTR_NPC_PAGES 48
#define CTR_NPC_NONE 0xFF

struct CtrNpcNames
{
    u8 count;
    u8 name[CTR_NPC_NAMES][CTR_NPC_NAME_MAX + 1];
    u8 page[CTR_NPC_PAGES];     /* the speaker's index, or CTR_NPC_NONE */
};

/* Takes the "NAME: " a page of text starts with out of it, in place, and
 * says whose each page is. signedBy is another text, which starts with the name
 * of who says this one until a page is signed; NULL for none. */
void CtrNpcNames_Split(u8 *text, const u8 *player, const u8 *signedBy, struct CtrNpcNames *names);

#endif
