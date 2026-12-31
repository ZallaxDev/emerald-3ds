/* Part of 3ds_bottom_ui.c: the battle menus drawn: actions, moves, targets. */

static void FightBody(const ViewState *s, int wide)
{
    int x = wide ? 6 : 18, w = wide ? 224 : 284;
    u8 state = PlateState(s, HIT_ACTION + 0, s->cursor == 0);
    int oy = DrawBattlePlate(wide ? BTA_FIGHT_WIDE : BTA_FIGHT_FULL, x, ACT_Y, w, ACT_H, sHueFight, state, s->blink,
                             HIT_ACTION + 0);
    Rgb dark = PLATE_DARK(sHueFight), shadow = PLATE_SHADOW(sHueFight);
    const u8 *label = ActionLabel(s->safari, 0);

    /* Rayquaza is in the plate's tint (BuildTint). */
    if (PlateOutsideClip(x, ACT_Y, w, ACT_H))
        return;
    if (s->safari)
    {
        DrawItemIcon(ITEM_SAFARI_BALL, x + w / 2 - 34, oy + ACT_H / 2 - 15);
        DrawSmoothStr(&sNormal, label, x + w / 2 - 4, oy + ACT_H / 2 - 16, 8, sCream, dark, &shadow);
        DrawSmoothStr(&sSmall, Times(s->safariBalls), x + w / 2 + 52, oy + ACT_H / 2 + 4, 4, sWhite, dark, NULL);
        return;
    }
    DrawSmoothStr(&sNormal, label, x + (60 + w - 64) / 2 - SmoothInkWidth(&sNormal, label, 10) / 2,
                  oy + ACT_H / 2 - 21, 10, sCream, dark, &shadow);
}

static void DrawFightPlate(const ViewState *s, bool8 wide)
{
    int x = wide ? 6 : 18, w = wide ? 224 : 284;
    u8 state = PlateState(s, HIT_ACTION + 0, s->cursor == 0);
    u32 stamp = Mix(Mix(Mix(1, wide), s->safari), s->safariBalls);

    DrawCached(CP_FIGHT, state, stamp, x, ACT_Y, wide ? BTA_FIGHT_WIDE : BTA_FIGHT_FULL, w, ACT_H, HIT_ACTION + 0,
               FightBody, s, wide);
}

/* The quick ball plate's name and count, its contents starting at oy. */
static void QuickBallLabels(u16 ball, u16 count, int oy)
{
    int x = 236, w = 78;
    Rgb dark = PLATE_DARK(sHueBall), shadow = PLATE_SHADOW(sHueBall);
    const u8 *name = GetItemName(ball), *times = Times(count);

    DrawSmoothStr(&sSmall, name, x + w / 2 - SmoothInkWidth(&sSmall, name, 4) / 2, oy + 6, 4, sWhite, dark, NULL);
    DrawSmoothStr(&sNormal, times, x + w / 2 - SmoothInkWidth(&sNormal, times, 4) / 2, oy + ACT_H - 16, 4,
                  sCream, dark, &shadow);
}

static void QuickBallBody(const ViewState *s, int unused)
{
    int x = 236, w = 78;

    (void)unused;
    u8 state = PlateState(s, HIT_QUICK_BALL, s->cursor == 4);
    int oy = DrawBattlePlate(BTA_BALL, x, ACT_Y, w, ACT_H, sHueBall, state, s->blink, HIT_QUICK_BALL);

    if (PlateOutsideClip(x, ACT_Y, w, ACT_H))
        return;
    DrawItemIconShadow(s->quickBall, x + 27, oy + ACT_H / 2 - 11);
    DrawItemIcon(s->quickBall, x + 26, oy + ACT_H / 2 - 13);
    QuickBallLabels(s->quickBall, s->quickBallCount, oy);
    /* The cycle arrows: translucent, the plate shows through. */
    for (int row = 0; row < 13; ++row)
    {
        int halfWidth = (row < 6 ? row : 12 - row) + 1;

        ShadeRect(x + 7 + 4 - halfWidth, oy + ACT_H / 2 - 6 + row, halfWidth + 1, 1);
        ShadeRect(x + w - 8 - 4, oy + ACT_H / 2 - 6 + row, halfWidth + 1, 1);
    }
}

