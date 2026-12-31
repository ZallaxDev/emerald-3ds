/* Part of 3ds_bottom_ui.c: the boxes' Pokémon on the top screen (included after 3ds_bottom_storage.inc). */

/*
 * While the boxes are drawn natively below, the top screen shows the Pokémon
 * the game's display is about - the one under the cursor, or in hand - with
 * the room the GBA's left panel never had: its front picture at twice its
 * size, its name, level and gender, its types and markings, what it holds,
 * its ability and nature, its stats (the nature's in red and blue, as the
 * summary) and its moves. With no Pokémon there, the box's name and how
 * full it is. A panel over the whole top screen (3ds_top_panel.h), drawn
 * with the bottom screen's writers, as the Rental Pokémon's is
 * (3ds_bottom_factory_top.inc); drawn again only when what it shows changes.
 * The Pokémon is read (CtrStorage_DisplayMon: a boxed one's stats worked out)
 * only when the game's display changes. A summary opened from the boxes keeps
 * the panel up, on the Pokémon it is on.
 */

#define STOP_RIGHT_X FTOP_RIGHT_X
#define STOP_RIGHT_W FTOP_RIGHT_W
#define STOP_STATS_W 112
#define STOP_MOVES_X (STOP_RIGHT_X + STOP_STATS_W + 4)
#define STOP_MOVES_W (STOP_RIGHT_W - STOP_STATS_W - 4)
#define STOP_LOW_Y 100
#define STOP_LOW_H 134

static u16 *sStoTopBack;
enum { STOP_NONE, STOP_SHOWN };
static u8 sStoTopKind;
static u16 sStoTopWait;

/* Everything the panel shows, to draw it again only on a change. */
static struct StoTopSig
{
    u8 mon, isEgg, shiny, gender, level, nature, markings, sprite;
    u8 option, boxCount, types[2];
    u16 species, pic, item, ability, hp;
    u16 stats[NUM_STATS];
    u16 moves[MAX_MON_MOVES];
    u8 pp[MAX_MON_MOVES];
    u8 nick[POKEMON_NAME_LENGTH + 2];
    u8 boxName[BOX_NAME_LENGTH + 1];
    u32 personality;
} sStoTopShown, sStoTopMon;

/* What made the Pokémon last read: the game's display and the cursor. */
static struct
{
    u16 species, item;
    u32 personality;
    u8 markings, holding, area, box;
    s8 pos;
} sStoTopKey;
static bool8 sStoTopKeyValid;

static void StorageTopLeave(void)
{
    free(sStoTopBack);
    sStoTopBack = NULL;
    sStoTopKind = STOP_NONE;
    sStoTopKeyValid = FALSE;
    sStoTopMon.mon = FALSE;
    sStoPicSpecies = SPECIES_NONE;
}

/* The Pokémon of personality `pid` in the box on show or the party, the ones
 * a summary opened from the boxes goes through. */
static bool8 StorageTopFind(u32 pid, struct Pokemon *mon)
{
    u8 box = StorageGetCurrentBox();

    for (int i = 0; i < IN_BOX_COUNT; ++i)
        if (GetBoxMonDataAt(box, i, MON_DATA_PERSONALITY) == pid && GetBoxMonDataAt(box, i, MON_DATA_SPECIES))
        {
            BoxMonAtToMon(box, i, mon);
            return TRUE;
        }
    for (int i = 0; i < PARTY_SIZE; ++i)
        if (GetMonData(&gPlayerParty[i], MON_DATA_PERSONALITY) == pid && GetMonData(&gPlayerParty[i], MON_DATA_SPECIES))
        {
            *mon = gPlayerParty[i];
            return TRUE;
        }
    return FALSE;
}

