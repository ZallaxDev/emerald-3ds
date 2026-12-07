#ifndef CTR_CLOCK_STORE_H
#define CTR_CLOCK_STORE_H

#include <stdbool.h>
#include <stddef.h>

bool CtrClockStore_Load(const void *save, size_t size);
bool CtrClockStore_Save(const void *save, size_t size);
/*
 * The record is bound to the save slot the game is in (CtrSave_ActiveSlot,
 * src/save.c): one of the two at the start of the image, 14 sectors of 4096
 * bytes each (src/save.c checks the figure). Not to the rest:
 *  - the other slot is where the next save goes, and one cut short there left
 *    the game on this slot with a clock bound to an image that was no more;
 *  - the Trainer Hill and recorded battle sectors after the slots are written
 *    without a game save, a battle recorded after the last save likewise.
 * Either put the clock back on the local RTC at the next start. A record
 * bound to both slots or to the whole image, as they were, is still read.
 */
#define CTR_CLOCK_SLOT_BYTES 0x1C000u   /* the two slots */
unsigned CtrSave_ActiveSlot(void);

/*
 * What the last CtrClockStore_Load found, for a notice (3ds_bottom_ui.c). It
 * only reports: the files, their format and the order they are tried in
 * (main, temp, backup) are unchanged, and so is the fallback to the local RTC.
 * SDK-free.
 */
typedef enum
{
    CTR_CLOCK_STORE_NONE,       /* no load yet, or no save to bind one to (a new game) */
    CTR_CLOCK_STORE_RESTORED,   /* the main file matched and was restored */
    CTR_CLOCK_STORE_RECOVERED,  /* the temp or backup file matched and was restored */
    CTR_CLOCK_STORE_MISSING,    /* no clock file at all: nothing was saved to restore */
    CTR_CLOCK_STORE_INVALID,    /* a file was there but unreadable, malformed or out of range */
    CTR_CLOCK_STORE_MISMATCH,   /* a well-formed file was there, bound to another save */
} CtrClockStoreStatus;

CtrClockStoreStatus CtrClockStore_Status(void);
/* Counts the loads, so a notice dismissed for one comes back after another. */
unsigned CtrClockStore_LoadSerial(void);
/* An existing save has no usable saved clock: the local RTC is in use.
 * NONE suppresses the notice for a new game without a save to bind. */
bool CtrClockStore_NeedsNotice(CtrClockStoreStatus status);

#endif
