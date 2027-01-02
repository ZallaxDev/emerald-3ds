/* Part of 3ds_bottom_ui.c: the snapshot of everything a redraw reads, and the pictures fetched for it. */

/* ------------------------------------------------------------------------ */
/* Snapshots                                                                */
/* ------------------------------------------------------------------------ */

/*
 * Where the player's mark stands on the region map and the area's name. The
 * mark is region_map.c's InitMapBasedOnPlayerLocation, without its UI state:
 * in a cave one can escape from, on the map outside it (Meteor Falls' mark on
 * Route 114). The name is the cave's own, as the game's map popup says.
 */
static u8 PlayerRegionPosition(u8 *outX, u8 *outY)
{
    const struct MapHeader *header = &gMapHeader;
    u16 mapWidth, mapHeight, x, y, scale;
    u8 mapsec, named = MAPSEC_NONE;

    switch (GetMapTypeByGroupAndId(gSaveBlock1Ptr->location.mapGroup, gSaveBlock1Ptr->location.mapNum))
    {
    case MAP_TYPE_UNDERGROUND:
    case MAP_TYPE_UNKNOWN:
        if (gMapHeader.allowEscaping)
        {
            header = Overworld_GetMapHeaderByGroupAndId(gSaveBlock1Ptr->escapeWarp.mapGroup,
                                                        gSaveBlock1Ptr->escapeWarp.mapNum);
            x = gSaveBlock1Ptr->escapeWarp.x;
            y = gSaveBlock1Ptr->escapeWarp.y;
            mapsec = header->regionMapSectionId;
            named = gMapHeader.regionMapSectionId;
        }
        else
        {
            mapsec = gMapHeader.regionMapSectionId;
            header = NULL;
            x = y = 1;
        }
        break;
    case MAP_TYPE_SECRET_BASE:
        header = Overworld_GetMapHeaderByGroupAndId(gSaveBlock1Ptr->dynamicWarp.mapGroup,
                                                    gSaveBlock1Ptr->dynamicWarp.mapNum);
        x = gSaveBlock1Ptr->dynamicWarp.x;
        y = gSaveBlock1Ptr->dynamicWarp.y;
        mapsec = header->regionMapSectionId;
        break;
    case MAP_TYPE_INDOOR:
    {
        const struct WarpData *warp = gMapHeader.regionMapSectionId != MAPSEC_DYNAMIC
                                    ? &gSaveBlock1Ptr->escapeWarp : &gSaveBlock1Ptr->dynamicWarp;
        header = Overworld_GetMapHeaderByGroupAndId(warp->mapGroup, warp->mapNum);
        mapsec = gMapHeader.regionMapSectionId != MAPSEC_DYNAMIC ? gMapHeader.regionMapSectionId
                                                                 : header->regionMapSectionId;
        x = warp->x;
        y = warp->y;
        break;
    }
    default:
        mapsec = gMapHeader.regionMapSectionId;
        x = gSaveBlock1Ptr->pos.x;
        y = gSaveBlock1Ptr->pos.y;
        break;
    }
    if (mapsec >= MAPSEC_NONE)
        return MAPSEC_NONE;
    mapWidth = header && header->mapLayout ? header->mapLayout->width : 1;
    mapHeight = header && header->mapLayout ? header->mapLayout->height : 1;
    if (gRegionMapEntries[mapsec].width && gRegionMapEntries[mapsec].height)
    {
        scale = mapWidth / gRegionMapEntries[mapsec].width;
        x /= scale ? scale : 1;
        if (x >= gRegionMapEntries[mapsec].width) x = gRegionMapEntries[mapsec].width - 1;
        scale = mapHeight / gRegionMapEntries[mapsec].height;
        y /= scale ? scale : 1;
        if (y >= gRegionMapEntries[mapsec].height) y = gRegionMapEntries[mapsec].height - 1;
    }
    else
    {
        x = y = 0;
    }
    /* 1 and 2 are region_map.c's MAPCURSOR_X_MIN / MAPCURSOR_Y_MIN. */
    *outX = gRegionMapEntries[mapsec].x + x + 1;
    *outY = gRegionMapEntries[mapsec].y + y + 2;
    return named < MAPSEC_NONE ? named : mapsec;
}

/*
 * The Fly cinematic (CtrVideo_FlyProgress): the player's mark leaves its
 * cell as the flight begins and glides to the destination's, arriving as
 * the camera lands, so the map below shows the journey. The route is taken
 * once, as the flight starts (before the warp moves the player).
 */
static struct { bool8 on; int fromMx, fromMy, toMx, toMy; } sFlyRoute;

static void MapFlyGlide(ViewState *s)
{
    float share, t;

    s->flyGlide = 0;
    s->flyMx = s->flyMy = 0;
    if (!CtrVideo_FlyProgress(&share))
    {
        sFlyRoute.on = FALSE;
        return;
    }
    if (!sFlyRoute.on)
    {
        const struct MapHeader *dest = GetDestinationWarpMapHeader();
        u8 to = dest != NULL ? dest->regionMapSectionId : MAPSEC_NONE;
        const struct RegionMapLocation *e;

        if (s->mapsec == MAPSEC_NONE || to >= MAPSEC_NONE)
            return;
        e = &gRegionMapEntries[to];
        sFlyRoute.fromMx = s->cursorX * 8 + 4;
        sFlyRoute.fromMy = s->cursorY * 8 + 4;
        /* The destination's middle, in PlayerRegionPosition's cell space. */
        sFlyRoute.toMx = (e->x + 1) * 8 + e->width * 4;
        sFlyRoute.toMy = (e->y + 2) * 8 + e->height * 4;
        sFlyRoute.on = TRUE;
    }
    t = share * share * (3.0f - 2.0f * share);
    s->flyGlide = 1;
    s->flyMx = (s16)(sFlyRoute.fromMx + (sFlyRoute.toMx - sFlyRoute.fromMx) * t + 0.5f);
    s->flyMy = (s16)(sFlyRoute.fromMy + (sFlyRoute.toMy - sFlyRoute.fromMy) * t + 0.5f);
}

static void CopyText(u8 *dst, int size, const u8 *src)
{
    int n = 0;

    while (src && n < size - 1 && src[n] != EOS)
    {
        dst[n] = src[n];
        ++n;
    }
    dst[n] = EOS;
}

/* trainer_card.c's GetRubyTrainerStars as Emerald fills it in. */
static u8 CardStars(void)
{
    return (GetGameStat(GAME_STAT_ENTERED_HOF) != 0) + (HasAllHoennMons() != 0)
         + (CountPlayerMuseumPaintings() >= CONTEST_CATEGORIES_COUNT);
}

/* The Pokédex's caught count as the card shows it (walks every species). */
static u16 CardDexCount(bool8 hasDex)
{
    return !hasDex ? 0 : IsNationalPokedexEnabled() ? GetNationalPokedexCount(FLAG_GET_CAUGHT)
                                                    : GetHoennPokedexCount(FLAG_GET_CAUGHT);
}

static void SnapshotCard(ViewState *s)
{
    static u16 dex, frames;
    static u8 stars;

    StringCopy(s->name, gSaveBlock2Ptr->playerName);
    s->id = gSaveBlock2Ptr->playerTrainerId[0] | (gSaveBlock2Ptr->playerTrainerId[1] << 8);
    s->money = GetMoney(&gSaveBlock1Ptr->money);
    s->hours = gSaveBlock2Ptr->playTimeHours > 999 ? 999 : gSaveBlock2Ptr->playTimeHours;
    s->minutes = gSaveBlock2Ptr->playTimeMinutes > 59 ? 59 : gSaveBlock2Ptr->playTimeMinutes;
    s->hasDex = FlagGet(FLAG_SYS_POKEDEX_GET);
    s->hasPass = FlagGet(FLAG_SYS_FRONTIER_PASS);
    /* Counting the Pokédex walks every species; twice a second is plenty. */
    if ((frames++ % 30) == 0)
    {
        dex = CardDexCount(s->hasDex);
        stars = CardStars();
    }
    s->dex = dex;
    s->stars = stars;
    for (int i = 0; i < NUM_BADGES; ++i)
        if (FlagGet(FLAG_BADGE01_GET + i))
            s->badges |= 1 << i;
}

static u16 CappedStat(u8 stat, u32 cap)
{
    u32 value = GetGameStat(stat);

    return value > cap ? cap : value;
}

/* The Frontier Pass, as frontier_pass.c's AllocateFrontierPassData fills
 * it in; on its map, where the player's head is. */