/* The Pokémon of the game's display or, `pid` given, that one. */
static void StorageTopRead(const u32 *pid)
{
    static struct Pokemon mon;
    struct StoTopSig *m = &sStoTopMon;

    memset(m, 0, sizeof(*m));
    if (!(pid ? StorageTopFind(*pid, &mon) : CtrStorage_DisplayMon(&mon)) || GetMonData(&mon, MON_DATA_SANITY_IS_BAD_EGG))
        return;
    m->mon = TRUE;
    m->species = GetMonData(&mon, MON_DATA_SPECIES);
    m->isEgg = GetMonData(&mon, MON_DATA_IS_EGG);
    m->personality = GetMonData(&mon, MON_DATA_PERSONALITY);
    m->shiny = !m->isEgg && IsMonShiny(&mon);
    m->pic = m->isEgg ? SPECIES_EGG : FacPicSpecies(m->species, m->personality);
    GetMonData(&mon, MON_DATA_NICKNAME, m->nick);
    StringGet_Nickname(m->nick);
    m->markings = GetMonData(&mon, MON_DATA_MARKINGS);
    if (m->isEgg)
        return;
    m->level = GetMonData(&mon, MON_DATA_LEVEL);
    m->gender = GetMonGender(&mon);
    m->item = GetMonData(&mon, MON_DATA_HELD_ITEM);
    m->nature = GetNature(&mon);
    m->ability = GetAbilityBySpecies(m->species, GetMonData(&mon, MON_DATA_ABILITY_NUM));
    m->types[0] = gSpeciesInfo[m->species].types[0];
    m->types[1] = gSpeciesInfo[m->species].types[1];
    m->hp = GetMonData(&mon, MON_DATA_HP);
    /* The summary's order: HP, ATTACK, DEFENSE, SP. ATK, SP. DEF, SPEED. */
    m->stats[0] = GetMonData(&mon, MON_DATA_MAX_HP);
    m->stats[1] = GetMonData(&mon, MON_DATA_ATK);
    m->stats[2] = GetMonData(&mon, MON_DATA_DEF);
    m->stats[3] = GetMonData(&mon, MON_DATA_SPATK);
    m->stats[4] = GetMonData(&mon, MON_DATA_SPDEF);
    m->stats[5] = GetMonData(&mon, MON_DATA_SPEED);
    for (int i = 0; i < MAX_MON_MOVES; ++i)
    {
        m->moves[i] = GetMonData(&mon, MON_DATA_MOVE1 + i);
        m->pp[i] = GetMonData(&mon, MON_DATA_PP1 + i);
    }
}

/* A stat label's style: the nature's raised one red, its lowered one blue (SummaryStatStyle). */
static u8 StorageTopStatStyle(const struct StoTopSig *m, int i)
{
    static const s8 column[NUM_STATS] = {-1, 0, 1, 3, 4, 2};
    s8 effect;

    if (column[i] < 0)
        return STYLE_GRAY;
    effect = gNatureStatTable[m->nature][column[i]];
    return effect > 0 ? STYLE_RED : effect < 0 ? STYLE_BLUE : STYLE_GRAY;
}

