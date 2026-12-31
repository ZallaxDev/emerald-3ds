/*
 * Part of 3ds_video.c. The colour under an opaque draw left unread
 * (ColourReadOff, ColourReadOn, CtrVideo_ColourUnread).
 */

/*
 * Citro3D has the GPU read a target's colour before it writes any
 * (GPUREG_COLORBUFFER_READ, with every target bound), which only a blended
 * draw needs. What it costs an opaque one is not documented, and neither is
 * what becomes of the pixels of a cache line a triangle leaves out, so both
 * are tried at boot (ColourReadProbe): the same draws with and without, timed,
 * and a picture of small pieces with some blended over them compared byte by
 * byte. Used only where it gains and the two pictures are one.
 *
 * Off between two draws of one target only with what is in the cache written
 * and dropped, as Citro3D does between lists; binding a target turns it on.
 * On an Old 3DS XL (2026-12-31): 0.44 ms against 0.52 for a flat 400x240, the
 * same for a picture copied, and the pictures alike.
 */
#define COLOUR_READ_GAIN 0.97f /* of the time with the read: less, or not used */
#define COLOUR_READ_ALL 0xFu

void C3Di_UpdateContext(void); /* Citro3D's, before each draw of its own */
static bool sColourUnread;

bool CtrVideo_ColourUnread(void)
{
    return sColourUnread;
}

/* Before opaque draws, the target bound and nothing drawn on it since the
 * last list or ColourReadOn. */
static void ColourReadOff(void)
{
    if (!sColourUnread) return;
    C3Di_UpdateContext(); /* (the target's own setting goes before) */
    GPUCMD_AddWrite(GPUREG_COLORBUFFER_READ, 0);
}

static void ColourReadOn(void)
{
    if (!sColourUnread) return;
    GPUCMD_AddWrite(GPUREG_FRAMEBUFFER_FLUSH, 1);
    GPUCMD_AddWrite(GPUREG_FRAMEBUFFER_INVALIDATE, 1);
    GPUCMD_AddWrite(GPUREG_COLORBUFFER_READ, COLOUR_READ_ALL);
}

enum { COLOUR_PROBE_FLAT, COLOUR_PROBE_COPY, COLOUR_PROBE_BLEND, COLOUR_PROBE_PIECES };
#define COLOUR_PROBE_LAYERS 6
#define COLOUR_PROBE_WAIT (SYSCLOCK_ARM11 / 5) /* ticks */
#define COLOUR_PROBE_BYTES (512u * 256u * 4u)

/* One frame of `what`, to no screen: how long the GPU took, ms (less than 0:
 * no frame). With `out`, the surface is copied there after it. */
static float ColourProbeFrame(unsigned what, bool unread, void *out)
{
    const Tex3DS_SubTexture logical = {CTR_GAME_WIDTH, CTR_GAME_HEIGHT, 0, 1,
        CTR_GAME_WIDTH / 512.0f, 1 - CTR_GAME_HEIGHT / 256.0f};
    bool was = sColourUnread;
    uint32_t seed = 12345u;
    uint64_t start;

    if (!C3D_FrameBegin(0)) return -1.0f;
    sColourUnread = unread;
    sSceneOn = NULL;
    C2D_Prepare();
    C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
    C2D_TargetClear(sLogical, C2D_Color32(20, 90, 160, 255));
    SceneOn(sLogical);
    C2D_ViewReset();
    if (what == COLOUR_PROBE_COPY)
    {
        /* the picture to the screen's target, as RenderVoxelTo lays it, but
         * without telling Citro3D, which would show it */
        C3D_SetFrameBuf(&sTop->frameBuf);
        C3D_SetViewport(0, 0, sTop->frameBuf.width, sTop->frameBuf.height);
        C2D_SceneSize(sTop->frameBuf.width, sTop->frameBuf.height, true);
    }
    /* (Blend asks the game's registers, not there yet) */
    C3D_AlphaTest(what == COLOUR_PROBE_PIECES, what == COLOUR_PROBE_PIECES ? GPU_GREATER : GPU_ALWAYS, 0);
    if (what == COLOUR_PROBE_BLEND)
        C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_ZERO, GPU_ONE);
    else
        C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ZERO, GPU_ONE, GPU_ZERO);
    if (what == COLOUR_PROBE_PIECES)
    {
        for (unsigned pass = 0; pass < 2; ++pass)
        {
            /* small and odd, over one another and across the cache's lines;
             * then some half seen, over what the first left */
            for (unsigned i = 0; i < 160u; ++i)
            {
                unsigned x, y, w, h;

                seed = seed * 1664525u + 1013904223u;
                x = (seed >> 8) % 380u;
                y = (seed >> 17) % 220u;
                w = 1u + (seed >> 5) % 19u;
                h = 1u + (seed >> 11) % 19u;
                if (i % 3u == 0)
                    C2D_DrawTriangle(x, y, seed | 0xFF000000u, x + w, y, ~seed | 0xFF000000u, x, y + h,
                                     (seed >> 3) | 0xFF000000u, 0);
                else
                    C2D_DrawRectSolid(x, y, 0, w, h, (seed & 0xFFFFFFu) | (pass ? 0x80000000u : 0xFF000000u));
            }
            if (pass == 0)
                ColourReadOff();
            C2D_Flush();
            if (pass == 0)
                ColourReadOn();
            C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_ZERO, GPU_ONE);
        }
    }
    else
    {
        for (unsigned i = 0; i < COLOUR_PROBE_LAYERS; ++i)
        {
            if (what == COLOUR_PROBE_FLAT)
                C2D_DrawRectSolid(0, 0, 0, CTR_GAME_WIDTH, CTR_GAME_HEIGHT, C2D_Color32(10 * i, 70, 90, 255));
            else
                C2D_DrawImageAt((C2D_Image){&sSurface, &logical}, 0, 0, 0, NULL, 1, 1);
        }
        ColourReadOff();
        C2D_Flush();
        ColourReadOn();
    }
    C3D_FrameSplit(0);
    if (out != NULL)
        GX_TextureCopy(sSurface.data, 0, out, 0, COLOUR_PROBE_BYTES, 8);
    start = svcGetSystemTick();
    C3D_FrameEnd(0);
    if (sFrameQueue != NULL && !gxCmdQueueWait(sFrameQueue, COLOUR_PROBE_WAIT)) start = 0;
    BlendForget();
    sSceneOn = NULL;
    sColourUnread = was;
    return start == 0 ? -1.0f : (svcGetSystemTick() - start) * 1000.0f / SYSCLOCK_ARM11;
}