static void DrawQuickBall(const ViewState *s)
{
    u8 state = PlateState(s, HIT_QUICK_BALL, s->cursor == 4);
    u32 stamp = Mix(Mix(2, s->quickBall), s->quickBallCount);

    DrawCached(CP_BALL, state, stamp, 236, ACT_Y, BTA_BALL, 78, ACT_H, HIT_QUICK_BALL, QuickBallBody, s, 0);
    AddHit(236, ACT_Y, 16, ACT_H, HIT_QUICK_BALL_PREV);
    AddHit(298, ACT_Y, 16, ACT_H, HIT_QUICK_BALL_NEXT);
}

static void ActionRowBody(const ViewState *s, int k)
{
    static const s16 rowX[3] = {6, 110, 214};
    const Rgb hues[3] = {sHueBag, sHueMon, sHueRun};
    int x = rowX[k], idx = k + 1;
    u8 state = PlateState(s, HIT_ACTION + idx, s->cursor == idx);
    int oy = DrawBattlePlate(BTA_BOTTOM, x, ROW_Y, ROW_W, ROW_H, hues[k], state, s->blink, HIT_ACTION + idx);
    const u8 *label = ActionLabel(s->safari, idx);

    if (PlateOutsideClip(x, ROW_Y, ROW_W, ROW_H))
        return;
    if (k == 1 && !s->safari)
        for (int b = 0; b < PARTY_SIZE; ++b)
            DrawBta(BTA_PARTY_OK + s->partyBalls[b], x + ROW_W - 82 + b * 14, oy + 18, hues[k], hues[k]);
    else if (s->safari)
        DrawBta(k == 0 ? BTA_ICON_BLOCK : k == 1 ? BTA_ICON_NEAR : BTA_ICON_RUN, x, oy, hues[k], hues[k]);
    else
        DrawBta(k == 0 ? BTA_ICON_BAG : BTA_ICON_RUN, x, oy, hues[k], hues[k]);
    DrawSmoothStr(&sNormal, label, x + 9, oy + ROW_H - 28, 6, PLATE_DARK(hues[k]), sCream, NULL);
}

static const u8 *StageText(int stage)
{
    static u8 text[8];

    u8 *end = text;

    if (stage > 0)
        end = CtrChars_Plus(end);
    else
        *end++ = CHAR_HYPHEN;
    StringCopy(end, Number(stage > 0 ? stage : -stage, 1, STR_CONV_MODE_LEFT_ALIGN));
    return text;
}

static int StageWidth(const Font *font, int stage)
{
    return StrWidth(font, StageText(stage));
}

/*
 * STAT CHANGES: a battler's name and each stat that is not at its start, on
 * a shaded line: raised in red, lowered in blue, as the summary's nature
 * colours. Too long for the screen, it goes narrow, then loses the name,
 * then the last stats.
 */
