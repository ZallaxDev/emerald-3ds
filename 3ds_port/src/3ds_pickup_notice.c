/*
 * PICKUP NOTICE (off by default, 3ds_extras.c): after a battle, back on the
 * field, a tag at the top left says for a moment which Pokemon found an item
 * with Pickup, and which item. Nothing waits for it and no button is needed.
 *
 * It shows only while the player is free to walk: with a script, a menu, a
 * fade or the map's name up it goes away, and comes back whole afterwards.
 * Its window stands where the map's name slides in, on tiles the menus use.
 */
#include "global.h"
#include "gpu_regs.h"
#include "item.h"
#include "main.h"
#include "menu.h"
#include "overworld.h"
#include "palette.h"
#include "pokemon.h"
#include "script.h"
#include "string_util.h"
#include "window.h"
#include "constants/items.h"
#include "3ds_extras.h"
#include "3ds_npc_names.h"

#define NOTICE_WAIT 16      /* frames of free field before it shows */
#define NOTICE_SHOWN 180

void CtrPickup_Text(u8 *dst, size_t size, const u8 *name, const u8 *item); /* 3ds_bottom_mode.inc */
void CtrPickup_Found(u8 slot, u16 item);
void CtrPickup_Field(void);

static u16 sFound[PARTY_SIZE];  /* what each has found and is still to be told */
static u8 sWindow = WINDOW_NONE;
static u8 sTimer;

/* battle_script_commands.c, Cmd_pickup. */
void CtrPickup_Found(u8 slot, u16 item)
{
    if (slot < PARTY_SIZE && CtrExtras_Get("pickup_notice"))
        sFound[slot] = item;
}

static bool8 FieldFree(void)
{
    return !ArePlayerFieldControlsLocked() && !ScriptContext_IsEnabled() && !gPaletteFade.active
        && GetMapNamePopUpWindowId() == WINDOW_NONE && GetGpuReg(REG_OFFSET_BG0VOFS) == 0;
}

static void Hide(void)
{
    CtrTag_Hide(sWindow);
    sWindow = WINDOW_NONE;
    sTimer = 0;
}

static void Show(struct Pokemon *mon, u16 item)
{
    u8 name[POKEMON_NAME_BUFFER_SIZE], itemName[ITEM_NAME_LENGTH + 20], text[96];

    GetMonData(mon, MON_DATA_NICKNAME, name);
    StringGet_Nickname(name);
    CopyItemName(item, itemName);
    CtrPickup_Text(text, sizeof(text), name, itemName);
    sWindow = CtrTag_Show(text, 1, 1);
}

/* Every frame, before the backgrounds are copied (3ds_menu_view.inc). */
void CtrPickup_Field(void)
{
    u8 slot;

    if (gMain.callback2 != CB2_Overworld)
        return;
    for (slot = 0; slot < PARTY_SIZE; slot++)
    {
        /* Given away or moved since then: no longer news. */
        if (sFound[slot] != ITEM_NONE && GetMonData(&gPlayerParty[slot], MON_DATA_HELD_ITEM) != sFound[slot])
            sFound[slot] = ITEM_NONE;
        if (sFound[slot] != ITEM_NONE)
            break;
    }
    if (slot == PARTY_SIZE || !FieldFree())
    {
        if (sWindow != WINDOW_NONE)
            Hide();
        sTimer = 0;
        return;
    }
    if (++sTimer < NOTICE_WAIT)
        return;
    if (sTimer >= NOTICE_WAIT + NOTICE_SHOWN)
    {
        Hide();
        sFound[slot] = ITEM_NONE;
    }
    else if (!CtrTag_IsUp(sWindow))
    {
        Show(&gPlayerParty[slot], sFound[slot]);
    }
}