/* A layer of a frame of them, ms: the best of two frames. */
static float ColourProbeTime(unsigned what, bool unread)
{
    float best = 1000.0f;

    for (unsigned i = 0; i < 2; ++i)
    {
        float ms = ColourProbeFrame(what, unread, NULL);

        if (ms < 0.0f) return -1.0f;
        if (ms < best) best = ms;
    }
    return best / COLOUR_PROBE_LAYERS;
}

/* At boot, once Citro2D can draw. settings.txt voxel_colour_read=1: as
 * Citro3D has it, nothing tried. */
static void ColourReadProbe(void)
{
    float flat[2], copy[2], blend;
    uint8_t *pictures;
    bool same = false;

    sColourUnread = false;
    if (CtrSettings_GetInt("voxel_colour_read", 0) != 0 || !QueueLong()) return;
    pictures = linearAlloc(2u * COLOUR_PROBE_BYTES);
    if (pictures == NULL) return;
    memset(pictures, 0, COLOUR_PROBE_BYTES);
    memset(pictures + COLOUR_PROBE_BYTES, 1, COLOUR_PROBE_BYTES);
    GSPGPU_FlushDataCache(pictures, 2u * COLOUR_PROBE_BYTES);
    if (ColourProbeFrame(COLOUR_PROBE_PIECES, false, pictures) >= 0.0f
     && ColourProbeFrame(COLOUR_PROBE_PIECES, true, pictures + COLOUR_PROBE_BYTES) >= 0.0f)
    {
        GSPGPU_InvalidateDataCache(pictures, 2u * COLOUR_PROBE_BYTES);
        same = memcmp(pictures, pictures + COLOUR_PROBE_BYTES, COLOUR_PROBE_BYTES) == 0;
    }
    linearFree(pictures);
    /* (the clear and the frame's own are in all of them alike) */
    flat[0] = ColourProbeTime(COLOUR_PROBE_FLAT, false);
    flat[1] = ColourProbeTime(COLOUR_PROBE_FLAT, true);
    copy[0] = ColourProbeTime(COLOUR_PROBE_COPY, false);
    copy[1] = ColourProbeTime(COLOUR_PROBE_COPY, true);
    blend = ColourProbeTime(COLOUR_PROBE_BLEND, false);
    /* nothing of it left for a first frame to show */
    if (C3D_FrameBegin(0))
    {
        C3D_FrameBufClear(&sTop->frameBuf, C3D_CLEAR_COLOR, 0, 0);
        C2D_TargetClear(sLogical, 0);
        C3D_FrameEnd(0);
        if (sFrameQueue != NULL) gxCmdQueueWait(sFrameQueue, COLOUR_PROBE_WAIT);
    }
    sSceneOn = NULL;
    /* (an emulator's take no time) */
    sColourUnread = same && flat[0] > 0.1f && flat[1] > 0.0f && copy[1] > 0.0f && flat[1] < flat[0] * COLOUR_READ_GAIN
                 && copy[1] <= copy[0] * 1.01f;
    CtrLog_Write(CTR_LOG_VIDEO, "GPU: 400x240 flat %.2f ms, its colour unread %.2f; the picture copied %.2f, unread "
                 "%.2f, blended %.2f; pictures %s: colour %s under opaque draws",
                 (double)flat[0], (double)flat[1], (double)copy[0], (double)copy[1], (double)blend,
                 same ? "alike" : "UNLIKE", sColourUnread ? "unread" : "read");
}