static void DrawStageLine(const StageLine *line, int y)
{
    static const char *const labels[STAGE_STATS] = {
        CTR_TEXT("ATK", "ATQ", "ATQ", "ATT", "AT.", "ANG", "こうげき"),
        CTR_TEXT("DEF", "DEF", "DÉF", "DIF", "DEF.", "VER", "ぼうぎょ"),
        CTR_TEXT("SP.ATK", "AT.ESP", "ATQ SP", "ATT.SP", "AT.ESP.", "SP.ANG", "とくこう"),
        CTR_TEXT("SP.DEF", "DEF.ESP", "DÉF SP", "DIF.SP", "DEF.ESP.", "SP.VER", "とくぼう"),
        CTR_TEXT("SPEED", "VEL", "VIT", "VEL", "VELOC.", "INIT", "すばやさ"),
        CTR_TEXT("ACC", "PREC", "PRÉC", "PREC", "PREC.", "GEN", "めいちゅう"),
        CTR_TEXT("EVA", "EVAS", "ESQ", "ELUS", "EVAS.", "FLU", "かいひ"),
    };
    const u16 white = PackRgb(255, 255, 255), dark = PackRgb(40, 40, 48);
    const Font *font = &sSmall;
    int width = 0, x;
    bool8 name = TRUE;

    if (!line->shown)
        return;
    /* 0: whole, 1: narrow, 2: narrow and nameless. */
    for (int fit = 0; fit < 3; ++fit)
    {
        font = fit ? &sSmallNarrow : &sSmall;
        if (fit == 2)
            name = FALSE;
        width = name ? StrWidth(font, line->nick) + 8 : 0;
        for (int i = 0; i < STAGE_STATS; ++i)
            if (line->stage[i])
                width += StrWidth(font, Ascii(labels[i])) + 2 + StageWidth(font, line->stage[i]) + 7;
        width -= 7;
        if (width <= 304)
            break;
    }
    if (width > 304)
        width = 304;
    x = 160 - width / 2;
    ShadeRect(x - 5, y, width + 10, 13);
    ShadeRect(x - 4, y, width + 8, 13);
    if (name)
        x = DrawStr(font, line->nick, x, y, white, dark) + 8;
    for (int i = 0; i < STAGE_STATS; ++i)
    {
        const u8 *label = Ascii(labels[i]);
        int stage = line->stage[i];

        if (!stage)
            continue;
        if (x + StrWidth(font, label) + 2 + StageWidth(font, stage) > 160 + 153)
            break;
        x = DrawStr(font, label, x, y, white, dark) + 2;
        x = DrawStr(font, StageText(stage), x, y, stage > 0 ? PackRgb(255, 144, 120) : PackRgb(136, 200, 255), dark) + 7;
    }
}

/* The foes' over the plates, the chooser's between the two rows. The menus
 * made ahead (WarmView) have none. */
static void DrawStages(const ViewState *s)
{
    bool8 two = s->stages[STAGE_FOE_RIGHT].shown;

    DrawStageLine(&s->stages[STAGE_FOE_LEFT], two ? 0 : 7);
    DrawStageLine(&s->stages[STAGE_FOE_RIGHT], 14);
    /* The weather's line has the place above it (DrawTurns). */
    DrawStageLine(&s->stages[STAGE_OWN], s->turns.sky ? 123 : 117);
}

#define TURNS_W 304   /* a line's room */

/* The turns left, or the layers of SPIKES: yellow, and red on the last turn. */
static int DrawTurnCount(const Font *font, const u8 *text, bool8 last, int x, int y)
{
    return DrawStr(font, text, x, y, last ? PackRgb(255, 144, 120) : PackRgb(255, 224, 96), PackRgb(40, 40, 48));
}

/* A side's line: whose it is, then each effect with its count. Too long for
 * the screen it goes narrow; what still does not fit is left out. */
static void DrawSideTurns(const ViewState *s, int side, int y)
{
    static const u16 moves[SIDE_EFFECTS] = {MOVE_REFLECT, MOVE_LIGHT_SCREEN, MOVE_SAFEGUARD, MOVE_SPIKES, MOVE_MIST};
    const u16 white = PackRgb(255, 255, 255), dark = PackRgb(40, 40, 48);
    const u8 *who = Ascii(side == B_SIDE_PLAYER ? CTR_TEXT("YOU", "TÚ", "VOUS", "TU", "VOCÊ", "DU", "じぶん")
                                                : CTR_TEXT("FOE", "RIVAL", "ENNEMI", "NEMICO", "INIMIGO", "GEGNER", "あいて"));
    const u8 *counts = s->turns.side[side];
    const Font *font = &sSmall;
    int width = 0, shown = 0, x;

    for (int fit = 0; fit < 2; ++fit)
    {
        font = fit ? &sSmallNarrow : &sSmall;
        width = StrWidth(font, who);
        for (shown = 0; shown < SIDE_EFFECTS; ++shown)
        {
            u8 n = counts[shown];
            int w = n ? 8 + StrWidth(font, gMoveNames[moves[shown]]) + 3
                          + StrWidth(font, shown == SIDE_SPIKES ? Times(n) : Number(n, 1, STR_CONV_MODE_LEFT_ALIGN)) : 0;

            if (width + w > TURNS_W)
                break;
            width += w;
        }
        if (shown == SIDE_EFFECTS)
            break;
    }
    x = 160 - width / 2;
    ShadeRect(x - 5, y, width + 10, 13);
    ShadeRect(x - 4, y, width + 8, 13);
    x = DrawStr(font, who, x, y, side == B_SIDE_PLAYER ? PackRgb(136, 200, 255) : PackRgb(255, 144, 120), dark);
    for (int i = 0; i < shown; ++i)
    {
        u8 n = counts[i];

        if (!n)
            continue;
        x = DrawStr(font, gMoveNames[moves[i]], x + 8, y, white, dark) + 3;
        x = DrawTurnCount(font, i == SIDE_SPIKES ? Times(n) : Number(n, 1, STR_CONV_MODE_LEFT_ALIGN),
                          i != SIDE_SPIKES && n == 1, x, y);
    }
}

