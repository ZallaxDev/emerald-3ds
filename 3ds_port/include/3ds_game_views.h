#ifndef GUARD_3DS_GAME_VIEWS_H
#define GUARD_3DS_GAME_VIEWS_H

/*
 * The bottom screen's own views of the game's screens (3ds_bottom_game.inc):
 * the game's menu code runs as always and these say where it is, so the
 * bottom screen can draw it natively instead of showing its picture, and
 * take a tap as the game's own tap code takes one (CtrMenu_PostTap). A view
 * the bottom screen cannot draw says so (state NONE) and the game's picture
 * is shown in its window as before.
 */

#include "global.h"
#include "3ds_naming_layout.h"

#define CTR_VIEW_ENTRIES 8
#define CTR_VIEW_TEXT 160

/* ------------------------------------------------------------ party menu */

enum
{
    CTR_PARTY_VIEW_NONE,    /* not one the bottom screen draws: the picture */
    CTR_PARTY_VIEW_LIST,    /* choosing a mon (to act on, switch, give, teach) */
    CTR_PARTY_VIEW_MENU,    /* a mon's actions, its moves, an item's GIVE/TAKE */
    CTR_PARTY_VIEW_STATS,   /* a level up's stats: what each rose by (page 0), what it is (1) */
};

#define CTR_PARTY_DESC_NONE 0xFF

struct CtrPartyView
{
    u8 state;
    s8 cursor;              /* the slot the game's cursor is on; PARTY_SIZE CONFIRM, PARTY_SIZE + 1 CANCEL */
    s8 moving;              /* the slot being switched, -1 */
    s8 chosen;              /* the slot the menu is about, -1 */
    u8 desc[PARTY_SIZE];    /* the box's description (ABLE, NOT ABLE...), CTR_PARTY_DESC_NONE */
    u8 numEntries;
    s8 entryCursor;
    u8 fieldMove;           /* bit per entry: a field move, coloured */
    s8 cancelEntry;         /* the entry that is CANCEL, -1 */
    bool8 message;          /* a message is up (msg) */
    bool8 yesNo;            /* a yes/no box is open */
    bool8 confirm;          /* the menu has a CONFIRM button over CANCEL (choosing a team) */
    const u8 *entries[CTR_VIEW_ENTRIES];
    u8 prompt[CTR_VIEW_TEXT]; /* the prompt shown ("Choose a POKéMON."), expanded */
    u8 msg[CTR_VIEW_TEXT];  /* the message printed, expanded */
    u8 statsPage;           /* STATS: 0 the rise, 1 the new figures */
    s16 statsBefore[6], statsAfter[6]; /* NUM_STATS: HP ATK DEF SPEED SPATK SPDEF */
    /* The game's icons as they move: the frame each shows, and how far the
     * chosen one bounces (up is negative). Last: CtrParty_IconsOnly. */
    u8 iconFrame[PARTY_SIZE];
    s8 iconLift[PARTY_SIZE];
};

bool8 CtrParty_GetView(struct CtrPartyView *view);
/* A box tapped, as the game's own tap on it; PARTY_SIZE is CONFIRM, PARTY_SIZE + 1 CANCEL. */
void CtrParty_TapSlot(s8 slot);
const u8 *CtrParty_DescText(u8 desc);
bool8 CtrParty_Building(void);
/* The party menu is in the bottom screen's window: every one but the multi battle's showcase. */
bool8 CtrParty_InWindow(void);

/* ------------------------------------------------------------ summary */

enum
{
    CTR_SUM_VIEW_NONE,
    CTR_SUM_VIEW_PAGE,      /* a page (INFO, SKILLS, BATTLE MOVES, CONTEST MOVES) */
};

enum
{
    CTR_SUM_MOVES_VIEW,     /* the moves as they are */
    CTR_SUM_MOVES_CHOOSE,   /* one chosen (its details shown) */
    CTR_SUM_MOVES_SWITCH,   /* one being moved to another place */
    CTR_SUM_MOVES_REPLACE,  /* the one to forget for the new one (a fifth) */
    CTR_SUM_MOVES_HM,       /* that one is an HM: the game says so */
};

/* The summary's taps, as its own code takes them (CtrSummary_NativeTap). */
enum
{
    CTR_SUM_TAP_PAGE,       /* a page's tab: index */
    CTR_SUM_TAP_MON,        /* the previous (0) or next (1) mon */
    CTR_SUM_TAP_MOVE,       /* a move's row: index, 4 the new move */
    CTR_SUM_TAP_BACK,       /* B */
    CTR_SUM_TAP_STATS,      /* SKILLS' stats, IVs, EVs */
    CTR_SUM_TAP_LEAVE,      /* B, for another screen (CtrBottom_LeaveTo) */
};

struct CtrSummaryView
{
    u8 state;
    bool8 loading;          /* still being built: its frame, nothing in it */
    u8 page, minPage, maxPage;
    u8 movesMode;           /* CTR_SUM_MOVES_* */
    u8 firstMove, secondMove;
    bool8 isEgg, shiny, canChangeMon;
    u8 level, gender, ailment, statsMode, ppBonuses;
    u16 species, picSpecies, ball, item, dexNum, otId;
    u32 pid, exp, toNextLevel;
    u16 hp, maxHp, stats[5];   /* ATK DEF SPATK SPDEF SPEED */
    u8 ivs[6], evs[6];
    u16 moves[5];           /* the fifth: the move to learn */
    u8 pp[5];
    u8 types[2];
    const u8 *abilityName, *abilityDesc;
    u8 nick[12], ot[12];
    u8 memo[CTR_VIEW_TEXT];
    /* Last: the mon's sprite as it is now, moving with its animation (the
     * bottom screen redraws only the picture when nothing before changed).
     * picTiles (64x64, the GBA's 1D layout) and picPal are copies, kept
     * after the summary closes; NULL with no sprite to read. picMatrix is
     * the sprite's 8.8 matrix, screen to picture, with picAffine set. */
    const u8 *picTiles;
    const u16 *picPal;
    u32 picSum;
    s16 picX, picY;
    s16 picMatrix[4];
    u8 picAffine;           /* ST_OAM_AFFINE_OFF, _NORMAL or _DOUBLE */
    bool8 picHFlip;
};

bool8 CtrSummary_GetView(struct CtrSummaryView *view);
/* The summary from the field's or a battle's party menu, or from the boxes,
 * is up (drawn here). */
