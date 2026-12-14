/* Host-only regression tests: the stereo adapter must never intercept
 * weather, masked-out sprites or the flat (slider-down) compositor.
 * All fixtures are synthetic; no ROM or artwork is required. */
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include "3ds_stereo_gate.h"

static unsigned failures;
#define CHECK(c) do { if (!(c)) { ++failures; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static bool Eligible(unsigned oam, unsigned count, float eye, const uint32_t mask[4],
                     bool fog, bool lattice, bool particle)
{
    return CtrStereoMon_DrawEligible(oam, count, eye, mask, fog, lattice, particle);
}

/* The planes' places (CtrStereoMon_PlaneShifts): whatever the slider, the
 * pivot and the plane count, every plane has a disparity of its own, in
 * order, nothing moves when nothing is asked for beyond the least step, and
 * a deep stack is as deep as was asked. */
static void PlaneShifts(void)
{
    static const float pivots[] = {0.0f, 0.62f, 1.0f};

    for (unsigned groups = 2; groups <= 8; ++groups)
        for (unsigned pv = 0; pv < 3; ++pv)
            for (unsigned i = 0; i <= 400; ++i)
            {
                const float pivot = pivots[pv] * (groups - 1), step = i * 0.025f;
                int l[CTR_STEREO_PLANE_SHIFTS], r[CTR_STEREO_PLANE_SHIFTS];

                CtrStereoMon_PlaneShifts(groups, pivot, step, true, l);
                CtrStereoMon_PlaneShifts(groups, pivot, step, false, r);
                for (unsigned p = 0; p < groups; ++p)
                {
                    int n = l[p] - r[p];
                    float want = ((float)p - pivot) * step;

                    /* The eyes share a plane's disparity: never more than a
                     * step between them, and opposite ways. */
                    CHECK(l[p] + r[p] >= -1 && l[p] + r[p] <= 1);
                    CHECK((l[p] >= 0 && r[p] <= 0) || (l[p] <= 0 && r[p] >= 0));
                    if (p > 0)
                    {
                        int before = l[p - 1] - r[p - 1];

                        CHECK(n - before >= CTR_STEREO_PLANE_MIN_STEP);
                        /* No further apart than asked, but for the least step. */
                        CHECK(n - before <= (int)(step + 1.0f) || n - before == CTR_STEREO_PLANE_MIN_STEP);
                    }
                    /* Within the least steps of where it was asked to be. */
                    CHECK(n - want <= 0.5f + (float)(groups * CTR_STEREO_PLANE_MIN_STEP));
                    CHECK(want - n <= 0.5f + (float)(groups * CTR_STEREO_PLANE_MIN_STEP));
                }
            }
    {
        /* The default four planes at the default spread (3 screen pixels an
         * eye at 1.5 screen pixels a sprite pixel: 8/3 of a grid step from
         * plane to plane), the slider at its top: evenly apart. */
        int l[CTR_STEREO_PLANE_SHIFTS], r[CTR_STEREO_PLANE_SHIFTS];

        CtrStereoMon_PlaneShifts(4, 0.62f * 3, 8.0f / 3, true, l);
        CtrStereoMon_PlaneShifts(4, 0.62f * 3, 8.0f / 3, false, r);
        CHECK(l[0] - r[0] == -5 && l[1] - r[1] == -2 && l[2] - r[2] == 0 && l[3] - r[3] == 3);
        /* And at a tenth of it, where every plane used to be in one place. */
        CtrStereoMon_PlaneShifts(4, 0.62f * 3, 0.8f / 3, true, l);
        CtrStereoMon_PlaneShifts(4, 0.62f * 3, 0.8f / 3, false, r);
        CHECK(l[0] - r[0] == -2 && l[1] - r[1] == -1 && l[2] - r[2] == 0 && l[3] - r[3] == 1);
    }
}

int main(void)
{
    uint32_t mask[4] = {0, 0, 0, 0};
    PlaneShifts();
    CHECK(CtrStereoMon_TileBaseValid(0));
    CHECK(CtrStereoMon_TileBaseValid(959));
    CHECK(CtrStereoMon_TileBaseValid(960));
    CHECK(!CtrStereoMon_TileBaseValid(961));
    CHECK(!CtrStereoMon_TileBaseValid(1023));
    CHECK(!CtrStereoMon_TileBaseValid(65535));
    CHECK(!Eligible(0, 1, 1.0f, NULL, false, false, false));
    CHECK(!Eligible(128, 1, 1.0f, mask, false, false, false));
    CHECK(!Eligible(65535, 1, 1.0f, mask, false, false, false));
    for (unsigned oam = 0; oam < 128; ++oam)
    {
        mask[oam >> 5] |= 1u << (oam & 31);
        CHECK(Eligible(oam, 1, 1.0f, mask, false, false, false));
        CHECK(Eligible(oam, 4, -1.0f, mask, false, false, false));
        CHECK(!Eligible(oam, 0, 1.0f, mask, false, false, false));
        CHECK(!Eligible(oam, 1, 0.0f, mask, false, false, false));
        CHECK(!Eligible(oam, 1, 1.0f, mask, true, false, false));
        CHECK(!Eligible(oam, 1, 1.0f, mask, false, true, false));
        CHECK(!Eligible(oam, 1, 1.0f, mask, false, false, true));
        CHECK(!Eligible(oam, 1, -1.0f, mask, true, true, true));
        for (unsigned other = 0; other < 128; ++other)
            if (other != oam)
                CHECK(!Eligible(other, 1, 1.0f, mask, false, false, false));
        mask[oam >> 5] &= ~(1u << (oam & 31));
        CHECK(!Eligible(oam, 1, 1.0f, mask, false, false, false));
    }
    /* Reusing the same OAM index in separate slots is ambiguous: draw
     * the original flat sprite rather than assigning somebody else's art. */
    {
        int slots[4] = {31, 32, 127, -1};
        CHECK(CtrStereoMon_DropAmbiguousOam(slots, 4) == 0);
        CHECK(slots[0] == 31 && slots[1] == 32 && slots[2] == 127 && slots[3] == -1);
    }
    {
        int slots[4] = {12, 12, 20, -1};
        CHECK(CtrStereoMon_DropAmbiguousOam(slots, 4) == 3);
        CHECK(slots[0] == -1 && slots[1] == -1 && slots[2] == 20);
    }
    {
        int slots[4] = {127, 127, 127, 6};
        CHECK(CtrStereoMon_DropAmbiguousOam(slots, 4) == 7);
        CHECK(slots[0] == -1 && slots[1] == -1 && slots[2] == -1 && slots[3] == 6);
    }
    {
        int slots[4] = {-1, -1, -1, -1};
        CHECK(CtrStereoMon_DropAmbiguousOam(slots, 4) == 0);
        CHECK(CtrStereoMon_DropAmbiguousOam(NULL, 4) == 0);
        CHECK(CtrStereoMon_DropAmbiguousOam(slots, 5) == 0);
    }
    printf("stereo_draw_gate_test: %s (%u failures)\n", failures ? "FAILED" : "PASS", failures);
    return failures ? 1 : 0;
}