/* WEATHER, TURNS: the weather between the two rows of plates, above the
 * chooser's stats; each side's effects under the plates. */
static void DrawTurns(const ViewState *s)
{
    static const char *const skies[] = {
        "",
        CTR_TEXT("RAIN", "LLUVIA", "PLUIE", "PIOGGIA", "CHUVA", "REGEN", "あめ"),
        CTR_TEXT("SANDSTORM", "TORM. ARENA", "TEMP. SABLE", "TEMP. SABBIA", "TEMPESTADE DE AREIA", "SANDSTURM", "すなあらし"),
        CTR_TEXT("STRONG SUN", "SOL INTENSO", "SOLEIL INTENSE", "SOLE INTENSO", "SOL FORTE", "STARKE SONNE", "ひざしが つよい"),
        CTR_TEXT("HAIL", "GRANIZO", "GRÊLE", "GRANDINE", "GRANIZO", "HAGEL", "あられ"),
    };
    const TurnsView *t = &s->turns;
    bool8 used[2] = {FALSE, FALSE};

    for (int side = 0; side < 2; ++side)
        for (int i = 0; i < SIDE_EFFECTS; ++i)
            used[side] |= t->side[side][i] != 0;
    if (t->sky != SKY_NONE)
    {
        const u8 *name = Ascii(skies[t->sky]), *count = Number(t->skyTurns, 1, STR_CONV_MODE_LEFT_ALIGN);
        int width = StrWidth(&sSmall, name) + (t->skyTurns ? 4 + StrWidth(&sSmall, count) : 0);
        int x = 160 - width / 2, y = s->stages[STAGE_OWN].shown ? 108 : 117;

        ShadeRect(x - 5, y, width + 10, 13);
        ShadeRect(x - 4, y, width + 8, 13);
        x = DrawStr(&sSmall, name, x, y, PackRgb(255, 255, 255), PackRgb(40, 40, 48));
        if (t->skyTurns)
            DrawTurnCount(&sSmall, count, t->skyTurns == 1, x + 4, y);
    }
    if (used[B_SIDE_OPPONENT])
        DrawSideTurns(s, B_SIDE_OPPONENT, used[B_SIDE_PLAYER] ? 213 : 220);
    if (used[B_SIDE_PLAYER])
        DrawSideTurns(s, B_SIDE_PLAYER, used[B_SIDE_OPPONENT] ? 227 : 220);
}

static void DrawBattleActions(const ViewState *s)
{
    static const s16 rowX[3] = {6, 110, 214};
    bool8 ball = !s->safari && s->quickBall != ITEM_NONE;

    DrawFightPlate(s, ball);
    if (ball)
        DrawQuickBall(s);
    for (int k = 0; k < 3; ++k)
    {
        int idx = k + 1;
        u32 stamp = Mix(Mix(3 + k, s->safari), 0);

        if (k == 1)
            for (int b = 0; b < PARTY_SIZE; ++b)
                stamp = Mix(stamp, s->partyBalls[b]);
        DrawCached(CP_BAG + k, PlateState(s, HIT_ACTION + idx, s->cursor == idx), stamp, rowX[k], ROW_Y, BTA_BOTTOM,
                   ROW_W, ROW_H, HIT_ACTION + idx, ActionRowBody, s, k);
    }
    DrawStages(s);
    DrawTurns(s);
}

/* The PP's colour as the game warns: at 0 red, then orange to a quarter,
 * yellow to half. */