bool8 CtrSummary_InWindow(void);
/* That summary was opened from the boxes: the dock leaves for no other screen. */
bool8 CtrSummary_FromBoxes(void);
void CtrSummary_NativeTap(u8 kind, u8 index);

/* ------------------------------------------------------------ bag */

enum
{
    CTR_BAG_VIEW_NONE,
    CTR_BAG_VIEW_LIST,      /* choosing an item */
    CTR_BAG_VIEW_SWAP,      /* one being moved (swapRow) */
    CTR_BAG_VIEW_ACTIONS,   /* its menu: USE, GIVE, TOSS... */
    CTR_BAG_VIEW_QUANTITY,  /* how many to toss, deposit or sell */
    CTR_BAG_VIEW_YESNO,     /* a question (text) and YES/NO */
    CTR_BAG_VIEW_MESSAGE,   /* a message (msg) waiting to go on */
};

#define CTR_BAG_ROWS 8
#define CTR_BAG_NAME 24
#define CTR_BAG_ENTRIES 6

/* A row's extras. */
#define CTR_BAG_ROW_COUNT      (1 << 0) /* its quantity is shown */
#define CTR_BAG_ROW_REGISTERED (1 << 1) /* the item SELECT uses */

struct CtrBagView
{
    u8 state;
    u8 pocket, bagFrame;    /* the bag's picture for the pocket (its frame) */
    bool8 female, pocketSwitch;
    u8 numRows, cursor;     /* the rows shown and the cursor's among them */
    s8 swapRow;             /* the row of the item being moved, -1 */
    u16 scroll, total;      /* the first row shown, the rows there are */
    u16 items[CTR_BAG_ROWS];   /* ITEM_NONE: CLOSE BAG */
    u16 counts[CTR_BAG_ROWS];
    u8 flags[CTR_BAG_ROWS];
    u8 names[CTR_BAG_ROWS][CTR_BAG_NAME];
    u16 item;               /* the item described or acted on */
    u8 sort;                /* SORT BAG's button: 0 none, 1 by kind, 2 by name */
    u8 numEntries;
    s8 entryCursor;         /* among the entries shown; YESNO: 0 YES, 1 NO */
    u8 entryPos[CTR_BAG_ENTRIES];  /* each one's place in the game's menu */
    const u8 *entries[CTR_BAG_ENTRIES];
    s16 count, max;
    u8 text[CTR_VIEW_TEXT]; /* what the description window says */
    u8 msg[CTR_VIEW_TEXT];  /* the message printed */
};

bool8 CtrBag_GetView(struct CtrBagView *view);
/* The bag in the bottom screen's window (from the field, the field's party
 * menu, a battle, the PC's deposit or a shop's SELL), not over the whole
 * screen. */
bool8 CtrBag_InWindow(void);
/* A point of the item list, its rows counted in 1/256s from its top, in
 * pixels of the bag's picture (for CtrBag_Touch). */
void CtrBag_ListPoint(s32 row256, s16 *x, s16 *y);
/* SORT BAG's button (START does the same). */
void CtrBag_TapSort(void);
/* The key item is registered (MORE REGISTERED: one of up to four). */
bool8 CtrRegistered_Has(u16 item);
/* The pocket name's arrows: the previous (-1) or next (1) pocket. */
void CtrBag_TapPocket(s8 dir);
/* How many: delta more (fewer), as the d-pad would count. */
void CtrBag_AddCount(s16 delta);
/* How many: the number taken (as A), or not (as B). */
void CtrBag_TapCount(bool8 ok);
/* Moving an item: left where it was. */
void CtrBag_CancelSwap(void);
u8 CtrBag_SpriteFrame(u8 pocket);
/* A text of the game's expanded, an amount as the game writes it, and what a
 * message shows last (after its last \\p), each into CTR_VIEW_TEXT at most:
 * for the shop's view too. */
void CtrBag_CopyText(u8 *dst, const u8 *src);
void CtrBag_Money(u8 *dst, s32 amount);
void CtrBag_LastPage(u8 *dst, const u8 *src);

/* ------------------------------------------------------------ shop */

enum
{
    CTR_SHOP_VIEW_NONE,
    CTR_SHOP_VIEW_LIST,     /* choosing what to buy */
    CTR_SHOP_VIEW_QUANTITY, /* how many */
    CTR_SHOP_VIEW_YESNO,    /* the price asked (text) and YES/NO */
    CTR_SHOP_VIEW_MESSAGE,  /* a message (msg) */
};

#define CTR_SHOP_PRICE 12

/* The shop's BUY screen: a mart's items or a decoration shop's. Its list is
 * as long as the bag's (CTR_BAG_ROWS). */
struct CtrShopView
{
    u8 state;
    bool8 decor;            /* decorations, not items */
    u8 numRows, cursor;     /* the rows shown and the cursor's among them */
    s8 answer;              /* YESNO: the game's cursor, 0 YES, 1 NO */
    u16 scroll, total;      /* the first row shown, the rows there are */
    u8 names[CTR_BAG_ROWS][CTR_BAG_NAME];
    u8 prices[CTR_BAG_ROWS][CTR_SHOP_PRICE]; /* empty: CANCEL */
    u16 item;               /* the item (or decoration) described; 0 CANCEL */
    s16 owned;              /* how many the player has */
    s16 count, max;
    u8 money[CTR_SHOP_PRICE];
    u8 text[CTR_VIEW_TEXT]; /* the description, or what is asked */
    u8 msg[CTR_VIEW_TEXT];  /* the message printed */
    /* A decoration's picture, as the game's sprite has it: picW by picH tiles
     * in rows, a copy; NULL with none. */
    const u8 *picTiles;
    const u16 *picPal;
    u32 picSum;
    u8 picW, picH;
};

bool8 CtrShop_GetView(struct CtrShopView *view);
/* As the bag's: a point of the list for CtrShop_Touch, so many more or fewer,
 * the number taken (as A) or not (as B). */
void CtrShop_ListPoint(s32 row256, s16 *x, s16 *y);
void CtrShop_AddCount(s16 delta);
void CtrShop_TapCount(bool8 ok);
/* B, whatever is up: the list closes, a number or a question is left, a
 * message goes on. */
void CtrShop_Back(void);
/* The window a message is printed in, for its page (CtrText_PrinterPage). */
u8 CtrShop_MessageWindow(void);

/* ------------------------------------------------------------ Pokédex */

