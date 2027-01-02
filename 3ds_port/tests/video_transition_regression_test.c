/* ROM-free host tests of actual video frame routing and transition quads. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "voxel_swoop.h"
#include "voxel_fly.h"
#include "3ds_field_zoom.h"
#include "transition_constants.inc"

#define VIDEO_PIECE static
#define CTR_FORCE_SLIDER 0.0f
#define CTR_SHOW_FPS 0
#define RENDER_RESERVE_MOST 1u
#define Min(a, b) ((a) < (b) ? (a) : (b))
typedef uint16_t u16;

/* Hardware and game-state boundaries. FrameVoxel and FrameOverlays below
 * are extracted unchanged, not duplicated in this test. */
static bool sStage, sCentred, sBattle, sWorldCleared, sTransition, sSwoopFieldObjs;
static bool sTopDark, sLookDown, sStereo;
static void *sSceneOn, *sTop, *sTopRight;
static unsigned sFieldMode, sRenderReserve, sNoHomeUntil;
static struct { unsigned frames; } sStats;
static struct { unsigned chunksMissing; } testStats;
static VoxelSwoop sSwoop;
static VoxelFly sFly;
static bool field = true, option, available = true, updateReady = true, warming, stale;
static bool terrainOmitted;
static bool zoomOption;
static CtrFieldZoom sFieldZoom;
static bool closeView;
static bool CtrCloseView_Wanted(void) { return closeView; }
static float sWorldZoom = 1.0f, sWorldOffX, sWorldOffY;
static uint64_t clockFrame = 1;
typedef struct {
    bool active, oldMap, noFade;
    float lift, rise, wisps, travel, dirX, dirZ;
} CtrVoxelFly;
static bool CtrGame_IsOverworld(void) { return field; }
static bool CtrSettings_Voxel(void) { return option; }
static int CtrSettings_GetInt(const char *key, int fallback)
{ return strcmp(key, "field_zoom") == 0 ? zoomOption : fallback; }
void FieldCamera_ZoomWindow(int *left, int *top)
{ *left = CTR_FIELD_ZOOM_LEFT; *top = CTR_FIELD_ZOOM_TOP; }
static bool CtrVoxel_IsAvailable(void) { return available; }
static bool CtrVoxel_Update(void) { return updateReady; }
static bool CtrVoxel_IsWarmingUp(void) { return warming; }
static bool FieldCamera_TerrainStale(void) { return stale; }
static void CtrVoxel_SetSwoop(float camera, float height, bool cards, bool shadows)
{
    (void)cards; (void)shadows;
    assert(isfinite(camera) && camera >= 0.0f && camera <= 1.0f);
    assert(isfinite(height) && height >= 0.0f && height <= 1.0f);
}
static void CtrVoxel_SetFly(const CtrVoxelFly *v) { assert(!v->active); }
static bool VoxelStereoWanted(void) { return false; }
static float VoxelStereoSlider(float v) { return v; }
static void CtrVoxel_SetStereo(float v) { assert(v == 0.0f); }
static bool CtrVoxel_GpuBound(void) { return false; }
static bool CtrVoxel_WideBackdrop(uint32_t *colour) { (void)colour; return false; }
static void WorldClearEarly(uint32_t colour) { (void)colour; }
static void TexelsWritten(void) {}
static void CtrFieldTerrain_NoteFrame(bool omit) { terrainOmitted = omit; }
static bool CtrGame_FieldPoison(void) { return false; }
static int PoisonVeil(void) { return 0; }
static void DrawNoHome(void *p) { (void)p; }
static void DrawPoisonVeil(void *p, int n) { (void)p; (void)n; }
static void FrameFly(const PresentFrame *f) { (void)f; }
static void DrawSwoopLight(void *p, const VoxelSwoopFrame *v) { (void)p; (void)v; }
static uint64_t CtrPlatform_FrameCount(void) { return clockFrame; }
#define CtrVoxel_GetStats() (&testStats)
static bool CtrTopPanel_Active(void) { return false; }
static void RenderTopPanel(bool stereo) { (void)stereo; }
static void CtrTopPanel_Idle(void) {}
static void CtrTopPanel_Tick(void) {}
static void HeldTopForget(void) {}
static void DrawLookDown(void *p) { (void)p; }
static int CtrPlatform_BattleSpeedBadge(void) { return 0; }
static void DrawSpeedBadge(void *p, int n) { (void)p; (void)n; }
static void BottomTransfer(void) {}
#include "transition_frames.inc"

