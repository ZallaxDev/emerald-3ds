/* Part of 3ds_bottom_ui.c: the PC's boxes drawn natively over the whole bottom screen (included after 3ds_bottom_rects.inc). */

/*
 * Without the classic menus the boxes are not the game's 240x160 picture in
 * the middle of the screen but a layout of their own over all of it:
 *
 *   y 4..28     the box's arrows (big targets) round its name and count;
 *               PARTY over the party's column
 *   y 34..204   the box's 6x5 grid, 40x34 a cell, over its own wallpaper
 *               (twice its size, its middle), with the Pokémon's icons; the
 *               party, always there, in a column on the right
 *   y 210..236  MOVE (the Pokémon's option: MOVE, WITHDRAW or STORE, as the
 *               PC's menu opened it), ITEMS (MOVE ITEMS), SUMMARY, CLOSE
 *
 * The game's storage code runs as always and decides everything
 * (pokemon_storage_system.c, 3ds_game_views.h): a tap here is a tap the game
 * takes where it takes the buttons (CtrStorage_NativeTap) - the cursor goes
 * to the slot and A is done there, or the menu's first entry - so moving,
 * withdrawing, depositing, the last Pokémon that can battle, mail, held
 * items, a full box, the markings and releasing are all its own, with its
 * messages, questions and menus drawn over the grid here. A slot tapped
 * once is chosen (the top screen shows it, 3ds_bottom_storage_top.inc),
 * tapped again its menu opens; with a Pokémon or an item in hand a tap puts
 * it there. A drag is the pick-up at the start and the drop at the end, both
 * the game's quick action. The +Control Pad and the buttons work as ever.
 *
 * Cost: what changes is noticed in the snapshot (the box's and the party's
 * bytes compared, decoded again only when they differ); the cursor and a
 * dragged icon redraw only their part (StorageDirty). The wallpaper is
 * decoded once a box, outside a redraw, into a picture that is copied in.
 */

#define ST_HEAD_Y 4
#define ST_HEAD_H 24
#define ST_GRID_X 4
#define ST_GRID_Y 34
#define ST_CELL_W 40
#define ST_CELL_H 34
#define ST_GRID_W (IN_BOX_COLUMNS * ST_CELL_W)
#define ST_GRID_H (IN_BOX_ROWS * ST_CELL_H)
#define ST_ARROW_W 36
#define ST_TITLE_X (ST_GRID_X + ST_ARROW_W + 4)
#define ST_TITLE_W (ST_GRID_W - 2 * (ST_ARROW_W + 4))
#define ST_NEXT_X (ST_GRID_X + ST_GRID_W - ST_ARROW_W)
#define ST_PARTY_X 250
#define ST_PARTY_W 66
#define ST_SLOT_PITCH 28
#define ST_SLOT_H 26
#define ST_DOCK_Y 210
#define ST_DOCK_H 26
#define ST_DOCK_W 75
#define ST_DOCK_GAP 4
#define ST_DOCK_COUNT 4
/* What is over the grid: a message's lines, the menus' entries. */
#define ST_LINE 15
#define ST_ENTRY_W ((ST_GRID_W - 4) / 2)
#define ST_ENTRY_H 26
#define ST_ENTRY_PITCH 30
#define ST_MARKINGS 4
/* A Pokémon in hand is drawn this much over its slot, and a dragged one
 * over the finger, so that it is seen. */
#define ST_LIFT 10
#define ST_DRAG_LIFT 14
/* Frames a drop is shown where it was made while the game carries it out. */
#define ST_DROP_FRAMES 120

enum
{
    HIT_ST_CELL = 0x50,                         /* + box slot */
    HIT_ST_PARTY = HIT_ST_CELL + IN_BOX_COUNT,  /* + party slot */
    HIT_ST_PREV = HIT_ST_PARTY + PARTY_SIZE,
    HIT_ST_NEXT,
    HIT_ST_TITLE,
    HIT_ST_DOCK,                                /* + dock button */
    HIT_ST_ENTRY = HIT_ST_DOCK + ST_DOCK_COUNT, /* + menu entry */
    HIT_ST_YES = HIT_ST_ENTRY + CTR_STORAGE_ENTRIES,
    HIT_ST_NO,
    HIT_ST_BOX_PREV,
    HIT_ST_BOX_NEXT,
    HIT_ST_BOX_PICK,
    HIT_ST_BOX_CANCEL,
    HIT_ST_MARK,                                /* + markings row: a marking, OK, CANCEL */
    HIT_ST_MSG = HIT_ST_MARK + ST_MARKINGS + 2,
    HIT_ST_AWAY,                                /* under what is over the grid, away from it */
};

enum { ST_DOCK_MONS, ST_DOCK_ITEMS, ST_DOCK_SUMMARY, ST_DOCK_CLOSE };

static bool8 StorageSlotHit(u8 id)
{
    return id >= HIT_ST_CELL && id < HIT_ST_PARTY + PARTY_SIZE;
}

/* A slot's hit as the game's cursor names it. */
static void StorageHitPlace(u8 id, s8 *area, s8 *pos)
{
    if (id < HIT_ST_PARTY)
    {
        *area = CTR_STORAGE_AREA_BOX;
        *pos = id - HIT_ST_CELL;
    }
    else
    {
        *area = CTR_STORAGE_AREA_PARTY;
        *pos = id - HIT_ST_PARTY;
    }
}

static const StorageSlot *StorageSlotOfHit(const ViewState *s, u8 id)
{
    return id < HIT_ST_PARTY ? &s->sto.box[id - HIT_ST_CELL] : &s->sto.party[id - HIT_ST_PARTY];
}

static void StorageCellXY(int pos, int *x, int *y)
{
    *x = ST_GRID_X + (pos % IN_BOX_COLUMNS) * ST_CELL_W;
    *y = ST_GRID_Y + (pos / IN_BOX_COLUMNS) * ST_CELL_H;
}

static int StorageDockX(int i)
{
    return ST_GRID_X + i * (ST_DOCK_W + ST_DOCK_GAP);
}

/* ------------------------------------------------------------------------ */
/* The wallpaper                                                            */
/* ------------------------------------------------------------------------ */

/*
 * The box's wallpaper as the game draws it (20x18 tiles, two palettes,
 * Walda's with her colours and icon), the middle of its icons' part -
 * 120x85 of its pixels - at twice their size behind the grid. Kept in the
 * canvas' column layout, a column a copy; made again only for another
 * wallpaper (sStoWallKey), in Prefetch, never in a redraw.
 */
#define ST_WALL_SRC_X 20
#define ST_WALL_SRC_Y 41
/* Walda's wallpaper (src/data/wallpapers.h's WALLPAPER_FRIENDS). */
#define ST_WALLPAPER_FRIENDS 16
static u16 *sStoWall;
static u32 sStoWallKey;
static bool8 sStoWallOk;

static u32 StorageWallKey(u8 box)
{
    u8 id = gPokemonStoragePtr->boxWallpapers[box];
    u32 key = 0x80000000u | id;

    if (id == ST_WALLPAPER_FRIENDS)
    {
        const u16 *colors = GetWaldaWallpaperColorsPtr();

        key |= GetWaldaWallpaperPatternId() << 8 | GetWaldaWallpaperIconId() << 12;
        key ^= (colors[0] * 31u + colors[1]) << 16;
    }
    return key;
}

