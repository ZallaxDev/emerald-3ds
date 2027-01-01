/* #299: read-only PokéNav data. No original menu substructure, graphics task,
 * cursor, scripted call or write to save data is used here. The UI owns the
 * cache until leaving/interruption; a bounded scan builds storage and trainer
 * lists without pausing the field. */

#define LIVE_NAV_SCAN_STEP 6
#define LIVE_NAV_CONTACT_CAP (MC_HEADER_COUNT + REMATCH_TABLE_ENTRIES)
_Static_assert(PARTY_SIZE + TOTAL_BOXES_COUNT * IN_BOX_COUNT == LIVE_NAV_CAPACITY,
               "Update live PokéNav capacity when the storage layout changes");

typedef struct {
    u16 id, rematch;
    u8 mapsec;
    u8 name[24], desc[18];
} LiveNavContact;

static struct {
    CtrLiveNavMon mons[LIVE_NAV_CAPACITY];
    LiveNavContact contacts[LIVE_NAV_CONTACT_CAP];
    u16 order[LIVE_NAV_CAPACITY];
    u16 monsCount, monScan, contactCount, contactScan, orderCount;
    u8 rankedPage, rankedFilter;
    bool8 partyRead, monDone, contactDone, ranked;
} sLiveNavCache;

static void LiveNavReset(void)
{
    CtrLiveNav_Reset(&sLiveNav);
    /* Do not clear thousands of cached rows: counts own their lifetime and
     * each newly appended row is initialized before publishing it. */
    sLiveNavCache.monsCount = sLiveNavCache.monScan = 0;
    sLiveNavCache.contactCount = sLiveNavCache.contactScan = 0;
    sLiveNavCache.orderCount = 0;
    sLiveNavCache.partyRead = sLiveNavCache.monDone = sLiveNavCache.contactDone = FALSE;
    sLiveNavCache.ranked = FALSE;
    sLiveNavHandoff = LIVE_NAV_HOME;
    sLiveNavHandoffFrames = 0;
}

static bool8 LiveNavMatchUnlocked(void)
{
    return FlagGet(FLAG_ADDED_MATCH_CALL_TO_POKENAV);
}

static bool8 LiveNavRibbonsUnlocked(void)
{
    return LiveNavMatchUnlocked() && FlagGet(FLAG_SYS_RIBBON_GET);
}

static u32 LiveNavMonData(u8 box, u8 slot, int field)
{
    return box == TOTAL_BOXES_COUNT ? GetMonData(&gPlayerParty[slot], field)
                                   : GetBoxMonDataAt(box, slot, field);
}

static void LiveNavReadMon(u8 box, u8 slot)
{
    static const u8 fields[] = {MON_DATA_COOL, MON_DATA_BEAUTY, MON_DATA_CUTE, MON_DATA_SMART, MON_DATA_TOUGH};
    static const u8 ribbons[] = {MON_DATA_COOL_RIBBON, MON_DATA_BEAUTY_RIBBON, MON_DATA_CUTE_RIBBON,
                                 MON_DATA_SMART_RIBBON, MON_DATA_TOUGH_RIBBON};
    CtrLiveNavMon *row;
    if (sLiveNavCache.monsCount >= LIVE_NAV_CAPACITY
        || !LiveNavMonData(box, slot, MON_DATA_SANITY_HAS_SPECIES)
        || LiveNavMonData(box, slot, MON_DATA_SANITY_IS_EGG)
        || LiveNavMonData(box, slot, MON_DATA_SANITY_IS_BAD_EGG)) return;
    row = &sLiveNavCache.mons[sLiveNavCache.monsCount++];
    memset(row, 0, sizeof(*row));
    row->box = box;
    row->slot = slot;
    if (box == TOTAL_BOXES_COUNT)
        GetMonData(&gPlayerParty[slot], MON_DATA_NICKNAME, row->name);
    else
        GetBoxMonNickAt(box, slot, row->name);
    row->name[sizeof(row->name) - 1] = EOS;
    for (unsigned i = 0; i < ARRAY_COUNT(fields); ++i)
    {
        row->stats[i] = LiveNavMonData(box, slot, fields[i]);
        row->ranks[i] = LiveNavMonData(box, slot, ribbons[i]);
    }
    row->ribbons = LiveNavMonData(box, slot, MON_DATA_RIBBON_COUNT);
}

