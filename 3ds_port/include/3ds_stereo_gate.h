#ifndef CTR_STEREO_GATE_H
#define CTR_STEREO_GATE_H

/* SDK-free guard for swapping a *validated* OAM battler with depth planes.
 * Deliberately does not inspect sprite attributes: the existing renderer
 * performs priority, OBJ window, animation, mask and visibility checks first.
 * All weather and non-battler sprites continue down its original path. */
#include <stdbool.h>
#include <stdint.h>

static inline bool CtrStereoMon_DrawEligible(unsigned oam, unsigned matched,
                                            float eyeParallax, const uint32_t skip[4],
                                            bool fog, bool lattice, bool particle)
{
    return matched != 0 && eyeParallax != 0.0f && skip != NULL && oam < 128
        && !fog && !lattice && !particle
        && (skip[oam >> 5] & (1u << (oam & 31))) != 0;
}

/* The same OAM entry must never represent two different battler slots.
 * Ambiguous matches are not depth-rendered; both use the original flat OAM
 * path instead. Only values 0..127 are candidate visible OAM entries. */
static inline unsigned CtrStereoMon_DropAmbiguousOam(int matched[4], unsigned count)
{
    unsigned ambiguous = 0;

    if (matched == NULL || count > 4) return 0;
    for (unsigned i = 0; i < count; ++i)
        if (matched[i] >= 0 && matched[i] < 128)
            for (unsigned j = i + 1; j < count; ++j)
                if (matched[i] == matched[j])
                    ambiguous |= (1u << i) | (1u << j);
    for (unsigned i = 0; i < count; ++i)
        if (ambiguous & (1u << i)) matched[i] = -1;
    return ambiguous;
}

/* The GBA's OBJ VRAM is 32 KiB (1024 4bpp tiles). A 64x64 4bpp
 * battler occupies 64 consecutive tiles. The depth matcher compares its
 * whole 2048-byte frame, so a base above 960 could read past OBJ VRAM.
 * The original hardware sprite renderer retains ownership instead. */
static inline bool CtrStereoMon_TileBaseValid(unsigned tileNum)
{
    return tileNum <= (32768u - 2048u) / 32u;
}

/*
 * Where each plane of a stack goes for one eye, in whole steps of the grid
 * the cards are drawn on (half a sprite pixel: the scene is composed at 2x).
 *
 * `step` is the wanted difference between the two eyes' pictures (their
 * disparity) from one plane to the next, in grid steps, and `pivot` the
 * plane (a fraction of one) that stays where the sprite is. Rounding each
 * eye's shift on its own to a whole sprite pixel, as was done, moved a plane
 * four grid steps of disparity at a time: at the default spread the four
 * planes had three places at the slider's top and one or two below its
 * middle, so the stack fell flat as the slider came down. Here the
 * disparity itself is rounded, one grid step at a time, and shared between
 * the eyes (the odd step to one of them); and going out from the pivot no
 * plane is ever nearer its neighbour than CTR_STEREO_PLANE_MIN_STEP, so
 * every plane keeps a place of its own down to the slider's bottom while
 * the stack as a whole grows no deeper than was asked for above it.
 *
 * `left` is the left eye, which sees what is nearer shifted right (+).
 */
#define CTR_STEREO_PLANE_MIN_STEP 1
#define CTR_STEREO_PLANE_SHIFTS 16
static inline void CtrStereoMon_PlaneShifts(unsigned groups, float pivot, float step, bool left,
                                           int out[CTR_STEREO_PLANE_SHIFTS])
{
    int disparity[CTR_STEREO_PLANE_SHIFTS];
    int anchor;

    if (groups > CTR_STEREO_PLANE_SHIFTS) groups = CTR_STEREO_PLANE_SHIFTS;
    if (groups == 0) return;
    if (!(step > 0.0f)) step = 0.0f;
    if (pivot < 0.0f) pivot = 0.0f;
    if (pivot > (float)(groups - 1)) pivot = (float)(groups - 1);
    anchor = (int)(pivot + 0.5f);
#define CTR_STEREO_ROUND(v) ((int)((v) < 0.0f ? (v) - 0.5f : (v) + 0.5f))
    disparity[anchor] = CTR_STEREO_ROUND(((float)anchor - pivot) * step);
    for (int p = anchor + 1; p < (int)groups; ++p)
    {
        int want = CTR_STEREO_ROUND(((float)p - pivot) * step);

        disparity[p] = want < disparity[p - 1] + CTR_STEREO_PLANE_MIN_STEP
                     ? disparity[p - 1] + CTR_STEREO_PLANE_MIN_STEP : want;
    }
    for (int p = anchor - 1; p >= 0; --p)
    {
        int want = CTR_STEREO_ROUND(((float)p - pivot) * step);

        disparity[p] = want > disparity[p + 1] - CTR_STEREO_PLANE_MIN_STEP
                     ? disparity[p + 1] - CTR_STEREO_PLANE_MIN_STEP : want;
    }
#undef CTR_STEREO_ROUND
    for (unsigned p = 0; p < groups; ++p)
    {
        int n = disparity[p];
        int l = n >= 0 ? (n + 1) / 2 : -((-n) / 2);

        out[p] = left ? l : -(n - l);
    }
}

#endif