static void StorageBuildWall(u8 box, u32 key)
{
    const u32 *tilesSrc, *mapSrc, *iconSrc;
    const u16 *palSrc, *walda;
    u8 *tiles = NULL, *icon = NULL;
    u16 *map = NULL;
    u32 tilesSize = 0, iconSize = 0;
    u16 pal[32];
    const u16 *raw;

    sStoWallKey = key;
    sStoWallOk = FALSE;
    if (!sStoWall)
        sStoWall = malloc(sizeof(u16) * ST_GRID_W * ST_GRID_H);
    if (!sStoWall || !CtrStorage_Wallpaper(box, &tilesSrc, &mapSrc, &palSrc, &walda, &iconSrc))
        return;
    tiles = Unlz(tilesSrc, &tilesSize);
    map = Unlz(mapSrc, NULL);
    raw = palSrc ? Port_ResolveAssetPointer(palSrc) : NULL;
    if (tiles && map && raw)
    {
        memcpy(pal, raw, sizeof(pal));
        if (walda)
        {
            pal[1] = walda[0], pal[2] = walda[1];
            pal[17] = walda[0], pal[18] = walda[1];
            icon = Unlz(iconSrc, &iconSize);
            if (icon && tilesSize >= 0x800 + iconSize)
                memcpy(tiles + 0x800, icon, iconSize);
        }
        for (int i = 0; i < 32; ++i)
            pal[i] = Rgb565(pal[i]);
        for (int x = 0; x < ST_GRID_W; ++x)
        {
            u16 *column = sStoWall + x * ST_GRID_H;
            int sx = ST_WALL_SRC_X + x / 2;

            for (int y = 0; y < ST_GRID_H; ++y)
            {
                int sy = ST_WALL_SRC_Y + y / 2;
                u16 e = map[(sy / 8) * 20 + sx / 8];
                u32 tile = e & 0x3FF;
                int px = sx & 7, py = sy & 7, p = ((e >> 12) - 1) & 1;
                u8 v = 0;

                if (e & 0x400) px = 7 - px;
                if (e & 0x800) py = 7 - py;
                if ((tile + 1) * 32 <= tilesSize)
                    v = (tiles[tile * 32 + py * 4 + px / 2] >> ((px & 1) * 4)) & 15;
                /* The column runs bottom to top, as the canvas. */
                column[ST_GRID_H - 1 - y] = pal[p * 16 + v];
            }
        }
        sStoWallOk = TRUE;
    }
    else
        CtrLog_Write(CTR_LOG_ERROR, "bottom: no wallpaper for box %u, plain grid", box);
    free(tiles);
    free(map);
    free(icon);
}

/* The wallpaper into the grid's place, inside the clip; a plain colour without it. */
static void StorageDrawWall(void)
{
    int x0 = ST_GRID_X + sOX, y0 = ST_GRID_Y;
    int cx0 = x0 > sClipX0 ? x0 : sClipX0, cx1 = x0 + ST_GRID_W < sClipX1 ? x0 + ST_GRID_W : sClipX1;
    int cy0 = y0 > sClipY0 ? y0 : sClipY0, cy1 = y0 + ST_GRID_H < sClipY1 ? y0 + ST_GRID_H : sClipY1;

    if (!sStoWallOk)
    {
        FillRgb(ST_GRID_X, ST_GRID_Y, ST_GRID_W, ST_GRID_H, sWildOff);
        return;
    }
    if (cx0 >= cx1 || cy0 >= cy1)
        return;
    for (int x = cx0; x < cx1; ++x)
        memcpy(sDst + x * H + (H - cy1), sStoWall + (x - x0) * ST_GRID_H + (y0 + ST_GRID_H - cy1),
               (size_t)(cy1 - cy0) * sizeof(u16));
}

/* ------------------------------------------------------------------------ */
/* The snapshot                                                             */
/* ------------------------------------------------------------------------ */

/* The box and the party as last decoded, and their bytes then. */
static struct
{
    u8 box;
    bool8 valid;
    struct BoxPokemon raw[IN_BOX_COUNT];
    StorageSlot slots[IN_BOX_COUNT];
    bool8 partyValid;
    struct Pokemon partyRaw[PARTY_SIZE];
    StorageSlot party[PARTY_SIZE];
} sStoRead;

/* A drag going on (sStoDrag.from a slot's hit), and a drop the game is
 * still carrying out (3ds_bottom_actions.inc hands them in). */
static struct
{
    u8 from;
    s16 x, y;
    bool8 refused;  /* this touch's slot was not draggable at some frame of it */
} sStoDrag = {HIT_NONE, 0, 0, FALSE};
static struct
{
    u8 from, to;
    u16 icon;
    u32 personality;
    u16 frames;
} sStoDrop = {HIT_NONE, HIT_NONE, 0, 0, 0};

static void StorageSlotOfBox(StorageSlot *slot, struct BoxPokemon *mon)
{
    u16 species = GetBoxMonData(mon, MON_DATA_SPECIES_OR_EGG);

    memset(slot, 0, sizeof(*slot));
    if (species == SPECIES_NONE)
        return;
    slot->personality = GetBoxMonData(mon, MON_DATA_PERSONALITY);
    slot->iconSpecies = GetIconSpecies(species, slot->personality);
    slot->item = GetBoxMonData(mon, MON_DATA_HELD_ITEM);
    slot->egg = species == SPECIES_EGG;
}

static void StorageReadSlots(ViewState *s)
{
    u8 box = s->sto.v.box;

    if (!sStoRead.valid || sStoRead.box != box
     || memcmp(sStoRead.raw, gPokemonStoragePtr->boxes[box], sizeof(sStoRead.raw)) != 0)
    {
        memcpy(sStoRead.raw, gPokemonStoragePtr->boxes[box], sizeof(sStoRead.raw));
        for (int i = 0; i < IN_BOX_COUNT; ++i)
            StorageSlotOfBox(&sStoRead.slots[i], &sStoRead.raw[i]);
        sStoRead.box = box;
        sStoRead.valid = TRUE;
    }
    if (!sStoRead.partyValid || memcmp(sStoRead.partyRaw, gPlayerParty, sizeof(sStoRead.partyRaw)) != 0)
    {
        memcpy(sStoRead.partyRaw, gPlayerParty, sizeof(sStoRead.partyRaw));
        for (int i = 0; i < PARTY_SIZE; ++i)
        {
            StorageSlot *slot = &sStoRead.party[i];

            StorageSlotOfBox(slot, &sStoRead.partyRaw[i].box);
            if (slot->iconSpecies != SPECIES_NONE)
            {
                slot->level = GetMonData(&sStoRead.partyRaw[i], MON_DATA_LEVEL);
                slot->fainted = !slot->egg && GetMonData(&sStoRead.partyRaw[i], MON_DATA_HP) == 0;
            }
        }
        sStoRead.partyValid = TRUE;
    }
    memcpy(s->sto.box, sStoRead.slots, sizeof(s->sto.box));
    memcpy(s->sto.party, sStoRead.party, sizeof(s->sto.party));
}

static void StorageBoxText(u8 box, u8 *name, u8 *count)
{
    StringCopyN(name, gPokemonStoragePtr->boxNames[box], BOX_NAME_LENGTH);
    name[BOX_NAME_LENGTH] = EOS;
    *count = CountMonsInBox(box);
}

static const StorageSlot *StorageCursorSlot(const ViewState *s)
{
    const struct CtrStorageView *v = &s->sto.v;

    if (v->cursorArea == CTR_STORAGE_AREA_BOX && v->cursorPos >= 0 && v->cursorPos < IN_BOX_COUNT)
        return &s->sto.box[v->cursorPos];
    if (v->cursorArea == CTR_STORAGE_AREA_PARTY && v->cursorPos >= 0 && v->cursorPos < PARTY_SIZE)
        return &s->sto.party[v->cursorPos];
    return NULL;
}