static void PpColours(u8 pp, u8 maxPp, u16 *fg, u16 *shadow)
{
    if (pp == 0)
        *fg = TXT_RED, *shadow = TXT_LRED;
    else if (pp <= maxPp / 4)
        *fg = PackRgb(224, 112, 32), *shadow = PackRgb(248, 200, 152);
    else if (pp <= maxPp / 2)
        *fg = PackRgb(200, 160, 16), *shadow = PackRgb(248, 232, 152);
    else
        *fg = TXT_DARK, *shadow = TXT_LIGHT;
}

#define MOVE_W 150

/* The move and target plates, two by two, and CANCEL under them: taller, and
 * nearer the screen's edges, with MOVE EFFECT's room at their foot. */
static int MovePlate(const ViewState *s) { return s->effectRoom ? BTA_MOVE_TALL : BTA_MOVE; }
static int MoveH(const ViewState *s) { return s->effectRoom ? 80 + BTA_TALL_GROW : 80; }
static int MoveX(int i) { return i & 1 ? 164 : 6; }
static int MoveY(const ViewState *s, int i) { return s->effectRoom ? (i & 2 ? 103 : 10) : (i & 2 ? 106 : 20); }
static int CancelY(const ViewState *s) { return s->effectRoom ? 196 : 192; }

/* MOVE EFFECT: how a move does, in the words the games have used for it since
 * the seventh generation: green for super effective, red for not very, grey
 * for no effect. A band across the plate's foot, as the name's is across its
 * top: the plate's own light and corners in the band's colour, from `part` 0
 * its whole width, 1 its left half and 2 its right one (two foes, `brief`
 * words). Drawn over the kept picture, which knows no foe. */
#define EFFECT_BAND_Y 66   /* from the plate's top */

static void DrawEffectBand(const ViewState *s, u8 effect, int x, int y, u8 state, int part)
{
    static const char *const texts[] = {
        CTR_TEXT("NO EFFECT", "NO AFECTA", "SANS EFFET", "NESSUN EFFETTO", "NÃO AFETA", "WIRKUNGSLOS", "こうかなし"),
        CTR_TEXT("NOT VERY EFFECTIVE", "POCO EFICAZ", "PEU EFFICACE", "POCO EFFICACE", "POUCO EFETIVO", "WENIG EFFEKTIV", "いまひとつ"),
        CTR_TEXT("EFFECTIVE", "EFICAZ", "EFFICACE", "EFFICACE", "EFETIVO", "EFFEKTIV", "こうかあり"),
        CTR_TEXT("SUPER EFFECTIVE", "MUY EFICAZ", "SUPER EFFICACE", "SUPEREFFICACE", "SUPER EFETIVO", "SEHR EFFEKTIV", "ばつぐん"),
    };
    static const char *const briefs[] = {
        CTR_TEXT("NO EFFECT", "NO AFECTA", "SANS EFFET", "NESSUN EFF.", "NÃO AFETA", "WIRKUNGSL.", "こうかなし"),
        CTR_TEXT("NOT VERY EFF.", "POCO EFICAZ", "PEU EFFICACE", "POCO EFFIC.", "POUCO EFETIVO", "WENIG EFF.", "いまひとつ"),
        CTR_TEXT("EFFECTIVE", "EFICAZ", "EFFICACE", "EFFICACE", "EFETIVO", "EFFEKTIV", "こうかあり"),
        CTR_TEXT("SUPER EFF.", "MUY EFICAZ", "SUPER EFFIC.", "SUPEREFFIC.", "SUPER EFETIVO", "SEHR EFF.", "ばつぐん"),
    };
    static const Rgb colours[] = {{104, 104, 120}, {224, 80, 72}, {136, 148, 168}, {56, 176, 96}};
    int x0 = part == 2 ? MOVE_W / 2 : 0, x1 = part == 1 ? MOVE_W / 2 : MOVE_W, k, top;
    const u8 *text;
    Rgb colour, dark, shadow;
    u16 line;

    if (effect == EFF_NONE || effect > EFF_QUAD)
        return;
    k = effect == EFF_IMMUNE ? 0 : effect < EFF_ONE ? 1 : effect == EFF_ONE ? 2 : 3;
    text = Ascii(part ? briefs[k] : texts[k]);
    colour = colours[k];
    dark = PLATE_DARK(colour);
    shadow = PLATE_SHADOW(colour);
    line = PackRgb(72, 72, 80);
    top = EFFECT_BAND_Y + (state == BTA_PRESSED ? BTA_SINK : 0);
    for (int i = x0; i < x1; ++i)
    {
        int sx = x + i + sOX;

        if (sx < sClipX0 || sx >= sClipX1)
            continue;
        for (int j = top; j < MoveH(s) + BTA_SINK; ++j)
        {
            int sy = y + j, light;
            u16 *dst;
            Rgb under;

            if (sy < sClipY0 || sy >= sClipY1 || BtaAlpha(MovePlate(s) + state, i, j) != 255)
                continue;
            dst = sDst + sx * H + (H - 1 - sy);
            if (j == top || (part == 2 && i == x0))
            {
                *dst = line;
                continue;
            }
            under = RgbOf(*dst);
            light = under.r > under.g ? under.r : under.g;
            if (under.b > light)
                light = under.b;
            *dst = PackRgb(Div255(colour.r * light), Div255(colour.g * light), Div255(colour.b * light));
        }
    }
    DrawSmoothStr(&sSmall, text, x + (x0 + x1) / 2 - SmoothInkWidth(&sSmall, text, 4) / 2, y + top + 4, 4, sWhite, dark,
                  &shadow);
}