enum
{
    CTR_DEX_VIEW_NONE,
    CTR_DEX_VIEW_LIST,      /* the list, all or a search's results */
    CTR_DEX_VIEW_INFO,      /* a mon's entry */
    CTR_DEX_VIEW_MENU,      /* the list's START menu, over the list */
    CTR_DEX_VIEW_SEARCH,    /* the search */
    CTR_DEX_VIEW_AREA,      /* the entry's area page */
    CTR_DEX_VIEW_CRY,       /* its cry page */
    CTR_DEX_VIEW_SIZE,      /* its size page */
    CTR_DEX_VIEW_CAUGHT,    /* the entry of a mon just caught, over the battle */
};

/* The search's parameters, in the game's order (pokedex.c's SEARCH_*). */
enum
{
    CTR_DEX_PARAM_NAME,
    CTR_DEX_PARAM_COLOR,
    CTR_DEX_PARAM_TYPE1,
    CTR_DEX_PARAM_TYPE2,
    CTR_DEX_PARAM_ORDER,
    CTR_DEX_PARAM_MODE,
    CTR_DEX_PARAMS
};

/* The search's state: choosing, searching, its result waiting for a tap. */
enum
{
    CTR_DEX_SEARCH_CHOOSE,
    CTR_DEX_SEARCH_BUSY,
    CTR_DEX_SEARCH_FOUND,
    CTR_DEX_SEARCH_NONE_FOUND,
};

/* The area page's map: the region map's cells (32 by 20 of its 8x8 tiles,
 * as region_map.c's GetRegionMapSecIdAt counts them) where the mon lives,
 * and the places marked (caves and the Safari Zone) by their cell. */
#define CTR_DEX_AREA_ROWS 20
#define CTR_DEX_AREA_MARKS 16
#define CTR_DEX_WAVE 64

/* The rows shown round the chosen one: it is in the middle, but for the
 * list's ends, where the rows start at the top (or end at the bottom). */
#define CTR_DEX_ROWS 5

struct CtrDexRow
{
    u16 dexNum;             /* national; 0 no row */
    u16 species;            /* SPECIES_NONE while not seen */
    bool8 owned;
    u8 number[8];           /* as the game numbers it in this dex ("No010") */
};

struct CtrDexView
{
    u8 state;
    bool8 national, searchResults, owned;
    u8 order;
    u16 seen, own, selected, count;
    struct CtrDexRow rows[CTR_DEX_ROWS];
    u8 chosenRow;           /* the row of the chosen one */
    /* The mon chosen (in the list) or the entry's. */
    u16 dexNum, species;
    u8 number[8];
    u8 category[32], height[16], weight[16];
    const u8 *description;
    u8 footprint[32];       /* 16x16, 1bpp, as the game's */
    /* INFO: the tab under the game's cursor (1 AREA, 2 CRY, 3 SIZE, 4 CANCEL). */
    u8 tabCursor;
    /* MENU: its cursor and how many entries (4, or 5 over search results). */
    u8 menuCursor, menuCount;
    /* SEARCH: each parameter's value (index of its options) and how many
     * options it has (0 when it is not offered), the top bar's item and the
     * menu's (the game's cursor), its state. */
    u8 param[CTR_DEX_PARAMS], paramCount[CTR_DEX_PARAMS];
    const u8 *paramText[CTR_DEX_PARAMS];
    u8 topBarItem, menuItem, searchState;
    bool8 searchMenu;       /* the cursor is on the parameters, not the top bar */
    /* AREA: a bit a cell, the marked places, whether none is known. */
    u32 areaRows[CTR_DEX_AREA_ROWS];
    u8 marks, markX[CTR_DEX_AREA_MARKS], markY[CTR_DEX_AREA_MARKS];
    bool8 areaUnknown;
    /* CRY: the waveform drawn so far, oldest first (-127..127), the meter. */
    s8 wave[CTR_DEX_WAVE];
    u8 volume;              /* 0..10 */
    /* SIZE: the game's scales (256 is 1:1) and offsets of the trainer and
     * the mon, the player's gender. */
    u16 trainerScale, monScale;
    s16 trainerOffset, monOffset;
    u8 gender;
};

enum
{
    CTR_DEX_TAP_CHOOSE,     /* A: the chosen mon's entry */
    CTR_DEX_TAP_SEARCH,     /* SELECT: the search */
    CTR_DEX_TAP_TAB,        /* the entry's tab: index */
    CTR_DEX_TAP_BACK,       /* B */
    CTR_DEX_TAP_MENU,       /* the START menu's entry: index (0xFF: close it) */
    CTR_DEX_TAP_PARAM,      /* a search parameter one back (index * 2) or on (+ 1) */
    CTR_DEX_TAP_SEARCH_GO,  /* the search's SEARCH (0) or SHIFT (1) */
    CTR_DEX_TAP_ANY,        /* a message waiting for A goes on */
    CTR_DEX_TAP_PLAY,       /* the cry page's play */
};

bool8 CtrPokedex_GetView(struct CtrDexView *view);
void CtrPokedex_NativeTap(u8 kind, u8 index);
/* A touch on the list, rows256 rows (1/256s) from the chosen one's middle,
 * as the list's own touch at that row (a tap, a drag scrolling it). */
void CtrPokedex_ListTouch(u8 phase, s32 rows256);
/* The scroll bar tapped at at256 of its length (0..256). */
void CtrPokedex_TapBar(s32 at256);
/* A touch on the entry, dy pixels down from where it began: a swipe up or
 * down is the next or previous mon, as in the game's own touch. */
void CtrPokedex_EntryTouch(u8 phase, s16 dy);
/* The page of a mon just caught (the battle's DisplayCaughtMonDexPage): up
 * from its loading to its fade out; the mon's national dex number, 0 with
 * none; a tap that goes on from it, as A or B. */
bool8 CtrPokedex_IsCaughtMonPage(void);
u16 CtrPokedex_CaughtDexNum(void);
void CtrPokedex_CaughtTap(void);
/* The game's caught mark: 8x16, 4bpp. */
const u8 *CtrPokedex_CaughtBallGfx(void);

/* ------------------------------------------------------------ the PC's boxes */