static PresentFrame step(unsigned gameFrames, bool down)
{
    PresentFrame frame = {.down = down};
    clockFrame += gameFrames;
    ++sStats.frames;
    FrameVoxel(&frame);
    FrameOverlays(&frame);
    return frame;
}

static void toggle(bool target, unsigned speed, unsigned skipped)
{
    option = target;
    unsigned completed = 0, draws = 0, swaps = 0;
    bool last = !target;
    for (unsigned i = 0; i < 160; ++i)
    {
        /* Variable cadence emulates dropped presentations at higher speeds. */
        PresentFrame f = step(speed * (1u + (i % 3 == 0 ? skipped : 0)), false);
        assert(!f.blank && f.field);
        if (f.voxel != last) { ++swaps; last = f.voxel; }
        if (VoxelSwoop_Active(&sSwoop)) ++draws;
        else if (f.voxel == target)
        {
            completed = i + 1;
            break;
        }
    }
    assert(completed && draws && swaps == 1);
    assert(sFieldMode == (target ? FIELD_MODE_VOXEL : FIELD_MODE_PIXEL));
    for (unsigned i = 0; i < 15; ++i)
    {
        PresentFrame f = step(speed, false);
        assert(!VoxelSwoop_Active(&sSwoop) && f.voxel == target && !f.blank);
        assert(terrainOmitted == target);
    }
}

static void runtime_test(void)
{
    sFieldMode = FIELD_MODE_PIXEL;
    for (unsigned speed = 1; speed <= 5; ++speed)
        for (unsigned skipped = 0; skipped <= 2; ++skipped)
        {
            toggle(true, speed, skipped);
            toggle(false, speed, skipped);
        }

    /* First voxel frame unavailable: keep the usable 2D field, not black.
     * When the world arrives, hold the crossfade while chunks are missing. */
    option = true; updateReady = false; warming = true;
    for (unsigned i = 0; i < 5; ++i)
    {
        PresentFrame f = step(5, false);
        assert(!f.voxel && !f.blank && !VoxelSwoop_Active(&sSwoop));
    }
    updateReady = true; testStats.chunksMissing = 12;
    for (unsigned i = 0; i < 5; ++i)
    {
        PresentFrame f = step(5, false);
        assert(f.voxel && sSwoop.phase == VOXEL_SWOOP_FLASH_IN && sSwoop.frame == 0);
        assert(!terrainOmitted);
    }
    /* Limiting the wait prevents a permanently missing chunk freezing the view. */
    for (unsigned i = 0; i < VOXEL_SWOOP_HOLD_FRAMES + 100; ++i) step(5, false);
    assert(!VoxelSwoop_Active(&sSwoop) && sFieldMode == FIELD_MODE_VOXEL);
    testStats.chunksMissing = 0; warming = false;
    option = false;
    step(5, false); assert(VoxelSwoop_Active(&sSwoop));
    /* World disappears during an outgoing swoop. Stale terrain is suppressed. */
    available = false; stale = true;
    PresentFrame lost = step(5, false);
    assert(lost.blank && !lost.voxel);
    stale = false;
    step(5, false);
    for (unsigned i = 0; i < 15; ++i) step(5, false);
    assert(!VoxelSwoop_Active(&sSwoop) && sFieldMode == FIELD_MODE_PIXEL);
    /* Leaving the overworld cancels in-flight transitions, including menus. */
    available = option = true;
    step(5, false); assert(VoxelSwoop_Active(&sSwoop));
    field = false;
    step(5, false);
    assert(sFieldMode == FIELD_MODE_NONE && !VoxelSwoop_Active(&sSwoop));
    field = true;
    step(5, false); assert(sFieldMode == FIELD_MODE_VOXEL);
    puts("PASS actual FrameVoxel/FrameOverlays: 30 bidirectional speed/cadence transitions, warmup, hold timeout, stale terrain and cancellation");
}

