#ifndef CTR_LIVE_NAV_H
#define CTR_LIVE_NAV_H

/* SDK-free state and indexing shared with host tests. The game owns all data
 * and tasks; this controller only holds a passive cursor and one request. */
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

enum { LIVE_NAV_HOME, LIVE_NAV_CONDITION, LIVE_NAV_CONTACTS, LIVE_NAV_RIBBONS, LIVE_NAV_PAGE_COUNT };
enum { LIVE_NAV_PARTY, LIVE_NAV_COOL, LIVE_NAV_BEAUTY, LIVE_NAV_CUTE, LIVE_NAV_SMART, LIVE_NAV_TOUGH, LIVE_NAV_FILTER_COUNT };
enum { LIVE_NAV_STAY, LIVE_NAV_CANCEL, LIVE_NAV_OPEN };
#define LIVE_NAV_ROWS 5
#define LIVE_NAV_ACTION_TIMEOUT 180
#define LIVE_NAV_CAPACITY 426 /* PARTY_SIZE + TOTAL_BOXES_COUNT * IN_BOX_COUNT */

typedef struct {
    uint8_t page, filter;
    uint16_t selected, scroll, pendingFrames;
    bool active, pending;
} CtrLiveNav;

typedef struct {
    uint8_t box, slot, stats[5], ranks[5], ribbons;
    uint8_t name[16];
} CtrLiveNavMon;

static inline void CtrLiveNav_Reset(CtrLiveNav *n) { memset(n, 0, sizeof(*n)); }

static inline void CtrLiveNav_Enter(CtrLiveNav *n)
{
    CtrLiveNav_Reset(n);
    n->active = true;
}

static inline void CtrLiveNav_OpenPage(CtrLiveNav *n, unsigned page)
{
    if (!n->active || page >= LIVE_NAV_PAGE_COUNT) return;
    n->page = (uint8_t)page;
    n->selected = n->scroll = n->pendingFrames = 0;
    n->pending = false;
}

static inline void CtrLiveNav_Request(CtrLiveNav *n)
{
    if (n->active) { n->pending = true; n->pendingFrames = 0; }
}

/* Walking is safe, but not idle. An interruption discards the browser and
 * its request; an action cannot survive a tab change or indefinitely wait. */
static inline unsigned CtrLiveNav_Tick(CtrLiveNav *n, bool safe, bool selected, bool idle)
{
    if (!n->active) return LIVE_NAV_STAY;
    if (!safe || !selected)
    {
        CtrLiveNav_Reset(n);
        return LIVE_NAV_CANCEL;
    }
    if (!n->pending) return LIVE_NAV_STAY;
    if (idle) return LIVE_NAV_OPEN;
    if (++n->pendingFrames >= LIVE_NAV_ACTION_TIMEOUT)
        n->pending = false;
    return LIVE_NAV_STAY;
}

static inline void CtrLiveNav_Clamp(CtrLiveNav *n, unsigned count)
{
    if (!count) { n->selected = n->scroll = 0; return; }
    if (n->selected >= count) n->selected = (uint16_t)(count - 1);
    if (n->scroll > n->selected) n->scroll = n->selected;
    if (n->selected >= n->scroll + LIVE_NAV_ROWS)
        n->scroll = n->selected - LIVE_NAV_ROWS + 1;
    if (count <= LIVE_NAV_ROWS) n->scroll = 0;
    else if (n->scroll > count - LIVE_NAV_ROWS) n->scroll = (uint16_t)(count - LIVE_NAV_ROWS);
}

static inline void CtrLiveNav_Move(CtrLiveNav *n, unsigned count, int step)
{
    if (!count) { CtrLiveNav_Clamp(n, count); return; }
    /* Bound before adding so even an extreme swipe cannot overflow int. */
    if (step > (int)count) step = (int)count;
    if (step < -(int)count) step = -(int)count;
    int next = (int)n->selected + step;
    if (next < 0) next = 0;
    if (next >= (int)count) next = (int)count - 1;
    n->selected = (uint16_t)next;
    CtrLiveNav_Clamp(n, count);
}

/* Stable descending counting sort: O(n+256), bounded on both 3DS models.
 * The PARTY filter preserves actual party order; RIBBONS omits zero ribbons.
 * The caller owns the fixed source and index arrays. */
static inline unsigned CtrLiveNav_Order(const CtrLiveNavMon *mons, unsigned count,
                                        unsigned partyBox, unsigned filter, bool ribbons,
                                        uint16_t order[LIVE_NAV_CAPACITY])
{
    if (count > LIVE_NAV_CAPACITY) count = LIVE_NAV_CAPACITY;
    if (!ribbons && filter == LIVE_NAV_PARTY)
    {
        unsigned used = 0;
        for (unsigned i = 0; i < count; ++i)
            if (mons[i].box == partyBox) order[used++] = (uint16_t)i;
        return used;
    }
    if (filter >= LIVE_NAV_FILTER_COUNT || (!ribbons && filter == 0)) return 0;
    uint16_t bins[256] = {0}, starts[256];
    unsigned used = 0;
    for (unsigned i = 0; i < count; ++i)
    {
        unsigned value = ribbons ? mons[i].ribbons : mons[i].stats[filter - 1];
        if (!ribbons || value) { ++bins[value]; ++used; }
    }
    unsigned next = 0;
    for (int value = 255; value >= 0; --value)
    {
        starts[value] = (uint16_t)next;
        next += bins[value];
    }
    for (unsigned i = 0; i < count; ++i)
    {
        unsigned value = ribbons ? mons[i].ribbons : mons[i].stats[filter - 1];
        if (!ribbons || value) order[starts[value]++] = (uint16_t)i;
    }
    return used;
}

/* Only preselect a real main-menu row which exists; never inject A or
 * impersonate actual PokéNav input, even on a previously selected detail. */
static inline int CtrLiveNav_MainRow(unsigned page, bool match, bool ribbons, int options)
{
    int row = -1;
    if (page == LIVE_NAV_CONDITION) row = 1;
    else if (page == LIVE_NAV_CONTACTS && match) row = 2;
    else if (page == LIVE_NAV_RIBBONS && match && ribbons) row = 3;
    return row >= 0 && row < options - 1 ? row : -1; /* last is SWITCH OFF */
}
#endif