/*
 * The boxes drawn natively over the whole bottom screen (without the
 * classic menus, 3ds_bottom_storage.inc): the game's storage code runs as
 * always, says here what it waits for, and takes the layout's taps
 * (CtrStorage_NativeTap) where it takes the buttons - the cursor goes to
 * the slot tapped and A, or the menu's first entry, is done there - so every
 * change to the boxes and the party is still its own. The box's and the
 * party's Pokémon are read from the save (gPokemonStoragePtr, gPlayerParty).
 */
enum
{
    CTR_STORAGE_VIEW_NONE,        /* not open */
    CTR_STORAGE_VIEW_LOADING,     /* being set up, or opened again in another option */
    CTR_STORAGE_VIEW_IDLE,        /* waiting for input in the boxes */
    CTR_STORAGE_VIEW_BUSY,        /* the cursor moving, a box scrolling, a Pokémon being picked up... */
    CTR_STORAGE_VIEW_MESSAGE,     /* a message waiting to go on (msg) */
    CTR_STORAGE_VIEW_MENU,        /* one of the PC's menus (entries), with its message */
    CTR_STORAGE_VIEW_YESNO,       /* a question (msg), YES or NO */
    CTR_STORAGE_VIEW_CHOOSE_BOX,  /* which box (chooseBox), with its message */
    CTR_STORAGE_VIEW_MARKINGS,    /* the markings menu */
    CTR_STORAGE_VIEW_ITEM_INFO,   /* an item's description (infoItem), waiting to go on */
};

/* The game's cursor areas (pokemon_storage_system.c's CURSOR_AREA_*). */
enum { CTR_STORAGE_AREA_BOX, CTR_STORAGE_AREA_PARTY, CTR_STORAGE_AREA_TITLE, CTR_STORAGE_AREA_BUTTONS };
/* The PC's options (OPTION_*). */
enum { CTR_STORAGE_WITHDRAW, CTR_STORAGE_DEPOSIT, CTR_STORAGE_MOVE_MONS, CTR_STORAGE_MOVE_ITEMS };

#define CTR_STORAGE_ENTRIES 7

struct CtrStorageView
{
    u8 state;
    u8 option;              /* CTR_STORAGE_WITHDRAW... */
    u8 box;                 /* the box on show */
    u8 cursorArea;          /* CTR_STORAGE_AREA_*, where the cursor is or is on its way to */
    s8 cursorPos;           /* a slot of the box, of the party (PARTY_SIZE its CANCEL), 0/1 of the buttons */
    bool8 partyShown;       /* the game's party is up (the cursor can go into it) */
    bool8 holdingMon;       /* a Pokémon in hand (CtrStorage_DisplayMon is it) */
    bool8 autoAction;       /* SELECT's auto action is on */
    u8 multi;               /* selecting or moving several (buttons only) */
    bool8 message;          /* the message window is up (msg) */
    u16 heldItem;           /* MOVE ITEMS: the item in hand, ITEM_NONE */
    /* What the game's display shows, for a change to be noticed. */
    u16 displaySpecies, displayItem;
    u32 displayPersonality;
    u8 displayMarkings;
    u8 numEntries;
    s8 entryCursor;         /* MENU, YESNO: the game's cursor */
    u8 chooseBox;           /* CHOOSE_BOX: the box it is on */
    u8 markings;            /* MARKINGS: as they are set in it (a bit each) */
    s8 markCursor;          /* ... its cursor: a marking, OK, CANCEL */
    u16 infoItem;
    const u8 *entries[CTR_STORAGE_ENTRIES];
    u8 msg[CTR_VIEW_TEXT];
};

/* The taps (CtrStorage_NativeTap), each taken by what waits for input when
 * it is the first; one for something else is dropped with those after it. */
enum
{
    CTR_STORAGE_TAP_SELECT,   /* a = area, b = position: the cursor goes there */
    CTR_STORAGE_TAP_OPEN,     /* ... and A is done there (its menu) */
    CTR_STORAGE_TAP_QUICK,    /* ... and the menu's first entry: pick up, place, shift, withdraw, store, take, give, switch */
    CTR_STORAGE_TAP_SCROLL,   /* a = 1 the next box, -1 the one before */
    CTR_STORAGE_TAP_SUMMARY,  /* the summary of the Pokémon at the cursor */
    CTR_STORAGE_TAP_MODE,     /* the boxes opened again in option a, as the PC's menu opens them */
    CTR_STORAGE_TAP_CLOSE,    /* CLOSE BOX */
    CTR_STORAGE_TAP_ENTRY,    /* a menu's or a question's entry a; -1 away from a menu (B; a question takes none) */
    CTR_STORAGE_TAP_ACK,      /* on with the message */
    CTR_STORAGE_TAP_BOX,      /* the box chooser: a = -1/1 its arrows, 0 a box chosen (b, or -1 the one shown), 2 CANCEL */
    CTR_STORAGE_TAP_MARK,     /* the markings menu's row a (a marking, OK, CANCEL); -1 away from it */
    CTR_STORAGE_TAP_PUT,      /* QUICK with something in hand; with the hand empty by then, SELECT */
};

bool8 CtrStorage_GetView(struct CtrStorageView *view);
void CtrStorage_NativeTap(u8 kind, s8 a, s8 b);
/* Taps not taken yet (or a slot the cursor is still going to). */
bool8 CtrStorage_NativePending(void);
/* The Pokémon the game's display is about, whole; FALSE with none. */
struct Pokemon;
bool8 CtrStorage_DisplayMon(struct Pokemon *mon);
/* A box's wallpaper as the game loads it (assets: Port_ResolveAssetPointer). */
bool8 CtrStorage_Wallpaper(u8 boxId, const u32 **tiles, const u32 **tilemap, const u16 **palettes,
                           const u16 **waldaColors, const u32 **waldaIcon);

/* ------------------------------------------------------------ menu.c */

/* A tap on the game's screen, in pixels of its picture. */
void CtrMenu_PostTap(s16 x, s16 y);
/* The open menu's entry tapped (or -1: away from it, as B), as a tap on the
 * picture there would be. */
void CtrMenu_PostEntry(s8 entry);
/* A message waiting for A goes on. */
void CtrMenu_PostAck(void);
bool8 CtrMenu_YesNoOpen(void);

/* The main menu is up (main_menu.c, 0095-main-menu-top-card.patch): the port's
 * panel is the top screen for all of it, so none of the menu's own windows is
 * ever seen there. */
bool8 CtrMainMenu_CardUp(void);
/* ... and it carries the saved game's trainer card, there being a game to
 * continue; before a new game the panel is the backdrop alone. */
