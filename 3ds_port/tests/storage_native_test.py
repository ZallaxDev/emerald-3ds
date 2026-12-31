"""The PC's boxes drawn natively (3ds_bottom_storage.inc): their tap queue and their layout.

Extracts by name, and compiles on the host with minimal stubs:
- src/pokemon_storage_system.c: the native layout's tap queue
  (CtrStorage_NativeTap, _Peek, _Pop, _TakeNative, _DropNative,
  _NativePending) and its life on gMain.vblankCounter1;
- include/3ds_game_views.h: the tap kinds.
Checks, from src/3ds_bottom_storage.inc's own numbers, that the layout fits
the 320x240 screen, that its cells and buttons are big enough to tap, that
nothing tappable overlaps, and that its hit ids are apart and below HIT_NONE.

Then, compiled the same way, the native taps as the game takes them
(CtrStorage_NativeInput, _CanShowSummary, StorageYesNoInput,
FreePokeStorageData) and as the layout makes them (StorageDraggable,
StorageDrop, StorageReleased, StorageTap), against the review of PR #352:
a new task set from a tap keeps the buttons from being read that frame
(INPUT_2), the party's CANCEL offers no summary, a drag within the party
lands on the Pokémon it was let go on, no drag while the game is busy, the
message plate does not outlive the screen, a tap away from a question is
nothing.
"""
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PORT = Path(__file__).resolve().parents[1]
REPO = PORT.parent


def block(source, pattern):
    """The text from the match of pattern through its matching closing brace (and a following name;)."""
    match = re.search(pattern, source, re.M)
    if not match:
        raise SystemExit("not found: " + pattern)
    start = match.start()
    brace = source.index('{', start)
    depth, end = 1, brace + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    tail = re.match(r'\s*\w*(\[\w*\])?\s*;', source[end:])
    if tail:
        end += tail.end()
    return source[start:end]


def line(source, pattern):
    match = re.search(pattern, source, re.M)
    if not match:
        raise SystemExit("not found: " + pattern)
    return match.group(0)


HARNESS = r'''
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int8_t s8;
typedef int16_t s16;
typedef uint8_t bool8;
#define TRUE 1
#define FALSE 0

static struct { u32 vblankCounter1; } gMain;
static u8 StorageGetCurrentBox(void) { return 0; }

@KINDS@

@TARGET@
@QDEF@
@QFRAMES@
@QUEUE@
@QHEAD@
@SCROLLHID@

@NATIVETAP@
@PENDING@
@PEEK@
@POP@
@DROP@
@TAKE@

int main(void)
{
    u8 kind;
    s8 a, b;

    /* In order, each once. */
    gMain.vblankCounter1 = 1000;
    CtrStorage_NativeTap(CTR_STORAGE_TAP_QUICK, 0, 5);
    CtrStorage_NativeTap(CTR_STORAGE_TAP_QUICK, 1, 2);
    assert(CtrStorage_NativePending());
    assert(CtrStorage_Peek(&kind, &a, &b) && kind == CTR_STORAGE_TAP_QUICK && a == 0 && b == 5);
    CtrStorage_Pop();
    assert(CtrStorage_TakeNative(CTR_STORAGE_TAP_QUICK, &a, &b) && a == 1 && b == 2);
    assert(!CtrStorage_NativePending());
    assert(!CtrStorage_Peek(&kind, &a, &b));

    /* One for something else drops it and all after it (a drag whose pick-up
     * the game refused does not go on to place). */
    CtrStorage_NativeTap(CTR_STORAGE_TAP_QUICK, 1, 3);
    CtrStorage_NativeTap(CTR_STORAGE_TAP_QUICK, 0, 9);
    assert(!CtrStorage_TakeNative(CTR_STORAGE_TAP_ACK, &a, &b));
    assert(!CtrStorage_NativePending());

    /* A slot still being gone to is pending; dropped with the rest. */
    sCtrTarget.active = TRUE;
    assert(CtrStorage_NativePending());
    CtrStorage_DropNative();
    assert(!sCtrTarget.active && !CtrStorage_NativePending());

    /* Full: the oldest goes. */
    for (int i = 0; i < CTR_STORAGE_QUEUE + 2; ++i)
        CtrStorage_NativeTap(CTR_STORAGE_TAP_ENTRY, (s8)i, 0);
    for (int i = 2; i < CTR_STORAGE_QUEUE + 2; ++i)
        assert(CtrStorage_TakeNative(CTR_STORAGE_TAP_ENTRY, &a, &b) && a == i);
    assert(!CtrStorage_Peek(&kind, &a, &b));

    /* Its life: CTR_STORAGE_QUEUE_FRAMES frames still taken, one more dropped;
     * the counter wrapping does not age a fresh one. */
    gMain.vblankCounter1 = 2000;
    CtrStorage_NativeTap(CTR_STORAGE_TAP_ACK, 0, 0);
    gMain.vblankCounter1 = 2000 + CTR_STORAGE_QUEUE_FRAMES;
    assert(CtrStorage_TakeNative(CTR_STORAGE_TAP_ACK, &a, &b));
    gMain.vblankCounter1 = 3000;
    CtrStorage_NativeTap(CTR_STORAGE_TAP_ACK, 0, 0);
    CtrStorage_NativeTap(CTR_STORAGE_TAP_SCROLL, 1, 0);
    gMain.vblankCounter1 = 3001 + CTR_STORAGE_QUEUE_FRAMES;
    assert(!CtrStorage_Peek(&kind, &a, &b));
    assert(!CtrStorage_NativePending());
    gMain.vblankCounter1 = 0xFFFFFFF0u;
    CtrStorage_NativeTap(CTR_STORAGE_TAP_BOX, 0, 7);
    gMain.vblankCounter1 = 5;
    assert(CtrStorage_TakeNative(CTR_STORAGE_TAP_BOX, &a, &b) && a == 0 && b == 7);

    puts("storage native queue: ok");
    return 0;
}
'''


