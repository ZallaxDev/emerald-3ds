/* Part of 3ds_bottom_ui.c: the sections' and screens' plates made ahead in idle frames. */

/*
 * Plates made ahead. The first time a section or one of the game's screens
 * is drawn, each of its plates is worked out pixel by pixel: 50-100 ms in one
 * frame in Azahar for the party menu, the bag, the summary or the card, more
 * on an Old 3DS. While the field is idle and a frame has time left, the
 * sections the dock can open are walked with nothing to draw into, so only
 * their missing plate pictures are made (sPlateWarm, WarmPlate): one at a
 * time within what the frame leaves, only into room free now - a plate made
 * already is never given up for it. The game's own screens are walked as
 * they were last shown (sWarmSeen); the party menu also before it ever has
 * been, from the party itself. Labels are left to the redraw.
 * A battle's party menu, summary and bag are drawn with their dock locked
 * and the header without Y, RUN or the Repel: plates of their own, made ahead
 * in a battle's idle frames once its menus are (WarmBattleMenus), from the
 * battle's screens as last shown, the party menu from the party.
 * Two screens outside the field and the battles are walked too: the main
 * menu's buttons in the intro's and the title screen's frames (WarmMainMenu),
 * and the contest's board and move choice while either is up (WarmContest).
 * A walk is also what asks the SD card's worker for a plate it keeps
 * (WarmPlate): a plate no walk asks for is only had from the card if the
 * read at boot reached it.
 */
#define PLATE_WARM_MS 4.0f
static ViewState sWarmSeen[NATIVE_BLANK], sWarmSeenBattle[NATIVE_BLANK];
static bool8 sWarmSeenOk[NATIVE_BLANK], sWarmSeenBattleOk[NATIVE_BLANK];
enum { WARM_POKEMON, WARM_BAG, WARM_SUMMARY, WARM_DEX, WARM_CARD, WARM_SAVE, WARM_OPTION, WARM_NUZLOCKE, WARM_SHOP,
       WARM_NAMING, WARM_CHAT, WARM_COUNT };
static bool8 sWarmScreenDone[WARM_COUNT], sWarmBattleDone[WARM_COUNT];
/* Walks in a row of a screen that overran their slice and made nothing (WarmScreens). */
#define WARM_FRUITLESS_MAX 8
static u8 sWarmFruitless[WARM_COUNT];
static u8 sWarmNext;
/* The shop's BUY screen is walked a foot at a time, as the keyboards are a view at a time. */
#define WARM_SHOP_VIEWS 6
static u8 sWarmShopAt;
static u32 sWarmEvicted = 0xFFFFFFFF;

/* The shop's BUY screen from no shop open: its plates are the same in every
 * one (most of them the bag's too) but for the scroll bar's thumb. Each of
 * its feet, every button of it once plain, with the cursor and held. */
static void WarmShopView(ViewState *v)
{
    static const struct { u8 state; s8 answer; u8 pressed; } views[WARM_SHOP_VIEWS] = {
        {CTR_SHOP_VIEW_LIST, 0, HIT_NONE},
        {CTR_SHOP_VIEW_QUANTITY, 0, HIT_BAG_COUNT},
        {CTR_SHOP_VIEW_YESNO, 0, HIT_NO},
        {CTR_SHOP_VIEW_MESSAGE, 0, HIT_NONE},
        {CTR_SHOP_VIEW_QUANTITY, 0, HIT_OK},
        {CTR_SHOP_VIEW_YESNO, 1, HIT_YES},
    };
    struct CtrShopView *shop = &v->shop;

    v->mode = MODE_SHOP;
    v->native = NATIVE_SHOP;
    v->focus = FOCUS_NONE;
    v->screen = SCR_BAG;
    v->dock = v->dockLocked = TRUE;
    v->registered = ITEM_NONE;
    v->run = 0;
    v->pressed = views[sWarmShopAt].pressed;
    memset(shop, 0, sizeof(*shop));
    shop->state = views[sWarmShopAt].state;
    shop->answer = views[sWarmShopAt].answer;
    shop->numRows = shop->total = CTR_BAG_ROWS;
    shop->count = shop->max = 1;
    /* Every text ended (EOS): zero is the game's space. */
    shop->money[0] = shop->text[0] = shop->msg[0] = EOS;
    for (int i = 0; i < CTR_BAG_ROWS; ++i)
        shop->names[i][0] = shop->prices[i][0] = EOS;
}