/* MODE_STORAGE without the classic menus: the boxes drawn here. */
static void SnapshotStorage(ViewState *s)
{
    struct StorageState *st = &s->sto;
    const StorageSlot *at;

    if (sClassicMenus || !gPokemonStoragePtr || !CtrStorage_GetView(&st->v))
    {
        sStoDrag.from = sStoDrop.from = HIT_NONE;
        return;
    }
    s->native = NATIVE_STORAGE;
    sNativeStale = FALSE;
    StorageReadSlots(s);
    StorageBoxText(st->v.box, st->boxName, &st->boxCount);
    st->wallKey = StorageWallKey(st->v.box);
    if (st->v.state == CTR_STORAGE_VIEW_LOADING)
        return;
    if (st->v.state == CTR_STORAGE_VIEW_CHOOSE_BOX && st->v.chooseBox < TOTAL_BOXES_COUNT)
        StorageBoxText(st->v.chooseBox, st->chooseName, &st->chooseCount);
    if (st->v.holdingMon && st->v.displaySpecies != SPECIES_NONE)
    {
        st->heldIcon = GetIconSpecies(st->v.displaySpecies, st->v.displayPersonality);
        st->heldPersonality = st->v.displayPersonality;
    }
    at = StorageCursorSlot(s);
    st->canSummary = st->v.option != CTR_STORAGE_MOVE_ITEMS && st->v.multi == 0
                  && ((at && at->iconSpecies != SPECIES_NONE)
                      || (st->v.holdingMon && st->v.option == CTR_STORAGE_MOVE_MONS && at));
    /* The drag going on, and a drop shown where it was made until the game
     * has done it (or ST_DROP_FRAMES, or the screen moved on). */
    if (sStoDrag.from != HIT_NONE && StorageSlotHit(sStoDrag.from))
    {
        st->dragFrom = sStoDrag.from;
        st->dragX = sStoDrag.x;
        st->dragY = sStoDrag.y;
    }
    else
        st->dragFrom = HIT_NONE;
    if (sStoDrop.from != HIT_NONE)
    {
        if (++sStoDrop.frames > ST_DROP_FRAMES
         || (!CtrStorage_NativePending() && st->v.state != CTR_STORAGE_VIEW_BUSY && sStoDrop.frames > 2))
            sStoDrop.from = HIT_NONE;
    }
    if (sStoDrop.from != HIT_NONE)
    {
        st->dropFrom = sStoDrop.from;
        st->dropTo = sStoDrop.to;
        st->dropIcon = sStoDrop.icon;
        st->dropPersonality = sStoDrop.personality;
    }
    else
        st->dropFrom = st->dropTo = HIT_NONE;
}

/* ------------------------------------------------------------------------ */
/* Icons, read ahead                                                        */
/* ------------------------------------------------------------------------ */

/*
 * The Pokémon's icons are the game's own assets, which its storage code has
 * read for its sprites already (and reads ahead, CtrStorage_Prefetch): they
 * are drawn from there. One the bottom screen has not asked for yet is asked
 * for here, outside the redraw, one read at most a frame, as the other icons
 * (sIconBudget); until then its slot is drawn empty.
 */
static u8 sStoIconAsked[(SPECIES_EGG + 28 + 7) / 8];
/* The front picture the top screen waits for (3ds_bottom_storage_top.inc). */
static u16 sStoPicSpecies;
static bool8 sStoPicShiny;

static bool8 StorageIconKnown(u16 iconSpecies)
{
    return iconSpecies < SPECIES_EGG + 28 && (sStoIconAsked[iconSpecies / 8] >> (iconSpecies & 7)) & 1;
}

static void StorageAskIcon(u16 iconSpecies)
{
    u32 misses;

    if (!sIconBudget || iconSpecies == SPECIES_NONE || iconSpecies >= SPECIES_EGG + 28
     || StorageIconKnown(iconSpecies))
        return;
    misses = CtrAssets_GetStats()->misses;
    Port_ResolveAssetPointer(GetMonIconTiles(iconSpecies, TRUE));
    sStoIconAsked[iconSpecies / 8] |= 1 << (iconSpecies & 7);
    if (CtrAssets_GetStats()->misses != misses)
        sIconBudget = FALSE;
}

static const u8 *StorageIcon(u16 iconSpecies)
{
    if (!StorageIconKnown(iconSpecies))
        return NULL;
    return Port_ResolveAssetPointer(GetMonIconTiles(iconSpecies, TRUE));
}

static void StoragePrefetch(const ViewState *s)
{
    const struct StorageState *st = &s->sto;
    bool8 items = st->v.option == CTR_STORAGE_MOVE_ITEMS;

    if (sIconBudget && sStoPicSpecies != SPECIES_NONE)
        FrontPic(sStoPicSpecies, sStoPicShiny);
    if (sIconBudget && st->wallKey != sStoWallKey && st->v.box < TOTAL_BOXES_COUNT)
    {
        StorageBuildWall(st->v.box, st->wallKey);
        sIconBudget = FALSE;
    }
    if (st->v.holdingMon)
        StorageAskIcon(st->heldIcon);
    for (int i = 0; i < PARTY_SIZE; ++i)
        StorageAskIcon(st->party[i].iconSpecies);
    for (int i = 0; i < IN_BOX_COUNT; ++i)
        StorageAskIcon(st->box[i].iconSpecies);
    if (st->v.heldItem && sIconBudget)
        ItemIcon(st->v.heldItem);
    if (st->v.state == CTR_STORAGE_VIEW_ITEM_INFO && st->v.infoItem && sIconBudget)
        ItemIcon(st->v.infoItem);
    for (int i = 0; i < PARTY_SIZE && items && sIconBudget; ++i)
        if (st->party[i].item)
            ItemIcon(st->party[i].item);
    for (int i = 0; i < IN_BOX_COUNT && items && sIconBudget; ++i)
        if (st->box[i].item)
            ItemIcon(st->box[i].item);
}

/* ------------------------------------------------------------------------ */
/* Drawing                                                                  */
/* ------------------------------------------------------------------------ */

static void StorageIconAt(u16 iconSpecies, int cx, int cy, bool8 grey)
{
    const u8 *tiles = StorageIcon(iconSpecies);
    u8 pal = iconSpecies < SPECIES_EGG + 28 ? gMonIconPaletteIndices[iconSpecies] : 0;

    if (tiles && pal < ARRAY_COUNT(sRes.monIconPal))
        IconCentred(tiles, 4, 2 * cx, 2 * cy, sRes.monIconPal[pal].c, grey);
}

/* A slot's Pokémon, centred on (cx, cy): its icon, and what it holds - the
 * party menu's sign, or in MOVE ITEMS the item's own icon at its foot (the
 * Pokémon greyed when it holds nothing, as the game fades them). */
static void StorageMonAt(const ViewState *s, const StorageSlot *slot, int cx, int cy)
{
    bool8 items = s->sto.v.option == CTR_STORAGE_MOVE_ITEMS;

    StorageIconAt(slot->iconSpecies, cx, cy, slot->fainted || (items && !slot->item && !slot->egg));
    if (!slot->item)
        return;
    if (items)
        DrawItemIcon(slot->item, cx + 2, cy - 4);
    else if (sRes.holdTiles)
        DrawSprite(sRes.holdTiles + (ItemIsMail(slot->item) ? 32 : 0), 1, 1, cx + 6, cy + 6, sRes.holdPal.c);
}

/* Whether a slot's Pokémon is drawn elsewhere just now: being dragged, or
 * dropped and not yet moved by the game. */
static bool8 StorageSlotHidden(const ViewState *s, u8 id)
{
    const struct StorageState *st = &s->sto;

    if (st->dragFrom == id)
        return TRUE;
    return st->dropFrom == id && StorageSlotOfHit(s, id)->personality == st->dropPersonality
        && StorageSlotOfHit(s, id)->iconSpecies != SPECIES_NONE;
}