/* With two foes there is one for each, at the left and at the right as they stand. */
static void DrawMoveEffects(const ViewState *s, int i, int x, int y)
{
    u8 state = PlateState(s, HIT_MOVE + i, s->cursor == i);

    DrawEffectBand(s, s->moveEffect[i][0], x, y, state, s->twoFoes ? 1 : 0);
    if (s->twoFoes)
        DrawEffectBand(s, s->moveEffect[i][1], x, y, state, 2);
}

static void MoveBody(const ViewState *s, int i)
{
    int x = MoveX(i), y = MoveY(s, i), oy, row1, row2;
    u16 move = s->moves4.moves[i], fg, sh;
    const struct BattleMove *data = &gBattleMoves[move];
    Rgb colour, dark, shadow;
    u8 text[20];

    if (move == MOVE_NONE)
    {
        DrawBattlePlate(MovePlate(s), x, y, MOVE_W, MoveH(s), sHueEmpty, BTA_NORMAL, 0, HIT_NONE);
        return;
    }
    colour = data->type < NUMBER_OF_MON_TYPES ? sTypeColour[data->type] : sHueEmpty;
    dark = PLATE_DARK(colour);
    shadow = PLATE_SHADOW(colour);
    oy = DrawBattlePlate(MovePlate(s), x, y, MOVE_W, MoveH(s), colour, PlateState(s, HIT_MOVE + i, s->cursor == i),
                         s->blink, HIT_MOVE + i);
    if (PlateOutsideClip(x, y, MOVE_W, MoveH(s)))
        return;
    row1 = oy + (s->effectRoom ? 30 : 33);
    row2 = oy + (s->effectRoom ? 47 : 56);
    DrawSmoothStr(&sNormal, gMoveNames[move], x + 10, oy + 5, 4, sWhite, dark, &shadow);
    DrawTypeIcon(data->type, x + 11, row1);
    DrawCategoryIcon(move, x + 46, row1);
    StringCopy(text, gText_MoveInterfacePP);
    StringAppend(text, Number(s->moves4.currentPp[i], 2, STR_CONV_MODE_RIGHT_ALIGN));
    StringAppend(text, gText_Slash);
    StringAppend(text, Number(s->moves4.maxPp[i], 2, STR_CONV_MODE_RIGHT_ALIGN));
    PpColours(s->moves4.currentPp[i], s->moves4.maxPp[i], &fg, &sh);
    DrawStrRight(&sNormal, text, x + MOVE_W - 12, row1 - 1, fg, sh);
    {
        int tx = DrawStr(&sSmall, Ascii(CTR_TEXT("POW ", "POT. ", "PUISS. ", "POT. ", "POD. ", "STÄ. ", "いりょく ")), x + 12, row2, TXT_DARK, TXT_LIGHT);

        DrawStr(&sSmall, data->power > 1 ? Number(data->power, 3, STR_CONV_MODE_LEFT_ALIGN) : Ascii("---"), tx,
                row2, TXT_DARK, TXT_LIGHT);
        StringCopy(text, Ascii(CTR_TEXT("ACC ", "PREC. ", "PRÉC. ", "PREC. ", "PREC. ", "GEN. ", "めいちゅう ")));
        StringAppend(text, data->accuracy ? Number(data->accuracy, 3, STR_CONV_MODE_LEFT_ALIGN) : Ascii("---"));
        DrawStrRight(&sSmall, text, x + MOVE_W - 12, row2, TXT_DARK, TXT_LIGHT);
    }
}