/* What the screen `which` would show, opened now (in a battle, from its
 * menu); FALSE for none to walk. */
static bool8 WarmScreenView(u8 which, ViewState *v, bool8 battle)
{
    static const u8 screens[WARM_COUNT] = {SCR_POKEMON, SCR_BAG, SCR_POKEMON, SCR_POKEDEX, SCR_CARD, SCR_SAVE,
                                           SCR_OPTION, SCR_NUZLOCKE, SCR_BAG};
    static const u8 natives[WARM_COUNT] = {NATIVE_PARTY, NATIVE_BAG, NATIVE_SUMMARY, NATIVE_DEX};
    u8 screen, keep = sScreen;

    /* The naming screen's keyboard and the chat's, from nothing seen yet. */
    if (which >= WARM_NAMING)
    {
        if (battle)
            return FALSE;
        WarmKeyboardView(v, which == WARM_CHAT);
        return TRUE;
    }
    screen = screens[which];
    if (battle)
    {
        u8 native;

        if (which > WARM_SUMMARY || sClassicMenus || !(EnabledScreens() & (1 << screen)))
            return FALSE;
        native = natives[which];
        if (sWarmSeenBattleOk[native])
        {
            *v = sWarmSeenBattle[native];
            v->pressed = HIT_NONE;
            v->focus = FOCUS_NONE;
            return TRUE;
        }
        if (native != NATIVE_PARTY)
            return FALSE;
        /* As Snapshot has a battle's party menu: in its section, only its
         * own button on the dock. */
        sScreen = screen;
        Snapshot(v, MODE_FIELD, HIT_NONE);
        sScreen = keep;
        v->focus = FOCUS_NONE;
        v->screen = screen;
        v->dock = v->dockLocked = TRUE;
        v->registered = ITEM_NONE;
        v->run = 0;
        v->mode = MODE_PARTY_MENU;
        v->native = NATIVE_PARTY;
        v->bagView = BAG_VIEW_SECTION;
        SnapshotPartyFull(v);
        memset(&v->pv, 0, sizeof(v->pv));
        v->pv.state = CTR_PARTY_VIEW_LIST;
        v->pv.moving = v->pv.chosen = -1;
        memset(v->pv.desc, CTR_PARTY_DESC_NONE, sizeof(v->pv.desc));
        return TRUE;
    }

    if (which == WARM_SHOP)
    {
        if (sClassicMenus)
            return FALSE;
        /* In the shop the dock's screens are off: from what is shown there. */
        if (sShown.native == NATIVE_SHOP)
            *v = sShown;
        else
            Snapshot(v, MODE_FIELD, HIT_NONE);
        WarmShopView(v);
        return TRUE;
    }
    if (!(EnabledScreens() & (1 << screen)) || screen == sScreen)
        return FALSE;
    if (which <= WARM_DEX)
    {
        u8 native = natives[which];

        if (sClassicMenus)
            return FALSE;
        if (sWarmSeenOk[native])
        {
            *v = sWarmSeen[native];
            v->pressed = HIT_NONE;
            v->focus = FOCUS_NONE;
            return TRUE;
        }
        if (native != NATIVE_PARTY)
            return FALSE;
    }
    if (which == WARM_CARD && sClassicMenus)
        return FALSE;
    sScreen = screen;
    Snapshot(v, MODE_FIELD, HIT_NONE);
    sScreen = keep;
    v->focus = FOCUS_NONE;
    if (which == WARM_POKEMON)
    {
        /* The party menu as it opens: its list, the cursor on the first. */
        v->mode = MODE_PARTY_MENU;
        v->native = NATIVE_PARTY;
        v->bagView = BAG_VIEW_SECTION;
        SnapshotPartyFull(v);
        memset(&v->pv, 0, sizeof(v->pv));
        v->pv.state = CTR_PARTY_VIEW_LIST;
        v->pv.moving = v->pv.chosen = -1;
        memset(v->pv.desc, CTR_PARTY_DESC_NONE, sizeof(v->pv.desc));
    }
    return v->dock;
}