static void LiveNavScanMons(bool8 partyOnly)
{
    if (!sLiveNavCache.partyRead)
    {
        for (unsigned i = 0; i < gPlayerPartyCount && i < PARTY_SIZE; ++i)
            LiveNavReadMon(TOTAL_BOXES_COUNT, i);
        sLiveNavCache.partyRead = TRUE;
        sLiveNavCache.ranked = FALSE;
    }
    if (partyOnly || sLiveNavCache.monDone) return;
    if (!gPokemonStoragePtr)
    {
        sLiveNavCache.monDone = TRUE;
        return;
    }
    for (unsigned n = 0; n < LIVE_NAV_SCAN_STEP && sLiveNavCache.monScan < TOTAL_BOXES_COUNT * IN_BOX_COUNT; ++n)
    {
        u16 index = sLiveNavCache.monScan++;
        LiveNavReadMon(index / IN_BOX_COUNT, index % IN_BOX_COUNT);
    }
    if (sLiveNavCache.monScan >= TOTAL_BOXES_COUNT * IN_BOX_COUNT)
    {
        sLiveNavCache.monDone = TRUE;
        sLiveNavCache.ranked = FALSE;
    }
}

static void LiveNavScanContacts(void)
{
    if (sLiveNavCache.contactDone) return;
    for (unsigned n = 0; n < LIVE_NAV_SCAN_STEP && sLiveNavCache.contactScan < LIVE_NAV_CONTACT_CAP; ++n)
    {
        const u8 *name = NULL, *desc = NULL;
        u16 scan = sLiveNavCache.contactScan++, id, rematch;
        u8 mapsec;
        if (scan < MC_HEADER_COUNT)
        {
            id = scan;
            if (!MatchCall_GetEnabled(id)) continue;
            MatchCall_GetNameAndDesc(id, &desc, &name);
            mapsec = MatchCall_GetMapSec(id);
            rematch = MatchCall_GetRematchTableIdx(id);
        }
        else
        {
            u32 trainer;
            id = scan - MC_HEADER_COUNT;
            if (MatchCall_HasRematchId(id) || !IsRematchEntryRegistered(id)) continue;
            trainer = GetTrainerIdxByRematchIdx(id);
            if (trainer >= TRAINERS_COUNT) continue;
            name = gTrainers[trainer].trainerName;
            desc = gTrainerClassNames[gTrainers[trainer].trainerClass];
            mapsec = GetMatchTableMapSectionId(id);
            rematch = id;
        }
        if (name && sLiveNavCache.contactCount < LIVE_NAV_CONTACT_CAP)
        {
            LiveNavContact *row = &sLiveNavCache.contacts[sLiveNavCache.contactCount++];
            memset(row, 0, sizeof(*row));
            row->id = scan;
            row->rematch = rematch;
            row->mapsec = mapsec;
            CopyText(row->name, sizeof(row->name), name);
            CopyText(row->desc, sizeof(row->desc), desc);
        }
    }
    if (sLiveNavCache.contactScan >= LIVE_NAV_CONTACT_CAP)
        sLiveNavCache.contactDone = TRUE;
}

static bool8 LiveNavContactReady(const LiveNavContact *row)
{
    return row->rematch < REMATCH_TABLE_ENTRIES && gSaveBlock1Ptr->trainerRematches[row->rematch] != 0;
}

static const u8 *LiveNavMonLocation(const CtrLiveNavMon *row)
{
    return row->box == TOTAL_BOXES_COUNT
        ? Ascii(CTR_TEXT("PARTY", "EQUIPO", "ÉQUIPE", "SQUADRA", "EQUIPE", "TEAM", "てもち"))
        : GetBoxNamePtr(row->box);
}