def check_queue(cc):
    storage = (REPO / 'src/pokemon_storage_system.c').read_text(encoding='utf-8')
    views = (PORT / 'include/3ds_game_views.h').read_text(encoding='utf-8')
    fill = {
        'KINDS': block(views, r'^enum\s*\{\s*CTR_STORAGE_TAP_SELECT'),
        'TARGET': block(storage, r'^static struct \{\s*bool8 active;\s*bool8 leftParty;'),
        'QDEF': line(storage, r'^#define CTR_STORAGE_QUEUE \d+'),
        'QFRAMES': line(storage, r'^#define CTR_STORAGE_QUEUE_FRAMES \d+'),
        'QUEUE': block(storage, r'^static struct \{\s*u8 kind;'),
        'QHEAD': line(storage, r'^static u8 sCtrQueueHead, sCtrQueueCount;'),
        'SCROLLHID': line(storage, r'^static bool8 sCtrScrollHid;'),
        'NATIVETAP': block(storage, r'^void CtrStorage_NativeTap\('),
        'PENDING': block(storage, r'^bool8 CtrStorage_NativePending\('),
        'PEEK': block(storage, r'^static bool8 CtrStorage_Peek\('),
        'POP': block(storage, r'^static void CtrStorage_Pop\('),
        'DROP': block(storage, r'^static void CtrStorage_DropNative\('),
        'TAKE': block(storage, r'^static bool8 CtrStorage_TakeNative\('),
    }
    source = HARNESS
    for key, value in fill.items():
        source = source.replace('@' + key + '@', value)
    with tempfile.TemporaryDirectory() as tmp:
        c = Path(tmp) / 'storage_native_test.c'
        exe = Path(tmp) / 'storage_native_test'
        c.write_text(source, encoding='utf-8')
        subprocess.run([cc, '-std=gnu99', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function', '-O1',
                        str(c), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)


def check_layout():
    text = (PORT / 'src/3ds_bottom_storage.inc').read_text(encoding='utf-8')
    defs = {'IN_BOX_COLUMNS': 6, 'IN_BOX_ROWS': 5, 'IN_BOX_COUNT': 30, 'PARTY_SIZE': 6, 'H': 240, 'W': 320}
    for name, value in re.findall(r'^#define (ST_\w+) (.+)$', text, re.M):
        defs[name] = eval(value.split('/*')[0], {}, dict(defs))
    d = defs
    W, H = 320, 240
    assert d['ST_CELL_W'] >= 36 and d['ST_CELL_H'] >= 32, 'cells too small to tap'
    rects = {}
    for i in range(d['IN_BOX_COUNT']):
        x = d['ST_GRID_X'] + (i % 6) * d['ST_CELL_W']
        y = d['ST_GRID_Y'] + (i // 6) * d['ST_CELL_H']
        rects['cell%d' % i] = (x, y, d['ST_CELL_W'], d['ST_CELL_H'])
    for i in range(d['PARTY_SIZE']):
        rects['party%d' % i] = (d['ST_PARTY_X'], d['ST_GRID_Y'] + i * d['ST_SLOT_PITCH'], d['ST_PARTY_W'],
                                d['ST_SLOT_PITCH'])
    rects['prev'] = (d['ST_GRID_X'], d['ST_HEAD_Y'], d['ST_ARROW_W'], d['ST_HEAD_H'])
    rects['title'] = (d['ST_TITLE_X'], d['ST_HEAD_Y'], d['ST_TITLE_W'], d['ST_HEAD_H'])
    rects['next'] = (d['ST_NEXT_X'], d['ST_HEAD_Y'], d['ST_ARROW_W'], d['ST_HEAD_H'])
    for i in range(d['ST_DOCK_COUNT']):
        rects['dock%d' % i] = (d['ST_GRID_X'] + i * (d['ST_DOCK_W'] + d['ST_DOCK_GAP']), d['ST_DOCK_Y'],
                               d['ST_DOCK_W'], d['ST_DOCK_H'])
    for name, (x, y, w, h) in rects.items():
        assert x >= 0 and y >= 0 and x + w <= W and y + h <= H, name + ' off the screen'
        assert w >= 28 and h >= 24, name + ' too small to tap'
    names = list(rects)
    for i, a in enumerate(names):
        ax, ay, aw, ah = rects[a]
        for b in names[i + 1:]:
            bx, by, bw, bh = rects[b]
            assert not (ax < bx + bw and bx < ax + aw and ay < by + bh and by < ay + ah), a + ' overlaps ' + b
    # The grid's foot above the dock, the party's foot inside the grid's rows.
    assert d['ST_GRID_Y'] + d['ST_GRID_H'] <= d['ST_DOCK_Y']
    assert d['ST_GRID_Y'] + 6 * d['ST_SLOT_PITCH'] <= d['ST_DOCK_Y']
    assert d['ST_GRID_X'] + d['ST_GRID_W'] <= d['ST_PARTY_X']
    # The wallpaper's crop inside its 160x144 picture, twice its size behind the grid.
    assert d['ST_WALL_SRC_X'] + d['ST_GRID_W'] // 2 <= 160 and d['ST_WALL_SRC_Y'] + d['ST_GRID_H'] // 2 <= 144
    # Hit ids: one apart from another, all below HIT_NONE (0xFF).
    enum = block(text, r'^enum\s*\{\s*HIT_ST_CELL')
    values, last = {}, -1
    counts = {'IN_BOX_COUNT': 30, 'PARTY_SIZE': 6, 'ST_DOCK_COUNT': d['ST_DOCK_COUNT'], 'CTR_STORAGE_ENTRIES': 7,
              'ST_MARKINGS': d['ST_MARKINGS']}
    for item in re.findall(r'^\s*(HIT_ST_\w+)(?:\s*=\s*([^,/]+))?,', enum, re.M):
        name, value = item
        last = eval(value, {}, dict(values, **counts)) if value.strip() else last + 1
        values[name] = last
    assert values['HIT_ST_AWAY'] < 0xFF
    assert values['HIT_ST_PARTY'] == values['HIT_ST_CELL'] + 30
    assert values['HIT_ST_ENTRY'] == values['HIT_ST_DOCK'] + d['ST_DOCK_COUNT']
    assert values['HIT_ST_YES'] == values['HIT_ST_ENTRY'] + 7
    assert values['HIT_ST_MSG'] == values['HIT_ST_MARK'] + d['ST_MARKINGS'] + 2
    assert len(set(values.values())) == len(values), 'two hit ids the same'
    print('storage native layout: ok (%d tappable rects, ids 0x%02X-0x%02X)'
          % (len(rects), values['HIT_ST_CELL'], values['HIT_ST_AWAY']))


GAME_HARNESS = r"""
#include <assert.h>
#include <stdio.h>
#include <stddef.h>
#include <stdint.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int8_t s8;
typedef int16_t s16;
typedef uint8_t bool8;
typedef void (*TaskFunc)(u8);
#define TRUE 1
#define FALSE 0
#define PLATFORM_3DS 1
#define PARTY_SIZE 6
#define IN_BOX_COUNT 30
#define SE_SELECT 5
#define SE_FAILURE 32
#define MENU_NOTHING_CHOSEN -2
#define MENU_B_PRESSED -1
#define FREE_AND_SET_NULL(p) ((p) = NULL)

static struct { u32 vblankCounter1; } gMain;

@KINDS@
@INPUTS@
@OPTIONS@
@AREAS@
@MODES@
@MENUS@
@WAITS@

struct StorageMenu { const u8 *text; int textId; };
static struct
{
    u8 boxOption, inBoxMovingMode, menuItemsCount, state;
    struct StorageMenu menuItems[7];
} sStorageData, *sStorage = &sStorageData;
static s8 sCursorArea, sCursorPosition;
static bool8 sIsMonBeingMoved;
static bool8 sCtrMessageUp;
static TaskFunc sTask;
static int sSound, sPastParty, sErased, sFreed;

static void PlaySE(u16 se) { sSound = se; }
static void SetPokeStorageTask(TaskFunc f) { sTask = f; sStorage->state = 0; }
static void Task_ShowMonSummary(u8 t) { (void)t; }
static void Task_CtrSwitchOption(u8 t) { (void)t; }
static void AnimateBoxScrollArrows(bool8 a) { (void)a; }
static bool8 IsMonBeingMoved(void) { return sIsMonBeingMoved; }
static bool8 IsMovingItem(void) { return FALSE; }
static u8 sBox;
static u8 StorageGetCurrentBox(void) { return sBox; }
static u8 CountPartyMons(void) { return 3; }
/* The game's: the species at the cursor read first (gPlayerParty[pos]). */
static u8 SetSelectionMenuTexts(void)
{
    if (sCursorArea == CURSOR_AREA_IN_PARTY && sCursorPosition >= PARTY_SIZE)
        sPastParty++;
    sStorage->menuItemsCount = 2;
    sStorage->menuItems[0].textId = sIsMonBeingMoved ? MENU_PLACE : MENU_MOVE;
    sStorage->menuItems[1].textId = MENU_SUMMARY;
    return TRUE;
}
static void TilemapUtil_Free(void) { sFreed++; }
static void MultiMove_Free(void) {}
static void FreeAllWindowBuffers(void) {}
static void CtrStorage_Waiting(u8 w) { (void)w; }
static bool8 CtrStorage_TakeTap(s16 *x, s16 *y) { (void)x; (void)y; return FALSE; }
static s8 CtrMenu_EntryAt(s16 x, s16 y) { (void)x; (void)y; return -1; }
static s8 CtrMenu_Choose(s8 entry, bool8 yesNo) { (void)yesNo; return entry; }
static void EraseYesNoWindow(void) { sErased++; }
static s8 Menu_ProcessInputNoWrapClearOnChoose(void) { return MENU_NOTHING_CHOSEN; }

@TARGET@
@QDEF@
@QFRAMES@
@QUEUE@
@QHEAD@
@SCROLLHID@
static u8 sCtrSwitchTo;

@NATIVETAP@
@PEEK@
@POP@
@DROP@
@TAKE@
@CANSUMMARY@
@NATIVEINPUT@
@YESNO@
@FREE@

int main(void)
{
    gMain.vblankCounter1 = 100;
    sStorage->boxOption = OPTION_MOVE_MONS;

    /* 1. The summary tapped: the task set, and INPUT_2, never INPUT_NONE,
     * so that HandleInput does not read the D-pad in the same frame. */
    sCursorArea = CURSOR_AREA_IN_BOX;
    sCursorPosition = 3;
    CtrStorage_NativeTap(CTR_STORAGE_TAP_SUMMARY, 0, 0);
    assert(CtrStorage_NativeInput() == INPUT_2 && sTask == Task_ShowMonSummary && sSound == SE_SELECT);
    /* ... and another option: the same. */
    sTask = NULL;
    CtrStorage_NativeTap(CTR_STORAGE_TAP_MODE, OPTION_MOVE_ITEMS, 0);
    assert(CtrStorage_NativeInput() == INPUT_2 && sTask == Task_CtrSwitchOption && sCtrSwitchTo == OPTION_MOVE_ITEMS);
    /* Refused, no task: the buttons are read as ever. */
    sTask = NULL;
    CtrStorage_NativeTap(CTR_STORAGE_TAP_MODE, OPTION_MOVE_MONS, 0);
    assert(CtrStorage_NativeInput() == INPUT_NONE && sTask == NULL && sSound == SE_FAILURE);

    /* 2. The party's CANCEL (position 6): no summary, gPlayerParty[6] not
     * read; with a Pokémon in hand, the held one's. */
    sCursorArea = CURSOR_AREA_IN_PARTY;
    sCursorPosition = PARTY_SIZE;
    sIsMonBeingMoved = FALSE;
    assert(!CtrStorage_CanShowSummary() && sPastParty == 0);
    CtrStorage_NativeTap(CTR_STORAGE_TAP_SUMMARY, 0, 0);
    assert(CtrStorage_NativeInput() == INPUT_NONE && sTask == NULL && sSound == SE_FAILURE && sPastParty == 0);
    sIsMonBeingMoved = TRUE;
    assert(CtrStorage_CanShowSummary() && sPastParty == 0);
    sIsMonBeingMoved = FALSE;
    sCursorPosition = 2;
    assert(CtrStorage_CanShowSummary());

    /* A slot tapped on a box that has turned since: dropped with what comes
     * after it. The party's do not turn. */
    CtrStorage_NativeTap(CTR_STORAGE_TAP_QUICK, CURSOR_AREA_IN_BOX, 4);
    CtrStorage_NativeTap(CTR_STORAGE_TAP_PUT, CURSOR_AREA_IN_BOX, 5);
    sBox = 1;
    assert(CtrStorage_NativeInput() == INPUT_NONE && !sCtrTarget.active && sCtrQueueCount == 0);
    CtrStorage_NativeTap(CTR_STORAGE_TAP_QUICK, CURSOR_AREA_IN_BOX, 4);
    assert(CtrStorage_NativeInput() == INPUT_NONE && sCtrTarget.active && sCtrTarget.action == CTR_STORAGE_TAP_QUICK);
    CtrStorage_DropNative();
    CtrStorage_NativeTap(CTR_STORAGE_TAP_QUICK, CURSOR_AREA_IN_PARTY, 2);
    sBox = 0;
    assert(CtrStorage_NativeInput() == INPUT_NONE && sCtrTarget.active);
    CtrStorage_DropNative();
    /* Put down: with something in hand; if not, the cursor only goes there. */
    sIsMonBeingMoved = TRUE;
    CtrStorage_NativeTap(CTR_STORAGE_TAP_PUT, CURSOR_AREA_IN_BOX, 5);
    assert(CtrStorage_NativeInput() == INPUT_NONE && sCtrTarget.active && sCtrTarget.action == CTR_STORAGE_TAP_QUICK);
    CtrStorage_DropNative();
    sIsMonBeingMoved = FALSE;
    CtrStorage_NativeTap(CTR_STORAGE_TAP_PUT, CURSOR_AREA_IN_BOX, 5);
    assert(CtrStorage_NativeInput() == INPUT_NONE && sCtrTarget.active && sCtrTarget.action == CTR_STORAGE_TAP_SELECT);
    CtrStorage_DropNative();

    /* 5. The message plate goes with the storage data (to the summary, the
     * bag, the naming screen, out). */
    sCtrMessageUp = TRUE;
    FreePokeStorageData();
    assert(!sCtrMessageUp && sStorage == NULL && sFreed == 1);
    sStorage = &sStorageData;

    /* A tap away from a question: nothing (not B, not the window erased);
     * YES and NO as ever. */
    CtrStorage_NativeTap(CTR_STORAGE_TAP_ENTRY, -1, 0);
    assert(StorageYesNoInput() == MENU_NOTHING_CHOSEN && sErased == 0);
    CtrStorage_NativeTap(CTR_STORAGE_TAP_ENTRY, 1, 0);
    assert(StorageYesNoInput() == 1 && sErased == 1);

    puts("storage native input: ok");
    return 0;
}
"""


LAYOUT_HARNESS = r"""
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int8_t s8;
typedef int16_t s16;
typedef uint8_t bool8;
#define TRUE 1
#define FALSE 0
#define PARTY_SIZE 6
#define IN_BOX_COLUMNS 6
#define IN_BOX_ROWS 5
#define IN_BOX_COUNT 30
#define SPECIES_NONE 0
#define ITEM_NONE 0
#define HIT_NONE 0xFF
#define CTR_VIEW_TEXT 160

@KINDS@
@VIEWSTATES@
@VIEWAREAS@
@VIEWOPTIONS@
@VIEWENTRIES@
@VIEW@

typedef struct
{
    u16 iconSpecies;
    u16 item;
    u32 personality;
    u8 level, egg, fainted, unused;
} StorageSlot;
struct StorageState
{
    struct CtrStorageView v;
    StorageSlot box[IN_BOX_COUNT];
    StorageSlot party[PARTY_SIZE];
};
typedef struct { struct StorageState sto; u8 pressed; } ViewState;

static bool8 ItemIsMail(u16 item) { (void)item; return FALSE; }
static u8 sHit;
static u8 HitTest(int x, int y) { (void)x; (void)y; return sHit; }
static struct { u8 kind; s8 a, b; } sTaps[8];
static int sTapCount;
static void CtrStorage_NativeTap(u8 kind, s8 a, s8 b)
{
    assert(sTapCount < 8);
    sTaps[sTapCount].kind = kind;
    sTaps[sTapCount].a = a;
    sTaps[sTapCount].b = b;
    sTapCount++;
}

@DEFINES@
@HITS@
@DRAG@
@DROPSTATE@
@SLOTHIT@
@HITPLACE@
@SLOTOFHIT@
@INHAND@
@CURSORON@
@TAP@
@DRAGGABLE@
@DROP@
@RELEASED@
@MOVED@

/* The game's MOVE POKéMON in the party, as the button path does it: the
 * quick action picks up (the party then closes its gap,
 * Task_HandleMovingMonFromParty), shifts with a Pokémon (it goes into the
 * hand) or places on an empty slot (the gap closed again). */
static int sParty[PARTY_SIZE], sHeld;
static void Compact(void)
{
    int out = 0;
    for (int i = 0; i < PARTY_SIZE; ++i)
        if (sParty[i])
            sParty[out++] = sParty[i];
    while (out < PARTY_SIZE)
        sParty[out++] = 0;
}
static void PlayTaps(void)
{
    for (int i = 0; i < sTapCount; ++i)
    {
        int pos = sTaps[i].b, held = sHeld;

        /* The first picks up; the second puts down what is then in hand. */
        assert(sTaps[i].kind == (i == 0 ? CTR_STORAGE_TAP_QUICK : CTR_STORAGE_TAP_PUT) && sTaps[i].a == CTR_STORAGE_AREA_PARTY);
        sHeld = sParty[pos];
        sParty[pos] = held;
        if (!held || !sHeld)
            Compact();
    }
    sTapCount = 0;
}
static void Party(ViewState *s, const int *mons)
{
    for (int i = 0; i < PARTY_SIZE; ++i)
    {
        sParty[i] = mons[i];
        s->sto.party[i].iconSpecies = (u16)mons[i];
    }
    sHeld = 0;
}
static void Drag(ViewState *s, int from, int to)
{
    sHit = (u8)(HIT_ST_PARTY + to);
    StorageDrop(s, (u8)(HIT_ST_PARTY + from), ST_PARTY_X + 10, ST_GRID_Y + to * ST_SLOT_PITCH + 4);
    PlayTaps();
}
static void Expect(const int *mons, int held)
{
    for (int i = 0; i < PARTY_SIZE; ++i)
        assert(sParty[i] == mons[i]);
    assert(sHeld == held);
}

int main(void)
{
    static ViewState s;
    static const int full[PARTY_SIZE] = {1, 2, 3, 4, 5, 6};
    static const int three[PARTY_SIZE] = {1, 2, 3, 0, 0, 0};

    s.sto.v.state = CTR_STORAGE_VIEW_IDLE;
    s.sto.v.option = CTR_STORAGE_MOVE_MONS;

    /* 3. 2 dropped on 4: put where 4 is, 4 in hand, as A on 4 does after
     * the pick-up (the party closed up: 4 is one up by then). */
    Party(&s, full);
    Drag(&s, 1, 3);
    Expect((const int[]){1, 3, 2, 5, 6, 0}, 4);
    /* Onto the last one: 6 in hand. */
    Party(&s, full);
    Drag(&s, 1, 5);
    Expect((const int[]){1, 3, 4, 5, 2, 0}, 6);
    /* Up: nothing above moves. */
    Party(&s, full);
    Drag(&s, 4, 1);
    Expect((const int[]){1, 5, 3, 4, 6, 0}, 2);
    /* Onto an empty slot below: to the party's end. */
    Party(&s, three);
    Drag(&s, 0, 4);
    Expect((const int[]){2, 3, 1, 0, 0, 0}, 0);
    /* From the box: no gap in the party, the slot as tapped. */
    sHit = HIT_ST_PARTY + 3;
    StorageDrop(&s, HIT_ST_CELL, ST_PARTY_X + 10, ST_GRID_Y + 3 * ST_SLOT_PITCH + 4);
    assert(sTapCount == 2 && sTaps[0].a == CTR_STORAGE_AREA_BOX && sTaps[1].a == CTR_STORAGE_AREA_PARTY
           && sTaps[1].b == 3);
    sTapCount = 0;
    /* MOVE ITEMS: an item leaves no gap. */
    s.sto.v.option = CTR_STORAGE_MOVE_ITEMS;
    Party(&s, full);
    sHit = HIT_ST_PARTY + 3;
    StorageDrop(&s, HIT_ST_PARTY + 1, ST_PARTY_X + 10, ST_GRID_Y + 3 * ST_SLOT_PITCH + 4);
    assert(sTapCount == 2 && sTaps[1].b == 3);
    sTapCount = 0;
    s.sto.v.option = CTR_STORAGE_MOVE_MONS;

    /* 4. Busy (a box scrolling): no drag, and none let go. */
    Party(&s, full);
    assert(StorageDraggable(&s, HIT_ST_PARTY + 1));
    s.sto.v.state = CTR_STORAGE_VIEW_BUSY;
    assert(!StorageDraggable(&s, HIT_ST_PARTY + 1));
    sStoDrag.from = HIT_ST_PARTY + 1;
    sHit = HIT_ST_PARTY + 3;
    StorageReleased(&s, HIT_ST_PARTY + 1, TRUE, ST_PARTY_X + 10, ST_GRID_Y + 3 * ST_SLOT_PITCH + 4);
    assert(sTapCount == 0);
    /* Idle at the release, but the drag never carried it (busy until then). */
    s.sto.v.state = CTR_STORAGE_VIEW_IDLE;
    sStoDrag.from = HIT_NONE;
    StorageReleased(&s, HIT_ST_PARTY + 1, TRUE, ST_PARTY_X + 10, ST_GRID_Y + 3 * ST_SLOT_PITCH + 4);
    assert(sTapCount == 0);
    /* Carried, idle: dropped. */
    sStoDrag.from = HIT_ST_PARTY + 1;
    StorageReleased(&s, HIT_ST_PARTY + 1, TRUE, ST_PARTY_X + 10, ST_GRID_Y + 3 * ST_SLOT_PITCH + 4);
    assert(sTapCount == 2 && sStoDrag.from == HIT_NONE);
    sTapCount = 0;
    /* A touch that came down while the box was scrolling, on a slot whose
     * box was then replaced by one with a Pokemon there: no drag, even once
     * the game is idle again, and nothing let go. */
    s.sto.v.state = CTR_STORAGE_VIEW_BUSY;
    StorageTouchMoved(&s, HIT_ST_PARTY + 1, TRUE, FALSE, ST_PARTY_X + 10, ST_GRID_Y + 4);
    s.sto.v.state = CTR_STORAGE_VIEW_IDLE;
    StorageTouchMoved(&s, HIT_ST_PARTY + 1, TRUE, TRUE, ST_PARTY_X + 10, ST_GRID_Y + 40);
    assert(sStoDrag.from == HIT_NONE);
    StorageReleased(&s, HIT_ST_PARTY + 1, TRUE, ST_PARTY_X + 10, ST_GRID_Y + 3 * ST_SLOT_PITCH + 4);
    assert(sTapCount == 0);
    StorageTouchMoved(&s, HIT_NONE, FALSE, FALSE, 0, 0);
    /* The next touch, idle from the start: it drags and drops. */
    StorageTouchMoved(&s, HIT_ST_PARTY + 1, TRUE, FALSE, ST_PARTY_X + 10, ST_GRID_Y + 4);
    StorageTouchMoved(&s, HIT_ST_PARTY + 1, TRUE, TRUE, ST_PARTY_X + 10, ST_GRID_Y + 40);
    assert(sStoDrag.from == HIT_ST_PARTY + 1);
    StorageReleased(&s, HIT_ST_PARTY + 1, TRUE, ST_PARTY_X + 10, ST_GRID_Y + 3 * ST_SLOT_PITCH + 4);
    assert(sTapCount == 2 && sStoDrag.from == HIT_NONE && !sStoDrag.refused);
    sTapCount = 0;

    /* A tap away from a question: nothing. YES and NO as ever. */
    s.sto.v.state = CTR_STORAGE_VIEW_YESNO;
    StorageTap(&s, HIT_ST_AWAY);
    assert(sTapCount == 0);
    StorageTap(&s, HIT_ST_NO);
    assert(sTapCount == 1 && sTaps[0].kind == CTR_STORAGE_TAP_ENTRY && sTaps[0].a == 1);
    sTapCount = 0;
    /* Away from a menu is still B (its CANCEL). */
    s.sto.v.state = CTR_STORAGE_VIEW_MENU;
    StorageTap(&s, HIT_ST_AWAY);
    assert(sTapCount == 1 && sTaps[0].kind == CTR_STORAGE_TAP_ENTRY && sTaps[0].a == -1);

    puts("storage native drags: ok");
    return 0;
}
"""


def compile_run(cc, source, name):
    with tempfile.TemporaryDirectory() as tmp:
        c = Path(tmp) / (name + '.c')
        exe = Path(tmp) / name
        c.write_text(source, encoding='utf-8')
        subprocess.run([cc, '-std=gnu99', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function',
                        '-Wno-unused-parameter', '-O1', str(c), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)


def fill(template, parts):
    for key, value in parts.items():
        template = template.replace('@' + key + '@', value)
    assert '@' not in re.sub(r'"[^"\n]*"', '', template), 'a part not filled'
    return template


def check_game_input(cc):
    storage = (REPO / 'src/pokemon_storage_system.c').read_text(encoding='utf-8')
    views = (PORT / 'include/3ds_game_views.h').read_text(encoding='utf-8')
    # INPUT_2 must stay one the main task does nothing with.
    main_task = block(storage, r'^static void Task_PokeStorageMain\(u8 taskId\)')
    assert 'case INPUT_2' not in main_task, 'Task_PokeStorageMain acts on INPUT_2'
    # Alloc leaves sStorage as the freed memory had it, and the view reads
    # cursorMoveSteps: it must start at 0 on opening and on coming back.
    for opener in (r'^static void EnterPokeStorage\(u8 boxOption\)', r'^static void CB2_ReturnToPokeStorage\(void\)'):
        assert 'sStorage->cursorMoveSteps = 0;' in block(storage, opener), opener + ' leaves cursorMoveSteps unset'
    # A summary opened from the boxes is the one drawn on the bottom screen
    # (CtrSummary_InWindow), goes back to them only (no leave from the dock).
    summary = (REPO / 'src/pokemon_summary_screen.c').read_text(encoding='utf-8')
    assert 'return callback == CB2_ReturnToPokeStorage;' in block(storage, r'^bool8 CtrStorage_IsSummaryReturn\(MainCallback callback\)\n\{')
    assert 'CtrStorage_IsSummaryReturn(sMonSummaryScreen->callback)' in block(summary, r'^bool8 CtrSummary_FromBoxes\(void\)\n\{')
    in_window = block(summary, r'^bool8 CtrSummary_InWindow\(void\)\n\{')
    assert in_window.index('CtrSummary_FromBoxes()') < in_window.index('isBoxMon'), 'box summaries refused before the boxes are asked'
    assert '!CtrSummary_FromBoxes()' in block(summary, r'^static void CloseSummaryScreen\(u8 taskId\)\n\{'), 'a summary from the boxes can leave for another screen'
    snapshot = (PORT / 'src/3ds_bottom_snapshot.inc').read_text(encoding='utf-8')
    assert re.search(r'dockLocked = [^;]*mode == MODE_SUMMARY && CtrSummary_FromBoxes\(\)', snapshot), 'the dock is not locked for a summary from the boxes'
    parts = {
        'KINDS': block(views, r'^enum\s*\{\s*CTR_STORAGE_TAP_SELECT'),
        'INPUTS': block(storage, r'^enum\s*\{\s*INPUT_NONE,'),
        'OPTIONS': block(storage, r'^enum\s*\{\s*OPTION_WITHDRAW,'),
        'AREAS': block(storage, r'^enum\s*\{\s*CURSOR_AREA_IN_BOX,'),
        'MODES': block(storage, r'^enum\s*\{\s*MOVE_MODE_NORMAL,'),
        'MENUS': block(storage, r'^enum\s*\{\s*MENU_CANCEL,'),
        'WAITS': block(storage, r'^enum\s*\{\s*CTR_WAIT_INPUT,'),
        'TARGET': block(storage, r'^static struct \{\s*bool8 active;\s*bool8 leftParty;'),
        'QDEF': line(storage, r'^#define CTR_STORAGE_QUEUE \d+'),
        'QFRAMES': line(storage, r'^#define CTR_STORAGE_QUEUE_FRAMES \d+'),
        'QUEUE': block(storage, r'^static struct \{\s*u8 kind;'),
        'QHEAD': line(storage, r'^static u8 sCtrQueueHead, sCtrQueueCount;'),
        'SCROLLHID': line(storage, r'^static bool8 sCtrScrollHid;'),
        'NATIVETAP': block(storage, r'^void CtrStorage_NativeTap\('),
        'PEEK': block(storage, r'^static bool8 CtrStorage_Peek\('),
        'POP': block(storage, r'^static void CtrStorage_Pop\('),
        'DROP': block(storage, r'^static void CtrStorage_DropNative\('),
        'TAKE': block(storage, r'^static bool8 CtrStorage_TakeNative\('),
        'CANSUMMARY': block(storage, r'^static bool8 CtrStorage_CanShowSummary\(void\)\n\{'),
        'NATIVEINPUT': block(storage, r'^static u8 CtrStorage_NativeInput\(void\)\n\{'),
        'YESNO': block(storage, r'^static s8 StorageYesNoInput\(void\)\n\{'),
        'FREE': block(storage, r'^static void FreePokeStorageData\(void\)\n\{'),
    }
    compile_run(cc, fill(GAME_HARNESS, parts), 'storage_native_input')


def check_drags(cc):
    text = (PORT / 'src/3ds_bottom_storage.inc').read_text(encoding='utf-8')
    views = (PORT / 'include/3ds_game_views.h').read_text(encoding='utf-8')
    parts = {
        'KINDS': block(views, r'^enum\s*\{\s*CTR_STORAGE_TAP_SELECT'),
        'VIEWSTATES': block(views, r'^enum\s*\{\s*CTR_STORAGE_VIEW_NONE'),
        'VIEWAREAS': line(views, r'^enum \{ CTR_STORAGE_AREA_BOX.*$'),
        'VIEWOPTIONS': line(views, r'^enum \{ CTR_STORAGE_WITHDRAW.*$'),
        'VIEWENTRIES': line(views, r'^#define CTR_STORAGE_ENTRIES \d+'),
        'VIEW': block(views, r'^struct CtrStorageView\s*\{'),
        'DEFINES': '\n'.join(re.findall(r'^#define ST_\w+ .+$', text, re.M)),
        'HITS': block(text, r'^enum\s*\{\s*HIT_ST_CELL') + '\n' + line(text, r'^enum \{ ST_DOCK_MONS.*$'),
        'DRAG': line(text, r'^static struct\s*\{\s*u8 from;\s*s16 x, y;[^}]*\} sStoDrag = \{[^}]*\};'),
        'DROPSTATE': line(text, r'^static struct\s*\{\s*u8 from, to;[^}]*\} sStoDrop = \{[^}]*\};'),
        'SLOTHIT': block(text, r'^static bool8 StorageSlotHit\('),
        'HITPLACE': block(text, r'^static void StorageHitPlace\('),
        'SLOTOFHIT': block(text, r'^static const StorageSlot \*StorageSlotOfHit\('),
        'INHAND': block(text, r'^static bool8 StorageInHand\('),
        'CURSORON': block(text, r'^static bool8 StorageCursorOn\('),
        'TAP': block(text, r'^static void StorageTap\('),
        'DRAGGABLE': block(text, r'^static bool8 StorageDraggable\('),
        'DROP': block(text, r'^static void StorageDrop\('),
        'RELEASED': block(text, r'^static void StorageReleased\('),
        'MOVED': block(text, r'^static void StorageTouchMoved\('),
    }
    compile_run(cc, fill(LAYOUT_HARNESS, parts), 'storage_native_drags')


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--cc', default='cc')
    args = parser.parse_args()
    check_layout()
    check_queue(args.cc)
    check_game_input(args.cc)
    check_drags(args.cc)


if __name__ == '__main__':
    main()