/* What a walk may take this frame: what the last frame's work left, as for
 * the battle menus, up to PLATE_WARM_MS (a plate that costs more waits for a
 * frame with room); 0 when too little is left. */
static float WarmSlice(void)
{
    const CtrTiming *timing = CtrPlatform_GetTiming();
    float slice = WARM_FRAME_MS - (timing->workMs - timing->bottomMs) - WARM_MARGIN_MS;

    if (slice > PLATE_WARM_MS)
        slice = PLATE_WARM_MS;
    return slice < WARM_MIN_MS ? 0.0f : slice;
}

/* Plates given up since the last walk: every walk is worth making again. */
static bool8 sWarmMenuDone, sWarmContestDone;

static void WarmCheckEvicted(void)
{
    if (sPlatesEvicted == sWarmEvicted)
        return;
    sWarmEvicted = sPlatesEvicted;
    memset(sWarmScreenDone, 0, sizeof(sWarmScreenDone));
    memset(sWarmBattleDone, 0, sizeof(sWarmBattleDone));
    sWarmMenuDone = sWarmContestDone = FALSE;
    WarmKeyboardRestart();
    sWarmShopAt = 0;
}

/*
 * One view walked with nothing to draw into: `draw` with an empty clip, so
 * only its missing plates are made (WarmPlate), for up to `slice`, and the
 * canvas' state is put back as it was. TRUE when nothing it has that fits the
 * cache is missing any more. `what` and `id` name it in the log.
 */
static bool8 WarmWalk(void (*draw)(const ViewState *), const ViewState *v, float slice, const char *what, unsigned id)
{
    int ox = sOX, hits = sHitCount, clip[4] = {sClipX0, sClipY0, sClipX1, sClipY1};
    bool8 refine = sRefineLabels, worked = sRedrawLabelWorked, bad = sCompBad, icons = sIconBudget;
    u32 misses = sLabelMisses;

    ResolveFonts();
    sOX = 0;
    sClipX0 = sClipY0 = sClipX1 = sClipY1 = 0;
    sBuildBudget = 0;
    sIconBudget = FALSE;
    sPlateWarm = TRUE;
    sPlateWarmStart = CtrPlatform_Ticks();
    sPlateWarmMs = slice;
    sPlateWarmShort = sPlateWarmFull = FALSE;
    sPlateWarmBuilt = 0;
    sPlateJobSeen = FALSE;
    draw(v);
    sPlateWarm = FALSE;
    /* A plate begun for a view that no longer has it goes. */
    if (sPlateJob.active && !sPlateJobSeen)
        PlateJobDrop();
    if (sPlateWarmBuilt)
        CtrLog_Write(CTR_LOG_VIDEO, "bottom screen: %u plates made ahead for %s %u%s", sPlateWarmBuilt, what, id,
                     sPlateWarmFull ? " (cache full)" : "");
    sBuildBudget = 0xFF;
    sIconBudget = icons;
    sRefineLabels = refine;
    sRedrawLabelWorked = worked;
    sCompBad = bad;
    sLabelMisses = misses;
    sOX = ox;
    sHitCount = hits;
    sClipX0 = clip[0];
    sClipY0 = clip[1];
    sClipX1 = clip[2];
    sClipY1 = clip[3];
    return !sPlateWarmShort;
}