static void SnapshotLiveNav(ViewState *s)
{
    s->liveNav.page = sLiveNav.page;
    s->liveNav.filter = sLiveNav.filter;
    s->liveNav.pending = sLiveNav.pending;
    s->liveNav.match = LiveNavMatchUnlocked();
    s->liveNav.ribbons = LiveNavRibbonsUnlocked();
    if (sLiveNav.page == LIVE_NAV_HOME) return;
    if (sLiveNav.page == LIVE_NAV_CONTACTS)
    {
        if (!s->liveNav.match) return;
        LiveNavScanContacts();
        if (!sLiveNavCache.contactDone)
        {
            s->liveNav.loading = TRUE;
            return;
        }
        s->liveNav.total = sLiveNavCache.contactCount;
        CtrLiveNav_Clamp(&sLiveNav, s->liveNav.total);
        if (!s->liveNav.total) return;
        for (unsigned i = 0; i < LIVE_NAV_ROWS && sLiveNav.scroll + i < s->liveNav.total; ++i)
        {
            const LiveNavContact *row = &sLiveNavCache.contacts[sLiveNav.scroll + i];
            CopyText(s->liveNav.row[i].name, sizeof(s->liveNav.row[i].name), row->name);
            CopyText(s->liveNav.row[i].desc, sizeof(s->liveNav.row[i].desc), row->desc);
            s->liveNav.row[i].ready = LiveNavContactReady(row);
            ++s->liveNav.rows;
        }
        const LiveNavContact *row = &sLiveNavCache.contacts[sLiveNav.selected];
        CopyText(s->liveNav.name, sizeof(s->liveNav.name), row->name);
        if (row->mapsec < MAPSEC_NONE)
            GetMapName(s->liveNav.location, row->mapsec, 0);
        else
            CopyText(s->liveNav.location, sizeof(s->liveNav.location), Ascii(CTR_TEXT("UNKNOWN", "DESCONOCIDO", "INCONNU", "SCONOSCIUTO", "DESCONHECIDO", "UNBEKANNT", "ふめい")));
        s->liveNav.contactReady = LiveNavContactReady(row);
    }
    else
    {
        bool8 ribbons = sLiveNav.page == LIVE_NAV_RIBBONS;
        bool8 partyOnly = !ribbons && sLiveNav.filter == LIVE_NAV_PARTY;
        if (ribbons && !s->liveNav.ribbons) return;
        LiveNavScanMons(partyOnly);
        if (!partyOnly && !sLiveNavCache.monDone)
        {
            s->liveNav.loading = TRUE;
            return;
        }
        if (!sLiveNavCache.ranked || sLiveNavCache.rankedPage != sLiveNav.page
            || sLiveNavCache.rankedFilter != sLiveNav.filter)
        {
            sLiveNavCache.orderCount = CtrLiveNav_Order(sLiveNavCache.mons, sLiveNavCache.monsCount,
                TOTAL_BOXES_COUNT, sLiveNav.filter, ribbons, sLiveNavCache.order);
            sLiveNavCache.rankedPage = sLiveNav.page;
            sLiveNavCache.rankedFilter = sLiveNav.filter;
            sLiveNavCache.ranked = TRUE;
        }
        s->liveNav.total = sLiveNavCache.orderCount;
        CtrLiveNav_Clamp(&sLiveNav, s->liveNav.total);
        if (!s->liveNav.total) return;
        for (unsigned i = 0; i < LIVE_NAV_ROWS && sLiveNav.scroll + i < s->liveNav.total; ++i)
        {
            const CtrLiveNavMon *row = &sLiveNavCache.mons[sLiveNavCache.order[sLiveNav.scroll + i]];
            CopyText(s->liveNav.row[i].name, sizeof(s->liveNav.row[i].name), row->name);
            CopyText(s->liveNav.row[i].desc, sizeof(s->liveNav.row[i].desc), LiveNavMonLocation(row));
            s->liveNav.row[i].value = ribbons ? row->ribbons : partyOnly ? row->slot + 1 : row->stats[sLiveNav.filter - 1];
            ++s->liveNav.rows;
        }
        const CtrLiveNavMon *row = &sLiveNavCache.mons[sLiveNavCache.order[sLiveNav.selected]];
        CopyText(s->liveNav.name, sizeof(s->liveNav.name), row->name);
        CopyText(s->liveNav.location, sizeof(s->liveNav.location), LiveNavMonLocation(row));
        memcpy(s->liveNav.stats, row->stats, sizeof(row->stats));
        memcpy(s->liveNav.ranks, row->ranks, sizeof(row->ranks));
        s->liveNav.ribbonCount = row->ribbons;
    }
    s->liveNav.scroll = sLiveNav.scroll;
    s->liveNav.selectedRow = sLiveNav.selected - sLiveNav.scroll;
}