bool8 CtrMainMenu_SavedGame(void);

/* ------------------------------------------------------------ naming screen */

enum
{
    CTR_NAMING_VIEW_NONE,   /* not up, or not made yet: the backdrop only (who is named is set, for the picture to load) */
    CTR_NAMING_VIEW_KEYS,   /* the keyboard, taking keys */
    CTR_NAMING_VIEW_BUSY,   /* a page turning, the cursor travelling, coming in or going out: the keys are drawn, they take no tap */
    CTR_NAMING_VIEW_MESSAGE,/* "sent to the PC": msg, a tap goes on */
};

#define CTR_NAMING_ROWS 4
#define CTR_NAMING_COLS CTR_NAMING_LAYOUT_COLS
#define CTR_NAMING_TEXT 16      /* the game's text buffer */

/* The game's tap kinds (CtrNaming_NativeTap). */
enum
{
    CTR_NAMING_TAP_KEY,     /* a = column, b = row | (page << 4) of the keyboard page shown */
    CTR_NAMING_TAP_PAGE,    /* a = the page to turn to (CtrNamingView.page's values) */
    CTR_NAMING_TAP_BACK,    /* delete, as B */
    CTR_NAMING_TAP_OK,      /* accept, as A on OK */
    CTR_NAMING_TAP_CELL,    /* a = a character cell of the text: the caret goes there */
    CTR_NAMING_TAP_MESSAGE, /* a tap on the message: on with it */
};

struct CtrNamingView
{
    u8 state;
    u8 use;                 /* NAMING_SCREEN_PLAYER, _BOX, _CAUGHT_MON, _NICKNAME, _WALDA */
    u8 maxChars;            /* the template's: 7, 8, 10, 15 in most games, 5 for a Japanese name */
    u8 caret;               /* the cell a key would write in */
    u8 text[CTR_NAMING_TEXT]; /* as typed: EOS where there is nothing yet */
    u8 page;                /* the keyboard page shown, the game's own number (0 symbols, 1 upper, 2 lower) */
    u8 cols;                /* the keys in a row on this page */
    u32 gapAfter;           /* bit n: a gap after column n (the keys come in groups) */
    u32 spacer;             /* bit n: column n holds no key (a Japanese row's space between groups) */
    u8 keys[CTR_NAMING_ROWS][CTR_NAMING_COLS]; /* the character each key writes */
    s8 cursorX, cursorY;    /* the game's cursor, for the focus ring; x == cols is the buttons' column */
    u8 gender;              /* a Pokémon's: MON_MALE, MON_FEMALE or MON_GENDERLESS */
    u16 species;            /* the Pokémon named; for the player's name, the player's gender */
    u32 personality;        /* its personality, for its colours */
    u8 title[CTR_VIEW_TEXT]; /* the question as the game prints it, expanded */
    u8 msg[CTR_VIEW_TEXT];  /* MESSAGE: what the game says */
};

bool8 CtrNaming_GetView(struct CtrNamingView *view);
/* A keyboard page as the player's name would show it (state KEYS, the game's language's keys and layout), with
 * no naming screen up: for its plates to be made ahead. FALSE for a page there is none of. */
bool8 CtrNaming_WarmView(struct CtrNamingView *view, u8 page);
/* True from when the naming screen is created until it is closed. */
bool8 CtrNaming_IsOpen(void);
/* A tap, as the game's own input takes it (CtrNaming_TakeTap in naming_screen.c). */
void CtrNaming_NativeTap(u8 kind, u8 a, u8 b);

/* ------------------------------------------------------------ union room chat */

enum
{
    CTR_CHAT_VIEW_NONE,     /* not up */
    CTR_CHAT_VIEW_KEYS,     /* the keyboard, taking keys */
    CTR_CHAT_VIEW_BUSY,     /* sending, a page turning, a message on its own: drawn, no tap */
    CTR_CHAT_VIEW_MENU,     /* the page menu (SELECT): items, itemCursor */
    CTR_CHAT_VIEW_YESNO,    /* a question: prompt, yes or no */
    CTR_CHAT_VIEW_MESSAGE,  /* a message with no choice; a tap goes on */
    CTR_CHAT_VIEW_PICK,     /* "register where": a row of the registered texts, or cancel */
};

#define CTR_CHAT_COLS 5
#define CTR_CHAT_ROWS 10
#define CTR_CHAT_LINES 4
#define CTR_CHAT_LINE_LEN 64
#define CTR_CHAT_MAX 15         /* MAX_MESSAGE_LENGTH */
#define CTR_CHAT_ITEMS 5
#define CTR_CHAT_PAGE_REGISTER 3   /* UNION_ROOM_KB_PAGE_REGISTER (checked in 3ds_chat_view.inc) */

/* The chat's taps (CtrChat_NativeTap). */
enum
{
    CTR_CHAT_TAP_KEY,       /* a = column, b = row; on the registered page its row is appended */
    CTR_CHAT_TAP_PAGE,      /* a = the page (UNION_ROOM_KB_PAGE_*) */
    CTR_CHAT_TAP_BACK,      /* delete, or quit from an empty message; the cancel of a pick */
    CTR_CHAT_TAP_SEND,      /* START */
    CTR_CHAT_TAP_CASE,      /* R: the last letter's case, or register on the registered page */
    CTR_CHAT_TAP_ITEM,      /* a = the page menu's item, or 0 yes, 1 no */
    CTR_CHAT_TAP_MESSAGE,   /* on with a message */
};

struct CtrChatView
{
    u8 state;
    u8 page;                /* UNION_ROOM_KB_PAGE_* */
    s8 col, row;            /* the game's cursor */
    u8 length;              /* the characters in the message */
    u8 text[2 * CTR_CHAT_MAX + 1];
    /* The page's keys, each a character (two bytes for an extra symbol), EOS where there is none. */
    u8 keys[CTR_CHAT_ROWS][CTR_CHAT_COLS][3];
    u8 registered[CTR_CHAT_ROWS][21];
    /* The last messages received, oldest first, and who from (a colour index). */
    u8 numLines;
    u8 lines[CTR_CHAT_LINES][CTR_CHAT_LINE_LEN];
    u8 lineColor[CTR_CHAT_LINES];
    const u8 *tabs[4];      /* the page menu's titles of the four pages */
    const u8 *items[CTR_CHAT_ITEMS];
    u8 numItems, itemCursor;
    u8 prompt[CTR_VIEW_TEXT];
};