/* The 2D field at twice its size: the voxel world and its swoop only ever
 * meet it at 1:1, both ways, whatever is toggled on the way. */
static void zoom_step(unsigned frames)
{
    PresentFrame f = step(frames, false);

    assert(!f.blank);
    assert(sWorldZoom >= 1.0f && sWorldZoom <= 2.0f);
    if (f.voxel || VoxelSwoop_Active(&sSwoop))
        assert(sWorldZoom == 1.0f && sWorldOffX == 0.0f && sWorldOffY == 0.0f);
}

static void zoom_test(void)
{
    option = false;
    for (unsigned i = 0; i < 200; ++i) step(1, false);
    assert(sFieldMode == FIELD_MODE_PIXEL && sWorldZoom == 1.0f);
    for (unsigned speed = 1; speed <= 5; ++speed)
    {
        unsigned seen = 0;

        /* The option itself eases, and rests on whole pixels. */
        zoomOption = true;
        for (unsigned i = 0; i < 40; ++i)
        {
            float was = sWorldZoom;

            zoom_step(speed);
            assert(sWorldZoom >= was);
            seen += sWorldZoom > 1.0f && sWorldZoom < 2.0f;
        }
        assert(seen != 0 && sWorldZoom == 2.0f);
        assert(sWorldOffX == -200.0f && sWorldOffY == -98.0f);
        /* To the voxel world: back to 1:1 first, the swoop after. */
        option = true;
        zoom_step(speed);
        assert(!VoxelSwoop_Active(&sSwoop) && sWorldZoom > 1.0f);
        for (unsigned i = 0; i < 200; ++i) zoom_step(speed);
        assert(sFieldMode == FIELD_MODE_VOXEL && !VoxelSwoop_Active(&sSwoop));
        /* And back: the swoop, then in to twice the size. */
        option = false;
        zoom_step(speed);
        assert(VoxelSwoop_Active(&sSwoop));
        for (unsigned i = 0; i < 200; ++i) zoom_step(speed);
        assert(sFieldMode == FIELD_MODE_PIXEL && sWorldZoom == 2.0f);
        /* Changed back before it reached 1:1: no swoop at all. */
        option = true;
        zoom_step(1);
        zoom_step(1);
        option = false;
        for (unsigned i = 0; i < 60; ++i)
        {
            zoom_step(1);
            assert(!VoxelSwoop_Active(&sSwoop) && sFieldMode == FIELD_MODE_PIXEL);
        }
        assert(sWorldZoom == 2.0f);
        zoomOption = false;
        for (unsigned i = 0; i < 40; ++i) zoom_step(speed);
        assert(sWorldZoom == 1.0f);
    }
    /* A battle's transition holds it; back from anywhere, it is there at once. */
    zoomOption = true;
    zoom_step(3);
    {
        float was = sWorldZoom;

        sTransition = true;
        zoom_step(3);
        assert(sWorldZoom == was);
        sTransition = false;
    }
    field = false;
    step(1, false);
    field = true;
    zoom_step(1);
    assert(sWorldZoom == 2.0f);
    zoomOption = false;
    field = false;
    step(1, false);
    field = true;
    zoom_step(1);
    assert(sWorldZoom == 1.0f);
    /* An area that wants a close view, the option at x1: twice the size as
     * its map comes up, 1:1 under the voxel world there, and 1:1 again as
     * the map after it does. */
    closeView = true;
    field = false;
    step(1, false);
    field = true;
    zoom_step(1);
    assert(sWorldZoom == 2.0f);
    option = true;
    for (unsigned i = 0; i < 200; ++i) zoom_step(1);
    assert(sFieldMode == FIELD_MODE_VOXEL && sWorldZoom == 1.0f);
    option = false;
    for (unsigned i = 0; i < 200; ++i) zoom_step(1);
    assert(sFieldMode == FIELD_MODE_PIXEL && sWorldZoom == 2.0f);
    /* The map may change only once the field is back: at once all the same. */
    for (unsigned i = 0; i < 4; ++i)
    {
        closeView = !closeView;
        zoom_step(1);
        assert(sWorldZoom == (closeView ? 2.0f : 1.0f));
    }
    closeView = false;
    zoom_step(1);
    assert(sWorldZoom == 1.0f);
    puts("PASS actual FieldZoomFrame: eases with the option, 1:1 under the voxel world and its swoop, cancelled, held and cut");
}