static void DrawMovePlate(const ViewState *s, int i)
{
    int x = MoveX(i), y = MoveY(s, i);
    int pid = (s->isDouble && GetBattlerPosition(s->battler) == B_POSITION_PLAYER_RIGHT ? CP_MOVE_RIGHT0 : CP_MOVE0) + i;
    u16 move = s->moves4.moves[i];
    /* The category icon follows ENHANCEMENTS' PHYS/SPEC SPLIT. */
    u32 stamp = Mix(Mix(Mix(Mix(Mix(4, move), s->moves4.currentPp[i]), s->moves4.maxPp[i]), i),
                    MoveSplitEnabled() | s->effectRoom << 1);

    if (move == MOVE_NONE)
        MoveBody(s, i);
    else
        DrawCached(pid, PlateState(s, HIT_MOVE + i, s->cursor == i), stamp, x, y, MovePlate(s), MOVE_W, MoveH(s),
                   HIT_MOVE + i, MoveBody, s, i);
    DrawMoveEffects(s, i, x, y);
}

static void CancelBody(const ViewState *s, int unused)
{
    int oy = DrawBattlePlate(BTA_CANCEL, 84, CancelY(s), 152, 26, sHueCancel,
                             PlateState(s, HIT_CANCEL, s->cursor == MAX_MON_MOVES), s->blink, HIT_CANCEL);

    (void)unused;
    DrawSmoothStr(&sNormal, gText_Cancel2, 160 - SmoothInkWidth(&sNormal, gText_Cancel2, 4) / 2, oy + 5, 4, sWhite,
                  PLATE_DARK(sHueCancel), NULL);
}

static void DrawBattleMoves(const ViewState *s)
{
    for (int i = 0; i < MAX_MON_MOVES; ++i)
        DrawMovePlate(s, i);
    DrawCached(CP_CANCEL, PlateState(s, HIT_CANCEL, s->cursor == MAX_MON_MOVES), 5 + s->effectRoom, 84, CancelY(s), BTA_CANCEL, 152, 26,
               HIT_CANCEL, CancelBody, s, 0);
}

/*
 * The target choice: the battlers where the moves were, opponents above in
 * red, the player's side below in blue, each with its party icon, name,
 * level and HP (the figures for the player's side only, as its health boxes
 * have them). One the move cannot reach is grey through and through and
 * takes no tap; an empty place has no plate at all.
 */
