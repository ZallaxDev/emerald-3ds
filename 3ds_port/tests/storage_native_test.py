"""The PC's boxes drawn natively (3ds_bottom_storage.inc): their tap queue and their layout.

Extracts by name, and compiles on the host with minimal stubs:
- src/pokemon_storage_system.c: the native layout's tap queue
  (CtrStorage_NativeTap, _Peek, _Pop, _TakeNative, _DropNative,
  _NativePending) and its life on gMain.vblankCounter1;
- include/3ds_game_views.h: the tap kinds.
Checks, from src/3ds_bottom_storage.inc's own numbers, that the layout fits
the 320x240 screen, that its cells and buttons are big enough to tap, that
nothing tappable overlaps, and that its hit ids are apart and below HIT_NONE.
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


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--cc', default='cc')
    args = parser.parse_args()
    check_layout()
    check_queue(args.cc)


if __name__ == '__main__':
    main()