static void SnapshotPass(ViewState *s)
{
    s->hasPass = TRUE;
    s->cardView = sCardView;
    s->passPick = sPassPick;
    s->passMapPos = sPassMapPos;
    s->passRecord = sPassRecord;
    s->battlePoints = gSaveBlock2Ptr->frontier.battlePoints;
    for (int i = 0; i < NUM_FRONTIER_FACILITIES; ++i)
        s->symbols |= (FlagGet(FLAG_SYS_TOWER_SILVER + i * 2) + FlagGet(FLAG_SYS_TOWER_GOLD + i * 2)) << (2 * i);
    if (sCardView == CARD_VIEW_MAP)
        s->passHead = CtrFrontierPass_PlayerHead(&s->passHeadX, &s->passHeadY);
}

/* The card's back, as trainer_card.c's SetPlayerCardData fills it in. */
static void SnapshotCardBack(ViewState *s)
{
    u32 hof = GetGameStat(GAME_STAT_FIRST_HOF_PLAY_TIME);

    s->cardBack = TRUE;
    s->hofHours = hof >> 16;
    s->hofMinutes = (hof >> 8) & 0xFF;
    if (s->hofHours > 999)
    {
        s->hofHours = 999;
        s->hofMinutes = 59;
    }
    s->linkWins = CappedStat(GAME_STAT_LINK_BATTLE_WINS, 9999);
    s->linkLosses = CappedStat(GAME_STAT_LINK_BATTLE_LOSSES, 9999);
    s->trades = CappedStat(GAME_STAT_POKEMON_TRADES, 0xFFFF);
    s->pokeblocks = CappedStat(GAME_STAT_POKEBLOCKS_WITH_FRIENDS, 0xFFFF);
    s->contests = CappedStat(GAME_STAT_WON_LINK_CONTEST, 999);
}

/* The party's icons, a fainted one grey. */
static void SnapshotParty(ViewState *s)
{
    for (int i = 0; i < PARTY_SIZE && i < gPlayerPartyCount; ++i)
    {
        struct Pokemon *mon = &gPlayerParty[i];
        u16 species = GetMonData(mon, MON_DATA_SPECIES);
        MonView *view = &s->party[i];

        if (species == SPECIES_NONE)
            continue;
        view->species = species;
        view->isEgg = GetMonData(mon, MON_DATA_IS_EGG);
        view->iconSpecies = view->isEgg ? SPECIES_EGG : GetIconSpecies(species, GetMonData(mon, MON_DATA_PERSONALITY));
        view->deoxys = species == SPECIES_DEOXYS;
        view->fainted = !view->isEgg && GetMonData(mon, MON_DATA_HP) == 0;
    }
}

/* The party as its own menu shows it: names, levels, genders, HP. */
static void SnapshotPartyFull(ViewState *s)
{
    SnapshotParty(s);
    for (int i = 0; i < PARTY_SIZE && i < gPlayerPartyCount; ++i)
    {
        struct Pokemon *mon = &gPlayerParty[i];
        MonView *view = &s->party[i];

        if (!view->species)
            continue;
        view->level = GetMonData(mon, MON_DATA_LEVEL);
        view->hp = GetMonData(mon, MON_DATA_HP);
        view->maxHp = GetMonData(mon, MON_DATA_MAX_HP);
        /* As the party menu reads it: fainted too, and Pokérus. */
        view->ailment = GetMonAilment(mon);
        {
            u16 item = GetMonData(mon, MON_DATA_HELD_ITEM);

            view->held = item == ITEM_NONE ? HELD_NONE : ItemIsMail(item) ? HELD_MAIL : HELD_ITEM;
        }
        GetMonData(mon, MON_DATA_NICKNAME, view->nick);
        StringGet_Nickname(view->nick);
        view->gender = view->isEgg ? MON_GENDERLESS : GetMonGender(mon);
        /* The game shows no sign by a NIDORAN still called so. */
        if ((view->species == SPECIES_NIDORAN_M || view->species == SPECIES_NIDORAN_F)
         && StringCompare(view->nick, gSpeciesNames[view->species]) == 0)
            view->gender = MON_GENDERLESS;
    }
}

/* A row's name as the Bag's own list has it (GetItemNameFromPocket, then
 * CtrBag_RowName): a TM or a berry with its number, a TM or an HM with its
 * move. Spelt here, not by those: they go through gStringVar1 and 2, which
 * the field's scripts may be using while this list is up. */
static void LiveBagRowName(u8 *dst, u8 pocket, u16 item)
{
    const u8 *name = GetItemName(item);
    int n = 0;

    if (pocket == TMHM_POCKET || pocket == BERRIES_POCKET)
    {
        u16 number = item - (pocket == BERRIES_POCKET ? FIRST_BERRY_INDEX : ITEM_TM01) + 1;

        if (pocket == TMHM_POCKET)
            name = gMoveNames[ItemIdToBattleMoveId(item)];
        if (pocket == TMHM_POCKET && item >= ITEM_HM01)
        {
            const char *mark = CTR_TEXT("HM", "MO", "CS", "MN", "MO", "VM", "HM");

            number = item - ITEM_HM01 + 1;
            dst[n++] = CHAR_A + (mark[0] - 'A');
            dst[n++] = CHAR_A + (mark[1] - 'A');
        }
        else
        {
            dst[n++] = CHAR_EXTRA_SYMBOL;
            dst[n++] = CHAR_NO;
        }
        n = ConvertIntToDecimalStringN(dst + n, number, STR_CONV_MODE_LEADING_ZEROS, 2) - dst;
        dst[n++] = CHAR_SPACE;
    }
    CopyText(dst + n, CTR_BAG_NAME - n, name);
}

/* Populate the approved v4.2 Bag renderer without running the game's Bag
 * menu task. The game encrypts item quantities in save data: always use
 * BagGetQuantityByPocketPosition, not ItemSlot.quantity directly. */
static void SnapshotLiveBag(ViewState *s)
{
    struct CtrBagView *v = &s->bv;
    u8 pocket = sLiveBagPocket < POCKETS_COUNT ? sLiveBagPocket : ITEMS_POCKET;
    struct BagPocket *items = &gBagPockets[pocket];
    /* Bag pockets are not always compacted: RemoveBagItem can leave holes
     * between occupied slots until the real Bag next opens. Display a
     * read-only, compact list without modifying the save or its order. */
    u8 occupied[256];  /* BagPocket.capacity is u8: every slot fits. */
    unsigned total = 0, maxScroll, scroll, selected;

    v->state = CTR_BAG_VIEW_LIST;
    v->pocket = pocket;
    v->bagFrame = pocket;
    v->female = s->gender == FEMALE;
    v->pocketSwitch = TRUE;
    if (items->itemSlots != NULL)
        for (unsigned slot = 0; slot < items->capacity; ++slot)
            if (items->itemSlots[slot].itemId != ITEM_NONE)
                occupied[total++] = slot;
    maxScroll = total > CTR_BAG_ROWS ? total - CTR_BAG_ROWS : 0;
    selected = total && sLiveBagCursor[pocket] < total ? sLiveBagCursor[pocket] : 0;
    scroll = sLiveBagScroll[pocket];
    if (scroll > maxScroll)
        scroll = maxScroll;
    if (selected < scroll)
        scroll = selected;
    if (total && selected >= scroll + CTR_BAG_ROWS)
        scroll = selected - CTR_BAG_ROWS + 1;
    sLiveBagCursor[pocket] = selected;
    sLiveBagScroll[pocket] = scroll;

    v->scroll = scroll;
    v->total = total;
    v->numRows = total - scroll < CTR_BAG_ROWS ? total - scroll : CTR_BAG_ROWS;
    v->cursor = selected - scroll;
    v->swapRow = -1;
    v->item = ITEM_NONE;
    for (unsigned i = 0; i < v->numRows; ++i)
    {
        unsigned index = occupied[scroll + i];
        u16 item = BagGetItemIdByPocketPosition(pocket + 1, index);

        v->items[i] = item;
        v->counts[i] = BagGetQuantityByPocketPosition(pocket + 1, index);
        /* As the Bag's list: an HM has no count. */
        if (pocket == BERRIES_POCKET || (pocket != KEYITEMS_POCKET && GetItemImportance(item) == FALSE))
            v->flags[i] = CTR_BAG_ROW_COUNT;
        else if (CtrRegistered_Has(item))
            v->flags[i] = CTR_BAG_ROW_REGISTERED;
        LiveBagRowName(v->names[i], pocket, item);
    }
    if (total)
    {
        v->item = BagGetItemIdByPocketPosition(pocket + 1, occupied[selected]);
        CopyText(v->text, sizeof(v->text), GetItemDescription(v->item));
    }
}

/* Return the item position after the native Bag compacts (and for TMs and
 * berries, sorts) its slots in UpdatePocketItemLists. The live cursor counts
 * occupied stacks, whereas the underlying save can contain gaps.
 * Never sort or compact the actual save just to calculate this index. */