/* A screen of the walk drawn as its redraw would draw it. */
static void WarmScreenDraw(const ViewState *v)
{
    if (v->mode == MODE_NAMING)
    {
        if (v->chat)
            DrawGameChat(v);
        else
            DrawGameNaming(v);
        return;
    }
    if (v->native)
        DrawGameView(v);
    else if (v->screen == SCR_CARD)
        DrawTrainerCard(v);
    else if (v->screen == SCR_SAVE)
        DrawSave(v);
    else if (v->screen == SCR_OPTION)
        DrawOptions(v);
    else if (v->screen == SCR_NUZLOCKE)
        DrawNuzlocke(v);
    DrawHeader(v);
    DrawDock(v);
}

/* One idle frame's walk, the field's or a battle's: the next screen not done
 * yet, then the next. */
static void WarmScreens(bool8 battle, u8 first, u8 last)
{
    bool8 *done = battle ? sWarmBattleDone : sWarmScreenDone;
    static ViewState v;
    float slice;

    WarmCheckEvicted();
    if ((slice = WarmSlice()) == 0.0f)
        return;
    for (int tries = 0; tries < WARM_COUNT; ++tries)
    {
        u8 which = sWarmNext;
        bool8 ready;
        int jobRow;
        uint64_t start;

        sWarmNext = (sWarmNext + 1) % WARM_COUNT;
        if (done[which] || which < first || which > last)
            continue;
        if (!WarmScreenView(which, &v, battle))
        {
            done[which] = TRUE;
            continue;
        }
        jobRow = sPlateJob.active ? sPlateJob.row : -1;
        start = CtrPlatform_Ticks();
        ready = WarmWalk(WarmScreenDraw, &v, slice, "screen", v.screen);
        /* A walk that overran its slice and moved no plate on would run again
         * every idle frame for nothing (its plate's rows start only within the
         * slice): after a few, its screen is left to be made when shown. */
        if (!ready && !sPlateWarmBuilt && (sPlateJob.active ? sPlateJob.row : -1) == jobRow
            && CtrPlatform_TickMs(CtrPlatform_Ticks() - start) > slice)
        {
            if (++sWarmFruitless[which] >= WARM_FRUITLESS_MAX)
            {
                CtrLog_Write(CTR_LOG_VIDEO, "bottom screen: walk of screen %u given up (%.2f ms, slice %.2f ms)",
                             which, CtrPlatform_TickMs(CtrPlatform_Ticks() - start), slice);
                if (sPlateJob.active)
                    PlateJobDrop();
                sWarmFruitless[which] = 0;
                done[which] = TRUE;
                break;
            }
        }
        else
            sWarmFruitless[which] = 0;
        /* A plate still being made keeps the walk on its screen. */
        if (sPlateJob.active)
            sWarmNext = which;
        /* Nothing missing that fits the cache: this screen is ready. */
        if (ready)
            done[which] = TRUE;
        /* The keyboards are walked a view at a time: ready with the last (WarmKeyboardView). */
        if (ready && v.mode == MODE_NAMING && WarmKeyboardAdvance(v.chat))
            done[which] = FALSE;
        /* The shop's likewise, a foot at a time (WarmShopView). */
        if (ready && which == WARM_SHOP)
        {
            sWarmShopAt = (sWarmShopAt + 1) % WARM_SHOP_VIEWS;
            done[which] = sWarmShopAt == 0;
        }
        break;
    }
}

/*
 * The main menu's buttons (main_menu.c, HandleMainMenuInput: the game's menu
 * as buttons, 3ds_bottom_fieldmenu.inc) made ahead in the frames of the intro
 * and the title screen, so the menu does not make them in the frame it comes
 * up in - nor wait for the SD card's copies, which only a walk asks for. Its
 * entries are counted as Task_MainMenuCheckSaveFile counts them, from the save
 * status read at boot: NEW GAME and OPTION, CONTINUE with a saved game, and
 * MYSTERY GIFT once it is on. What they say is not needed: labels are left to
 * the redraw. A view per entry with the cursor on it, then one on CANCEL, so
 * each plate is made lit and not.
 */
