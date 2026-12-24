#ifndef CTR_NPC_NAMES_H
#define CTR_NPC_NAMES_H
/* Who says each page of a field message (3ds_npc_names.c). */
#include "global.h"

#define CTR_NPC_NAME_MAX 15 /* before ": " */
#define CTR_NPC_TAG_MAX 32  /* a trainer's class and name, with the end */
#define CTR_NPC_NAMES 6     /* speakers a message */
#define CTR_NPC_PAGES 48
#define CTR_NPC_NONE 0xFF

struct CtrNpcNames
{
    u8 count;
    u8 name[CTR_NPC_NAMES][CTR_NPC_TAG_MAX];
    u8 page[CTR_NPC_PAGES];     /* the speaker's index, or CTR_NPC_NONE */
};

/* Takes the "NAME: " a page of text starts with out of it, in place, and
 * says whose each page is. speaker is who says the text until a page is
 * signed; NULL when not known. */
void CtrNpcNames_Split(u8 *text, const u8 *player, const u8 *speaker, struct CtrNpcNames *names);

#endif