static unsigned LiveBagNativeIndex(u8 pocket, unsigned displayIndex, unsigned *total)
{
    const struct BagPocket *bag;
    unsigned slot = 0xFFFF, seen = 0;

    *total = 0;
    if (pocket >= POCKETS_COUNT)
        return 0xFFFF;
    bag = &gBagPockets[pocket];
    if (!bag->itemSlots)
        return 0xFFFF;
    for (unsigned i = 0; i < bag->capacity; ++i)
    {
        if (bag->itemSlots[i].itemId == ITEM_NONE)
            continue;
        if (seen == displayIndex)
            slot = i;
        ++seen;
    }
    *total = seen;
    if (slot == 0xFFFF)
        return 0xFFFF;
    if (pocket == TMHM_POCKET || pocket == BERRIES_POCKET)
    {
        /* The native menu sorts these pockets by item ID, stably. */
        unsigned nativeIndex = 0;
        u16 id = bag->itemSlots[slot].itemId;

        for (unsigned i = 0; i < bag->capacity; ++i)
        {
            u16 other = bag->itemSlots[i].itemId;

            if (other != ITEM_NONE && (other < id || (other == id && i < slot)))
                ++nativeIndex;
        }
        return nativeIndex;
    }
    return displayIndex;
}

/* A stored selection can outlive a party member (e.g., depositing Pokémon
 * in the PC). Normalize it, not just the displayed cursor. */
static void NormalizeLivePartyCursor(void)
{
    if (sLivePartyCursor >= gPlayerPartyCount
     || (gPlayerPartyCount && GetMonData(&gPlayerParty[sLivePartyCursor], MON_DATA_SPECIES) == SPECIES_NONE))
        sLivePartyCursor = 0;
}

/* Which native view the mode on show has, NATIVE_NONE for none. */
static u8 NativeKind(const ViewState *s)
{
    if (sClassicMenus)
        return NATIVE_NONE;
    if (s->mode == MODE_FIELD && s->dock && !s->fm.count && !s->fl.count)
    {
        if (s->screen == SCR_POKEMON && CtrExtras_Get("live_party") == 1)
            return NATIVE_PARTY;
        if (s->screen == SCR_BAG && CtrExtras_Get("live_bag") == 1)
            return NATIVE_BAG;
    }
    if (s->mode == MODE_SUMMARY)
        return NATIVE_SUMMARY;
    if (s->mode == MODE_POKEDEX || s->mode == MODE_DEX_CAUGHT)
        return NATIVE_DEX;
    if (s->mode == MODE_BAG_MENU && s->bagView == BAG_VIEW_SECTION)
        return NATIVE_BAG;
    if (s->mode == MODE_PARTY_MENU && s->dock)
        return NATIVE_PARTY;
    if (s->mode == MODE_SHOP)
        return NATIVE_SHOP;
    return NATIVE_NONE;
}

/* The page of the bag's message the game's window shows (the last once it is
 * printed), as the party's (CtrParty_MessagePage): the view's text is all of
 * it, and a TM's "Teach...?" hung out of the box under the page before it. */
s16 CtrText_PrinterPage(u8 windowId, const u8 *str); /* text.c */

static void BagMessagePage(u8 *msg, s16 page)
{
    u16 i, start = 0, end = 0;

    for (i = 0; i < CTR_VIEW_TEXT && msg[i] != EOS; ++i)
    {
        if (msg[i] == EXT_CTRL_CODE_BEGIN && i + 1 < CTR_VIEW_TEXT && msg[i + 1] != EOS)
            i += GetExtCtrlCodeLength(msg[i + 1]);
        else if (msg[i] == CHAR_PROMPT_CLEAR && i + 1 < CTR_VIEW_TEXT && msg[i + 1] != EOS)
        {
            if (page == 0)
                break;
            --page;
            start = i + 1;
        }
    }
    end = i < CTR_VIEW_TEXT ? i : CTR_VIEW_TEXT - 1;
    memmove(msg, msg + start, end - start);
    msg[end - start] = EOS;
}

/* The game's screen on show, drawn by the bottom screen itself: what it
 * reads of it. With nothing to read for a moment (the menu coming in or
 * going out, a state it has no view of) what was drawn stays; with nothing
 * drawn yet, the section's empty backdrop (NATIVE_BLANK). The game's
 * picture is never shown for these. What stays is stale: still drawn, but
 * its plates are no longer the game's, so a tap on them is not taken. */
static bool8 sNativeStale;

static void SnapshotNative(ViewState *s)
{
    u8 kind = NativeKind(s);
    bool8 got = FALSE;

    /* No native view now: one still shown is stale too, until redrawn. */
    sNativeStale = kind == NATIVE_NONE && sShown.native != NATIVE_NONE;
    if (kind == NATIVE_NONE)
        return;
    if (kind == NATIVE_BAG && s->mode == MODE_FIELD)
    {
        s->liveBag = TRUE;
        SnapshotLiveBag(s);
        got = TRUE;
    }
    else if (kind == NATIVE_PARTY && s->mode == MODE_FIELD)
    {
        /* This is a view, not an emulated running menu. Never call
         * CtrParty_GetView or the game-side touch handler for it. */
        s->liveParty = TRUE;
        NormalizeLivePartyCursor();
        s->pv.state = CTR_PARTY_VIEW_LIST;
        s->pv.cursor = sLivePartyCursor;
        s->pv.moving = -1;
        s->pv.chosen = -1;
        s->pv.cancelEntry = -1;
        memset(s->pv.desc, CTR_PARTY_DESC_NONE, sizeof(s->pv.desc));
        CopyText(s->pv.prompt, sizeof(s->pv.prompt), gText_ChoosePokemon);
        got = TRUE;
    }
    else switch (kind)
    {
    case NATIVE_SUMMARY:
        got = CtrSummary_GetView(&s->sv) && s->sv.state != CTR_SUM_VIEW_NONE;
        break;
    case NATIVE_DEX:
        got = CtrPokedex_GetView(&s->dx) && s->dx.state != CTR_DEX_VIEW_NONE;
        break;
    case NATIVE_BAG:
        got = CtrBag_GetView(&s->bv) && s->bv.state != CTR_BAG_VIEW_NONE;
        if (got && s->bv.state == CTR_BAG_VIEW_MESSAGE && gBagMenu->windowIds[ITEMWIN_MESSAGE] != WINDOW_NONE)
            BagMessagePage(s->bv.msg, CtrText_PrinterPage(gBagMenu->windowIds[ITEMWIN_MESSAGE], gStringVar4));
        break;
    case NATIVE_SHOP:
        got = CtrShop_GetView(&s->shop);
        if (got && s->shop.state == CTR_SHOP_VIEW_MESSAGE)
            BagMessagePage(s->shop.msg, CtrText_PrinterPage(CtrShop_MessageWindow(), gStringVar4));
        break;
    case NATIVE_PARTY:
        got = CtrParty_GetView(&s->pv) && s->pv.state != CTR_PARTY_VIEW_NONE;
        break;
    }
    if (got)
        s->native = kind;
    else if (sShown.native == kind)
    {
        sNativeStale = TRUE;
        s->native = kind;
        s->pv = sShown.pv;
        s->sv = sShown.sv;
        s->bv = sShown.bv;
        s->shop = sShown.shop;
        s->dx = sShown.dx;
    }
    else
    {
        memset(&s->pv, 0, sizeof(s->pv));
        memset(&s->sv, 0, sizeof(s->sv));
        memset(&s->bv, 0, sizeof(s->bv));
        memset(&s->shop, 0, sizeof(s->shop));
        memset(&s->dx, 0, sizeof(s->dx));
        s->native = NATIVE_BLANK;
    }
    if (s->native == NATIVE_PARTY)
        SnapshotPartyFull(s);
}

/* The save view's file: the card's figures, where the player is, the party. */
static void SnapshotSave(ViewState *s)
{
    SnapshotCard(s);
    s->mapsec = gMapHeader.regionMapSectionId;
    SnapshotParty(s);
}

/* The NUZLOCKE section: the tracker's own figures and texts. */
static void SnapshotNuzlocke(ViewState *s)
{
    int slot = CtrNuzlockeUi_Slot();

    SnapshotParty(s);
    s->nuzStatus = CtrNuzlockeUi_AreaStatus();
    s->nuzSlot = slot < 0 ? 0xFF : slot;
    for (int i = 0; i < PARTY_SIZE; ++i)
        if (CtrNuzlockeUi_SlotFallen(i))
            s->nuzFallen |= 1 << i;
    CopyText(s->nuzArea, NUZ_TEXT, CtrNuzlockeUi_AreaText());
    CopyText(s->nuzLink, NUZ_TEXT, CtrNuzlockeUi_LinkText());
    CopyText(s->nuzFallenText, NUZ_TEXT, CtrNuzlockeUi_FallenText());
    CopyText(s->nuzFainted, NUZ_TEXT, CtrNuzlockeUi_MarkFaintedText());
    CopyText(s->nuzCap, NUZ_TEXT, CtrNuzlockeUi_CapText());
    CopyText(s->nuzTotals, NUZ_TEXT, CtrNuzlockeUi_TotalsText());
}