static u8 sWarmMenuCount, sWarmMenuView;

static u8 MainMenuCountAhead(void)
{
    if (gSaveFileStatus != SAVE_STATUS_OK && gSaveFileStatus != SAVE_STATUS_ERROR)
        return 2;
    return gSaveBlock1Ptr && IsMysteryGiftEnabled() ? 4 : 3;
}

static void WarmMenuDraw(const ViewState *v)
{
    DrawFieldMenu(v);
}

static void WarmMainMenu(void)
{
    static ViewState v;
    u8 count = MainMenuCountAhead();
    float slice;

    WarmCheckEvicted();
    /* The save read since (the intro starts before it is): that menu's walk instead. */
    if (count != sWarmMenuCount)
    {
        sWarmMenuCount = count;
        sWarmMenuView = 0;
        sWarmMenuDone = FALSE;
    }
    if (sWarmMenuDone || (slice = WarmSlice()) == 0.0f)
        return;
    memset(&v, 0, sizeof(v));
    v.mode = MODE_OFF;
    v.fm.count = count;
    /* No text: each entry ended at once. Zero is the game's space, not its
     * end (EOS is 0xFF): left zeroed, every label ran on through memory,
     * 300-580 ms a frame in the intro on an Old 3DS. */
    for (int i = 0; i < CTR_FM_MAX; ++i)
        v.fm.text[i][0] = EOS;
    v.fm.cursor = sWarmMenuView < count ? sWarmMenuView : 0;
    v.fmCancel = sWarmMenuView >= count;
    if (WarmWalk(WarmMenuDraw, &v, slice, "main menu view", sWarmMenuView) && ++sWarmMenuView > count)
    {
        sWarmMenuView = 0;
        sWarmMenuDone = TRUE;
    }
}

/*
 * The contest's plates made ahead while it runs: the board's boxes and the
 * move choice are the same plates whatever the contest, so the screen not on
 * show is made while the other one is up - every box in either colour, lit and
 * not (the player's row changes after each appeal), each move plate however it
 * may be drawn, and the choice's head, effect and buttons.
 */
static void WarmContestPlates(const ViewState *v)
{
    static const u8 states[] = {PLATE_STATE_NORMAL, PLATE_STATE_FOCUS, PLATE_STATE_PRESSED};

    (void)v;
    for (int row = 0; row < CTR_CONTEST_BOXES; ++row)
        for (int k = 0; k < 4; ++k)
            ContestBoxPlate(row, k >> 1, k & 1);
    for (int i = 0; i < CTR_CONTEST_MOVES; ++i)
        for (u32 k = 0; k < ARRAY_COUNT(states); ++k)
            ContestMovePlate(i, states[k]);
    ContestChoicePlate(CONTEST_PLATE_HEAD, PLATE_STATE_NORMAL);
    ContestChoicePlate(CONTEST_PLATE_DESC, PLATE_STATE_NORMAL);
    for (int k = 0; k < 2; ++k)
    {
        ContestChoicePlate(CONTEST_PLATE_CANCEL, k ? PLATE_STATE_PRESSED : PLATE_STATE_NORMAL);
        ContestChoicePlate(CONTEST_PLATE_OK, k ? PLATE_STATE_PRESSED : PLATE_STATE_NORMAL);
    }
}

static void WarmContest(void)
{
    float slice;

    WarmCheckEvicted();
    if (sWarmContestDone || (slice = WarmSlice()) == 0.0f)
        return;
    if (WarmWalk(WarmContestPlates, &sShown, slice, "contest", 0))
        sWarmContestDone = TRUE;
}
