/*
 * The Berry Blender's view for the 3DS bottom screen (3ds_game_views.h).
 * Included at the end of src/berry_blender.c (under PLATFORM_3DS): it reads
 * that file's own sBerryBlender. The bowl keeps turning on the top screen;
 * the bottom one has the big button the game reads as A while it is taken,
 * and the figures.
 * The drawing is 3ds_bottom_blender.inc.
 */

#include "3ds_game_views.h"

/* The callbacks that make up the screen, from DoBerryBlending to the way out. */
bool8 CtrBlender_Active(void)
{
    MainCallback cb = gMain.callback2;

    return cb == DoBerryBlending || cb == CB2_LoadBerryBlender || cb == StartBlender
        || cb == CB2_StartBlenderLink || cb == CB2_StartBlenderLocal || cb == CB2_PlayBlender
        || cb == CB2_EndBlenderGame || cb == CB2_CheckPlayAgainLocal || cb == CB2_CheckPlayAgainLink;
}

/* The countdown the game drops onto the bowl (SpriteCB_CountdownNumber, its
 * number in data[3]: 0 is "3"), then START (SpriteCB_Start). */
static u8 CtrBlender_Countdown(void)
{
    for (int i = 0; i < MAX_SPRITES; i++)
    {
        const struct Sprite *sprite = &gSprites[i];

        if (!sprite->inUse)
            continue;
        if (sprite->callback == SpriteCB_CountdownNumber && sprite->data[3] >= 0 && sprite->data[3] < 3)
            return CTR_BLENDER_LABEL_3 + sprite->data[3];
        if (sprite->callback == SpriteCB_Start)
            return CTR_BLENDER_LABEL_START;
    }
    return CTR_BLENDER_LABEL_NONE;
}

/*
 * The bowl turns and the game reads A (CB2_PlayBlender), CTR_BLENDER_PLAY;
 * the berries going in, the bowl landing, the countdown, the bowl slowing
 * down at the end and the results, CTR_BLENDER_WATCH (the panel stays, its
 * button unlit: it never blinks away between them); the rest (the intro
 * text, the berry choice that is the bag's own) nothing.
 */
bool8 CtrBlender_GetView(struct CtrBlenderView *view)
{
    u8 i, j, n;
    MainCallback cb = gMain.callback2;
    bool8 starting = cb == CB2_StartBlenderLink || cb == CB2_StartBlenderLocal;

    memset(view, 0, sizeof(*view));
    if (sBerryBlender == NULL)
        return FALSE;
    if (cb == CB2_PlayBlender && sBerryBlender->gameEndState == 0)
        view->state = CTR_BLENDER_PLAY;
    else if (cb == CB2_PlayBlender || cb == CB2_EndBlenderGame || cb == CB2_CheckPlayAgainLocal
          || cb == CB2_CheckPlayAgainLink || (starting && sBerryBlender->mainState >= 11))
        view->state = CTR_BLENDER_WATCH;
    else
        return FALSE;
    n = sBerryBlender->numPlayers;
    if (n < 2 || n > CTR_BLENDER_PLAYERS)
    {
        view->state = 0;
        return FALSE;
    }
    view->numPlayers = n;
    view->own = gReceivedRemoteLinkPlayers ? GetMultiplayerId() : 0;
    if (view->state == CTR_BLENDER_WATCH)
        view->label = starting ? CtrBlender_Countdown() : CTR_BLENDER_LABEL_DONE;
    /* The bowl is in once it has landed (CB2_StartBlender*, state 15). */
    view->bowl = !starting || sBerryBlender->mainState >= 15;
    if (view->bowl)
    {
        view->needle = sBerryBlender->arrowPos >> 8;
        view->rpm = ArrowSpeedToRPM(sBerryBlender->speed);
    }
    view->maxRpm = sBerryBlender->maxRPM;
    /* The bar a step at a time: it moves every frame otherwise. */
    view->progress = sBerryBlender->maxProgressBarValue / CTR_BLENDER_STEP;
    view->progressMax = MAX_PROGRESS_BAR / CTR_BLENDER_STEP;
    /* Arrow i stands for player sPlayerIdMap[n - 2][i], as the berries thrown
     * in from each say (CB2_StartBlenderLocal, state 11). */
    for (i = 0; i < CTR_BLENDER_PLAYERS; i++)
        if (sPlayerIdMap[n - 2][i] < CTR_BLENDER_PLAYERS)
            view->arrow[sPlayerIdMap[n - 2][i]] = i;
    for (i = 0; i < n; i++)
    {
        view->items[i] = sBerryBlender->chosenItemId[i];
        for (j = 0; j < NUM_SCORE_TYPES && j < 3; j++)
            view->scores[i][j] = sBerryBlender->scores[i][j];
        StringCopyN(view->names[i], gLinkPlayers[i].name, CTR_BLENDER_NAME - 1);
        view->names[i][CTR_BLENDER_NAME - 1] = EOS;
    }
    return TRUE;
}

void CtrBlender_GetArt(struct CtrBlenderArt *art)
{
    art->outerPal = sBlenderOuter_Pal;
}