/* The party ball states, as battle_interface.c's party indicator has them. */
enum { PARTY_BALL_OK, PARTY_BALL_STATUS, PARTY_BALL_FAINT, PARTY_BALL_EMPTY };

/* The focus ring's blink tone, by the clock and not by game frames (16 of
 * them at 60 Hz, 267 ms): fast-forward runs several game frames in a shown
 * one, and a ring counted in them blinked as many times faster. */
static u8 BlinkPhase(void)
{
    return (CtrPlatform_Milliseconds() / 267) & 1;
}

static void SnapshotBattle(ViewState *s)
{
    s->isDouble = (gBattleTypeFlags & BATTLE_TYPE_DOUBLE) != 0;
    s->safari = (gBattleTypeFlags & BATTLE_TYPE_SAFARI) != 0;
    if (s->mode == MODE_BATTLE_INFO)
        return;
    s->blink = BlinkPhase();
}

/* The six party balls: the mons in party order, then the empty places (an
 * egg is one, as in the game's indicator). */
static void SnapshotPartyBalls(ViewState *s)
{
    int n = 0;

    for (int i = 0; i < PARTY_SIZE; ++i)
    {
        struct Pokemon *mon = &gPlayerParty[i];
        u16 species = GetMonData(mon, MON_DATA_SPECIES_OR_EGG);

        if (species == SPECIES_NONE || species == SPECIES_EGG)
            continue;
        if (GetMonData(mon, MON_DATA_HP) == 0)
            s->partyBalls[n++] = PARTY_BALL_FAINT;
        else if (GetMonData(mon, MON_DATA_STATUS) != 0)
            s->partyBalls[n++] = PARTY_BALL_STATUS;
        else
            s->partyBalls[n++] = PARTY_BALL_OK;
    }
    while (n < PARTY_SIZE)
        s->partyBalls[n++] = PARTY_BALL_EMPTY;
}

/* A link battle's gBattleMons are the leader's alone; the others have the
 * battlers in the two parties, which the leader keeps up to date. */
static const struct BattlePokemon *TargetMon(u8 b)
{
    static struct BattlePokemon mon;
    struct Pokemon *from;

    if (!(gBattleTypeFlags & BATTLE_TYPE_LINK) || (gBattleTypeFlags & BATTLE_TYPE_IS_MASTER))
        return &gBattleMons[b];
    memset(&mon, 0, sizeof(mon));
    if (b >= gBattlersCount || gBattlerPartyIndexes[b] >= PARTY_SIZE)
        return &mon;
    from = &(GetBattlerSide(b) == B_SIDE_PLAYER ? gPlayerParty : gEnemyParty)[gBattlerPartyIndexes[b]];
    mon.species = GetMonData(from, MON_DATA_SPECIES);
    mon.personality = GetMonData(from, MON_DATA_PERSONALITY);
    mon.hp = GetMonData(from, MON_DATA_HP);
    mon.maxHP = GetMonData(from, MON_DATA_MAX_HP);
    mon.level = GetMonData(from, MON_DATA_LEVEL);
    GetMonData(from, MON_DATA_NICKNAME, mon.nickname);
    return &mon;
}

/* The battlers the target plates show. */
static void SnapshotTargets(ViewState *s, u8 user)
{
    for (int i = 0; i < MAX_BATTLERS_COUNT; ++i)
    {
        TargetView *t = &s->targets[i];
        u8 b = GetBattlerAtPosition(sTargetPlatePos[i]);
        const struct BattlePokemon *mon = TargetMon(b);

        if (b >= gBattlersCount || (gAbsentBattlerFlags & (1u << b)) || mon->species == SPECIES_NONE)
            continue;
        t->species = mon->species;
        t->iconSpecies = GetIconSpecies(mon->species, mon->personality);
        t->deoxys = mon->species == SPECIES_DEOXYS;
        t->hp = mon->hp;
        t->maxHp = mon->maxHP;
        t->level = mon->level;
        t->gender = GetGenderFromSpeciesAndPersonality(mon->species, mon->personality);
        t->live = TargetLive(b, user);
        {
            int k = 0;

            for (; k < POKEMON_NAME_LENGTH && mon->nickname[k] != EOS; ++k)
                t->nick[k] = mon->nickname[k];
            t->nick[k] = EOS;
        }
    }
}

/* Every option's value as the OPTIONS screen shows it. */
static void ReadOptionValues(u8 options[OPTION_ROWS])
{
    options[0] = gSaveBlock2Ptr->optionsTextSpeed;
    options[1] = gSaveBlock2Ptr->optionsBattleSceneOff;
    options[2] = gSaveBlock2Ptr->optionsBattleStyle;
    options[3] = gSaveBlock2Ptr->optionsSound;
    options[4] = gSaveBlock2Ptr->optionsButtonMode;
    options[5] = gSaveBlock2Ptr->optionsWindowFrameType;
    options[OPT_FPS] = CtrSettings_ShowFps();
    options[OPT_VOXEL] = CtrSettings_Voxel();
    options[OPT_VOXEL_PITCH] = CtrSettings_VoxelPitch();
    options[OPT_VOXEL_ZOOM] = CtrSettings_VoxelZoom();
    options[OPT_VOXEL_BLUR] = CtrSettings_VoxelBlurStrength();
    options[OPT_VOXEL_BATTLE] = CtrSettings_VoxelBattle();
}

/*
 * The Safari Zone (3ds_bottom_field.inc's panel). Its areas as the panel lays
 * them out, the north row west to east and then the south one: their maps'
 * numbers in the zone's group. The two east ones are the expansion, closed by
 * the workers in the south area until the Hall of Fame takes them away
 * (FLAG_HIDE_SAFARI_ZONE_SOUTH_CONSTRUCTION_WORKERS, data/scripts/hall_of_fame.inc).
 */
static const u8 sSafariAreaMap[SAFARI_AREAS] = {
    MAP_NUM(MAP_SAFARI_ZONE_NORTHWEST), MAP_NUM(MAP_SAFARI_ZONE_NORTH), MAP_NUM(MAP_SAFARI_ZONE_NORTHEAST),
    MAP_NUM(MAP_SAFARI_ZONE_SOUTHWEST), MAP_NUM(MAP_SAFARI_ZONE_SOUTH), MAP_NUM(MAP_SAFARI_ZONE_SOUTHEAST),
};

static bool8 SafariAreaExpansion(u8 area)
{
    return area == 2 || area == 5;
}

static u8 SafariAreaOf(u8 mapGroup, u8 mapNum)
{
    if (mapGroup == MAP_GROUP(MAP_SAFARI_ZONE_NORTH))
        for (u8 i = 0; i < SAFARI_AREAS; ++i)
            if (sSafariAreaMap[i] == mapNum)
                return i;
    return SAFARI_AREAS;
}

/* Read only, as the game keeps them (safari_zone.c). Off in a battle: the
 * Safari battle's own menu says what it has to. */
static void SnapshotSafari(ViewState *s)
{
    SafariView *v = &s->sz;
    u8 maps[SAFARI_FEEDERS];

    if (!GetSafariZoneFlag() || s->inBattle)
    {
        sSafariListArea = SAFARI_AREAS;
        return;
    }
    v->on = TRUE;
    v->area = SafariAreaOf(gSaveBlock1Ptr->location.mapGroup, gSaveBlock1Ptr->location.mapNum);
    v->open = FlagGet(FLAG_HIDE_SAFARI_ZONE_SOUTH_CONSTRUCTION_WORKERS) != 0;
    v->balls = gNumSafariBalls;
    CtrSafari_Visit(&v->steps, &v->caught, &v->thrown);
    v->feeders = CtrSafari_Feeders(maps, v->feederSteps, v->feederColour, SAFARI_FEEDERS);
    for (u8 i = 0; i < v->feeders; ++i)
        v->feederArea[i] = SafariAreaOf(MAP_GROUP(MAP_SAFARI_ZONE_NORTH), maps[i]);
    v->listArea = sSafariListArea < SAFARI_AREAS && (v->open || !SafariAreaExpansion(sSafariListArea))
                ? sSafariListArea : SAFARI_AREAS;
}

/*
 * Map extras (3ds_field_qol_extras.inc). The wild list reads the area's
 * normal tables as the game's encounters do: the map's header in
 * gWildMonHeaders (Altering Cave's set by VAR_ALTERING_CAVE_WILD_SET), the
 * grass table through CtrEncounters_Land, so the timed tables (WILD POKEMON:
 * TIMED) show what the hour gives. Each method with a table is a page: grass,
 * surfing, Rock Smash, and the three rods (their slots of the fishing table).
 * Not shown, as they are not in those tables: Feebas's tiles, a TV outbreak's
 * species, the roamers, the Battle Pyramid's and Pike's own tables, static and
 * scripted Pokemon. A later randomizer (CtrRandomizer_Wild) is to map the
 * species here too, once its API is final.
 */
