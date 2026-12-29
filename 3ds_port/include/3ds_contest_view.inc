/*
 * The contest's move choice for the 3DS bottom screen (3ds_game_views.h).
 * Included at the end of src/contest.c (under PLATFORM_3DS): it reads that
 * file's own state. The stage stays on the top screen; the bottom one offers
 * the moves as buttons. A tap is stored and taken by the choice's own task
 * (CtrContest_Take), which then does what the D-pad, A or B would have done.
 * The view exists exactly while that task is the one running. The drawing is
 * 3ds_bottom_contest.inc.
 */

#include "3ds_game_views.h"

bool8 CtrContestUtil_Active(void);

static u8 sCtrContestAct = 0xFF, sCtrContestValue;

/* The contest is the screen running: its start, its appeals and its results. */
bool8 CtrContest_Active(void)
{
    return gMain.callback2 == CB2_StartContest
        || gMain.callback2 == CB2_ContestMain
        || CtrContestUtil_Active();
}

/* The move choice is up: the contest runs and its choice task is the one polling. */
static bool8 CtrContest_Waiting(void)
{
    return CtrContest_Active() && FuncIsActiveTask(Task_HandleMoveSelectInput);
}

bool8 CtrContest_GetView(struct CtrContestView *view)
{
    u8 i;
    const struct ContestPokemon *mon;

    memset(view, 0, sizeof(*view));
    if (!CtrContest_Waiting())
        return FALSE;
    mon = &gContestMons[gContestPlayerMonIndex];
    view->state = 1;
    view->round = eContest.appealNumber + 1;
    view->rounds = CONTEST_NUM_APPEALS;
    view->species = mon->species;
    view->personality = mon->personality;
    memcpy(view->nick, mon->nickname, CTR_CONTEST_NICK - 1);
    view->nick[CTR_CONTEST_NICK - 1] = EOS;
    for (i = 0; i < MAX_MON_MOVES; i++)
    {
        u16 move = mon->moves[i];
        const struct ContestEffect *effect = &gContestEffects[gContestMoves[move].effect];
        u8 hearts = effect->appeal == 0xFF ? 0 : effect->appeal / 10;
        u8 jam = effect->jam == 0xFF ? 0 : effect->jam / 10;

        if (move == MOVE_NONE)
            break;
        view->moves[i] = move;
        view->category[i] = gContestMoves[move].contestCategory;
        view->hearts[i] = hearts > MAX_CONTEST_MOVE_HEARTS ? MAX_CONTEST_MOVE_HEARTS : hearts;
        view->jam[i] = jam > MAX_CONTEST_MOVE_HEARTS ? MAX_CONTEST_MOVE_HEARTS : jam;
        if (eContestantStatus[gContestPlayerMonIndex].prevMove != MOVE_NONE
            && IsContestantAllowedToCombo(gContestPlayerMonIndex)
            && AreMovesContestCombo(eContestantStatus[gContestPlayerMonIndex].prevMove, move)
            && eContestantStatus[gContestPlayerMonIndex].hasJudgesAttention)
            view->flags[i] |= CTR_CONTEST_COMBO;
        else if (eContestantStatus[gContestPlayerMonIndex].prevMove == move
                 && gContestMoves[move].effect != CONTEST_EFFECT_REPETITION_NOT_BORING)
            view->flags[i] |= CTR_CONTEST_REPEAT;
    }
    view->count = i;
    view->selected = eContest.playerMoveChoice;
    view->effect = gContestEffectDescriptionPointers[gContestMoves[mon->moves[eContest.playerMoveChoice]].effect];
    return TRUE;
}

void CtrContest_Act(u8 kind, u8 value)
{
    if (!CtrContest_Waiting())
        return;
    sCtrContestAct = kind;
    sCtrContestValue = value;
}

/* The move the choice is on, moved as the game moves it. */
static void CtrContest_Select(u8 move)
{
    EraseMoveSelectArrow(eContest.playerMoveChoice);
    eContest.playerMoveChoice = move;
    DrawMoveSelectArrow(eContest.playerMoveChoice);
    PrintContestMoveDescription(gContestMons[gContestPlayerMonIndex].moves[eContest.playerMoveChoice]);
    PlaySE(SE_SELECT);
}

/*
 * The +Control Pad on the bottom screen's grid of moves (3ds_bottom_contest.inc:
 * move i in column i % 2, row i / 2), not on the GBA's list of four: left and
 * right go to the other column of the row, up and down to the other row of
 * the column, round at the edges. A row the moves do not fill: down from the
 * right column goes to the left one of the row below; right goes nowhere.
 * Returns the move it goes to, or the one it is on.
 */
static u8 CtrContest_GridStep(u8 from, u16 keys, u8 numMoves)
{
    u8 to = from;

    if (keys == DPAD_LEFT || keys == DPAD_RIGHT)
        to = from ^ 1;
    else if (keys == DPAD_UP || keys == DPAD_DOWN)
    {
        to = from ^ 2;
        if (to >= numMoves)
            to &= ~1;
    }
    return to < numMoves ? to : from;
}