/* Capture actual Citro2D quads into a software nearest-sampling oracle. The
 * synthetic surfaces encode their source coordinates, not game artwork.
 * This checks screen coverage, texture addressing, and ordering; it does
 * not claim to emulate the 3DS filter or blending hardware. */
typedef struct { unsigned width, height; uint32_t *pixels; } C3D_Tex;
typedef struct { u16 width, height; float left, top, right, bottom; } Tex3DS_SubTexture;
typedef struct { C3D_Tex *tex; const Tex3DS_SubTexture *subtex; } C2D_Image;
typedef struct { uint32_t colour; float amount; } C2D_ImageTint;
static uint32_t logical[512 * 256], scene[SCENE_W * SCENE_H];
static C3D_Tex sSurface = {512, 256, logical}, sSceneTex = {SCENE_W, SCENE_H, scene};
static uint16_t sLineRegs[CTR_GBA_LINES][CTR_LINE_REGS];
static uint32_t screen[CTR_GAME_WIDTH * CTR_GAME_HEIGHT];
static unsigned cover[CTR_GAME_WIDTH * CTR_GAME_HEIGHT];
static float sOffX, sOffY;
#define GPU_BLEND_ADD 0
#define GPU_ONE 1
#define GPU_CONSTANT_ALPHA 2
#define GPU_ZERO 3
static void C2D_Flush(void) {}
static void BlendForget(void) {}
static void C3D_AlphaBlend(int a,int b,int c,int d,int e,int f)
{ (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; }
static void C3D_BlendingColor(unsigned n) { (void)n; }
static uint32_t C2D_Color32(unsigned r,unsigned g,unsigned b,unsigned a)
{ return r | g << 8 | b << 16 | a << 24; }
static void C2D_PlainImageTint(C2D_ImageTint *t, uint32_t colour, float amount)
{ t->colour = colour; t->amount = amount; }
static void C2D_DrawImageAt(C2D_Image im, float x, float y, float z,
                            const C2D_ImageTint *t, float sx, float sy)
{
    (void)z;
    const Tex3DS_SubTexture *r = im.subtex;
    float w = r->width * sx, h = r->height * sy;
    assert(x >= 0 && y >= 0 && x + w <= CTR_GAME_WIDTH + 0.001f
           && y + h <= CTR_GAME_HEIGHT + 0.001f && w > 0 && h > 0);
    assert(r->left >= 0 && r->right <= 1 && r->left <= r->right);
    assert(r->bottom >= 0 && r->top <= 1 && r->bottom <= r->top);
    if (t) assert(t->amount > 0 && t->amount <= 1);
    /* Coordinates at integer boundaries are sampled with a small epsilon so
     * exact texel boundaries are deterministic on different host compilers. */
    for (unsigned py = 0; py < CTR_GAME_HEIGHT; ++py)
        for (unsigned px = 0; px < CTR_GAME_WIDTH; ++px)
        {
            const float dx = px + 0.5f - x, dy = py + 0.5f - y;
            if (dx < 0 || dy < 0 || dx >= w || dy >= h) continue;
            unsigned tx = (unsigned)floorf((r->left + dx / w * (r->right - r->left)) * im.tex->width + 0.0001f);
            unsigned ty = (unsigned)floorf((1 - r->top + dy / h * (r->top - r->bottom)) * im.tex->height + 0.0001f);
            assert(tx < im.tex->width && ty < im.tex->height);
            unsigned at = py * CTR_GAME_WIDTH + px;
            screen[at] = im.tex->pixels[ty * im.tex->width + tx];
            ++cover[at];
        }
}
#include "transition_geometry.inc"

static uint32_t marker(unsigned x, unsigned y) { return 1 + x + 512u * y; }
static void clear_screen(void)
{
    memset(cover, 0, sizeof(cover));
    memset(screen, 0, sizeof(screen));
}

static void geometry_test(void)
{
    /* Field bands with positive and negative offsets, leaving uncovered
     * margins rather than sampling padding or wrapping. */
    for (unsigned y = 0; y < 256; ++y)
        for (unsigned x = 0; x < 512; ++x) logical[y * 512 + x] = marker(x, y);
    for (unsigned y = 0; y < CTR_GBA_LINES; ++y)
    {
        sLineRegs[y][(0x14 - CTR_LINE_REG_FIRST) / 2] = y < 40 ? 0 : y < 80 ? 3 : -5;
        sLineRegs[y][(0x16 - CTR_LINE_REG_FIRST) / 2] = y < 80 ? 0 : 7;
    }
    clear_screen(); TransitionField();
    for (int y = 0; y < CTR_GAME_HEIGHT; ++y)
        for (int x = 0; x < CTR_GAME_WIDTH; ++x)
        {
            int sourceX = x + (y < 60 ? 0 : y < 120 ? 5 : -8);
            int sourceY = y + (y < 120 ? 0 : 11);
            bool valid = sourceX >= 0 && sourceX < CTR_GAME_WIDTH && sourceY < CTR_GAME_HEIGHT;
            unsigned at = (unsigned)y * CTR_GAME_WIDTH + (unsigned)x;
            assert(cover[at] == (unsigned)valid);
            assert(screen[at] == (valid ? marker(sourceX, sourceY) : 0));
        }

    /* Compose the source halves using production placement. Padding is
     * sentinel zero. A missing overlap, wrong half offset or seam shows up. */
    for (int half = 0; half < 2; ++half)
    {
        int first, end;
        TransitionHalf(half, &first, &end);
        assert(first == (half ? 79 : 0) && end == (half ? 160 : 81));
        for (int y = first; y < end; ++y)
            for (int x = 0; x < 240; ++x)
                for (int dy = 0; dy < 2; ++dy)
                    for (int dx = 0; dx < 2; ++dx)
                    {
                        int tx = (int)sOffX + 2 * x + dx, ty = (int)sOffY + 2 * y + dy;
                        assert(tx >= 0 && tx < SCENE_W && ty >= 0 && ty < SCENE_H);
                        scene[ty * SCENE_W + tx] = marker(x, y);
                    }
    }
    memset(sLineRegs, 0, sizeof(sLineRegs));
    /* Brightness changes immediately around the seam and at odd rows;
     * these split the picture into fractional-pixel-height bands. */
    for (unsigned y = 0; y < CTR_GBA_LINES; ++y)
    {
        sLineRegs[y][(0x50 - CTR_LINE_REG_FIRST) / 2] = (2u << 6) | 1;
        sLineRegs[y][(0x54 - CTR_LINE_REG_FIRST) / 2] = y % 3 == 0 ? 31 : 4;
    }
    assert(TransitionBandAt(0, 1).bright == 1.0f);
    assert(TransitionBandAt(1, 1).bright == 0.25f);
    assert(TransitionBandAt(1, 2).bright == 0.0f);
    clear_screen(); TransitionPicture();
    for (unsigned y = 0; y < CTR_GAME_HEIGHT; ++y)
        for (unsigned x = 0; x < CTR_GAME_WIDTH; ++x)
        {
            unsigned gx = x < 20 ? 0 : x >= 380 ? 239 : (2 * (x - 20) + 1) / 3;
            unsigned gy = (2 * y + 1) / 3;
            unsigned at = y * CTR_GAME_WIDTH + x;
            assert(cover[at] == 1);
            assert(screen[at] == marker(gx, gy));
        }
    puts("PASS actual TransitionField/Half/Picture: 192000 pixel coverage and source-coordinate checks (clipping, margins, brightness bands and seam)");
}

int main(void)
{
    runtime_test();
    zoom_test();
    geometry_test();
    return 0;
}
