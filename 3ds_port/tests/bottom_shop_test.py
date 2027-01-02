#!/usr/bin/env python3
"""Compile-test the shop's BUY screen as the bottom screen sees and touches it.

The touch and view code of src/shop.c (its PLATFORM_3DS block) is compiled as
it is against a small stand-in for the game: no ROM or devkitARM is needed.
"""
from pathlib import Path
import os
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
shop = (ROOT / "src/shop.c").read_text(encoding="utf-8")
views = (ROOT / "3ds_port/include/3ds_game_views.h").read_text(encoding="utf-8")
start = shop.index("enum {\n    CTR_SHOP_TOUCH_DOWN,")
end = shop.rindex("#endif")
code = shop[start:end]
start = views.index("enum\n{\n    CTR_SHOP_VIEW_NONE")
view = views[start:views.index("bool8 CtrShop_GetView", start)]

# With the classic menus the buy menu sits in the same window as the bag and
# the party menu, never over the whole bottom screen; without them its picture
# is never composed.
bottom = (ROOT / "3ds_port/src/video/bottom.inc").read_text(encoding="utf-8")


def body(name):
    at = bottom.index("static bool %s(unsigned screen)\n{" % name)
    return bottom[at:bottom.index("\n}", at)]


assert "CTR_CENTRED_SHOP" not in body("BottomWhole")
assert "CTR_CENTRED_SHOP" in body("BottomScreen") and "CTR_CENTRED_SHOP" in body("BottomNative")

fixture = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32;
typedef int8_t s8; typedef int16_t s16; typedef int32_t s32;
typedef u8 bool8;
#define TRUE 1
#define FALSE 0
#define EOS 0
#define CHAR_SPACE ' '
#define CHAR_NEWLINE '\n'
#define ARRAY_COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define min(a, b) ((a) < (b) ? (a) : (b))
#define ITEM_NAME_LENGTH 14
#define MOVE_NAME_LENGTH 12
#define CTR_BAG_ROWS 8
#define CTR_BAG_NAME 24
#define CTR_VIEW_TEXT 160
#define MAX_ITEMS_SHOWN 8
#define ITEMS_POCKET 0
#define POCKET_ITEMS 1
#define POCKET_TM_HM 3
#define POKENEWS_SLATEPORT 1
#define LIST_CANCEL -2
#define TASK_NONE 0xFF
#define MAX_SPRITES 64
#define SE_SELECT 5
#define TILE_SIZE_4BPP 32
#define OBJ_PLTT_ID(n) (0x100 + (n) * 16)
#define FONTATTR_MAX_LETTER_HEIGHT 1
enum { ST_OAM_SQUARE, ST_OAM_H_RECTANGLE, ST_OAM_V_RECTANGLE };
enum { WINDOW_TILEMAP_LEFT, WINDOW_TILEMAP_TOP, WINDOW_WIDTH, WINDOW_HEIGHT };
enum { WIN_MONEY, WIN_ITEM_LIST, WIN_ITEM_DESCRIPTION, WIN_QUANTITY_IN_BAG, WIN_QUANTITY_PRICE, WIN_MESSAGE };
enum { MART_TYPE_NORMAL, MART_TYPE_DECOR, MART_TYPE_DECOR2 };
enum { CTR_QUANTITY_NONE, CTR_QUANTITY_CHANGED, CTR_QUANTITY_OK, CTR_QUANTITY_CANCEL };

/* VIEW */

typedef void (*TaskFunc)(u8);
static void Task_BuyMenu(u8 t) { (void)t; }
static void Task_BuyHowManyDialogueHandleInput(u8 t) { (void)t; }
static void Task_ExitBuyMenu(u8 t) { (void)t; }
static void Task_Message(u8 t) { (void)t; }
static void CB2_BuyMenu(void) {}
static void CB2_InitBuyMenu(void) {}
static struct { void (*callback2)(void); } gMain = {CB2_BuyMenu};
static struct { bool8 active; } gPaletteFade;
static struct { TaskFunc func; s16 data[16]; } gTasks[1];
static bool8 FuncIsActiveTask(TaskFunc f) { return gTasks[0].func == f; }
static u8 FindTaskIdByFunc(TaskFunc f) { return gTasks[0].func == f ? 0 : TASK_NONE; }
static int exits;
static void ExitBuyMenu(u8 t) { gTasks[t].func = Task_ExitBuyMenu; ++exits; }