enum { ENC_LAND, ENC_WATER, ENC_ROCK, ENC_OLD_ROD, ENC_GOOD_ROD, ENC_SUPER_ROD, ENC_METHODS };

/* The game's slot chances (wild_encounter.c), in percent; the fishing table's
 * slots are the old rod's 0-1, the good rod's 2-4, the super rod's 5-9. */
static const u8 sEncLandRates[12] = {20, 20, 10, 10, 10, 10, 5, 5, 4, 4, 1, 1};
static const u8 sEncWaterRates[5] = {60, 30, 5, 4, 1};
static const u8 sEncFishRates[10] = {70, 30, 60, 20, 20, 40, 40, 15, 4, 1};
static const u8 sEncFirst[ENC_METHODS] = {0, 0, 0, 0, 2, 5};
static const u8 sEncSlots[ENC_METHODS] = {12, 5, 5, 2, 3, 5};

/* The slots [first, first + count) as rows, one a species in slot order,
 * their chances added up and their levels' range; how many rows. */
static u8 EncCollect(EncRow *rows, const struct WildPokemon *mons, u8 first, u8 count, const u8 *rates, u8 mapsec)
{
    u8 n = 0;

    for (u8 i = 0; i < count; ++i)
    {
        const struct WildPokemon *mon = &mons[first + i];
        u8 k = 0;
        u16 species;

        if (mon->species == SPECIES_NONE)
            continue;
        species = CtrEncounters_DisplaySpecies(WildEncounter_NightSpecies(mon->species, mapsec));
        if (species == SPECIES_NONE)
            continue;
        while (k < n && rows[k].species != species)
            ++k;
        if (k == n)
        {
            if (n == ENC_ROWS)
                continue;
            rows[n].species = species;
            rows[n].minLevel = mon->minLevel;
            rows[n].maxLevel = mon->maxLevel;
            rows[n].percent = 0;
            rows[n].seen = 0;
            ++n;
        }
        if (mon->minLevel < rows[k].minLevel)
            rows[k].minLevel = mon->minLevel;
        if (mon->maxLevel > rows[k].maxLevel)
            rows[k].maxLevel = mon->maxLevel;
        rows[k].percent += rates[first + i];
    }
    return n;
}

/* A map's wild header, as the game finds it, or NULL. */
static const struct WildPokemonHeader *EncHeader(u8 group, u8 num)
{
    for (u16 i = 0; gWildMonHeaders[i].mapGroup != MAP_GROUP(MAP_UNDEFINED); ++i)
    {
        if (gWildMonHeaders[i].mapGroup != group || gWildMonHeaders[i].mapNum != num)
            continue;
        /* Altering Cave's sets follow each other; an unknown set is the first, as in the game. */
        if (group == MAP_GROUP(MAP_ALTERING_CAVE) && num == MAP_NUM(MAP_ALTERING_CAVE))
        {
            u16 set = VarGet(VAR_ALTERING_CAVE_WILD_SET), run = 0;

            while (gWildMonHeaders[i + run].mapGroup == group && gWildMonHeaders[i + run].mapNum == num)
                ++run;
            if (set < run)
                i += set;
        }
        return &gWildMonHeaders[i];
    }
    return NULL;
}

/* Compare only the save bytes the Pokédex uses to validate seen/caught. */
typedef struct {
    u8 owned[sizeof(gSaveBlock2Ptr->pokedex.owned)];
    u8 seen[sizeof(gSaveBlock2Ptr->pokedex.seen)];
    u8 seen1[sizeof(gSaveBlock1Ptr->seen1)];
    u8 seen2[sizeof(gSaveBlock1Ptr->seen2)];
} EncDexFlags;

static void CaptureEncDexFlags(EncDexFlags *flags)
{
    memcpy(flags->owned, gSaveBlock2Ptr->pokedex.owned, sizeof(flags->owned));
    memcpy(flags->seen, gSaveBlock2Ptr->pokedex.seen, sizeof(flags->seen));
    memcpy(flags->seen1, gSaveBlock1Ptr->seen1, sizeof(flags->seen1));
    memcpy(flags->seen2, gSaveBlock1Ptr->seen2, sizeof(flags->seen2));
}

typedef struct {
    u8 page, pages, method, count, total, caught, togglePage;
    EncRow rows[ENC_SHOWN];
} EncPage;

/* Each method with a table, ENC_SHOWN rows a page: the page on show. */
static void BuildEncounterPage(EncPage *s, bool8 uncaught, u8 group, u8 num, u8 mapsec)
{
    const struct WildPokemonHeader *header = EncHeader(group, num);
    const struct WildPokemonInfo *info[ENC_METHODS] = {NULL};
    static const u8 *const rates[ENC_METHODS] = {sEncLandRates, sEncWaterRates, sEncWaterRates,
                                                 sEncFishRates, sEncFishRates, sEncFishRates};
    EncRow rows[ENC_METHODS][ENC_ROWS];
    u8 totals[ENC_METHODS] = {0}, visible[ENC_METHODS] = {0}, caught[ENC_METHODS] = {0};
    u8 pages = 0, togglePage = 0, page;

    if (header)
    {
        info[ENC_LAND] = CtrEncounters_Land(header->landMonsInfo, group, num);
        info[ENC_WATER] = header->waterMonsInfo;
        info[ENC_ROCK] = header->rockSmashMonsInfo;
        info[ENC_OLD_ROD] = info[ENC_GOOD_ROD] = info[ENC_SUPER_ROD] = header->fishingMonsInfo;
    }
    for (u8 m = 0; m < ENC_METHODS; ++m)
    {
        if (!info[m] || !info[m]->wildPokemon)
            continue;
        totals[m] = EncCollect(rows[m], info[m]->wildPokemon, sEncFirst[m], sEncSlots[m], rates[m], mapsec);
        for (u8 i = 0; i < totals[m]; ++i)
        {
            EncRow row = rows[m][i];
            u16 national = SpeciesToNationalPokedexNum(row.species);

            /* Only query the caught flag for species the Pokédex has seen. */
            if (!GetSetPokedexFlag(national, FLAG_GET_SEEN))
                row.seen = ENC_UNSEEN;
            else if (GetSetPokedexFlag(national, FLAG_GET_CAUGHT))
            {
                row.seen = ENC_CAUGHT;
                ++caught[m];
                if (uncaught)
                    continue;
            }
            else
                row.seen = ENC_SEEN;
            rows[m][visible[m]++] = row;
        }
        pages += visible[m] ? (visible[m] + ENC_SHOWN - 1) / ENC_SHOWN : 1;
    }
    s->pages = pages;
    if (pages == 0)
        return;
    s->page = page = sEncPage % pages;
    for (u8 m = 0; m < ENC_METHODS; ++m)
    {
        u8 n, alternate, remaining;

        if (!info[m] || !info[m]->wildPokemon)
            continue;
        n = visible[m] ? (visible[m] + ENC_SHOWN - 1) / ENC_SHOWN : 1;
        if (page >= n)
        {
            page -= n;
            alternate = uncaught ? totals[m] : totals[m] - caught[m];
            togglePage += alternate ? (alternate + ENC_SHOWN - 1) / ENC_SHOWN : 1;
            continue;
        }
        s->method = m;
        s->total = totals[m];
        s->caught = caught[m];
        s->togglePage = togglePage;
        remaining = visible[m] - page * ENC_SHOWN;
        s->count = remaining > ENC_SHOWN ? ENC_SHOWN : remaining;
        memcpy(s->rows, rows[m] + page * ENC_SHOWN, s->count * sizeof(EncRow));
        break;
    }
}