static void DrawStorageTop(const struct StoTopSig *m, int slot)
{
    int oy, x;
    u8 label[24];

    FacTopPaint(sDst);
    /* The title bar: the name, level and gender; or the box's name and count. */
    oy = Plate(FTOP_LEFT_X, FTOP_BAR_Y, FTOP_W - 2 * FTOP_LEFT_X, FTOP_BAR_H, sEmerald, PLATE_STATE_NORMAL);
    if (m->mon)
    {
        TextIn(m->nick, FTOP_LEFT_X + 8, oy, 220, 20, &sNormal, 'l', STYLE_WHITE, 0);
        if (!m->isEgg)
        {
            x = FTOP_W - FTOP_LEFT_X - 10;
            if (m->gender == MON_MALE || m->gender == MON_FEMALE)
            {
                GenderSign(x - 8, TextY(oy, 20, &sSmall), m->gender);
                x -= 14;
            }
            StyledRight(&sSmall, LevelText(m->level), x, TextY(oy, 20, &sSmall), STYLE_WHITE);
        }
    }
    else
    {
        TextIn(m->boxName, FTOP_LEFT_X + 8, oy, 220, 20, &sNormal, 'l', STYLE_WHITE, 0);
        StringCopy(label, Number(m->boxCount, 2, STR_CONV_MODE_LEFT_ALIGN));
        StringAppend(label, Ascii("/30"));
        StyledRight(&sSmall, label, FTOP_W - FTOP_LEFT_X - 10, TextY(oy, 20, &sSmall), STYLE_WHITE);
    }
    /* The picture, twice its size, on the ball and its ground. */
    oy = Plate(FTOP_LEFT_X, 36, FTOP_LEFT_W, 148, sCreamPlate, PLATE_STATE_NORMAL);
    FacTopRing(FTOP_LEFT_X + FTOP_LEFT_W / 2, oy + 72, 64, 10, PackRgb(234, 222, 206));
    FacTopEllipse(FTOP_LEFT_X + FTOP_LEFT_W / 2, oy + 128, 52, 8, PackRgb(214, 200, 184));
    if (slot >= 0)
        DrawSprite2x(sFronts[slot].tiles, 8, 8, FTOP_LEFT_X + FTOP_LEFT_W / 2 - 64, oy + 6, sFronts[slot].pal.c);
    /* Its types and markings. */
    oy = Plate(FTOP_LEFT_X, FTOP_TEAM_Y, FTOP_LEFT_W, FTOP_TEAM_H, sCreamPlate, PLATE_STATE_NORMAL);
    if (m->mon && !m->isEgg)
    {
        DrawTypeIcon(m->types[0], FTOP_LEFT_X + 10, oy + 4);
        if (m->types[1] != m->types[0])
            DrawTypeIcon(m->types[1], FTOP_LEFT_X + 46, oy + 4);
    }
    for (int i = 0; i < ST_MARKINGS && m->mon; ++i)
        StorageMarkShape(i, FTOP_LEFT_X + 18 + i * 18, oy + 30,
                         (m->markings >> i) & 1 ? PackRgb(56, 56, 64) : PackRgb(214, 200, 184));
    if (!m->mon)
    {
        /* No Pokémon there: the option the boxes are in. */
        oy = Plate(STOP_RIGHT_X, 36, STOP_RIGHT_W, 44, sCreamPlate, PLATE_STATE_NORMAL);
        TextIn(m->option == CTR_STORAGE_MOVE_ITEMS ? gText_MoveItems : StorageMonModeText(m->option), STOP_RIGHT_X + 10,
               oy, STOP_RIGHT_W - 20, 40, &sNormal, 'l', STYLE_INK, 0);
        return;
    }
    if (m->isEgg)
        return;
    /* What it holds, its ability, its nature. */
    oy = Plate(STOP_RIGHT_X, 36, STOP_RIGHT_W, 58, sCreamPlate, PLATE_STATE_NORMAL);
    FacTopRow(Ascii(CTR_TEXT("ITEM", "OBJETO", "OBJET", "STRUMENTO", "ITEM", "ITEM", "もちもの")),
              m->item ? GetItemName(m->item)
                      : Ascii(CTR_TEXT("NONE", "NINGUNO", "AUCUN", "NESSUNO", "NENHUM", "KEINE", "なし")),
              oy + 4);
    FacTopRow(Ascii(CTR_TEXT("ABILITY", "HABILIDAD", "TALENT", "ABILITÀ", "HABILIDADE", "FÄHIGKEIT", "とくせい")),
              gAbilityNames[m->ability], oy + 20);
    FacTopRow(Ascii(CTR_TEXT("NATURE", "NATURALEZA", "NATURE", "NATURA", "NATUREZA", "WESEN", "せいかく")),
              gNatureNamePointers[m->nature], oy + 36);
    /* Its stats, each with a bar (to 255, the highest a stat of the GBA games reaches often). */
    oy = Plate(STOP_RIGHT_X, STOP_LOW_Y, STOP_STATS_W, STOP_LOW_H, sCreamPlate, PLATE_STATE_NORMAL);
    for (int i = 0; i < NUM_STATS; ++i)
    {
        int ry = oy + 4 + i * 21, bar = m->stats[i] * (STOP_STATS_W - 16) / 255;
        const u8 *name = SummaryStatName(i);

        if (bar > STOP_STATS_W - 16)
            bar = STOP_STATS_W - 16;
        StyledStr(FitFont(&sSmall, name, 62), name, STOP_RIGHT_X + 8, ry, StorageTopStatStyle(m, i));
        StyledRight(&sSmall, i == 0 ? HpText(m->hp, m->stats[0]) : Number(m->stats[i], 3, STR_CONV_MODE_LEFT_ALIGN),
                    STOP_RIGHT_X + STOP_STATS_W - 8, ry, STYLE_INK);
        FillRect(STOP_RIGHT_X + 8, ry + 14, STOP_STATS_W - 16, 3, PackRgb(226, 214, 198));
        FillRect(STOP_RIGHT_X + 8, ry + 14, bar, 3, i == 0 ? PackRgb(88, 208, 128) : PackRgb(72, 160, 112));
    }
    /* Its moves, each with its type. */
    oy = Plate(STOP_MOVES_X, STOP_LOW_Y, STOP_MOVES_W, STOP_LOW_H, sCreamPlate, PLATE_STATE_NORMAL);
    for (int i = 0; i < MAX_MON_MOVES; ++i)
    {
        int ry = oy + 4 + i * 32;
        u16 move = m->moves[i];

        if (move == MOVE_NONE)
            continue;
        DrawTypeIcon(gBattleMoves[move].type, STOP_MOVES_X + 6, ry);
        StringCopy(label, Ascii("PP"));
        StringAppend(label, Number(m->pp[i], 2, STR_CONV_MODE_LEFT_ALIGN));
        StyledRight(&sSmall, label, STOP_MOVES_X + STOP_MOVES_W - 6, ry + 2, STYLE_GRAY);
        TextIn(gMoveNames[move], STOP_MOVES_X + 2, ry + 15, STOP_MOVES_W - 4, 16, &sSmall, 'l', STYLE_INK, 4);
    }
}