/* Called by the choice's task each frame: what a tap asked for, as keys, and
 * the +Control Pad on the grid. */
static void CtrContest_Take(u16 *keys, bool8 *confirm, u8 numMoves)
{
    u8 act = sCtrContestAct;

    if (*keys == DPAD_LEFT || *keys == DPAD_RIGHT || *keys == DPAD_UP || *keys == DPAD_DOWN)
    {
        u8 to = CtrContest_GridStep(eContest.playerMoveChoice, *keys, numMoves);

        *keys = 0;
        if (to != eContest.playerMoveChoice)
            CtrContest_Select(to);
    }
    if (act == 0xFF)
        return;
    sCtrContestAct = 0xFF;
    if (act == CTR_CONTEST_CONFIRM)
        *confirm = TRUE;
    else if (act == CTR_CONTEST_CANCEL)
        *keys = B_BUTTON;
    else if (sCtrContestValue < numMoves && sCtrContestValue != eContest.playerMoveChoice)
        CtrContest_Select(sCtrContestValue);
}

/* The choice starts or ends: no tap is left over for the next one. */
static void CtrContest_Done(void)
{
    sCtrContestAct = 0xFF;
}

/* ------------------------------------------------------------ The hall: its boxes below, its stage above */

/*
 * The rows the boxes stand in, as the GBA's column last drew them
 * (DrawContestantWindows): the turn order changes at the end of a round, but
 * the boxes are put in their new rows only under the curtain.
 */
static u8 sCtrShownOrder[CONTESTANT_COUNT] = {0, 1, 2, 3};
/* The two sprites blinking over each box for its turn, as id + 1 (0: none). */
static u8 sCtrBlink[CONTESTANT_COUNT][2];
/* The contestant whose Pokemon is on the stage, from its slide in to its slide out. */
static u8 sCtrPerformer = CONTESTANT_NONE;

static void CtrContest_BoxesDrawn(void)
{
    memcpy(sCtrShownOrder, gContestantTurnOrder, sizeof(sCtrShownOrder));
}

static void CtrContest_BlinkSprites(u8 contestant, u8 spriteId1, u8 spriteId2)
{
    if (contestant >= CONTESTANT_COUNT)
        return;
    sCtrBlink[contestant][0] = spriteId1 == SPRITE_NONE ? 0 : spriteId1 + 1;
    sCtrBlink[contestant][1] = spriteId2 == SPRITE_NONE ? 0 : spriteId2 + 1;
}

static void CtrContest_Performer(u8 contestant)
{
    sCtrPerformer = contestant;
}

/*
 * BG3, the audience, carried on past the boxes' column (x 168..240, black on
 * the GBA) by each row's own period - the crowd every 19 tiles, the rail
 * every 6, the floor one tile - and its spotlight moved with the judge
 * (ctr_contest_layout.h). Called each time the audience's map is loaded.
 */
static void CtrContest_WidenAudience(void)
{
    u16 *map = (u16 *)gContestResources->contestBgTilemaps[3];
    const s32 shift = CTR_CONTEST_JUDGE_DX / 8;
    u16 spot[2][11];
    s32 r, c;

    if (map == NULL)
        return;
    for (r = 0; r < 16; r++)
        for (c = 21; c < 30; c++)
            map[r * 32 + c] = r <= 2 ? map[r * 32 + c % 19] : r <= 4 ? map[r * 32 + c % 6] : map[r * 32];
    /* The spotlight: rows 6 and 7, columns 9 to 19, round the judge's x. */
    for (r = 0; r < 2; r++)
        for (c = 0; c < 11; c++)
        {
            spot[r][c] = map[(6 + r) * 32 + 9 + c];
            map[(6 + r) * 32 + 9 + c] = map[(6 + r) * 32];
        }
    for (r = 0; r < 2; r++)
        for (c = 0; c < 11; c++)
            if (9 + c + shift >= 0 && 9 + c + shift < 32)
                map[(6 + r) * 32 + 9 + c + shift] = spot[r][c];
}

/*
 * The boxes' sprites - the heart sliders, the NEXT TURN marks, the blink of
 * a box for its turn - are drawn on the bottom screen: they are left out of
 * the OAM the top screen is composed from, and nothing else of them changes.
 * The contest's last frame gets here with its resources already freed
 * (Task_ContestReturnToField, run just before by CB2_ContestMain).
 */
static void CtrContest_BuildOamBuffer(void)
{
    u8 ids[CONTESTANT_COUNT * 4];
    bool8 hidden[CONTESTANT_COUNT * 4];
    u32 i, n = 0;

    if (gContestResources == NULL)
    {
        BuildOamBuffer();
        return;
    }
    for (i = 0; i < CONTESTANT_COUNT; i++)
    {
        ids[n++] = eContestGfxState[i].sliderHeartSpriteId;
        ids[n++] = eContestGfxState[i].nextTurnSpriteId;
        if (sCtrBlink[i][0])
            ids[n++] = sCtrBlink[i][0] - 1;
        if (sCtrBlink[i][1])
            ids[n++] = sCtrBlink[i][1] - 1;
    }
    for (i = 0; i < n; i++)
    {
        hidden[i] = gSprites[ids[i]].invisible;
        gSprites[ids[i]].invisible = TRUE;
    }
    BuildOamBuffer();
    for (i = 0; i < n; i++)
        gSprites[ids[i]].invisible = hidden[i];
}