/* The bottom view snapshots every frame, even while its contents stand still. */
static void SnapshotEncounters(ViewState *s)
{
    static struct {
        bool8 valid;
        u8 group, num, requestedPage;
        u16 caveSet;
        unsigned phase;
        unsigned randomSeed;
        bool8 randomized, uncaught;
        u16 night;
        EncDexFlags flags;
        EncPage page;
    } cache;
    u8 group = gSaveBlock1Ptr->location.mapGroup, num = gSaveBlock1Ptr->location.mapNum;
    u16 caveSet = group == MAP_GROUP(MAP_ALTERING_CAVE) && num == MAP_NUM(MAP_ALTERING_CAVE)
                ? VarGet(VAR_ALTERING_CAVE_WILD_SET) : 0;
    unsigned phase = CtrEncounters_LandPhase();
    bool8 randomized = CtrSettings_GetInt("rand_wild", 0) == 1;
    unsigned randomSeed = randomized ? (unsigned)CtrSettings_GetInt("rand_seed", 0) : 0;
    u16 night;
    u8 mapsec;
    EncDexFlags flags;

    /* Another Safari Zone area's, asked for on its panel. */
    if (s->sz.on && s->sz.listArea < SAFARI_AREAS)
    {
        group = MAP_GROUP(MAP_SAFARI_ZONE_NORTH);
        num = sSafariAreaMap[s->sz.listArea];
    }
    mapsec = Overworld_GetMapHeaderByGroupAndId(group, num)->regionMapSectionId;
    /* Meteor Falls' Solrock, met as Lunatone at night (wild_encounter.c). */
    night = WildEncounter_NightSpecies(SPECIES_SOLROCK, mapsec);
    CaptureEncDexFlags(&flags);
    if (!cache.valid || cache.night != night || cache.group != group || cache.num != num || cache.requestedPage != sEncPage
     || cache.caveSet != caveSet || cache.phase != phase || cache.randomized != randomized
     || cache.randomSeed != randomSeed || cache.uncaught != sEncUncaught
     || memcmp(&cache.flags, &flags, sizeof(flags)) != 0)
    {
        memset(&cache.page, 0, sizeof(cache.page));
        BuildEncounterPage(&cache.page, sEncUncaught, group, num, mapsec);
        cache.night = night;
        cache.valid = TRUE;
        cache.group = group;
        cache.num = num;
        cache.requestedPage = sEncPage;
        cache.caveSet = caveSet;
        cache.phase = phase;
        cache.randomized = randomized;
        cache.randomSeed = randomSeed;
        cache.uncaught = sEncUncaught;
        /* The game's flag readers can repair inconsistent copies. */
        CaptureEncDexFlags(&cache.flags);
    }
    s->encPages = cache.page.pages;
    s->encPage = cache.page.page;
    s->encMethod = cache.page.method;
    s->encCount = cache.page.count;
    s->encTotal = cache.page.total;
    s->encCaught = cache.page.caught;
    s->encTogglePage = cache.page.togglePage;
    s->encUncaught = cache.uncaught;
    memcpy(s->enc, cache.page.rows, sizeof(s->enc));
}

/*
 * The berry list (BERRY LIST): the trees the player has come across - the
 * game leaves the others' growth stopped until they are first on the screen -
 * a row for each route's trees of one berry, those to pick first, then by the
 * hours left.
 */
/* Each tree's route (constants/berry.h, the maps' events); 0 for none. */
static const u8 sBerryTreeRoute[] = {
    0, 102, 102, 104, 104, 103, 103, 103, 104, 104, 104, 104, 104, 104, 123, 123, 110, 110, 110, 111,
    111, 112, 112, 112, 112, 116, 116, 117, 117, 117, 123, 118, 118, 118, 119, 119, 119, 120, 120, 120,
    120, 120, 120, 120, 120, 120, 120, 121, 121, 121, 121, 121, 121, 121, 121, 115, 115, 0, 123, 123,
    123, 123, 123, 123, 123, 123, 116, 116, 114, 115, 115, 115, 123, 123, 123, 104, 104, 114, 114, 123,
    111, 111, 130, 119, 119, 119, 119, 123, 123, 123,
};
#define BERRY_ROWS 90

/* A tree's hours until its berries, 0 with them on it. */
static u8 BerryHours(const struct BerryTree *tree)
{
    u32 minutes;

    if (tree->stage >= BERRY_STAGE_BERRIES)
        return 0;
    minutes = tree->minutesUntilNextStage
            + (BERRY_STAGE_BERRIES - 1 - tree->stage) * GetBerryInfo(tree->berry)->stageDuration * 60;
    minutes = (minutes + 59) / 60;
    return minutes == 0 ? 1 : minutes > 255 ? 255 : minutes;
}

static void SnapshotBerries(ViewState *s)
{
    BerryRow rows[BERRY_ROWS];
    u8 count = 0, i, first;

    for (u8 id = 1; id < ARRAY_COUNT(sBerryTreeRoute); ++id)
    {
        const struct BerryTree *tree = &gSaveBlock1Ptr->berryTrees[id];
        BerryRow row;

        if (!sBerryTreeRoute[id] || !tree->berry || tree->stage == BERRY_STAGE_NO_BERRY || tree->stopGrowth)
            continue;
        row.mapsec = MAPSEC_ROUTE_101 + sBerryTreeRoute[id] - 101;
        row.berry = tree->berry;
        row.trees = 1;
        row.hours = BerryHours(tree);
        for (i = 0; i < count; ++i)
            if (rows[i].mapsec == row.mapsec && rows[i].berry == row.berry && !rows[i].hours == !row.hours)
                break;
        if (i < count)
        {
            row.trees += rows[i].trees;
            if (rows[i].hours < row.hours)
                row.hours = rows[i].hours;
            /* Out, and in again where its hours put it. */
            memmove(&rows[i], &rows[i + 1], (--count - i) * sizeof(rows[0]));
        }
        for (i = count; i > 0 && (rows[i - 1].hours > row.hours
                                  || (rows[i - 1].hours == row.hours && rows[i - 1].mapsec > row.mapsec)); --i)
            rows[i] = rows[i - 1];
        rows[i] = row;
        ++count;
    }
    s->encPages = (count + ENC_SHOWN - 1) / ENC_SHOWN;
    if (count == 0)
        return;
    s->encPage = sEncPage % s->encPages;
    first = s->encPage * ENC_SHOWN;
    s->berryCount = count - first > ENC_SHOWN ? ENC_SHOWN : count - first;
    memcpy(s->berry, &rows[first], s->berryCount * sizeof(rows[0]));
}

static void SnapshotMapExtras(ViewState *s)
{
    s->wildOn = CtrExtras_Get("map_encounters") == 1;
    SnapshotSafari(s);
    s->berryOn = CtrExtras_Get("berry_list") == 1 && !s->sz.on;
    s->encOn = s->wildOn || s->berryOn;
    /* The Safari Zone's panel has its areas' lists whatever the setting:
     * the title goes back to the panel. */
    if (s->sz.on)
        s->encOn = s->wildOn = TRUE;
    s->encView = s->encOn && sEncView;
    s->berryView = s->encView && s->berryOn && (sBerryView || !s->wildOn);
    if (s->sz.on && !s->encView)
    {
        /* The panel has no marks either. */
        s->cursorX = s->cursorY = 0;
        s->pickMapsec = MAPSEC_NONE;
        s->pickX = s->pickY = 0;
    }
    if (s->encView)
    {
        /* The list has no marks: walking in the area redraws nothing. */
        s->cursorX = s->cursorY = 0;
        s->pickMapsec = MAPSEC_NONE;
        s->pickX = s->pickY = 0;
        if (s->berryView)
            SnapshotBerries(s);
        else
            SnapshotEncounters(s);
    }
    s->clockNotice = CtrExtras_Get("clock_notice") == 1 && CtrClockStore_NeedsNotice(CtrClockStore_Status())
                  && CtrClockStore_LoadSerial() != sClockNoticeSerial;
}

/* The header's clock: the hour always; the part of the day with the
 * day/night clock or SHOW CLOCK SPEED on (both run the clock; off, the hour
 * is the game's own), and its speed with SHOW CLOCK SPEED alone. */
static void SnapshotClock(ViewState *s)
{
    unsigned seconds = 0, rate = 1;

    s->clockSpeed = CtrSettings_GetInt("show_clock", 0) == 1;
    s->clockShown = CtrSettings_GetInt("day_night", 0) == 1 || s->clockSpeed;
    s->clockValid = CtrDayNight_Time(&seconds, &rate);
    if (!s->clockValid)
        s->clockValid = CtrGame_LocalTimeSeconds(&seconds);
    if (s->clockValid)
    {
        s->clockMinute = seconds / 60;
        s->clockRate = rate;
        s->clockPhase = CtrEncounters_Phase(seconds);
    }
}

static void SnapshotOptionRows(ViewState *s);
static u8 MapLandmarks(u8 mapsec, u8 type, u8 pos);

/* The map's own FLY: with a town picked one can fly to, the Feather Badge
 * and a Pokemon that knows Fly, ready where the field lets Fly be used and
 * grey where it does not (indoors, a script); the party's icons for the
 * choice of who flies. */
static void SnapshotMapFly(ViewState *s)
{
    u8 flyers;

    if (s->mode != MODE_FIELD || s->inBattle || s->encView || s->pickMapsec == MAPSEC_NONE
     || (s->pickType != MAPSECTYPE_CITY_CANFLY && s->pickType != MAPSECTYPE_BATTLE_FRONTIER)
     || !FlagGet(FLAG_BADGE06_GET))
        return;
    flyers = MapFlyers();
    if (flyers == 0)
        return;
    s->flyers = flyers;
    s->flyPick = MapFlyerSlot(flyers);
    s->flyNow = MapFlyField() ? MAP_FLY_READY : MAP_FLY_GREY;
    SnapshotParty(s);
}