struct ListMenuItem { const u8 *name; s32 id; };
static struct ListMenuItem items[16], *sListMenuItems = items;
static struct { const u16 *itemList; u16 itemCount; u8 martType; } sMartInfo;
struct ShopData { u32 totalCost; u16 itemsShowed, selectedRow, scrollOffset; u8 maxQuantity, iconSlot, itemSpriteIds[2]; };
static struct ShopData data, *sShopData = &data;
static const struct { u8 upText_Y, itemVerticalPadding, fontId; } sShopBuyMenuListTemplate = {1, 0, 0};
static u8 sCtrShopMsg[CTR_VIEW_TEXT];
static s16 GetFontAttribute(u8 font, u8 what) { (void)font; (void)what; return 16; }
static const u8 windows[6][4] = {{1, 1, 10, 2}, {14, 2, 15, 16}, {0, 13, 14, 6}, {1, 11, 12, 2}, {18, 11, 10, 2}, {2, 15, 27, 4}};
static u32 GetWindowAttribute(u8 w, u8 a) { return windows[w][a]; }
static int sounds;
static void PlaySE(u16 se) { (void)se; ++sounds; }

static bool8 yesNo, tapped, acked;
static s16 tapX, tapY;
static s8 cursorPos;
void CtrMenu_PostTap(s16 x, s16 y) { tapped = TRUE; tapX = x; tapY = y; }
void CtrMenu_PostAck(void) { acked = TRUE; }
bool8 CtrMenu_TakeTap(s16 *x, s16 *y) { if (!tapped) return FALSE; tapped = FALSE; *x = tapX; *y = tapY; return TRUE; }
bool8 CtrMenu_YesNoOpen(void) { return yesNo; }
static s8 Menu_GetCursorPos(void) { return cursorPos; }

/* The list: scroll and row, as list_menu.c keeps them. */
static int listScroll, listRow;
static void ListMenuGetScrollAndRow(u8 t, u16 *s, u16 *r) { (void)t; *s = listScroll; *r = listRow; }
s16 CtrListMenu_RowAt(u8 t, s16 x, s16 y)
{
    int row = (y - 17) / 16;
    (void)t; (void)x;
    return y < 17 || row >= sShopData->itemsShowed ? -1 : row;
}
void CtrListMenu_Select(u8 t, u16 row) { (void)t; listRow = row; }
s16 CtrListMenu_Scroll(u8 t, s16 rows)
{
    int most = sMartInfo.itemCount + 1 - sShopData->itemsShowed;
    (void)t;
    listScroll += rows;
    if (listScroll > most) listScroll = most;
    if (listScroll < 0) listScroll = 0;
    return rows;
}

struct CtrAssetStats { u32 misses; };
static struct CtrAssetStats stats;
static const struct CtrAssetStats *CtrAssets_GetStats(void) { return &stats; }
static u16 iconsRead[64];
static int reads;
static const void *GetItemIconPicOrPalette(u16 item, u8 which) { iconsRead[reads] = item * 2 + which; return &iconsRead[reads++]; }
static const void *Port_ResolveAssetPointer(const void *p) { ++stats.misses; return p; }

