/* Part of 3ds_bottom_ui.c: what changed between two snapshots, and the part redraw. */

/*
 * The clip a redraw can be limited to, when the new view differs from the
 * shown one only in things that touch one part of the screen: the button lit
 * by a press or the battle cursor, the clock, the Repel's steps, the
 * options' panel (a value, the focus), the options' tabs. FALSE when anything
 * else differs, or the part cannot be told.
 */
/*
 * The contest's boxes (3ds_bottom_contest.inc): the part of a box that
 * changed - its hearts, stars, symbol, track, NEXT TURN or icon, the whole
 * plate for a light or another contestant - and the curtain down to the lower
 * of its two places and its shadow. FALSE with the move choice up, a wipe
 * going on, or anything else of the view changed.
 */
static bool8 ContestDirty(const ViewState *now, const ViewState *shown, Rect *r)
{
    static ViewState probe;
    const ContestAnim *a = &now->ca, *b = &shown->ca;

    if (!now->cb.state || !shown->cb.state || now->co.state || shown->co.state || a->wipe || b->wipe)
        return FALSE;
    probe = *now;
    probe.cb = shown->cb;
    probe.ca = shown->ca;
    probe.pressed = shown->pressed;
    if (memcmp(&probe, shown, sizeof(probe)) != 0)
        return FALSE;
    RectInit(r);
    for (int row = 0; row < CTR_CONTEST_BOXES; ++row)
    {
        const struct CtrContestBox *n = &now->cb.box[row], *o = &shown->cb.box[row];
        int x = CB_X, y = ContestBoxY(row);

        if (n->species != o->species || n->personality != o->personality || n->player != o->player
         || memcmp(n->nick, o->nick, sizeof(n->nick)) != 0 || memcmp(n->trainer, o->trainer, sizeof(n->trainer)) != 0
         || a->lit[row] != b->lit[row])
        {
            int x0, y0, x1, y1;

            ContestBoxBounds(row, &x0, &y0, &x1, &y1);
            RectAdd(r, x0, y0, x1, y1);
            continue;
        }
        if (a->iconFrame[row] != b->iconFrame[row])
            RectAdd(r, x + CB_ICON_X, y + CB_ICON_Y, x + CB_ICON_X + 32, y + CB_ICON_Y + 32);
        /* A popping heart and its sparks reach 7 px past its tile. */
        if (memcmp(n->hearts, o->hearts, sizeof(n->hearts)) != 0 || a->heartAge[row] != b->heartAge[row]
         || a->popFrom[row] != b->popFrom[row])
            RectAdd(r, x + CB_HEARTS_X - 8, y + CB_HEARTS_Y - 8,
                    x + CB_HEARTS_X + CTR_CONTEST_BOX_HEARTS * CB_HEART_STEP + 8, y + CB_HEARTS_Y + 16);
        if (n->stars != o->stars || a->starAge[row] != b->starAge[row])
            RectAdd(r, x + CB_STARS_RIGHT - 8 - 3 * CB_HEART_STEP - 8, y + CB_HEARTS_Y - 8, x + CB_STARS_RIGHT + 8,
                    y + CB_HEARTS_Y + 16);
        if (n->symbol != o->symbol || a->symbolAge[row] != b->symbolAge[row])
            RectAdd(r, x + CB_SYMBOL_X, y + CB_SYMBOL_Y - 2, x + CB_SYMBOL_X + 16, y + CB_SYMBOL_Y + 16);
        if (n->slider != o->slider)
            RectAdd(r, x + CB_TRACK_X0 - 4, y + CB_TRACK_Y - 3, x + CB_TRACK_X1 + 4, y + CB_TRACK_Y + 5);
        if (n->nextTurn != o->nextTurn || a->badgeAge[row] != b->badgeAge[row])
            RectAdd(r, x + 3, y + 2, x + CB_W - 3, y + CB_BADGE_Y + 8);
    }
    if (now->cb.round != shown->cb.round || now->cb.rounds != shown->cb.rounds
     || now->cb.category != shown->cb.category || now->cb.rank != shown->cb.rank)
    {
        RectAdd(r, 0, H - 16, W, H);
        if (a->curtainY > -CONTEST_CURTAIN_H)
            RectAdd(r, 0, 0, W, a->curtainY + CONTEST_CURTAIN_H);
    }
    if (a->curtainY != b->curtainY || a->dropped != b->dropped)
    {
        int bottom = (a->curtainY > b->curtainY ? a->curtainY : b->curtainY) + CONTEST_CURTAIN_H + 2;

        if (bottom > 0)
            RectAdd(r, 0, 0, W, bottom);
    }
    /* Nothing that shows changed (the game's curtain all the way up, say):
     * TRUE with an empty rect, which draws nothing. */
    return TRUE;
}

/* The Safari Zone's panel: the plates whose numbers changed - a step is the
 * steps' plate and, with Pokeblocks out, the feeders' and the areas'. */
static bool8 SafariPanelBoth(const ViewState *now, const ViewState *shown)
{
    return now->screen == SCR_MAP && now->sz.on && shown->sz.on && !now->encView && !shown->encView;
}