/* The left (dir < 0) or right arrow of a button, a filled triangle. */
static void StorageArrow(int cx, int cy, int dir, u16 c)
{
    for (int i = 0; i < 8; ++i)
    {
        int x = dir < 0 ? cx - 4 + i : cx + 4 - i;

        FillRect(x, cy - i, 1, 2 * i + 1, c);
    }
}

static bool8 StorageCursorOn(const ViewState *s, u8 area, s8 pos)
{
    const struct CtrStorageView *v = &s->sto.v;

    return v->state != CTR_STORAGE_VIEW_LOADING && v->cursorArea == area && v->cursorPos == pos;
}

static u8 StoragePlateState(const ViewState *s, u8 id)
{
    return s->pressed == id ? PLATE_STATE_PRESSED : PLATE_STATE_NORMAL;
}

static void StorageDrawHeader(const ViewState *s)
{
    const struct StorageState *st = &s->sto;
    bool8 deposit = st->v.option == CTR_STORAGE_DEPOSIT;
    bool8 title = StorageCursorOn(s, CTR_STORAGE_AREA_TITLE, 0);
    u16 ink = PackRgb(255, 255, 255);
    int oy;
    u8 count[8];

    for (int i = 0; i < 2; ++i)
    {
        u8 id = i ? HIT_ST_NEXT : HIT_ST_PREV;
        int x = i ? ST_NEXT_X : ST_GRID_X;

        oy = Plate(x, ST_HEAD_Y, ST_ARROW_W, ST_HEAD_H, deposit ? sOffGrey : s->pressed == id ? sEmerald : sSlate,
                   StoragePlateState(s, id));
        StorageArrow(x + ST_ARROW_W / 2, oy + ST_HEAD_H / 2 - 1, i ? 1 : -1, ink);
        if (!deposit)
            AddHit(x - 2, 0, ST_ARROW_W + 4, ST_HEAD_H + 8, id);
    }
    oy = Plate(ST_TITLE_X, ST_HEAD_Y, ST_TITLE_W, ST_HEAD_H, title || s->pressed == HIT_ST_TITLE ? sEmerald : sCreamPlate,
               StoragePlateState(s, HIT_ST_TITLE));
    TextIn(st->boxName, ST_TITLE_X, oy, ST_TITLE_W - 44, ST_HEAD_H, &sNormal, 'l',
           title ? STYLE_WHITE : STYLE_INK, 8);
    StringCopy(count, Number(st->boxCount, 2, STR_CONV_MODE_LEFT_ALIGN));
    StringAppend(count, Ascii("/30"));
    TextIn(count, ST_TITLE_X + ST_TITLE_W - 48, oy, 48, ST_HEAD_H, &sSmall, 'r', title ? STYLE_WHITE : STYLE_GRAY, 8);
    if (!deposit)
        AddHit(ST_TITLE_X, ST_HEAD_Y, ST_TITLE_W, ST_HEAD_H, HIT_ST_TITLE);
    /* The party's title: lit where the game's cursor is on its CANCEL or on
     * PARTY POKéMON, which have no place of their own here. */
    {
        bool8 lit = StorageCursorOn(s, CTR_STORAGE_AREA_PARTY, PARTY_SIZE)
                 || StorageCursorOn(s, CTR_STORAGE_AREA_BUTTONS, 0);

        oy = Plate(ST_PARTY_X, ST_HEAD_Y, ST_PARTY_W, ST_HEAD_H, lit ? sEmerald : sCreamPlate, PLATE_STATE_NORMAL);
        TextIn(Ascii(CTR_TEXT("PARTY", "EQUIPO", "ÉQUIPE", "SQUADRA", "EQUIPE", "TEAM", "てもち")), ST_PARTY_X, oy,
               ST_PARTY_W, ST_HEAD_H, &sSmall, 'c', lit ? STYLE_WHITE : STYLE_INK, 4);
    }
}

/* A frame round a cell: the game's cursor (red with its auto action on). */
static void StorageCellFrame(int x, int y, Rgb c)
{
    FillRgb(x + 1, y, ST_CELL_W - 2, 2, c);
    FillRgb(x + 1, y + ST_CELL_H - 2, ST_CELL_W - 2, 2, c);
    FillRgb(x, y + 1, 2, ST_CELL_H - 2, c);
    FillRgb(x + ST_CELL_W - 2, y + 1, 2, ST_CELL_H - 2, c);
}

static void StorageDrawGrid(const ViewState *s)
{
    const struct StorageState *st = &s->sto;
    Rgb cursorColour = st->v.autoAction ? sRedPlate : sEmerald;

    FillRgb(ST_GRID_X - 2, ST_GRID_Y - 2, ST_GRID_W + 4, ST_GRID_H + 4, sPlateInk);
    StorageDrawWall();
    /* The cells' lines, the wallpaper darkened under them. */
    for (int c = 1; c < IN_BOX_COLUMNS; ++c)
        ShadeRect(ST_GRID_X + c * ST_CELL_W, ST_GRID_Y, 1, ST_GRID_H);
    for (int r = 1; r < IN_BOX_ROWS; ++r)
        ShadeRect(ST_GRID_X, ST_GRID_Y + r * ST_CELL_H, ST_GRID_W, 1);
    for (int i = 0; i < IN_BOX_COUNT; ++i)
    {
        int x, y;

        StorageCellXY(i, &x, &y);
        if (s->pressed == HIT_ST_CELL + i)
            ShadeRect(x + 1, y + 1, ST_CELL_W - 1, ST_CELL_H - 1);
        if (st->box[i].iconSpecies != SPECIES_NONE && !StorageSlotHidden(s, HIT_ST_CELL + i))
            StorageMonAt(s, &st->box[i], x + ST_CELL_W / 2, y + ST_CELL_H / 2);
        if (StorageCursorOn(s, CTR_STORAGE_AREA_BOX, i))
            StorageCellFrame(x, y, cursorColour);
        AddHit(x, y, ST_CELL_W, ST_CELL_H, HIT_ST_CELL + i);
    }
}

static void StorageDrawParty(const ViewState *s)
{
    const struct StorageState *st = &s->sto;

    for (int i = 0; i < PARTY_SIZE; ++i)
    {
        const StorageSlot *slot = &st->party[i];
        int y = ST_GRID_Y + i * ST_SLOT_PITCH, oy;
        bool8 cursor = StorageCursorOn(s, CTR_STORAGE_AREA_PARTY, i);
        Rgb colour = cursor || s->pressed == HIT_ST_PARTY + i ? sEmerald
                   : slot->iconSpecies == SPECIES_NONE ? sGroupOff : slot->fainted ? sRedPlate : sBlue;

        oy = Plate(ST_PARTY_X, y, ST_PARTY_W, ST_SLOT_H, colour, StoragePlateState(s, HIT_ST_PARTY + i));
        if (slot->iconSpecies != SPECIES_NONE && !StorageSlotHidden(s, HIT_ST_PARTY + i))
        {
            StorageMonAt(s, slot, ST_PARTY_X + 15, oy + ST_SLOT_H / 2 - 2);
            if (!slot->egg)
                StyledRight(&sSmall, LevelText(slot->level), ST_PARTY_X + ST_PARTY_W - 4, TextY(oy, ST_SLOT_H, &sSmall),
                            STYLE_WHITE);
        }
        AddHit(ST_PARTY_X, y, ST_PARTY_W, ST_SLOT_PITCH, HIT_ST_PARTY + i);
    }
}