static void ContestAnimate(ViewState *s);
static void BlenderAnimate(ViewState *s);

/* The game's menu, as buttons. One whose last entry is the game's CANCEL
 * has its way out: no plate for B under it, saying the same twice. */
static void SnapshotFieldMenu(ViewState *s)
{
    CtrFieldMenu_GetView(&s->fm);
    if (s->fm.count && StringCompare(s->fm.text[s->fm.count - 1], gText_Cancel2) == 0)
        s->fm.noCancel = TRUE;
}

static void Snapshot(ViewState *s, u8 mode, u8 pressed)
{
    memset(s, 0, sizeof(*s));
    s->mode = mode;
    s->pressed = pressed;
    s->fmCancel = sFmCancel;
    s->pickMapsec = MAPSEC_NONE;
    /* Away from the controller the Blender's panel is gone: its pictures go too. */
    if (mode != MODE_PAD)
        BlenderAnimate(s);
    if (s->mode == MODE_OFF)
    {
        s->title = CtrTitleScreen_RayquazaBg() >= 0;
        s->dim = sPreField && !s->title;
        /* OPTION chosen on the main menu: the OPTIONS page has the screen to
         * itself, so none of the menus below is read for it. */
        if (sMenuOptions)
        {
            s->menuOptions = TRUE;
            s->dim = FALSE;
            ReadOptionValues(s->options);
            s->optPage = sOptPage;
            s->optSub = sOptSub;
            s->optFocus = sOptFocus;
            s->optPopup = sOptPopup;
            s->optPopupRow = sOptPopupRow;
            s->optPopupSel = sOptPopupSel;
            SnapshotOptionRows(s);
            return;
        }
        /* The title menu, the professor's questions: the game's own menus, as buttons. */
        SnapshotFieldMenu(s);
        CtrFieldList_GetView(&s->fl);
        return;
    }
    if (mode == MODE_PAD)
    {
        s->screen = SCR_COUNT;
        CtrBlender_GetView(&s->bl);
        BlenderAnimate(s);
        CtrContest_GetView(&s->co);
        CtrContest_GetBoard(&s->cb);
        ContestAnimate(s);
        CtrEasyChat_GetView(&s->ec);
        CtrFactory_GetView(&s->fac);
        /* The Rental Pokemon's plates come up whole: once every icon on them is in. */
        s->fac.loaded = s->fac.count != 0;
        for (int i = 0; i < s->fac.count && i < CTR_FAC_MONS; ++i)
            if (!MonIconIn(GetIconSpecies(s->fac.species[i], s->fac.personality[i])))
                s->fac.loaded = FALSE;
        SnapshotFieldMenu(s);
        CtrFieldList_GetView(&s->fl);
        return;
    }
    if (mode == MODE_FIELD)
    {
        SnapshotFieldMenu(s);
        CtrFieldList_GetView(&s->fl);
    }
    if (s->mode == MODE_NAMING)
    {
        /* The whole screen, no dock or header: nothing of the save is read
         * (the player's name is being made, before there is one). */
        s->screen = SCR_COUNT;
        s->chat = CtrChat_IsOpen();
        if (s->chat)
            CtrChat_GetView(&s->ch);
        else
            CtrNaming_GetView(&s->nm);
        return;
    }
    s->gender = gSaveBlock2Ptr->playerGender ? FEMALE : MALE;
    s->inBattle = gMain.inBattle;
    s->enabled = EnabledScreens();
    s->screen = sScreen;
    /* The hidden menus take over the view they belong to. */
    if (mode == MODE_PARTY_MENU)
    {
        s->screen = SCR_POKEMON;
        /* The party menu from the field or a battle is in the window; from a
         * contest or a facility it has the whole screen (CtrCentredParty). */
        s->bagView = CtrParty_InWindow() ? BAG_VIEW_SECTION : BAG_VIEW_WHOLE;
        if (s->bagView == BAG_VIEW_WHOLE)
            s->screen = SCR_COUNT;
    }
    else if (mode == MODE_BAG_MENU)
    {
        s->screen = SCR_BAG;
        /* The bag from the field or a battle is in the window; from anything
         * else it has the whole screen. */
        s->bagView = CtrBag_InWindow() ? BAG_VIEW_SECTION : BAG_VIEW_WHOLE;
        if (s->bagView == BAG_VIEW_WHOLE)
            s->screen = SCR_COUNT;
    }
    else if (mode == MODE_POKENAV)
        s->screen = SCR_POKENAV;
    else if (mode == MODE_CARD)
        s->screen = SCR_CARD;
    else if (mode == MODE_SHOP)
        s->screen = SCR_BAG;
    else if (mode == MODE_POKEDEX)
        s->screen = SCR_POKEDEX;
    else if (mode == MODE_SUMMARY)
        s->screen = SCR_POKEMON;
    else if (mode == MODE_STORAGE || mode == MODE_DEX_CAUGHT)
        s->screen = SCR_COUNT;   /* the boxes, a caught mon's page: the whole screen */
    if (s->screen < SCR_COUNT && !((s->enabled >> s->screen) & 1))
        s->screen = SCR_MAP;
    /* In a battle, its party menu, summary and bag in their section, nothing else
     * of the bottom screen's to go to: the dock with only their own button. */
    s->dock = mode < MODE_BATTLE_INFO && s->screen < SCR_COUNT
           && (!s->inBattle || mode == MODE_SUMMARY
               || ((mode == MODE_PARTY_MENU || mode == MODE_BAG_MENU) && s->bagView == BAG_VIEW_SECTION));
    /* The Fly map: only MAP, which cancels it, as in a battle's menus. */
    s->mapFly = sMapFly && mode == MODE_FIELD && s->screen == SCR_MAP && s->dock;
    /* A summary from the boxes goes back to them only: as in a battle, the
     * dock has only its own button, which is back. */
    s->dockLocked = s->dock && (s->inBattle || s->mapFly || BagReturnsToMenu(mode) || ShopShown(mode) || ChoosesForScript(mode)
                                || (mode == MODE_SUMMARY && CtrSummary_FromBoxes()));
    StringCopy(s->name, gSaveBlock2Ptr->playerName);
    /* The header's Y and RUN, and the focus on the dock or the header; in a
     * battle neither is for now. */
    s->registered = s->dockLocked ? ITEM_NONE : gSaveBlock1Ptr->registeredItem;
    s->run = s->dockLocked ? 0 : (CtrSettings_RunAlways() ? 1 : 0) | (FlagGet(FLAG_SYS_B_DASH) ? 2 : 0);
    s->focus = sFocus;
    s->optFocus = FOCUS_NONE;

    if (s->dock)
    {
        /* The header: the area's name and the map extras' toggle with it,
         * the Repel, the clock. */
        s->mapsec = PlayerRegionPosition(&s->cursorX, &s->cursorY);
        MapFlyGlide(s);
        if (s->screen == SCR_MAP)
        {
            s->pickMapsec = sPickMapsec;
            s->pickX = sPickX;
            s->pickY = sPickY;
            s->mapZoom = sMapZoom;
            if (sMapZoom)
            {
                s->mapViewX = sMapViewX;
                s->mapViewY = sMapViewY;
            }
            if (sPickMapsec != MAPSEC_NONE)
            {
                s->pickType = CtrRegionMap_MapSecType(sPickMapsec);
                s->pickPos = sPickPos;
                if (sMapZoom)
                    s->landmarks = MapLandmarks(sPickMapsec, s->pickType, sPickPos);
            }
            if (s->mapFly)
            {
                for (int i = 0; i <= MAPSEC_EVER_GRANDE_CITY - MAPSEC_LITTLEROOT_TOWN; ++i)
                    if (FlagGet(FLAG_VISITED_LITTLEROOT_TOWN + i))
                        s->flyVisited |= 1 << i;
                s->flyFrontier = FlagGet(FLAG_LANDMARK_BATTLE_FRONTIER) != 0;
                s->flyCanFly = s->pickType == MAPSECTYPE_CITY_CANFLY || s->pickType == MAPSECTYPE_BATTLE_FRONTIER;
            }
            else
            {
                SnapshotMapExtras(s);
                SnapshotMapFly(s);
            }
        }
        else
            s->cursorX = s->cursorY = 0;
        /* Read only: the step counter is the game's (UpdateRepelCounter). */
        if (CtrExtras_Get("repel_steps") == 1 && !s->inBattle && !s->mapFly)
        {
            s->repelShown = TRUE;
            s->repelSteps = VarGet(VAR_REPEL_STEP_COUNT);
        }
        SnapshotClock(s);
    }

    SnapshotNative(s);
    if (s->mode == MODE_STORAGE)
        SnapshotStorage(s);
    switch (s->mode)
    {
    case MODE_FIELD:
        switch (s->screen)
        {
        case SCR_CARD:
            /* The pass drawn here is the new menus'; the classic ones open
             * the game's. */
            if (sCardView != CARD_VIEW_CARD && !sClassicMenus)
                SnapshotPass(s);
            else
            {
                SnapshotCard(s);
                if (sCardBack)
                    SnapshotCardBack(s);
            }
            break;
        case SCR_SAVE:
            SnapshotSave(s);
            s->saveStep = sSaveStep;
            s->canSave = FieldIdle();
            s->saveSel = sInside == INSIDE_SAVE && sSaveStep != SAVE_DONE && sSaveStep != SAVE_SAVING ? sSaveSel : 0xFF;
            CopyText(s->text, sizeof(s->text), sSaveMessage);
            break;
        case SCR_OPTION:
            ReadOptionValues(s->options);
            s->optPage = sOptPage;
            s->optSub = sOptSub;
            s->optPopup = sOptPopup;
            s->optPopupRow = sOptPopupRow;
            s->optPopupSel = sOptPopupSel;
            SnapshotOptionRows(s);
            if (sInside == INSIDE_OPTIONS)
                s->optFocus = sOptFocus;
            break;
        case SCR_NUZLOCKE:
            SnapshotNuzlocke(s);
            break;
        }
        break;
    case MODE_BATTLE_ACTION:
    {
        u8 b = sAsked.battler;
        SnapshotBattle(s);
        SnapshotPartyBalls(s);
        s->battler = b;
        s->cursor = sQuickBallFocus ? 4 : gActionSelectionCursor[b];
        if (s->safari)
            s->safariBalls = gNumSafariBalls;
        else
            s->quickBall = CtrBattle_QuickBallItem();
        if (s->quickBall != ITEM_NONE)
            s->quickBallCount = CountTotalItemQuantityInBag(s->quickBall);
        SnapshotStages(s, b);
        SnapshotTurns(s);
        break;
    }
    case MODE_BATTLE_MOVE:
    {
        u8 b = sAsked.battler;
        SnapshotBattle(s);
        s->battler = b;
        s->cursor = sMoveCancel ? MAX_MON_MOVES : gMoveSelectionCursor[b];
        memcpy(&s->moves4, &gBattleBufferA[b][4], sizeof(s->moves4));
        SnapshotMoveEffects(s, b);
        break;
    }
    case MODE_BATTLE_TARGET:
    {
        u8 b = sAsked.battler;
        SnapshotBattle(s);
        s->battler = b;
        s->cursor = TargetPlate(gMultiUsePlayerCursor);
        SnapshotTargets(s, b);
        SnapshotTargetEffects(s, b);
        break;
    }
    case MODE_BATTLE_INFO:
        SnapshotBattle(s);
        break;
    }
}