static void SafariPlateRect(Rect *r, int x, int y, int w, int h)
{
    int x0, y0, x1, y1;

    PlateBounds(x, y, w, h, &x0, &y0, &x1, &y1);
    RectAdd(r, x0, y0, x1, y1);
}

static void SafariDirty(const SafariView *a, const SafariView *b, Rect *r)
{
    if (a->balls != b->balls)
        SafariPlateRect(r, SZ_L, SZ_TOP_Y, SZ_W, SZ_TOP_H);
    if (a->steps != b->steps)
        SafariPlateRect(r, SZ_R, SZ_TOP_Y, SZ_W, SZ_TOP_H);
    if (a->area != b->area || a->open != b->open || a->feeders != b->feeders
     || memcmp(a->feederArea, b->feederArea, sizeof(a->feederArea)) != 0
     || memcmp(a->feederColour, b->feederColour, sizeof(a->feederColour)) != 0)
        SafariPlateRect(r, SZ_L, SZ_MID_Y, SZ_W, SZ_MID_H);
    if (a->feeders != b->feeders || memcmp(a->feederArea, b->feederArea, sizeof(a->feederArea)) != 0
     || memcmp(a->feederColour, b->feederColour, sizeof(a->feederColour)) != 0
     || memcmp(a->feederSteps, b->feederSteps, sizeof(a->feederSteps)) != 0)
        SafariPlateRect(r, SZ_R, SZ_MID_Y, SZ_W, SZ_MID_H);
    if (a->caught != b->caught || a->thrown != b->thrown)
        SafariPlateRect(r, SZ_L, SZ_LOW_Y, SZ_W, SZ_LOW_H);
}