static int sale, money = 3000;
static u16 GetItemPrice(u16 item) { return item * 100; }
static int IsPokeNewsActive(u8 n) { (void)n; return sale; }
static u32 GetMoney(u32 *m) { (void)m; return money; }
static struct { u32 money; } save1, *gSaveBlock1Ptr = &save1;
static u8 GetItemPocket(u16 item) { return item >= 90 ? POCKET_TM_HM : POCKET_ITEMS; }
static void CopyItemName(u16 item, u8 *dst) { sprintf((char *)dst, item >= 90 ? "TM%02d" : "ITEM%d", item); }
static const u8 *GetItemDescription(u16 item) { return (const u8 *)(item == 3 ? "three" : "other"); }
static u16 CountTotalItemQuantityInBag(u16 item) { return item * 2; }
static u16 ItemIdToBattleMoveId(u16 item) { return item - 90; }
static const u8 gMoveNames[2][13] = {"HAIL", "FIRE BLAST"};
static const struct { u8 name[16]; u8 category; u16 price; const u8 *description; } gDecorations[4] = {
    {"", 0, 0, NULL}, {"SMALL DESK", 0, 3000, (const u8 *)"a desk"}, {"PIKA DOLL", 1, 5000, (const u8 *)"a doll"}, {"PIKA CUSHION", 1, 2000, (const u8 *)"soft"}};
static u8 desks[3] = {1, 1, 0}, dolls[2] = {3, 0};
struct DecorationInventory { u8 *items; u8 size; };
static struct DecorationInventory gDecorationInventories[2] = {{desks, 3}, {dolls, 2}};
static u8 *StringCopy(u8 *dst, const u8 *src) { while ((*dst = *src) != EOS) ++dst, ++src; return dst; }
static u16 StringLength(const u8 *s) { return strlen((const char *)s); }
static void CtrBag_CopyText(u8 *dst, const u8 *src) { StringCopy(dst, src); }
static void CtrBag_LastPage(u8 *dst, const u8 *src) { StringCopy(dst, src); }
static void CtrBag_Money(u8 *dst, s32 n) { sprintf((char *)dst, "$%d", (int)n); }
static const u8 gText_Cancel2[] = "CANCEL", gText_QuitShopping[] = "Quit shopping.";

struct Sprite { bool8 inUse; struct { u8 shape, size, paletteNum; u16 tileNum; } oam; };
static struct Sprite gSprites[MAX_SPRITES];
static u16 gPlttBufferUnfaded[0x200];
static u8 vram[128 * TILE_SIZE_4BPP];
#define OBJ_VRAM0 vram

/* PRODUCTION */

static struct CtrShopView v;
#define SAYS(field, text) assert(strcmp((const char *)(field), (text)) == 0)

static void Drag(int x, int from, int to)
{
    CtrShop_Touch(CTR_SHOP_TOUCH_DOWN, x, from);
    CtrShop_Touch(CTR_SHOP_TOUCH_MOVE, x, to);
}