/* Where the game's cursor is, on screen: a slot's middle; FALSE elsewhere. */
static bool8 StorageCursorXY(const ViewState *s, int *cx, int *cy)
{
    const struct CtrStorageView *v = &s->sto.v;

    if (v->cursorArea == CTR_STORAGE_AREA_BOX && v->cursorPos >= 0 && v->cursorPos < IN_BOX_COUNT)
    {
        StorageCellXY(v->cursorPos, cx, cy);
        *cx += ST_CELL_W / 2;
        *cy += ST_CELL_H / 2;
        return TRUE;
    }
    if (v->cursorArea == CTR_STORAGE_AREA_PARTY && v->cursorPos >= 0 && v->cursorPos < PARTY_SIZE)
    {
        *cx = ST_PARTY_X + 15;
        *cy = ST_GRID_Y + v->cursorPos * ST_SLOT_PITCH + ST_SLOT_H / 2 - 2;
        return TRUE;
    }
    if (v->cursorArea == CTR_STORAGE_AREA_TITLE)
    {
        *cx = ST_TITLE_X + ST_TITLE_W / 2;
        *cy = ST_HEAD_Y + ST_HEAD_H / 2;
        return TRUE;
    }
    return FALSE;
}

/* A soft shadow under something held up. */
static void StorageShadow(int cx, int cy)
{
    ShadeRect(cx - 9, cy, 18, 3);
    ShadeRect(cx - 6, cy - 1, 12, 1);
    ShadeRect(cx - 6, cy + 3, 12, 1);
}

/* What is in hand, over the cursor; what is dragged, over the finger; what
 * was dropped, where it was, until the game has moved it. */
static void StorageDrawHeld(const ViewState *s)
{
    const struct StorageState *st = &s->sto;
    int cx, cy;

    if (st->dragFrom != HIT_NONE)
    {
        const StorageSlot *slot = StorageSlotOfHit(s, st->dragFrom);

        if (st->v.option == CTR_STORAGE_MOVE_ITEMS && slot->item)
            DrawItemIcon(slot->item, st->dragX - 12, st->dragY - ST_DRAG_LIFT - 12);
        else
        {
            StorageShadow(st->dragX, st->dragY + 4);
            StorageIconAt(slot->iconSpecies, st->dragX, st->dragY - ST_DRAG_LIFT, FALSE);
        }
        return;
    }
    if (st->dropFrom != HIT_NONE && st->dropIcon)
    {
        int x, y;

        if (st->dropTo >= HIT_ST_CELL && st->dropTo < HIT_ST_PARTY)
        {
            StorageCellXY(st->dropTo - HIT_ST_CELL, &x, &y);
            StorageIconAt(st->dropIcon, x + ST_CELL_W / 2, y + ST_CELL_H / 2, FALSE);
        }
        else if (st->dropTo >= HIT_ST_PARTY && st->dropTo < HIT_ST_PARTY + PARTY_SIZE)
            StorageIconAt(st->dropIcon, ST_PARTY_X + 15, ST_GRID_Y + (st->dropTo - HIT_ST_PARTY) * ST_SLOT_PITCH + 11,
                          FALSE);
        return;
    }
    if (!StorageCursorXY(s, &cx, &cy))
        return;
    if (st->v.holdingMon && st->heldIcon)
    {
        StorageShadow(cx, cy + 8);
        StorageIconAt(st->heldIcon, cx, cy - ST_LIFT, FALSE);
    }
    else if (st->v.heldItem)
        DrawItemIcon(st->v.heldItem, cx - 12, cy - ST_LIFT - 12);
}

static const u8 *StorageMonModeText(u8 option)
{
    switch (option)
    {
    case CTR_STORAGE_WITHDRAW: return gPCText_Withdraw;
    case CTR_STORAGE_DEPOSIT: return gPCText_Store;
    }
    return gPCText_Move;
}

static void StorageDrawDock(const ViewState *s)
{
    const struct StorageState *st = &s->sto;
    bool8 inHand = st->v.holdingMon || st->v.heldItem || st->v.multi;
    bool8 closeLit = StorageCursorOn(s, CTR_STORAGE_AREA_BUTTONS, 1);

    for (int i = 0; i < ST_DOCK_COUNT; ++i)
    {
        int x = StorageDockX(i), oy;
        u8 id = HIT_ST_DOCK + i, state = StoragePlateState(s, id);
        const u8 *label;
        Rgb colour;

        switch (i)
        {
        case ST_DOCK_MONS:
            label = StorageMonModeText(st->v.option);
            colour = st->v.option != CTR_STORAGE_MOVE_ITEMS ? sEmerald : inHand ? sOffGrey : sSlate;
            break;
        case ST_DOCK_ITEMS:
            label = Ascii(CTR_TEXT("ITEMS", "OBJETOS", "OBJETS", "STRUMENTI", "ITENS", "ITEMS", "どうぐ"));
            colour = st->v.option == CTR_STORAGE_MOVE_ITEMS ? sEmerald : inHand ? sOffGrey : sSlate;
            break;
        case ST_DOCK_SUMMARY:
            label = gPCText_Summary;
            colour = st->canSummary ? sBlue : sOffGrey;
            break;
        default:
            label = Ascii(CTR_TEXT("CLOSE", "SALIR", "QUITTER", "ESCI", "SAIR", "ENDE", "やめる"));
            colour = sRedPlate;
            if (closeLit && state == PLATE_STATE_NORMAL)
                state = PLATE_STATE_FOCUS;
            break;
        }
        oy = Plate(x, ST_DOCK_Y, ST_DOCK_W, ST_DOCK_H, colour, state);
        TextIn(label, x, oy, ST_DOCK_W, ST_DOCK_H, &sNormal, 'c', STYLE_WHITE, 4);
        AddHit(x, ST_DOCK_Y, ST_DOCK_W, H - ST_DOCK_Y, id);
    }
}

/* The message over the grid's foot; returns where it starts (the grid's foot without one). */
static int StorageDrawMessage(const u8 *text, bool8 tappable)
{
    int lines, h, y, oy;

    if (!text || *text == EOS)
        return ST_GRID_Y + ST_GRID_H;
    lines = TextLines(text, 0, 0, ST_GRID_W - 16, ST_LINE, 3, &sNormal, STYLE_INK, FALSE);
    if (lines < 1)
        lines = 1;
    h = 12 + lines * ST_LINE;
    y = ST_GRID_Y + ST_GRID_H - h;
    oy = Plate(ST_GRID_X, y, ST_GRID_W, h, sCreamPlate, PLATE_STATE_NORMAL);
    TextLines(text, ST_GRID_X + 8, oy + 5, ST_GRID_W - 16, ST_LINE, 3, &sNormal, STYLE_INK, TRUE);
    if (tappable)
        AddHit(ST_GRID_X, y, ST_GRID_W, h, HIT_ST_MSG);
    return y;
}

/* An entry's plate over the grid: col 0 or 1 of a row whose top is y. */
static void StorageEntry(const ViewState *s, int col, int y, const u8 *text, u8 id, Rgb colour, bool8 cursor)
{
    int x = ST_GRID_X + col * (ST_ENTRY_W + 4), oy;
    bool8 pressed = s->pressed == id;

    oy = Plate(x, y, ST_ENTRY_W, ST_ENTRY_H, pressed ? sEmerald : colour,
               pressed ? PLATE_STATE_PRESSED : cursor ? PLATE_STATE_FOCUS : PLATE_STATE_NORMAL);
    EntryDot(x + 13, oy + ST_ENTRY_H / 2, cursor ? sEmerald : colour);
    TextIn(text, x + 24, oy, ST_ENTRY_W - 28, ST_ENTRY_H, &sNormal, 'l', STYLE_WHITE, 2);
    AddHit(x, y, ST_ENTRY_W, ST_ENTRY_H, id);
}