bool8 CtrChat_GetView(struct CtrChatView *view);
bool8 CtrChat_IsOpen(void);
void CtrChat_NativeTap(u8 kind, u8 a, u8 b);

/* ------------------------------------------------------------ a menu in the field */

#define CTR_FM_MAX 12
#define CTR_FM_TEXT 24

/*
 * The game's own menu (menu.c: a script's multichoice, a yes/no box, the PC's
 * and the others that use its cursor) being asked for an answer, for the
 * bottom screen to offer its entries as buttons. What an entry says is what
 * the game printed in the menu's window; a tap is the entry chosen as A
 * would (CtrFieldMenu_Pick).
 */
struct CtrFieldMenuView
{
    u8 count;               /* 0: no menu is waiting */
    u8 columns;             /* 1 for a list */
    u8 cursor;
    u8 yesNo;
    u8 locked;              /* still up, but the game is not taking an answer (an animation of its own) */
    u8 noCancel;            /* B does nothing in it: no CANCEL button */
    u8 serial;              /* which menu this is: a tap is given back with it (CtrFieldMenu_Pick) */
    u8 text[CTR_FM_MAX][CTR_FM_TEXT];
};

bool8 CtrFieldMenu_GetView(struct CtrFieldMenuView *view);
/* An entry tapped; -1 is B. serial is the view's: a tap on a menu that is gone is dropped. */
void CtrFieldMenu_Pick(s8 entry, u8 serial);
/* The game's code, on a frame its menu is up but not asked for an answer: the
 * buttons stay, locked, instead of going away for the length of an animation. */
void CtrMenu_Hold(void);
/* The menu just set up ignores B (until its window is forgotten or another menu is set up). */
void CtrMenu_SetNoCancel(void);
/* Every window is gone (InitWindows, FreeAllWindowBuffers): nothing printed is an entry any more. */
void CtrMenu_ForgetAll(void);
/* Whether a menu set up now is offered as those buttons: then its window is
 * taken off the top screen, where the game's picture is, so that it is not
 * seen a second time there (menu.c, CtrMenu_NewMenu). The menus of the game's
 * own screens - the bag's, the party's, the boxes' - are not: those screens
 * have buttons of their own here, and their picture is not the field's. */
bool8 CtrMenu_ShownBelow(void);

/* ------------------------------------------------------------ Berry Blender */

#define CTR_BLENDER_PLAYERS 4
#define CTR_BLENDER_STEP 20 /* the Pokéblock's bar is given in steps of this many of the game's units */
#define CTR_BLENDER_NAME 8  /* PLAYER_NAME_LENGTH + 1 */

enum { CTR_BLENDER_NONE, CTR_BLENDER_PLAY, CTR_BLENDER_WATCH };
/* What the bowl's button shows while it cannot be pressed: nothing (the
 * berries going in), the game's countdown, or that the blend is done. */
enum { CTR_BLENDER_LABEL_NONE, CTR_BLENDER_LABEL_3, CTR_BLENDER_LABEL_2, CTR_BLENDER_LABEL_1, CTR_BLENDER_LABEL_START,
       CTR_BLENDER_LABEL_DONE };

struct CtrBlenderView
{
    u8 state;               /* CTR_BLENDER_NONE; _PLAY: the bowl turning, taking A; _WATCH: berries going in, the countdown, the end */
    u8 numPlayers, own;     /* who is playing, and which of them is this console's */
    u8 label;               /* CTR_BLENDER_LABEL_*, with _WATCH */
    u8 bowl;                /* the bowl is in: its needle shows */
    u8 needle;              /* where the bowl's needle points: arrowPos >> 8, 0 up, growing anticlockwise */
    u8 arrow[CTR_BLENDER_PLAYERS];      /* each player's arrow: 0 top left, 1 top right, 2 bottom left, 3 bottom right */
    u16 rpm, maxRpm;        /* hundredths of a revolution per minute, now (0 without the bowl) and the best so far */
    u16 progress, progressMax; /* the bar as the game shows it, in CTR_BLENDER_STEPs */
    u16 scores[CTR_BLENDER_PLAYERS][3]; /* best, good, miss */
    u16 items[CTR_BLENDER_PLAYERS];     /* the berry each put in */
    u8 names[CTR_BLENDER_PLAYERS][CTR_BLENDER_NAME];
};

/* The Berry Blender's own pictures, for the bottom screen to draw them (any
 * may be an asset stub: Port_ResolveAssetPointer). */
struct CtrBlenderArt
{
    const u16 *outerPal;    /* the machine's palette (outer.gbapal) */
};
void CtrBlender_GetArt(struct CtrBlenderArt *art);
bool8 CtrBlender_GetView(struct CtrBlenderView *view);
/* The Berry Blender's screen is the one running, from its first frame to its last. */
bool8 CtrBlender_Active(void);

/* ------------------------------------------------------------ Contest: the move to appeal with */

#define CTR_CONTEST_MOVES 4
#define CTR_CONTEST_NICK 12
#define CTR_CONTEST_HEARTS 8 /* the hearts a move can have (MAX_CONTEST_MOVE_HEARTS) */

enum { CTR_CONTEST_COMBO = 1, CTR_CONTEST_REPEAT = 2 };
enum { CTR_CONTEST_SELECT, CTR_CONTEST_CONFIRM, CTR_CONTEST_CANCEL };

/*
 * The contest's move choice (Task_HandleMoveSelectInput) while it waits: the
 * four moves with what the game's own page shows of each - its category, the
 * appeal hearts, the jam hearts and the COMBO / repeated marks - and the text
 * of the effect of the one the cursor is on. A tap is handed back as the
 * D-pad, A or B would have been (CtrContest_Act).
 */
struct CtrContestView
{
    u8 state;               /* 0: no choice is waiting */
    u8 count, selected;     /* moves it has, and the cursor's */
    u8 round, rounds;       /* the appeal now, of how many */
    u16 species;
    u32 personality;
    u8 nick[CTR_CONTEST_NICK];
    u16 moves[CTR_CONTEST_MOVES];
    u8 category[CTR_CONTEST_MOVES];
    u8 hearts[CTR_CONTEST_MOVES], jam[CTR_CONTEST_MOVES];
    u8 flags[CTR_CONTEST_MOVES];
    const u8 *effect;       /* the selected move's description */
};