bool8 CtrContest_GetBoard(struct CtrContestBoard *board)
{
    const u16 *bg0;
    u16 bg1Cnt;
    u8 c;

    memset(board, 0, sizeof(*board));
    if (gMain.callback2 != CB2_ContestMain || gContestResources == NULL)
        return FALSE;
    bg0 = (const u16 *)gContestResources->contestBgTilemaps[0];
    if (bg0 == NULL)
        return FALSE;
    board->state = 1;
    board->round = eContest.appealNumber + 1 > CONTEST_NUM_APPEALS ? CONTEST_NUM_APPEALS : eContest.appealNumber + 1;
    board->rounds = CONTEST_NUM_APPEALS;
    board->category = gSpecialVar_ContestCategory;
    board->rank = (gLinkContestFlags & LINK_CONTEST_FLAG_IS_LINK) ? CONTEST_RANK_LINK : gSpecialVar_ContestRank;
    /* The curtain is BG1 on the boxes' tiles (SetBgForCurtainDrop until
     * UpdateContestantBoxOrder): all the way down at scroll 0, up at 160. */
    bg1Cnt = GetGpuReg(REG_OFFSET_BG1CNT);
    if (((bg1Cnt >> 2) & 3) == 0)
    {
        s16 y = (s16)gBattle_BG1_Y;

        board->curtain = y <= 0 ? CTR_CONTEST_CURTAIN : y >= CTR_CONTEST_CURTAIN ? 0 : CTR_CONTEST_CURTAIN - y;
    }
    for (c = 0; c < CONTESTANT_COUNT; c++)
    {
        u8 row = sCtrShownOrder[c];
        struct CtrContestBox *box;
        const struct ContestPokemon *mon = &gContestMons[c];
        const struct Sprite *slider = &gSprites[eContestGfxState[c].sliderHeartSpriteId];
        const struct Sprite *next = &gSprites[eContestGfxState[c].nextTurnSpriteId];
        u32 base, k;

        if (row >= CTR_CONTEST_BOXES)
            continue;
        box = &board->box[row];
        box->species = mon->species;
        box->personality = mon->personality;
        memcpy(box->nick, mon->nickname, CTR_CONTEST_NICK - 1);
        box->nick[CTR_CONTEST_NICK - 1] = EOS;
        memcpy(box->trainer, mon->trainerName, CTR_CONTEST_TRAINER - 1);
        box->trainer[CTR_CONTEST_TRAINER - 1] = EOS;
        box->player = c == gContestPlayerMonIndex;
        /* What the game drew on the box's BG0 rows: hearts in columns 22-29
         * of its two lines (UpdateAppealHearts), stars down column 19
         * (DrawConditionStars), the symbol at 20 (DrawStatusSymbol). */
        base = (row * 5 + 2) * 32;
        for (k = 0; k < CTR_CONTEST_BOX_HEARTS; k++)
        {
            u16 tile = bg0[base + (k / 8) * 32 + 22 + k % 8] & 0x3FF;

            box->hearts[k] = tile == 0x12 ? CTR_CONTEST_HEART_RED : tile == 0x14 ? CTR_CONTEST_HEART_BLACK
                                                                                    : CTR_CONTEST_HEART_NONE;
        }
        for (k = 0; k < 3; k++)
            if ((bg0[base + k * 32 + 19] & 0x3FF) == 0x34)
                box->stars++;
        switch (bg0[base + 20] & 0x3FF)
        {
        case 0x80: box->symbol = CTR_CONTEST_SYMBOL_CIRCLE; break;
        case 0x84: box->symbol = CTR_CONTEST_SYMBOL_WAVE; break;
        case 0x86: box->symbol = CTR_CONTEST_SYMBOL_X; break;
        case 0x88: box->symbol = CTR_CONTEST_SYMBOL_SWIRL; break;
        case 0x82: box->symbol = CTR_CONTEST_SYMBOL_SQUARE; break;
        }
        box->slider = slider->invisible ? CTR_CONTEST_NO_SLIDER
                    : slider->x2 < 0 ? 0 : slider->x2 > CTR_CONTEST_SLIDER_MAX ? CTR_CONTEST_SLIDER_MAX : slider->x2;
        if (!next->invisible)
            box->nextTurn = eContestantStatus[c].turnOrderMod == 1 ? eContestantStatus[c].nextTurnOrder + 1
                                                                    : CTR_CONTEST_NEXT_RANDOM;
        box->blinking = eContestGfxState[c].boxBlinking;
        box->performing = sCtrPerformer == c && FuncIsActiveTask(Task_DoAppeals);
    }
    return TRUE;
}