/* A shape of the markings menu: circle, square, triangle, heart (the game's order). */
static void StorageMarkShape(int which, int cx, int cy, u16 c)
{
    static const u16 shapes[ST_MARKINGS][9] = {
        {0x038, 0x0FE, 0x1FF, 0x1FF, 0x1FF, 0x1FF, 0x1FF, 0x0FE, 0x038},
        {0x1FF, 0x1FF, 0x1FF, 0x1FF, 0x1FF, 0x1FF, 0x1FF, 0x1FF, 0x1FF},
        {0x010, 0x038, 0x038, 0x07C, 0x07C, 0x0FE, 0x0FE, 0x1FF, 0x1FF},
        {0x0C6, 0x1EF, 0x1FF, 0x1FF, 0x1FF, 0x0FE, 0x07C, 0x038, 0x010},
    };

    for (int y = 0; y < 9; ++y)
        for (int x = 0; x < 9; ++x)
            if ((shapes[which][y] >> (8 - x)) & 1)
                Put(cx - 4 + x, cy - 4 + y, c);
}

static void StorageDrawOver(const ViewState *s)
{
    const struct CtrStorageView *v = &s->sto.v;
    int top, y;

    switch (v->state)
    {
    case CTR_STORAGE_VIEW_MESSAGE:
        AddHit(0, 0, W, H, HIT_ST_AWAY);
        StorageDrawMessage(v->msg, TRUE);
        break;
    case CTR_STORAGE_VIEW_MENU:
    {
        int rows = (v->numEntries + 1) / 2;

        AddHit(0, 0, W, H, HIT_ST_AWAY);
        ShadeRect(ST_GRID_X, ST_GRID_Y, ST_GRID_W, ST_GRID_H);
        top = StorageDrawMessage(v->message ? v->msg : NULL, FALSE) - 4 - rows * ST_ENTRY_PITCH;
        if (top < ST_GRID_Y)
            top = ST_GRID_Y;
        for (int i = 0; i < v->numEntries; ++i)
        {
            bool8 cancel = v->entries[i] == gPCText_Cancel;

            StorageEntry(s, i & 1, top + (i / 2) * ST_ENTRY_PITCH, v->entries[i], HIT_ST_ENTRY + i,
                         cancel ? sCancelGrey : sSlate, i == v->entryCursor);
        }
        break;
    }
    case CTR_STORAGE_VIEW_YESNO:
        AddHit(0, 0, W, H, HIT_ST_AWAY);
        ShadeRect(ST_GRID_X, ST_GRID_Y, ST_GRID_W, ST_GRID_H);
        y = StorageDrawMessage(v->msg, FALSE) - 4 - ST_ENTRY_PITCH;
        StorageEntry(s, 0, y, gText_Yes, HIT_ST_YES, sSlate, v->entryCursor == 0);
        StorageEntry(s, 1, y, gText_No, HIT_ST_NO, sCancelGrey, v->entryCursor == 1);
        break;
    case CTR_STORAGE_VIEW_CHOOSE_BOX:
    {
        const struct StorageState *st = &s->sto;
        int x = ST_GRID_X + ST_ARROW_W + 4, w = ST_GRID_W - 2 * (ST_ARROW_W + 4), oy;
        u8 count[8];

        AddHit(0, 0, W, H, HIT_ST_AWAY);
        ShadeRect(ST_GRID_X, ST_GRID_Y, ST_GRID_W, ST_GRID_H);
        y = StorageDrawMessage(v->message ? v->msg : NULL, FALSE) - 4 - ST_ENTRY_PITCH;
        StorageEntry(s, 1, y, gText_Cancel2, HIT_ST_BOX_CANCEL, sCancelGrey, FALSE);
        y -= 36;
        for (int i = 0; i < 2; ++i)
        {
            u8 id = i ? HIT_ST_BOX_NEXT : HIT_ST_BOX_PREV;
            int ax = i ? ST_GRID_X + ST_GRID_W - ST_ARROW_W : ST_GRID_X;

            oy = Plate(ax, y, ST_ARROW_W, 30, s->pressed == id ? sEmerald : sSlate, StoragePlateState(s, id));
            StorageArrow(ax + ST_ARROW_W / 2, oy + 14, i ? 1 : -1, PackRgb(255, 255, 255));
            AddHit(ax, y, ST_ARROW_W, 30, id);
        }
        oy = Plate(x, y, w, 30, sEmerald, StoragePlateState(s, HIT_ST_BOX_PICK));
        TextIn(st->chooseName, x, oy, w - 44, 30, &sNormal, 'l', STYLE_WHITE, 8);
        StringCopy(count, Number(st->chooseCount, 2, STR_CONV_MODE_LEFT_ALIGN));
        StringAppend(count, Ascii("/30"));
        TextIn(count, x + w - 48, oy, 48, 30, &sSmall, 'r', STYLE_WHITE, 8);
        AddHit(x, y, w, 30, HIT_ST_BOX_PICK);
        break;
    }
    case CTR_STORAGE_VIEW_MARKINGS:
    {
        int mw = (ST_GRID_W - 3 * 4) / ST_MARKINGS;

        AddHit(0, 0, W, H, HIT_ST_AWAY);
        ShadeRect(ST_GRID_X, ST_GRID_Y, ST_GRID_W, ST_GRID_H);
        y = StorageDrawMessage(v->message ? v->msg : NULL, FALSE) - 4 - ST_ENTRY_PITCH;
        StorageEntry(s, 0, y, gText_Ok, HIT_ST_MARK + ST_MARKINGS, sSlate, v->markCursor == ST_MARKINGS);
        StorageEntry(s, 1, y, gText_Cancel2, HIT_ST_MARK + ST_MARKINGS + 1, sCancelGrey,
                     v->markCursor == ST_MARKINGS + 1);
        y -= 36;
        for (int i = 0; i < ST_MARKINGS; ++i)
        {
            int x = ST_GRID_X + i * (mw + 4), oy;
            u8 id = HIT_ST_MARK + i;
            bool8 on = (v->markings >> i) & 1;

            oy = Plate(x, y, mw, 30, on ? sEmerald : sCreamPlate,
                       s->pressed == id ? PLATE_STATE_PRESSED : v->markCursor == i ? PLATE_STATE_FOCUS : PLATE_STATE_NORMAL);
            StorageMarkShape(i, x + mw / 2, oy + 14, on ? PackRgb(255, 255, 255) : PackRgb(150, 156, 166));
            AddHit(x, y, mw, 30, id);
        }
        break;
    }
    case CTR_STORAGE_VIEW_ITEM_INFO:
    {
        int oy, h = 80;

        AddHit(0, 0, W, H, HIT_ST_MSG);
        y = ST_GRID_Y + ST_GRID_H - h;
        oy = Plate(ST_GRID_X, y, ST_GRID_W, h, sCreamPlate, PLATE_STATE_NORMAL);
        if (v->infoItem)
        {
            DrawItemIcon(v->infoItem, ST_GRID_X + 8, oy + 4);
            TextIn(GetItemName(v->infoItem), ST_GRID_X + 36, oy + 2, ST_GRID_W - 44, 24, &sNormal, 'l', STYLE_INK, 2);
            TextLines(GetItemDescription(v->infoItem), ST_GRID_X + 8, oy + 30, ST_GRID_W - 16, ST_LINE, 3, &sSmall,
                      STYLE_INK, TRUE);
        }
        break;
    }
    default:
        /* Busy: a message the game has up meanwhile, nothing to tap. */
        if (v->message)
            StorageDrawMessage(v->msg, FALSE);
        break;
    }
}

static void DrawStorage(const ViewState *s)
{
    StorageDrawHeader(s);
    StorageDrawGrid(s);
    StorageDrawParty(s);
    StorageDrawDock(s);
    StorageDrawHeld(s);
    StorageDrawOver(s);
}

/* ------------------------------------------------------------------------ */
/* Taps and drags                                                           */
/* ------------------------------------------------------------------------ */

