/*
 * The intro's scenes that are laid out for the whole top screen instead of
 * the GBA's 240 columns: the bike ride and the legendaries (src/intro.c),
 * and the credits' (src/credits.c).
 *
 * A stage shows its 240x160 picture 1:1 in the middle of the 400x240 screen,
 * so CTR_INTRO_MARGIN more columns show on each side. In these scenes the
 * game itself places things for that width - sprites come in from past the
 * real edges, the clouds stop at them - and tells the compositor which scene
 * is up, so it fills each layer as that scene needs (video/stage.inc) and
 * reads sprite columns over the wide range (video/obj.inc, src/sprite.c).
 */
#ifndef CTR_INTRO_SCENE_H
#define CTR_INTRO_SCENE_H

#define CTR_INTRO_MARGIN 80

enum
{
    CTR_INTRO_NONE,
    /* The bike ride: every layer is scenery that wraps round. */
    CTR_INTRO_RIDE,
    /* Groudon and Kyogre: a pattern that tiles, and one of the map's three
     * poses on the affine layer (CtrIntro_Subject). */
    CTR_INTRO_LEGEND,
    /* The clouds closing over the sun: BG0 and BG1 the banks, BG2 the sky. */
    CTR_INTRO_CLOUDS,
    /* Rayquaza: BG0 both cloud banks in one map, BG2 the sky and Rayquaza. */
    CTR_INTRO_RAYQUAZA,
    /* The credits' ride: BG0 the names, the others art whose maps go on past
     * the picture on every side. */
    CTR_INTRO_CREDITS,
    /* The credits' Pokemon: BG0 the names, BG3 a meadow 30 columns wide that
     * goes on above and below. */
    CTR_INTRO_CREDITS_MONS,
};

/* Where the banks of CTR_INTRO_RAYQUAZA's map go: the columns left of
 * CTR_INTRO_BANKS_SPLIT to the left edge of the screen, the rest (which end
 * at CTR_INTRO_BANKS_END) to the right one. */
#define CTR_INTRO_BANKS_SPLIT 136
#define CTR_INTRO_BANKS_END 248
#define CTR_INTRO_BANK_LEFT_SHIFT (-CTR_INTRO_MARGIN)
#define CTR_INTRO_BANK_RIGHT_SHIFT (240 + CTR_INTRO_MARGIN - CTR_INTRO_BANKS_END)

/* The scene on screen, CTR_INTRO_NONE outside the intro and the credits. */
int CtrIntro_Scene(void);
/* The credits' part of it (src/credits.c). */
int CtrCredits_Scene(void);
/* CTR_INTRO_LEGEND: the part of the affine map being shown, as x0, y0, x1,
 * y1 in the map's pixels, whole tiles. The map holds three poses and wraps
 * round every 512, and on the wide view the others came into the margins.
 * A pose the scene shows through the wrap is named in that turn of the map:
 * 512 less, so negative. */
const short *CtrIntro_Subject(void);

#endif