bool8 CtrContest_GetView(struct CtrContestView *view);

/* ------------------------------------------------------------ Contest: the contestants' boxes */

#define CTR_CONTEST_BOXES 4
#define CTR_CONTEST_TRAINER 8
#define CTR_CONTEST_BOX_HEARTS 16   /* two lines of eight, as the GBA's box has room for */
#define CTR_CONTEST_SLIDER_MAX 56   /* the heart's slide along its line, in GBA pixels */
#define CTR_CONTEST_NO_SLIDER 0xFF
#define CTR_CONTEST_CURTAIN 160     /* the curtain all the way down, in GBA lines */
enum { CTR_CONTEST_HEART_NONE, CTR_CONTEST_HEART_RED, CTR_CONTEST_HEART_BLACK };
enum
{
    CTR_CONTEST_SYMBOL_NONE,
    CTR_CONTEST_SYMBOL_CIRCLE,
    CTR_CONTEST_SYMBOL_WAVE,
    CTR_CONTEST_SYMBOL_X,
    CTR_CONTEST_SYMBOL_SWIRL,
    CTR_CONTEST_SYMBOL_SQUARE,
};
/* nextTurn: 0 none shown, 1-4 the turn, CTR_CONTEST_NEXT_RANDOM the game's "?" */
#define CTR_CONTEST_NEXT_RANDOM 5

/*
 * One contestant's box, as the GBA's right-hand column shows it: what the
 * game drew on it (its hearts, stars and symbol are read from the layer it
 * draws them on), where its heart slider is, its NEXT TURN mark, and whether
 * its box is blinking for its turn or its Pokemon is on the stage.
 */
struct CtrContestBox
{
    u32 personality;
    u16 species;
    u8 nick[CTR_CONTEST_NICK];
    u8 trainer[CTR_CONTEST_TRAINER];
    u8 hearts[CTR_CONTEST_BOX_HEARTS];
    u8 stars, symbol;
    u8 slider;              /* 0..CTR_CONTEST_SLIDER_MAX, or CTR_CONTEST_NO_SLIDER */
    u8 nextTurn;
    bool8 player, blinking, performing;
    u8 unused[3];           /* no padding: the bottom screen compares views with memcmp */
};

/*
 * The contest hall's boxes in their rows, top to bottom, while its appeals
 * run (CB2_ContestMain), and how far the curtain over them is down. The
 * bottom screen draws them; the top keeps the stage (ctr_contest_layout.h).
 */
struct CtrContestBoard
{
    u8 state;               /* 0: no contest hall */
    u8 round, rounds;       /* the appeal now, of how many */
    u8 category, rank;      /* CONTEST_CATEGORY_*, CONTEST_RANK_* */
    u8 curtain;             /* 0 up .. CTR_CONTEST_CURTAIN down */
    u8 unused[2];
    struct CtrContestBox box[CTR_CONTEST_BOXES];
};

bool8 CtrContest_GetBoard(struct CtrContestBoard *board);
/* The contest is the screen running (its appeals and its results), from its first frame to its last. */
bool8 CtrContest_Active(void);
/* kind CTR_CONTEST_SELECT: move `value` of those shown; the others take no value. */
void CtrContest_Act(u8 kind, u8 value);

/* ------------------------------------------------------------ Easy Chat */

#define CTR_EC_WORDS 9
#define CTR_EC_TEXT 20
#define CTR_EC_GROUPS 22

/* What the game is asking: the phrase and its buttons, the groups or the alphabet, a group's words, a message
 * to read (A), the Quiz Lady's question shown (A: the answer, B: back); OTHER is a prompt, whose YES / NO are
 * the game's own menu. */
enum { CTR_EC_NONE, CTR_EC_MAIN, CTR_EC_KEYBOARD, CTR_EC_WORDS_PAGE, CTR_EC_MESSAGE, CTR_EC_OTHER, CTR_EC_QUIZ };

#define CTR_EC_PAGE 12 /* the words the bottom screen shows at a time */

/*
 * What a tap asks for (CtrEasyChat_Act); each is carried out as the keys the
 * game reads would, and is taken only in the state its button is drawn in:
 * SLOT and FOOTER in CTR_EC_MAIN; GROUP, LETTER, KB_MODE and KB_DELETE in
 * CTR_EC_KEYBOARD; WORD in CTR_EC_WORDS_PAGE; BACK and MESSAGE in the state
 * given as their `a` (BACK: keyboard, words or quiz; MESSAGE: message or quiz).
 */
enum
{
    CTR_EC_ACT_NONE,
    CTR_EC_ACT_SLOT,        /* a: the phrase's word to change */
    CTR_EC_ACT_FOOTER,      /* a: DEL. ALL / CANCEL / OK / (the quiz's) */
    CTR_EC_ACT_GROUP,       /* a: the group, in the order the game lists them */
    CTR_EC_ACT_LETTER,      /* a: row * 8 + column of the alphabet */
    CTR_EC_ACT_WORD,        /* a: the word of the group */
    CTR_EC_ACT_KB_MODE,     /* groups <-> alphabet */
    CTR_EC_ACT_KB_DELETE,   /* clear the word being changed */
    CTR_EC_ACT_BACK,        /* B; a: the state it is drawn in */
    CTR_EC_ACT_MESSAGE      /* A: a message read, the quiz's answer; a: the state it is drawn in */
};

/*
 * The Easy Chat screen (easy_chat.c): the phrase, and what the game is asking
 * of it - the slot or button the cursor is on, the page of groups or of the
 * alphabet, or the words of a group. Its words are not copied here: the
 * bottom screen asks for them as it draws (CtrEasyChat_WordText).
 */
struct CtrEasyChatView
{
    u8 state;                       /* CTR_EC_NONE ... */
    u8 columns, rows, maxWords;     /* the phrase's grid */
    u8 footer;                      /* 3 or 4 buttons under it */
    const u8 *footerText[4];        /* the game's own labels for them, NULL where it has none */
    s8 mainColumn, mainRow;         /* the cursor; row == rows: on the footer */
    u8 alphabet;                    /* the keyboard shows the alphabet, not the groups */
    s8 keyColumn, keyRow;           /* its cursor; column -1: on the side buttons */
    u8 keyScroll;
    u8 numGroups;
    u16 numWords;                   /* of the group opened */
    s8 wordColumn;
    u16 wordRow;                    /* the cursor in the words, the row from the top */
    u16 first;                      /* the first word of the page shown (CtrEasyChat_Page) */
    u16 phrase[CTR_EC_WORDS];       /* EC_EMPTY_WORD (0xFFFF) for none */
    u8 phraseText[CTR_EC_WORDS][CTR_EC_TEXT];
    const u8 *title;
    const u8 *group[CTR_EC_GROUPS];
    const u8 *groupOpen;            /* the name of the group opened, NULL in the alphabet */
};