static void TargetBody(const ViewState *s, int i)
{
    const TargetView *t = &s->targets[i];
    int x = MoveX(i), y = MoveY(s, i), oy, tx;
    Rgb colour = !t->live ? sHueEmpty : i < 2 ? sHueFight : sHueRun;
    Rgb dark = PLATE_DARK(colour), shadow = PLATE_SHADOW(colour);
    u16 dim = PackRgb(dark.r, dark.g, dark.b), faint = PackRgb(200, 200, 204);
    u8 text[16];

    oy = DrawBattlePlate(MovePlate(s), x, y, MOVE_W, MoveH(s), colour,
                         t->live ? PlateState(s, HIT_TARGET + i, s->cursor == i) : BTA_NORMAL, s->blink,
                         t->live ? HIT_TARGET + i : HIT_NONE);
    if (!t->species || PlateOutsideClip(x, y, MOVE_W, MoveH(s)))
        return;
    {
        const u8 *tiles = MonIcon(t->iconSpecies, t->deoxys);
        u8 pal = gMonIconPaletteIndices[t->iconSpecies];

        u16 grey[16];

        if (tiles && pal < 3)
        {
            if (!t->live)
                GreyPal(sRes.monIconPal[pal].c, grey);
            DrawSpriteCentred(tiles, 4, 4, 2 * (x + 26), 2 * (oy + 46), t->live ? sRes.monIconPal[pal].c : grey);
        }
    }
    DrawSmoothStr(&sNormal, t->nick, x + MOVE_W / 2 - SmoothInkWidth(&sNormal, t->nick, 4) / 2, oy + 5, 4, sWhite,
                  dark, &shadow);
    StringCopy(CtrChars_Lv(text), Number(t->level, 3, STR_CONV_MODE_LEFT_ALIGN));
    tx = DrawStr(&sSmall, text, x + 50, oy + 32, t->live ? TXT_DARK : dim, t->live ? TXT_LIGHT : faint);
    if (t->gender != MON_GENDERLESS && t->species != SPECIES_NIDORAN_F && t->species != SPECIES_NIDORAN_M)
    {
        text[0] = t->gender == MON_FEMALE ? CHAR_FEMALE : CHAR_MALE;
        text[1] = EOS;
        if (!t->live)
            DrawStr(&sSmall, text, tx + 4, oy + 32, dim, faint);
        else
            DrawStr(&sSmall, text, tx + 4, oy + 32, t->gender == MON_FEMALE ? TXT_RED : TXT_BLUE,
                    t->gender == MON_FEMALE ? TXT_LRED : TXT_LBLUE);
    }
    /* The health box's bar: green over half, yellow over a fifth, then red. */
    {
        int bx = x + 50, by = oy + 48, bw = 90, fill = t->maxHp ? (t->hp * (bw - 2) + t->maxHp - 1) / t->maxHp : 0;
        u16 bar = !t->live ? PackRgb(176, 176, 180) : t->hp * 2 > t->maxHp ? PackRgb(88, 208, 128)
                : t->hp * 5 > t->maxHp ? PackRgb(248, 224, 0) : PackRgb(248, 88, 40);

        FillRect(bx, by, bw, 6, dim);
        FillRect(bx + 1, by + 1, bw - 2, 4, t->live ? PackRgb(80, 104, 88) : PackRgb(120, 120, 126));
        FillRect(bx + 1, by + 1, fill, 4, bar);
    }
    if (GetBattlerSide(GetBattlerAtPosition(sTargetPlatePos[i])) == B_SIDE_PLAYER)
    {
        StringCopy(text, Number(t->hp, 3, STR_CONV_MODE_LEFT_ALIGN));
        StringAppend(text, gText_Slash);
        StringAppend(text, Number(t->maxHp, 3, STR_CONV_MODE_LEFT_ALIGN));
        DrawStrRight(&sSmall, text, x + MOVE_W - 10, oy + 56, t->live ? TXT_DARK : dim, t->live ? TXT_LIGHT : faint);
    }
}

static void DrawBattleTarget(const ViewState *s)
{
    for (int i = 0; i < MAX_BATTLERS_COUNT; ++i)
    {
        const TargetView *t = &s->targets[i];
        u32 stamp = Mix(Mix(Mix(Mix(Mix(7, i), t->iconSpecies | (t->deoxys << 16)), t->species),
                            t->hp | (t->maxHp << 16)), t->level | (t->gender << 8) | (t->live << 16) | (s->effectRoom << 17));

        if (!t->species)
            continue;
        for (int k = 0; k < POKEMON_NAME_LENGTH + 1; ++k)
            stamp = Mix(stamp, t->nick[k]);
        DrawCached(CP_TARGET0 + i, t->live ? PlateState(s, HIT_TARGET + i, s->cursor == i) : BTA_NORMAL, stamp,
                   MoveX(i), MoveY(s, i), MovePlate(s), MOVE_W, MoveH(s), t->live ? HIT_TARGET + i : HIT_NONE,
                   TargetBody, s, i);
        /* Under the bar, where a foe's plate has no figures; the nickname has the top. */
        DrawEffectBand(s, t->effect, MoveX(i), MoveY(s, i),
                       t->live ? PlateState(s, HIT_TARGET + i, s->cursor == i) : BTA_NORMAL, 0);
    }
    DrawCached(CP_CANCEL, PlateState(s, HIT_CANCEL, FALSE), 5 + s->effectRoom, 84, CancelY(s), BTA_CANCEL, 152, 26, HIT_CANCEL, CancelBody,
               s, 0);
}