int main(void)
{
    static const u16 mart[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 91}, decor[] = {1, 2, 3};
    s32 id;
    s16 x, y, count;

    sMartInfo.itemList = mart;
    sMartInfo.itemCount = ARRAY_COUNT(mart);
    for (int i = 0; i < sMartInfo.itemCount; ++i)
        items[i].id = mart[i];
    items[sMartInfo.itemCount].id = LIST_CANCEL;
    data.itemsShowed = 8;
    data.itemSpriteIds[0] = data.itemSpriteIds[1] = 0xFF;
    gTasks[0].func = Task_BuyMenu;

    /* The list: names, prices, what the cursor is on, how many there are. */
    data.selectedRow = 2;
    assert(CtrShop_IsOpen() && CtrShop_GetView(&v) && v.state == CTR_SHOP_VIEW_LIST);
    assert(v.numRows == 8 && v.total == 11 && v.item == 3 && v.owned == 6 && !v.decor && v.picTiles == NULL);
    SAYS(v.names[2], "ITEM3"); SAYS(v.prices[2], "$300"); SAYS(v.text, "three"); SAYS(v.money, "$3000");
    /* A sale halves the prices shown as it halves those paid. */
    sale = 1;
    CtrShop_GetView(&v);
    SAYS(v.prices[2], "$150");
    sale = 0;
    /* The end of the list: a TM told by its move; CANCEL. */
    data.scrollOffset = 3;
    data.selectedRow = 6;
    CtrShop_GetView(&v);
    SAYS(v.names[6], "TM91 FIRE BLAST"); SAYS(v.names[7], "CANCEL"); SAYS(v.prices[7], "");
    assert(v.item == 91);
    data.selectedRow = 7;
    CtrShop_GetView(&v);
    assert(v.item == 0 && v.owned == 0);
    SAYS(v.text, "Quit shopping.");

    /* How many, the question, a message; nothing to read as it leaves. */
    data.scrollOffset = 0;
    data.selectedRow = 2;
    gTasks[0].func = Task_BuyHowManyDialogueHandleInput;
    gTasks[0].data[1] = 4;
    data.maxQuantity = 10;
    data.totalCost = 1200;
    assert(CtrShop_GetView(&v) && v.state == CTR_SHOP_VIEW_QUANTITY && v.count == 4 && v.max == 10);
    SAYS(v.text, "ITEM3\n$1200");
    gTasks[0].func = Task_Message;
    strcpy((char *)sCtrShopMsg, "That will be $1200.");
    assert(CtrShop_GetView(&v) && v.state == CTR_SHOP_VIEW_MESSAGE);
    SAYS(v.msg, "That will be $1200.");
    yesNo = TRUE;
    cursorPos = 1;
    assert(CtrShop_GetView(&v) && v.state == CTR_SHOP_VIEW_YESNO && v.answer == 1);
    SAYS(v.text, "That will be $1200.");

    /* B from the dock, at every step. */
    CtrShop_Back();
    assert(tapped && tapX == -1 && !acked && !exits);
    tapped = yesNo = FALSE;
    CtrShop_Back();
    assert(acked && !tapped && !exits);
    acked = FALSE;
    gTasks[0].func = Task_BuyHowManyDialogueHandleInput;
    CtrShop_Back();
    count = 1;
    assert(tapped && CtrShop_QuantityTouch(&count, 10) == CTR_QUANTITY_CANCEL);
    gPaletteFade.active = TRUE;
    gTasks[0].func = Task_BuyMenu;
    CtrShop_Back();
    assert(!exits && !tapped && !acked);
    gPaletteFade.active = FALSE;
    CtrShop_Back();
    assert(exits == 1 && !CtrShop_GetView(&v));
    gMain.callback2 = CB2_InitBuyMenu;
    assert(CtrShop_IsOpen() && !CtrShop_GetView(&v));
    gMain.callback2 = CB2_BuyMenu;
    gTasks[0].func = Task_BuyMenu;

    /* The count: the buttons' steps and a drag, kept within 1 and the most. */
    CtrShop_StopTouch();
    CtrShop_AddCount(10);
    assert(CtrShop_QuantityTouch(&count, 7) == CTR_QUANTITY_CHANGED && count == 7);
    CtrShop_AddCount(1);
    assert(CtrShop_QuantityTouch(&count, 7) == CTR_QUANTITY_NONE && count == 7);
    CtrShop_AddCount(-10);
    assert(CtrShop_QuantityTouch(&count, 7) == CTR_QUANTITY_CHANGED && count == 1);
    Drag(200, 100, 76);
    assert(CtrShop_QuantityTouch(&count, 7) == CTR_QUANTITY_CHANGED && count == 4);
    CtrShop_StopTouch();
    CtrShop_TapCount(TRUE);
    assert(CtrShop_QuantityTouch(&count, 7) == CTR_QUANTITY_OK && count == 4);

    /* A tap on a row takes the cursor there, a second one chooses it. */
    CtrShop_ListPoint(4 * 256 + 128, &x, &y);
    for (int i = 0; i < 2; ++i)
    {
        id = -1;
        CtrShop_Touch(CTR_SHOP_TOUCH_DOWN, x, y);
        CtrShop_Touch(CTR_SHOP_TOUCH_UP, 0, 0);
        CtrShop_ListTouch(0, &id);
        assert(listRow == 4 && id == (i ? 5 : -1));
    }
    /* An answer meant for a message that has just gone is no tap on the list. */
    CtrMenu_PostTap(-1, -1);
    id = -1;
    CtrShop_ListTouch(0, &id);
    assert(id == -1 && listRow == 4 && listScroll == 0);
    /* Dragged, the list follows the finger; let go moving, it goes on to its end and stops. */
    Drag(x, 120, 90);
    CtrShop_ListTouch(0, &id);
    assert(listScroll == 2);
    CtrShop_Touch(CTR_SHOP_TOUCH_UP, 0, 0);
    for (int i = 0; i < 200; ++i)
        CtrShop_ListTouch(0, &id);
    assert(listScroll == 3 && !sCtrTouch.coasting && id == -1);
    /* A drag begun off the list moves nothing. */
    CtrShop_StopTouch();
    Drag(40, 40, 120);
    CtrShop_ListTouch(0, &id);
    assert(listScroll == 3);
    CtrShop_StopTouch();

    /* The icons read ahead, one read a frame, each once. */
    for (int i = 0; i < 64; ++i)
    {
        int before = reads;

        CtrShop_Prefetch();
        assert(reads <= before + 1);
    }
    assert(reads == 2 * sMartInfo.itemCount && iconsRead[0] == 2 && iconsRead[19] == 91 * 2 + 1);

    /* Decorations: counted in their own category, their picture copied from
     * the sprite; the icon table's are 3 tiles square in one of 4. */
    sMartInfo.martType = MART_TYPE_DECOR;
    sMartInfo.itemList = decor;
    sMartInfo.itemCount = 3;
    data.itemsShowed = 4;
    data.selectedRow = data.scrollOffset = 0;
    data.itemSpriteIds[0] = 7;
    data.iconSlot = 1;
    gSprites[7].inUse = TRUE;
    gSprites[7].oam.shape = ST_OAM_SQUARE;
    gSprites[7].oam.size = 2;
    gSprites[7].oam.tileNum = 8;
    for (int t = 0; t < 16; ++t)
        if (t < 12 && t % 4 < 3)
            memset(vram + (8 + t) * TILE_SIZE_4BPP, t + 1, TILE_SIZE_4BPP);
    assert(CtrShop_GetView(&v) && v.decor && v.owned == 2 && v.item == 1);
    SAYS(v.names[0], "SMALL DESK"); SAYS(v.prices[0], "$3000"); SAYS(v.text, "a desk"); SAYS(v.names[3], "CANCEL");
    assert(v.picW == 3 && v.picH == 3 && v.picTiles[3 * TILE_SIZE_4BPP] == 5 && v.picTiles[8 * TILE_SIZE_4BPP] == 11);
    vram[(8 + 15) * TILE_SIZE_4BPP] = 9;
    CtrShop_GetView(&v);
    assert(v.picW == 4 && v.picH == 4 && v.picTiles[15 * TILE_SIZE_4BPP] == 9);
    data.selectedRow = 1;
    CtrShop_GetView(&v);
    assert(v.owned == 0);
    data.selectedRow = 3;
    CtrShop_GetView(&v);
    assert(v.item == 0 && v.picTiles == NULL);

    puts("shop BUY screen fixture passed");
    return 0;
}
'''
source = fixture.replace("/* VIEW */", view).replace("/* PRODUCTION */", code)
with tempfile.TemporaryDirectory() as tmp:
    inp = Path(tmp) / "shop.c"
    out = Path(tmp) / "shop"
    inp.write_text(source, encoding="utf-8")
    subprocess.run([os.environ.get("HOSTCC", "gcc"), "-std=gnu99", "-O2", "-Wall", "-Wextra", "-Werror",
                    "-Wno-sign-compare", str(inp), "-o", str(out)], check=True)
    subprocess.run([str(out)], check=True)