static bool8 DirtyRect(const ViewState *now, const ViewState *shown, Rect *r)
{
    static ViewState probe;
    bool8 battle = now->mode >= MODE_BATTLE_INFO;
    bool8 iconsOnly = FALSE;

    if (now->mode != shown->mode || now->screen != shown->screen || now->dock != shown->dock)
        return FALSE;
    /* The keyboards: the key, the cursor or the text that changed (3ds_bottom_naming.inc, _chat.inc). */
    if (now->mode == MODE_NAMING)
        return now->chat == shown->chat && (now->chat ? ChatDirty(now, shown, r) : NamingDirty(now, shown, r));
    if (now->mode == MODE_PAD)
        return ContestDirty(now, shown, r);
    if (!battle && !now->dock)
        return FALSE;
    probe = *now;
    probe.pressed = shown->pressed;
    if (battle)
    {
        probe.cursor = shown->cursor;
        probe.blink = shown->blink;
        /* Another ball chosen: its plate alone (both draw one, of one size). */
        if (now->mode == MODE_BATTLE_ACTION && !now->safari && now->quickBall != ITEM_NONE
         && shown->quickBall != ITEM_NONE)
        {
            probe.quickBall = shown->quickBall;
            probe.quickBallCount = shown->quickBallCount;
        }
        if (memcmp(&probe, shown, sizeof(probe)) != 0)
            return FALSE;
        RectInit(r);
        /* A plate pressed or let go, the cursor moved, its ring blinked. */
        if (now->pressed != shown->pressed
         && !((now->pressed == HIT_NONE || RectAddPlate(r, now->pressed))
              && (shown->pressed == HIT_NONE || RectAddPlate(r, shown->pressed))))
            return FALSE;
        if ((now->cursor != shown->cursor || now->blink != shown->blink)
         && !(RectAddPlate(r, BattleCursorHit(now, now->cursor)) && RectAddPlate(r, BattleCursorHit(now, shown->cursor))))
            return FALSE;
        if ((now->quickBall != shown->quickBall || now->quickBallCount != shown->quickBallCount)
         && !RectAddPlate(r, HIT_QUICK_BALL))
            return FALSE;
        return r->x0 < r->x1 && r->y0 < r->y1;
    }

    /* The header's clock and Repel. */
    probe.clockShown = shown->clockShown;
    probe.clockSpeed = shown->clockSpeed;
    probe.clockValid = shown->clockValid;
    probe.clockRate = shown->clockRate;
    probe.clockPhase = shown->clockPhase;
    probe.clockMinute = shown->clockMinute;
    probe.repelSteps = shown->repelSteps;
    probe.focus = shown->focus;
    /* The area's name on the title, crossing into another: off the MAP
     * (whose mark moves with it, MoveMapCursor) and the SAVE file (which
     * shows it in its panel), it is on the title alone. */
    if (now->screen != SCR_MAP && now->screen != SCR_SAVE)
        probe.mapsec = shown->mapsec;
    /* The options' panel, and their tabs. */
    if (now->screen == SCR_OPTION)
    {
        memcpy(probe.options, shown->options, sizeof(probe.options));
        memcpy(probe.rows, shown->rows, sizeof(probe.rows));
        probe.optFocus = shown->optFocus;
        probe.optPage = shown->optPage;
        probe.optSub = shown->optSub;
    }
    if (SafariPanelBoth(now, shown))
        probe.sz = shown->sz;
    /* A native view of the game's screen: its area. */
    if (now->native && now->native == shown->native)
    {
        probe.pv = shown->pv;
        probe.sv = shown->sv;
        probe.bv = shown->bv;
        probe.dx = shown->dx;
        memcpy(probe.party, shown->party, sizeof(probe.party));
    }
    if (memcmp(&probe, shown, sizeof(probe)) != 0)
        return FALSE;
    RectInit(r);
    /* The party menu's icons moving, and nothing else of it: theirs alone.
     * A slot whose icon is not drawn (all but the chosen one over the menu)
     * goes on animating unseen: nothing to draw for it, not a whole redraw. */
    if (now->native == NATIVE_PARTY && memcmp(&now->pv, &shown->pv, offsetof(struct CtrPartyView, iconFrame)) == 0
     && memcmp(now->party, shown->party, sizeof(now->party)) == 0)
    {
        iconsOnly = TRUE;
        for (int i = 0; i < PARTY_SIZE; ++i)
        {
            int x0, y0, x1, y1;

            if (now->pv.iconFrame[i] == shown->pv.iconFrame[i] && now->pv.iconLift[i] == shown->pv.iconLift[i])
                continue;
            if (PartyIconRect(now, i, &x0, &y0, &x1, &y1))
                RectAdd(r, x0, y0, x1, y1);
        }
    }
    /* The summary's mon moving with its animation, and nothing else of it:
     * the picture's part of its plate alone. */
    else if (now->native == NATIVE_SUMMARY
          && memcmp(&now->sv, &shown->sv, offsetof(struct CtrSummaryView, picTiles)) == 0
          && memcmp(&now->pv, &shown->pv, sizeof(now->pv)) == 0 && memcmp(&now->bv, &shown->bv, sizeof(now->bv)) == 0
          && memcmp(&now->dx, &shown->dx, sizeof(now->dx)) == 0
          && memcmp(now->party, shown->party, sizeof(now->party)) == 0)
    {
        if (memcmp(&now->sv, &shown->sv, sizeof(now->sv)) != 0)
            RectAdd(r, AREA_X, SUM_Y, AREA_X + SUM_LEFT_W, SUM_PIC_BOTTOM);
    }
    else if (now->native && (memcmp(&now->pv, &shown->pv, sizeof(now->pv)) != 0
                        || memcmp(&now->sv, &shown->sv, sizeof(now->sv)) != 0
                        || memcmp(&now->bv, &shown->bv, sizeof(now->bv)) != 0
                        || memcmp(&now->dx, &shown->dx, sizeof(now->dx)) != 0
                        || memcmp(now->party, shown->party, sizeof(now->party)) != 0))
        AreaRect(r);
    if (now->clockShown != shown->clockShown || now->clockSpeed != shown->clockSpeed || now->clockValid != shown->clockValid
     || now->clockRate != shown->clockRate || now->clockPhase != shown->clockPhase
     || now->clockMinute != shown->clockMinute)
    {
        int x0, y0, x1, y1;

        ClockRect(&x0, &y0, &x1, &y1);
        RectAdd(r, x0, y0, x1, y1);
    }
    if (now->repelSteps != shown->repelSteps)
    {
        int x0, y0, x1, y1;

        RepelRect(&x0, &y0, &x1, &y1);
        RectAdd(r, x0, y0, x1, y1);
    }
    if (SafariPanelBoth(now, shown))
        SafariDirty(&now->sz, &shown->sz, r);
    if (now->mapsec != shown->mapsec)
    {
        int x0, y0, x1, y1;

        TitleRect(now, &x0, &y0, &x1, &y1);
        RectAdd(r, x0, y0, x1, y1);
    }
    if (now->pressed != shown->pressed && !(RectAddHit(r, now->pressed) && RectAddHit(r, shown->pressed)))
        return FALSE;
    if (now->focus != shown->focus && !(RectAddFocus(r, now, now->focus) && RectAddFocus(r, shown, shown->focus)))
        return FALSE;
    if (now->screen == SCR_OPTION)
    {
        if (now->optPage != shown->optPage || now->optSub != shown->optSub)
            AreaRect(r);
        else if (memcmp(now->options, shown->options, sizeof(now->options)) != 0
              || memcmp(now->rows, shown->rows, sizeof(now->rows)) != 0 || now->optFocus != shown->optFocus)
        {
            int x0, y0, x1, y1;

            OptionsPanelRect(&x0, &y0, &x1, &y1);
            RectAdd(r, x0, y0, x1, y1);
        }
    }
    /* Only hidden icons moved: TRUE with an empty rect, which draws nothing. */
    return (r->x0 < r->x1 && r->y0 < r->y1) || iconsOnly;
}


/* Draws one part of the screen. The canvas outside it keeps what is shown. */
static void RenderPart(const ViewState *s, int x0, int y0, int x1, int y1)
{
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > W) x1 = W;
    if (y1 > H) y1 = H;
    if (x0 >= x1 || y0 >= y1)
        return;
    sClipX0 = x0;
    sClipY0 = y0;
    sClipX1 = x1;
    sClipY1 = y1;
    Render(s);
    sClipX0 = sClipY0 = 0;
    sClipX1 = W;
    sClipY1 = H;
}