/* The picture the summary shows: an egg's, an UNOWN's letter. */
static u16 SummaryPicSpecies(const struct CtrSummaryView *v)
{
    if (v->isEgg)
        return SPECIES_EGG;
    if (v->species == SPECIES_UNOWN)
    {
        u16 letter = GetUnownLetterByPersonality(v->pid);

        return letter ? SPECIES_UNOWN_B + letter - 1 : SPECIES_UNOWN;
    }
    return v->species;
}

static u16 FacPicSpecies(u16 species, u32 personality);

/* Loads one icon or picture the snapshot needs; TRUE if it did. */
static bool8 Prefetch(const ViewState *s)
{
    sIconBudget = TRUE;
    if (s->native == NATIVE_STORAGE)
        StoragePrefetch(s);
    for (int i = 0; i < PARTY_SIZE && sIconBudget; ++i)
        if (s->party[i].species)
            MonIcon(s->party[i].iconSpecies, s->party[i].deoxys);
    for (int i = 0; i < MAX_BATTLERS_COUNT && sIconBudget && s->mode == MODE_BATTLE_TARGET; ++i)
        if (s->targets[i].species)
            MonIcon(s->targets[i].iconSpecies, s->targets[i].deoxys);
    /* The party menu's icons move: their second frames too. */
    for (int i = 0; i < PARTY_SIZE && sIconBudget && s->native == NATIVE_PARTY; ++i)
        if (s->party[i].species)
            MonIconFrame(s->party[i].iconSpecies, s->party[i].deoxys, 1);
    for (int i = 0; i < s->encCount && sIconBudget; ++i)
        if (s->enc[i].seen)
            MonIcon(GetIconSpecies(s->enc[i].species, 0), FALSE);
    for (int i = 0; i < s->berryCount && sIconBudget; ++i)
        ItemIcon(FIRST_BERRY_INDEX + s->berry[i].berry - 1);
    if (sIconBudget && s->registered != ITEM_NONE && s->mode < MODE_BATTLE_INFO)
        ItemIcon(s->registered);
    if (sIconBudget && s->mode == MODE_BATTLE_ACTION && s->quickBall != ITEM_NONE)
        ItemIcon(s->quickBall);
    if (sIconBudget && s->mode == MODE_BATTLE_ACTION && s->safari)
        ItemIcon(ITEM_SAFARI_BALL);
    if (sIconBudget && s->sz.on && !s->encView && s->screen == SCR_MAP)
        ItemIcon(ITEM_SAFARI_BALL);
    if (sIconBudget && s->sz.on && !s->encView && s->screen == SCR_MAP)
        ItemIcon(ITEM_ESCAPE_ROPE);
    if (s->native == NATIVE_SUMMARY && !s->sv.loading)
    {
        if (sIconBudget)
            FrontPic(SummaryPicSpecies(&s->sv), s->sv.shiny);
        if (sIconBudget && s->sv.ball)
            ItemIcon(s->sv.ball);
        if (sIconBudget && s->sv.item)
            ItemIcon(s->sv.item);
    }
    /* The Pokémon being named, whole; the player's own picture is loaded already. */
    if (s->mode == MODE_NAMING && s->nm.species
        && (s->nm.use == NAMING_SCREEN_CAUGHT_MON || s->nm.use == NAMING_SCREEN_NICKNAME) && sIconBudget)
        FrontPic(s->nm.species, FALSE);
    /* The berries in the Berry Blender. */
    for (int i = 0; i < s->bl.numPlayers && i < CTR_BLENDER_PLAYERS && sIconBudget && s->mode == MODE_PAD && s->bl.state; ++i)
        ItemIcon(s->bl.items[i]);
    /* The contest's Pokemon and the Rental Pokemon, loaded one a frame. */
    if (s->mode == MODE_PAD && s->co.state && s->co.species)
        MonIcon(GetIconSpecies(s->co.species, s->co.personality), FALSE);
    /* The board's four, both frames (the one appealing hops). */
    for (int i = 0; i < CTR_CONTEST_BOXES && sIconBudget && s->mode == MODE_PAD && s->cb.state; ++i)
        if (s->cb.box[i].species)
            for (u8 f = 0; f < 2 && sIconBudget; ++f)
                MonIconFrame(GetIconSpecies(s->cb.box[i].species, s->cb.box[i].personality), FALSE, f);
    if (s->mode == MODE_PAD && s->fac.screen)
        for (int i = 0; i < s->fac.count && i < CTR_FAC_MONS && sIconBudget; ++i)
            if (s->fac.species[i])
                MonIcon(GetIconSpecies(s->fac.species[i], s->fac.personality[i]), FALSE);
    if (s->mode == MODE_PAD && s->fac.screen && s->fac.count && s->fac.focus < s->fac.count && sIconBudget)
        FrontPic(FacPicSpecies(s->fac.species[s->fac.focus], s->fac.personality[s->fac.focus]), s->fac.shiny);
    if (s->native == NATIVE_DEX)
    {
        if (sIconBudget && s->dx.species)
            FrontPic(s->dx.species, FALSE);
        for (int i = 0; i < CTR_DEX_ROWS && sIconBudget; ++i)
            if (s->dx.rows[i].species)
                MonIcon(GetIconSpecies(s->dx.rows[i].species, 0), FALSE);
    }
    if (s->native == NATIVE_BAG)
    {
        if (sIconBudget)
            BagPic(s->bv.female, s->bv.bagFrame);
        if (sIconBudget)
            ItemIcon(s->bv.item != ITEM_NONE ? s->bv.item : ITEM_LIST_END);
    }
    if (s->native == NATIVE_SHOP)
    {
        if (sIconBudget && (!s->shop.decor || s->shop.item == ITEM_NONE))
            ItemIcon(s->shop.item != ITEM_NONE ? s->shop.item : ITEM_LIST_END);
    }
    if (sIconBudget)
    {
        sIconBudget = FALSE;
        return FALSE;
    }
    return TRUE;
}