/* Something in hand: a tap on a slot puts it there. */
static bool8 StorageInHand(const ViewState *s)
{
    return s->sto.v.holdingMon || s->sto.v.heldItem;
}

static void StorageTap(const ViewState *s, u8 id)
{
    const struct CtrStorageView *v = &s->sto.v;

    switch (v->state)
    {
    case CTR_STORAGE_VIEW_MESSAGE:
    case CTR_STORAGE_VIEW_ITEM_INFO:
        CtrStorage_NativeTap(CTR_STORAGE_TAP_ACK, 0, 0);
        return;
    case CTR_STORAGE_VIEW_MENU:
        if (id >= HIT_ST_ENTRY && id < HIT_ST_ENTRY + v->numEntries)
            CtrStorage_NativeTap(CTR_STORAGE_TAP_ENTRY, id - HIT_ST_ENTRY, 0);
        else
            CtrStorage_NativeTap(CTR_STORAGE_TAP_ENTRY, -1, 0);
        return;
    case CTR_STORAGE_VIEW_YESNO:
        /* Away from YES and NO: nothing. B is NO, which on "Continue BOX
         * operations?" closes the PC. */
        if (id == HIT_ST_YES || id == HIT_ST_NO)
            CtrStorage_NativeTap(CTR_STORAGE_TAP_ENTRY, id == HIT_ST_YES ? 0 : 1, 0);
        return;
    case CTR_STORAGE_VIEW_CHOOSE_BOX:
        CtrStorage_NativeTap(CTR_STORAGE_TAP_BOX, id == HIT_ST_BOX_PREV ? -1 : id == HIT_ST_BOX_NEXT ? 1
                             : id == HIT_ST_BOX_PICK ? 0 : 2, -1);
        return;
    case CTR_STORAGE_VIEW_MARKINGS:
        CtrStorage_NativeTap(CTR_STORAGE_TAP_MARK, id >= HIT_ST_MARK && id < HIT_ST_MARK + ST_MARKINGS + 2
                             ? id - HIT_ST_MARK : -1, 0);
        return;
    case CTR_STORAGE_VIEW_LOADING:
        return;
    }
    /* The main view (idle or busy: the game takes it when it waits again). */
    if (StorageSlotHit(id))
    {
        s8 area, pos;

        StorageHitPlace(id, &area, &pos);
        if (StorageInHand(s))
            CtrStorage_NativeTap(CTR_STORAGE_TAP_QUICK, area, pos);
        else if (StorageCursorOn(s, area, pos) && StorageSlotOfHit(s, id)->iconSpecies != SPECIES_NONE)
            CtrStorage_NativeTap(CTR_STORAGE_TAP_OPEN, area, pos);
        else
            CtrStorage_NativeTap(CTR_STORAGE_TAP_SELECT, area, pos);
        return;
    }
    switch (id)
    {
    case HIT_ST_PREV:
    case HIT_ST_NEXT:
        CtrStorage_NativeTap(CTR_STORAGE_TAP_SCROLL, id == HIT_ST_NEXT ? 1 : -1, 0);
        break;
    case HIT_ST_TITLE:
        CtrStorage_NativeTap(CTR_STORAGE_TAP_OPEN, CTR_STORAGE_AREA_TITLE, 0);
        break;
    case HIT_ST_DOCK + ST_DOCK_MONS:
        if (v->option == CTR_STORAGE_MOVE_ITEMS || v->option != CTR_STORAGE_MOVE_MONS)
            CtrStorage_NativeTap(CTR_STORAGE_TAP_MODE, CTR_STORAGE_MOVE_MONS, 0);
        break;
    case HIT_ST_DOCK + ST_DOCK_ITEMS:
        if (v->option != CTR_STORAGE_MOVE_ITEMS)
            CtrStorage_NativeTap(CTR_STORAGE_TAP_MODE, CTR_STORAGE_MOVE_ITEMS, 0);
        break;
    case HIT_ST_DOCK + ST_DOCK_SUMMARY:
        CtrStorage_NativeTap(CTR_STORAGE_TAP_SUMMARY, 0, 0);
        break;
    case HIT_ST_DOCK + ST_DOCK_CLOSE:
        CtrStorage_NativeTap(CTR_STORAGE_TAP_CLOSE, 0, 0);
        break;
    }
}

/* A slot whose contents a drag can take: a Pokémon (in MOVE ITEMS, one with
 * an item), nothing in hand, and the game waiting for input: while it is busy
 * (a box scrolling) the slots on show may not be the ones the drag acts on. */
static bool8 StorageDraggable(const ViewState *s, u8 id)
{
    const StorageSlot *slot;

    if (!StorageSlotHit(id) || s->sto.v.multi || StorageInHand(s) || s->sto.v.state != CTR_STORAGE_VIEW_IDLE)
        return FALSE;
    slot = StorageSlotOfHit(s, id);
    if (slot->iconSpecies == SPECIES_NONE)
        return FALSE;
    if (s->sto.v.option == CTR_STORAGE_MOVE_ITEMS)
        return slot->item != ITEM_NONE && !ItemIsMail(slot->item);
    /* WITHDRAW takes from the box only, DEPOSIT from the party only. */
    if (s->sto.v.option == CTR_STORAGE_WITHDRAW)
        return id < HIT_ST_PARTY;
    if (s->sto.v.option == CTR_STORAGE_DEPOSIT)
        return id >= HIT_ST_PARTY;
    return TRUE;
}

/* The touch as it goes (3ds_bottom_actions.inc): a drag from a slot shows
 * its Pokémon under the finger. */
static void StorageTouchMoved(const ViewState *s, u8 pressed, bool8 active, bool8 dragged, int x, int y)
{
    if (!active)
    {
        sStoDrag.from = HIT_NONE;
        sStoDrag.refused = FALSE;
        return;
    }
    /* Once refused, never for this touch: a box that was scrolling under the
     * finger shows another box by the time the game is ready, and the drag
     * would take what was not there when the finger came down. */
    if (!StorageDraggable(s, pressed))
        sStoDrag.refused = TRUE;
    if (dragged && !sStoDrag.refused)
    {
        sStoDrag.from = pressed;
        sStoDrag.x = x;
        sStoDrag.y = y;
    }
    else
        sStoDrag.from = HIT_NONE;
}

/* A drag let go at (x, y): the game picks up at its start and puts down at
 * its end, each its own quick action; as the options allow. */