/*
 * Every frame of the boxes drawn natively: the Pokémon read again when the
 * game's display changes, its picture waited for (FTOP_WAIT_FRAMES at most,
 * the card shown meanwhile staying), the panel drawn again only when what it
 * shows changed.
 */
static void StorageTopFrame(const ViewState *s)
{
    const struct StorageState *st = &s->sto;
    const struct CtrStorageView *v = &st->v;
    u16 *dst = sDst;
    int ox = sOX, cx0 = sClipX0, cy0 = sClipY0, cx1 = sClipX1, cy1 = sClipY1;
    int slot = -1, front = FRONT_FAILED;
    struct StoTopSig sig;

    bool8 summary = s->mode == MODE_SUMMARY && s->native != NATIVE_NONE && CtrSummary_FromBoxes();

    if (summary)
    {
        /* One not found (it is in hand) leaves the card of before, held. */
        if (!s->sv.loading && (!sStoTopMon.mon || sStoTopMon.personality != s->sv.pid))
        {
            StorageTopRead(&s->sv.pid);
            sStoTopWait = 0;
        }
        sStoTopKeyValid = FALSE;
    }
    if (summary ? !sStoTopMon.mon : s->mode != MODE_STORAGE || s->native != NATIVE_STORAGE)
    {
        if (sStoTopBack || sStoTopKind != STOP_NONE)
            StorageTopLeave();
        return;
    }
    if (sStoTopKind != STOP_NONE && !CtrTopPanel_Active())
        sStoTopKind = STOP_NONE;
    /* While they are set up (or put away for a summary) the card shown stays. */
    if (summary || v->state == CTR_STORAGE_VIEW_LOADING)
        sStoTopKeyValid = FALSE;
    else if (!sStoTopKeyValid || sStoTopKey.species != v->displaySpecies || sStoTopKey.item != v->displayItem
          || sStoTopKey.personality != v->displayPersonality || sStoTopKey.markings != v->displayMarkings
          || sStoTopKey.holding != v->holdingMon || sStoTopKey.area != v->cursorArea || sStoTopKey.pos != v->cursorPos
          || sStoTopKey.box != v->box)
    {
        sStoTopKey.species = v->displaySpecies;
        sStoTopKey.item = v->displayItem;
        sStoTopKey.personality = v->displayPersonality;
        sStoTopKey.markings = v->displayMarkings;
        sStoTopKey.holding = v->holdingMon;
        sStoTopKey.area = v->cursorArea;
        sStoTopKey.pos = v->cursorPos;
        sStoTopKey.box = v->box;
        sStoTopKeyValid = TRUE;
        StorageTopRead(NULL);
        sStoTopWait = 0;
    }
    sig = sStoTopMon;
    if (!sig.mon)
    {
        sig.option = v->option;
        sig.boxCount = st->boxCount;
        memcpy(sig.boxName, st->boxName, sizeof(sig.boxName));
    }
    /* The picture: asked for in Prefetch (sStoPicSpecies), waited for here. */
    sStoPicSpecies = sig.mon ? sig.pic : SPECIES_NONE;
    sStoPicShiny = sig.shiny;
    if (sig.mon)
    {
        front = FacFrontState(sig.pic, sig.shiny, &slot);
        if (front == FRONT_PENDING && sStoTopWait < FTOP_WAIT_FRAMES)
        {
            ++sStoTopWait;
            /* The card shown stays while its picture is on its way. */
            if (sStoTopKind != STOP_NONE)
            {
                CtrTopPanel_Keep(0);
                return;
            }
        }
        if (front != FRONT_READY)
            slot = -1;
    }
    sig.sprite = slot >= 0;
    if (sStoTopKind == STOP_NONE || memcmp(&sig, &sStoTopShown, sizeof(sig)) != 0)
    {
        if (!sStoTopBack)
        {
            sStoTopBack = malloc(sizeof(u16) * FTOP_W * FTOP_H);
            if (sStoTopBack)
                TopBackdropRead(sStoTopBack);
        }
        sDst = CtrTopPanel_Canvas();
        sOX = 0;
        sClipX0 = sClipY0 = 0;
        sClipX1 = FTOP_W;
        sClipY1 = FTOP_H;
        {
            /* The panel's backdrop is its own (FacTopPaint copies the Rental one's). */
            u16 *factory = sFacTopBack;

            sFacTopBack = sStoTopBack;
            DrawStorageTop(&sig, slot);
            sFacTopBack = factory;
        }
        sDst = dst;
        sOX = ox;
        sClipX0 = cx0;
        sClipY0 = cy0;
        sClipX1 = cx1;
        sClipY1 = cy1;
        CtrTopPanel_Show();
        sStoTopShown = sig;
        sStoTopKind = STOP_SHOWN;
    }
    CtrTopPanel_Keep(0);
}