bool8 CtrEasyChat_GetView(struct CtrEasyChatView *view);
/* Easy Chat is the screen running, from its first frame to its last. */
bool8 CtrEasyChat_Active(void);
void CtrEasyChat_Act(u8 kind, u16 a);
/* The words shown go on a page (+1) or back one (-1); the game's cursor stays where it is. */
void CtrEasyChat_Page(s8 direction);
/* The text of a word of the group opened, "" past the last. */
void CtrEasyChat_WordText(u16 index, u8 *dst);

/* ------------------------------------------------------------ Battle Factory (Rental Pokémon) */

#define CTR_FAC_MONS 6

enum { CTR_FAC_NONE, CTR_FAC_SELECT, CTR_FAC_SWAP };
/* BUSY: the game is animating or between screens; CHOOSE: its cursor on a Pokémon; MENU: the popup; YESNO: the
 * question; INFO: a message waiting for A (that one cannot be picked twice). */
enum { CTR_FAC_BUSY, CTR_FAC_CHOOSE, CTR_FAC_MENU, CTR_FAC_YESNO, CTR_FAC_INFO };
enum
{
    CTR_FAC_ACT_NONE,
    CTR_FAC_ACT_CURSOR,     /* a: the Pokémon, or (swap) the button 3 + n */
    CTR_FAC_ACT_SLOT,       /* a: the Pokémon, and A on it */
    CTR_FAC_ACT_OPTION,     /* a: the popup's option (opens it first) */
    CTR_FAC_ACT_YES,
    CTR_FAC_ACT_NO,
    CTR_FAC_ACT_BACK,
    CTR_FAC_ACT_OK          /* the message's A */
};

/*
 * The Rental Pokémon screens (battle_factory_screen.c): choosing three of
 * six, and swapping one after a win. What the bottom screen needs of either:
 * the Pokémon with their order of choice, where the game's cursor is, the
 * popup's and the question's cursors, and which question it is. A tap is
 * carried out as the keys the game reads (CtrFactory_Act), like Easy Chat's.
 */
struct CtrFactoryView
{
    u8 screen, phase;
    u8 count;                       /* the Pokémon shown: 6, or 3 when swapping */
    u8 cursor;                      /* the Pokémon; swapping, 3 + n is a button */
    u8 buttons;                     /* swapping: the buttons after them (CANCEL, PKMN FOR SWAP) */
    u8 enemy;                       /* swapping: choosing the new one */
    u8 menuCursor, yesNoCursor;
    u8 chosen;                      /* the Pokémon chosen so far (choosing) */
    u8 cursorChosen;                /* the one the cursor is on is among them */
    u16 species[CTR_FAC_MONS];
    u32 personality[CTR_FAC_MONS];
    u8 order[CTR_FAC_MONS];         /* 0, or 1..3: the order chosen */
    /* Set by the bottom screen, not the game: every picture the view shows is
     * loaded, so it is drawn whole at once, never half and then again. */
    u8 loaded;
    const u8 *question;
    /* The Pokemon the cursor is on (or was last on, while it is on a
     * button), for the top screen's panel: focus is its index. */
    u8 focus, level, ability, nature;
    u8 shiny;                       /* the one in focus is shiny */
    u16 item;
    u16 moves[MAX_MON_MOVES];
};

bool8 CtrFactory_GetView(struct CtrFactoryView *view);
/* A Rental Pokemon screen is the one running (being set up too), from its first frame to its last. */
bool8 CtrFactory_Active(void);
/* 0..16: how far the game's fade to black has gone while the screen leaves. */
u8 CtrFactory_Dark(void);
void CtrFactory_Act(u8 kind, u8 a);

/* ------------------------------------------------------------ a list in the field */

#define CTR_FL_ROWS 8
#define CTR_FL_EXTRA 16
#define CTR_FL_MARK_MOVING 3

/*
 * The game's own scrolling list (list_menu.c: a script's long choice, the
 * move relearner's moves, the Pokéblock case...) being asked for an answer,
 * for the bottom screen to offer its rows as buttons. What a row says is the
 * name of its item; a tap chooses it as A would, an arrow scrolls the list as
 * the D-pad does (CtrFieldList_Pick).
 */
struct CtrFieldListView
{
    u8 count;               /* the rows shown, 0: no list is waiting */
    u8 selected;            /* the row (of those shown) the game's cursor is on, 0xFF: none of them */
    u16 total, scroll;      /* every item the list has, and the first shown */
    u8 header;              /* bit per row: a heading, not to be chosen */
    u8 first;               /* the rows of the game's window above the first shown: it has more than CTR_FL_ROWS */
    u8 serial;              /* which list this is: a tap is given back with it (CtrFieldList_Pick) */
    u8 text[CTR_FL_ROWS][CTR_FM_TEXT];
    u8 extra[CTR_FL_ROWS][CTR_FL_EXTRA]; /* what the row says at its right (how many of an item, a level), or nothing */
    u8 mark[CTR_FL_ROWS];   /* 1: the red ball beside it (a decoration in the secret base), 2: the blue one (in the room),
                             * CTR_FL_MARK_MOVING: the item being moved to another place */
};

/* A string printed into a window (menu.c), for the row of a list being printed. */
void CtrList_NotePrint(const u8 *str);
/* The field's list the bottom screen has is off the top screen: kept so, and asked. */
void CtrList_KeepOffTop(void);
bool8 CtrList_OffTop(void);
void CtrMenu_KeepWindowOffTop(u8 windowId);

enum { CTR_FL_ROW, CTR_FL_SCROLL, CTR_FL_CANCEL };

bool8 CtrFieldList_GetView(struct CtrFieldListView *view);
/* kind CTR_FL_ROW: the row of the game's window chosen (the view's first + the row shown);
 * CTR_FL_SCROLL: value rows down (up if negative). serial is the view's: a tap on a list that is gone is dropped. */
void CtrFieldList_Pick(u8 kind, s16 value, u8 serial);

#endif