static void StorageDrop(const ViewState *s, u8 from, int x, int y)
{
    const struct CtrStorageView *v = &s->sto.v;
    const StorageSlot *slot = StorageSlotOfHit(s, from);
    u8 to = HitTest(x, y);
    s8 fromArea, fromPos, toArea, toPos;
    bool8 shown = TRUE;

    StorageHitPlace(from, &fromArea, &fromPos);
    /* Onto the party's column anywhere, or the box's grid anywhere. */
    if (!StorageSlotHit(to) && x >= ST_PARTY_X - 4 && y >= ST_GRID_Y && y < ST_GRID_Y + PARTY_SIZE * ST_SLOT_PITCH)
        to = HIT_ST_PARTY + (y - ST_GRID_Y) / ST_SLOT_PITCH;
    if (to == from)
        return;
    switch (v->option)
    {
    case CTR_STORAGE_WITHDRAW:
        /* Into the party: WITHDRAW (it goes to the party's end). */
        if (!(to >= HIT_ST_PARTY && to < HIT_ST_PARTY + PARTY_SIZE))
            return;
        CtrStorage_NativeTap(CTR_STORAGE_TAP_QUICK, fromArea, fromPos);
        shown = FALSE;
        break;
    case CTR_STORAGE_DEPOSIT:
        /* Into this box: STORE, and the box chosen is the one on show. */
        if (!(to >= HIT_ST_CELL && to < HIT_ST_PARTY))
            return;
        CtrStorage_NativeTap(CTR_STORAGE_TAP_QUICK, fromArea, fromPos);
        CtrStorage_NativeTap(CTR_STORAGE_TAP_BOX, 0, (s8)v->box);
        shown = FALSE;
        break;
    default:
        if (to == HIT_ST_PREV || to == HIT_ST_NEXT)
        {
            /* Onto an arrow: picked up, and the box turns; it stays in hand. */
            CtrStorage_NativeTap(CTR_STORAGE_TAP_QUICK, fromArea, fromPos);
            CtrStorage_NativeTap(CTR_STORAGE_TAP_SCROLL, to == HIT_ST_NEXT ? 1 : -1, 0);
            return;
        }
        if (!StorageSlotHit(to))
            return;
        StorageHitPlace(to, &toArea, &toPos);
        /* A Pokémon picked up from the party closes the party's gap
         * (Task_HandleMovingMonFromParty): a slot below it is one up by
         * the time it is put down. Items leave no gap. */
        if (v->option == CTR_STORAGE_MOVE_MONS && fromArea == CTR_STORAGE_AREA_PARTY
         && toArea == CTR_STORAGE_AREA_PARTY && toPos > fromPos)
            toPos--;
        CtrStorage_NativeTap(CTR_STORAGE_TAP_QUICK, fromArea, fromPos);
        CtrStorage_NativeTap(CTR_STORAGE_TAP_QUICK, toArea, toPos);
        break;
    }
    if (shown && v->option != CTR_STORAGE_MOVE_ITEMS)
    {
        sStoDrop.from = from;
        sStoDrop.to = to;
        sStoDrop.icon = slot->iconSpecies;
        sStoDrop.personality = slot->personality;
        sStoDrop.frames = 0;
    }
}

/* A touch let go on the boxes (3ds_bottom_actions.inc). */
static void StorageReleased(const ViewState *s, u8 pressed, bool8 dragged, int x, int y)
{
    /* The drag was carrying it until now (StorageTouchMoved). */
    bool8 carried = sStoDrag.from == pressed && !sStoDrag.refused;

    sStoDrag.from = HIT_NONE;
    sStoDrag.refused = FALSE;
    if (dragged)
    {
        if (carried && StorageDraggable(s, pressed))
            StorageDrop(s, pressed, x, y);
        /* With something in hand, a slot let go on takes it, as a tap. */
        else if (StorageInHand(s) && StorageSlotHit(HitTest(x, y)))
            StorageTap(s, HitTest(x, y));
        return;
    }
    if (pressed != HIT_NONE && HitTest(x, y) == pressed)
        StorageTap(s, pressed);
}

/* ------------------------------------------------------------------------ */
/* What changed                                                             */
/* ------------------------------------------------------------------------ */

/* Where the game's cursor shows, with a held thing over it and the dock's SUMMARY that follows it. */
static void StorageCursorRect(const ViewState *s, Rect *r)
{
    const struct CtrStorageView *v = &s->sto.v;
    int x, y;

    switch (v->cursorArea)
    {
    case CTR_STORAGE_AREA_BOX:
        if (v->cursorPos < 0 || v->cursorPos >= IN_BOX_COUNT)
            break;
        StorageCellXY(v->cursorPos, &x, &y);
        RectAdd(r, x - 4, y - ST_LIFT - 22, x + ST_CELL_W + 4, y + ST_CELL_H + 4);
        break;
    case CTR_STORAGE_AREA_PARTY:
        if (v->cursorPos >= 0 && v->cursorPos < PARTY_SIZE)
        {
            y = ST_GRID_Y + v->cursorPos * ST_SLOT_PITCH;
            RectAdd(r, ST_PARTY_X - 18, y - ST_LIFT - 22, ST_PARTY_X + ST_PARTY_W + PLATE_MR,
                    y + ST_SLOT_H + PLATE_MB);
        }
        else
            RectAdd(r, ST_PARTY_X - PLATE_ML, 0, ST_PARTY_X + ST_PARTY_W + PLATE_MR, ST_HEAD_Y + ST_HEAD_H + PLATE_MB);
        break;
    case CTR_STORAGE_AREA_TITLE:
        RectAdd(r, ST_TITLE_X - PLATE_ML, 0, ST_TITLE_X + ST_TITLE_W + PLATE_MR, ST_HEAD_Y + ST_HEAD_H + PLATE_MB + 8);
        break;
    default:
        RectAdd(r, ST_PARTY_X - PLATE_ML, 0, ST_PARTY_X + ST_PARTY_W + PLATE_MR, ST_HEAD_Y + ST_HEAD_H + PLATE_MB);
        RectAdd(r, StorageDockX(ST_DOCK_CLOSE) - PLATE_ML, ST_DOCK_Y - PLATE_MT, W, H);
        break;
    }
    RectAdd(r, StorageDockX(ST_DOCK_SUMMARY) - PLATE_ML, ST_DOCK_Y - PLATE_MT,
            StorageDockX(ST_DOCK_SUMMARY) + ST_DOCK_W + PLATE_MR, H);
}

static void StorageDragRect(const struct StorageState *st, Rect *r)
{
    if (st->dragFrom != HIT_NONE)
        RectAdd(r, st->dragX - 20, st->dragY - ST_DRAG_LIFT - 20, st->dragX + 20, st->dragY + 10);
}

/*
 * A redraw of the parts that changed, when only these did: a plate pressed
 * or let go, the game's cursor moved (with what it holds), a dragged icon
 * moved. Anything else - a slot's contents, a box, what is over the grid -
 * is a whole redraw.
 */
static bool8 StorageDirty(const ViewState *now, const ViewState *shown, Rect *r)
{
    static ViewState probe;
    const struct StorageState *a = &now->sto, *b = &shown->sto;

    if (shown->native != NATIVE_STORAGE || a->v.state == CTR_STORAGE_VIEW_LOADING
     || (a->dragFrom == HIT_NONE) != (b->dragFrom == HIT_NONE))
        return FALSE;
    probe = *now;
    probe.pressed = shown->pressed;
    probe.sto.v.cursorArea = b->v.cursorArea;
    probe.sto.v.cursorPos = b->v.cursorPos;
    probe.sto.v.displaySpecies = b->v.displaySpecies;
    probe.sto.v.displayItem = b->v.displayItem;
    probe.sto.v.displayPersonality = b->v.displayPersonality;
    probe.sto.v.displayMarkings = b->v.displayMarkings;
    probe.sto.canSummary = b->canSummary;
    probe.sto.dragX = b->dragX;
    probe.sto.dragY = b->dragY;
    /* Idle or busy is the same picture; a state with something over the grid is not. */
    if ((a->v.state == CTR_STORAGE_VIEW_IDLE || a->v.state == CTR_STORAGE_VIEW_BUSY)
     && (b->v.state == CTR_STORAGE_VIEW_IDLE || b->v.state == CTR_STORAGE_VIEW_BUSY))
        probe.sto.v.state = b->v.state;
    if (memcmp(&probe, shown, sizeof(probe)) != 0)
        return FALSE;
    RectInit(r);
    if (now->pressed != shown->pressed && !(RectAddHit(r, now->pressed) && RectAddHit(r, shown->pressed)))
        return FALSE;
    if (a->v.cursorArea != b->v.cursorArea || a->v.cursorPos != b->v.cursorPos || a->canSummary != b->canSummary)
    {
        StorageCursorRect(now, r);
        StorageCursorRect(shown, r);
    }
    if (a->dragX != b->dragX || a->dragY != b->dragY)
    {
        StorageDragRect(a, r);
        StorageDragRect(b, r);
    }
    /* Nothing that shows changed (the display's Pokémon, for the top screen): an empty rect. */
    return TRUE;
}
