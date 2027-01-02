#ifndef CTR_NPC_NAMES_H
#define CTR_NPC_NAMES_H
/* Who says each page of a field message (3ds_npc_names.c). */
#include "global.h"
#include "3ds_textbox.h"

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

/* A small box with a line of text, over the field; both kinds are never up at
 * once. The tiles are free while no menu is: after the coins' window (0x141,
 * 16 tiles) and the yes/no's, before the message box's (0x194). */
#define CTR_TAG_BLOCK CTR_TEXTBOX_TAG_BLOCK
#define CTR_TAG_TILES_MAX 28
bool8 CtrTag_IsUp(u8 windowId);
u8 CtrTag_Show(const u8 *text, u8 left, u8 top); /* the window, or WINDOW_NONE */
void CtrTag_Hide(u8 windowId);

#endif
