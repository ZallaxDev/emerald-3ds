/*
 * The Pokédex on the top screen, native side (3ds_dex_top.h): the picture
 * and backdrop textures and the device drawn around them.
 *
 * What the game side hands over is kept in plain buffers here and written
 * into the textures only inside the frame (CtrDexTop_Upload), once
 * C3D_FrameBegin has waited for the GPU to finish the last one: the GPU never
 * reads a texture half written. The textures are made when the Pokédex is
 * first drawn and given back as soon as it is not (CtrDexTop_Idle).
 *
 * With OPTIONS' 3D POKéMON on and the 3D slider up, a Pokémon that has
 * depth planes (3ds_stereo_mon.h) stands in the window as its stack of
 * planes, as it does in a battle, rather than as one flat card: the planes
 * are prepared on the first upload. The game already holds the previous
 * selection while the list scrolls.
 */
#include <3ds.h>
#include <citro2d.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "3ds_video.h"
#include "3ds_log.h"
#include "3ds_dex_top.h"
#ifdef CTR_STEREO_BATTLE
#include "3ds_platform.h"
#include "3ds_stereo_mon.h"
#include "3ds_stereo_gate.h"
#endif

#define DIM CTR_DEX_TOP_DIM
#define FRAMES CTR_DEX_TOP_FRAMES
#define BACKDROP_W CTR_DEX_TOP_BACKDROP_W
#define BACKDROP_H CTR_DEX_TOP_BACKDROP_H
/* The picture texture: the frames one under the other. */
#define PICTURE_TEX_H (FRAMES * DIM)

/* The screen window on the top screen, and the picture in it at 2x (every
 * GBA pixel an exact 2x2), its middle at (WIN_CX, PICTURE_CY). */
#define WIN_X 106
#define WIN_Y 22
#define WIN_W 264
#define WIN_H 178
#define WIN_CX (WIN_X + WIN_W / 2)
#define PICTURE_SCALE 2.0f
#define PICTURE_CY 108.0f
/* With the 3D slider up the device has depth, in screen pixels per eye at
 * the slider's top (+ towards the viewer): its shell and the screen's bezel
 * on the screen's own plane, the buttons standing out of it - the wheel
 * low, its blue centre cupped inward - and what the device's screen shows
 * sunk behind the bezel like a real screen behind its glass: the terrain
 * far back, the Pokémon in front of it but still inside. */
#define PICTURE_DEPTH (-1.0f)
#define BACKDROP_DEPTH (-3.5f)
#define GLASS_DEPTH (-1.5f)
#define WHEEL_DEPTH 1.2f
#define HUB_FLOOR_DEPTH (WHEEL_DEPTH - 4.0f)
#define BUTTON_DEPTH 1.0f
#define PILL_DEPTH 1.5f
#define HINGE_DEPTH 1.0f
/* The backdrop's magnification in the window, and where the opponent's
 * mound is in it (the battle stands the opponent there): under the
 * Pokémon's feet. */
#define BACKDROP_SCALE 1.6f
#define BACKDROP_MOUND_X 176
#define BACKDROP_MOUND_Y 76

/* What the game side handed over. */
static bool sActive;
static uint16_t sNational;
static unsigned sFrames;
static uint16_t sPicture[FRAMES][DIM * DIM];
static char sName[CTR_DEX_TOP_NAME];
static uint16_t sBackdrop[BACKDROP_H][BACKDROP_W];
static unsigned sBackdropRows;
/* The sky: the backdrop's top-left pixel, for the window above it. */
static uint32_t sSky;

/* The textures, and whether they hold what was handed over. */
static C3D_Tex sPictureTex, sBackdropTex;
static bool sTexAllocated, sTexFailLogged;
/* Frames to wait before trying to make them again after linear memory ran
 * short: a moment's shortage does not take the device away for the session. */
#define TEX_RETRY_FRAMES 120
static unsigned sTexRetry;
static bool sPictureDirty, sBackdropDirty, sBackdropShown;
static uint32_t sTick;
/* The picture's pose (CtrDexTop_Pose). */
static struct { int dx, dy; float a, b, c, d; bool hidden, second; } sPose = {0, 0, 1.0f, 0.0f, 0.0f, 1.0f, false, false};

void CtrDexTop_Pose(int dx, int dy, float a, float b, float c, float d, bool hidden, bool second)
{
    /* A matrix that folds the picture flat is no pose to draw. */
    if (fabsf(a * d - b * c) < 0.00001f) { a = d = 1.0f; b = c = 0.0f; }
    sPose.dx = dx; sPose.dy = dy;
    sPose.a = a; sPose.b = b; sPose.c = c; sPose.d = d;
    sPose.hidden = hidden;
    sPose.second = second;
}

/* One card of the picture (the flat one, or a plane) with its top-left
 * corner at (x, y) at rest, in its pose: plain, a whole-pixel draw; else
 * through the sprite's matrix inverted about the picture's middle, as the
 * battle draws its planes (3ds_stereo_battle.c). */
static void DrawCard(C2D_Image image, float x, float y)
{
    const bool plain = sPose.a == 1.0f && sPose.b == 0.0f && sPose.c == 0.0f && sPose.d == 1.0f;

    if (sPose.hidden) return;
    x += sPose.dx * PICTURE_SCALE;
    y += sPose.dy * PICTURE_SCALE;
    if (plain)
    {
        C2D_DrawImageAt(image, x, y, 0, NULL, PICTURE_SCALE, PICTURE_SCALE);
        return;
    }
    {
        const float det = sPose.a * sPose.d - sPose.b * sPose.c;
        const float ia = sPose.d / det * PICTURE_SCALE, ib = -sPose.b / det * PICTURE_SCALE;
        const float ic = -sPose.c / det * PICTURE_SCALE, id = sPose.a / det * PICTURE_SCALE;
        const float cx = x + DIM / 2 * PICTURE_SCALE, cy = y + DIM / 2 * PICTURE_SCALE;
        C3D_Mtx saved, m, view;

        C2D_ViewSave(&saved);
        Mtx_Identity(&m);
        m.r[0] = FVec4_New(ia, ib, 0, roundf(cx - (ia + ib) * DIM / 2.0f));
        m.r[1] = FVec4_New(ic, id, 0, roundf(cy - (ic + id) * DIM / 2.0f));
        Mtx_Multiply(&view, &saved, &m);
        C2D_ViewRestore(&view);
        C2D_DrawImageAt(image, 0, 0, 0, NULL, 1.0f, 1.0f);
        C2D_Flush();
        C2D_ViewRestore(&saved);
    }
}

#ifdef CTR_STEREO_BATTLE
/* The picture's planes: PLANE_GROUPS cards a frame, each a 64x64 tile of a
 * 128x256 texture (64 KiB), two across; the frames' tiles one after the
 * other. */
#define PLANE_GROUPS 4
#define PLANES_TEX_W (2 * DIM)
#define PLANES_TEX_H (FRAMES * PLANE_GROUPS / 2 * DIM)
/* Pixels of the planes behind carried on each card, and the plane at the
 * picture's own depth (3ds_stereo_battle.c SKIRT, PIVOT_FRACTION). */
#define PLANES_SKIRT 2
/* Fixed AROUND pivot and full-slider spread in screen pixels per eye. */
#define DEX_PIVOT 0.62f
#define DEX_SPREAD 3.0f

static C3D_Tex sPlanesTex;
static bool sPlanesTexAllocated, sPlanesTexFailed;
/* Which Pokémon's planes the texture holds (0 none), how many cards a
 * frame, and how long the one shown has been. */
static uint16_t sPlanesNational;
static unsigned sPlanesGroups;
static uint8_t sPlanesData[FRAMES * DIM * DIM / 2];
static uint8_t sPlanesGroupMap[DIM * DIM];

/* Compose once per selection before either eye draws. */
static void PlanesUpdate(void)
{
    const CtrStereoMonHeader *header;
    CtrStereoMonHeader hdr;
    unsigned groups;

    if (sNational == 0 || sFrames == 0 || sPlanesTexFailed || sPlanesNational == sNational) return;
    /* Tried once for this Pokémon, whatever comes of it. */
    sPlanesNational = sNational;
    sPlanesGroups = 0;
    if (!CtrStereoBattle_Enabled() || !CtrStereoMon_Load() || !CtrStereoMon_Has(sNational)) return;
    header = CtrStereoMon_Header();
    if (header == NULL || header->planes < 2 || header->entryBytes > sizeof(sPlanesData)
     || !CtrStereoMon_PlanesFor(sNational, sPlanesData, sizeof(sPlanesData)))
        return;
    if (!sPlanesTexAllocated)
    {
        if (!C3D_TexInit(&sPlanesTex, PLANES_TEX_W, PLANES_TEX_H, GPU_RGBA5551))
        {
            sPlanesTexFailed = true;
            CtrLog_Write(CTR_LOG_ERROR, "Pokedex top: no linear memory for the planes (free=%lu)",
                         (unsigned long)linearSpaceFree());
            return;
        }
        C3D_TexSetFilter(&sPlanesTex, GPU_NEAREST, GPU_NEAREST);
        C3D_TexSetWrap(&sPlanesTex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
        sPlanesTexAllocated = true;
    }
    hdr = *header;
    groups = hdr.planes < PLANE_GROUPS ? hdr.planes : PLANE_GROUPS;
    memset(sPlanesTex.data, 0, PLANES_TEX_W * PLANES_TEX_H * sizeof(uint16_t));
    for (unsigned f = 0; f < sFrames; ++f)
    {
        CtrStereoMon_GroupFrame(sPlanesData, &hdr, f, groups, sPlanesGroupMap);
        for (unsigned g = 0; g < groups; ++g)
        {
            unsigned tile = f * PLANE_GROUPS + g;

            CtrStereoMon_ComposeGroupedTile(sPicture[f], sPlanesGroupMap, g, sPlanesTex.data, PLANES_TEX_W,
                                            (tile % 2) * DIM, (tile / 2) * DIM, PLANES_SKIRT);
        }
    }
    C3D_TexFlush(&sPlanesTex);
    sPlanesGroups = groups;
}
#endif

void CtrDexTop_Show(uint16_t national, const uint16_t *picture, unsigned frames, const char *name)
{
    if (!sActive) sTick = 0;
    sActive = true;
    sNational = picture != NULL && frames > 0 ? national : 0;
    sFrames = sNational ? (frames > FRAMES ? FRAMES : frames) : 0;
    if (sFrames) memcpy(sPicture, picture, sFrames * sizeof(sPicture[0]));
    snprintf(sName, sizeof(sName), "%s", sNational && name ? name : "");
    sPictureDirty = true;
    CtrDexTop_Pose(0, 0, 1.0f, 0.0f, 0.0f, 1.0f, false, false);
#ifdef CTR_STEREO_BATTLE
    /* Another picture: its planes are not in yet. */
    sPlanesNational = 0;
    sPlanesGroups = 0;
#endif
    /* The backdrop is kept: the game side sends a new one (BackdropBegin)
     * when this Pokémon's terrain is not the last one's. */
}

bool CtrDexTop_BackdropComplete(void)
{
    return sBackdropRows == BACKDROP_H;
}

void CtrDexTop_BackdropBegin(void)
{
    sBackdropRows = 0;
    sBackdropDirty = sBackdropShown = false;
}

void CtrDexTop_BackdropRow(unsigned y, const uint16_t *row)
{
    if (y >= BACKDROP_H || row == NULL) return;
    if (y == 0)
        sSky = C2D_Color32(((row[0] >> 11) & 31) * 255 / 31, ((row[0] >> 6) & 31) * 255 / 31,
                           ((row[0] >> 1) & 31) * 255 / 31, 255);
    memcpy(sBackdrop[y], row, sizeof(sBackdrop[y]));
    if (++sBackdropRows == BACKDROP_H) sBackdropDirty = true;
}

void CtrDexTop_Hide(void) { sActive = false; }
bool CtrDexTop_Active(void) { return sActive; }

static bool TexturesReady(void)
{
    if (sTexAllocated) return true;
    if (sTexRetry != 0)
    {
        --sTexRetry;
        return false;
    }
    if (!C3D_TexInit(&sPictureTex, DIM, PICTURE_TEX_H, GPU_RGBA5551))
    {
        sTexRetry = TEX_RETRY_FRAMES;
        if (!sTexFailLogged)
            CtrLog_Write(CTR_LOG_ERROR, "Pokedex top: no linear memory for its picture (free=%lu)",
                         (unsigned long)linearSpaceFree());
        sTexFailLogged = true;
        return false;
    }
    if (!C3D_TexInit(&sBackdropTex, BACKDROP_W, BACKDROP_H, GPU_RGBA5551))
    {
        C3D_TexDelete(&sPictureTex);
        sTexRetry = TEX_RETRY_FRAMES;
        if (!sTexFailLogged)
            CtrLog_Write(CTR_LOG_ERROR, "Pokedex top: no linear memory for its backdrop (free=%lu)",
                         (unsigned long)linearSpaceFree());
        sTexFailLogged = true;
        return false;
    }
    sTexFailLogged = false;
    C3D_TexSetFilter(&sPictureTex, GPU_NEAREST, GPU_NEAREST);
    C3D_TexSetWrap(&sPictureTex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
    C3D_TexSetFilter(&sBackdropTex, GPU_LINEAR, GPU_LINEAR);
    C3D_TexSetWrap(&sBackdropTex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
    sTexAllocated = true;
    /* Fresh memory: whatever was handed over goes in again. */
    sPictureDirty = true;
    sBackdropDirty = sBackdropRows == BACKDROP_H;
    sBackdropShown = false;
    return true;
}

void CtrDexTop_Upload(void)
{
    if (!sActive || !TexturesReady()) return;
    ++sTick;
    if (sPictureDirty)
    {
        uint16_t *texels = sPictureTex.data;

        /* Every texel written: a missing frame is transparent. */
        memset(texels, 0, DIM * PICTURE_TEX_H * sizeof(uint16_t));
        for (unsigned f = 0; f < sFrames; ++f)
            for (unsigned y = 0; y < DIM; ++y)
                for (unsigned x = 0; x < DIM; ++x)
                    texels[CtrVideo_Texel(x, f * DIM + y, DIM)] = sPicture[f][y * DIM + x];
        C3D_TexFlush(&sPictureTex);
        sPictureDirty = false;
    }
#ifdef CTR_STEREO_BATTLE
    PlanesUpdate();
#endif
    if (sBackdropDirty)
    {
        uint16_t *texels = sBackdropTex.data;

        for (unsigned y = 0; y < BACKDROP_H; ++y)
            for (unsigned x = 0; x < BACKDROP_W; ++x)
                texels[CtrVideo_Texel(x, y, BACKDROP_W)] = sBackdrop[y][x];
        C3D_TexFlush(&sBackdropTex);
        sBackdropDirty = false;
        sBackdropShown = true;
    }
}

void CtrDexTop_Idle(void)
{
    /* Not shown: the next time it is, the textures are tried at once. */
    sTexRetry = 0;
    if (!sTexAllocated) return;
    C3D_TexDelete(&sPictureTex);
    C3D_TexDelete(&sBackdropTex);
    sTexAllocated = false;
#ifdef CTR_STEREO_BATTLE
    if (sPlanesTexAllocated) C3D_TexDelete(&sPlanesTex);
    sPlanesTexAllocated = sPlanesTexFailed = false;
    sPlanesNational = 0;
    sPlanesGroups = 0;
#endif
}

/* ── Text: a 3x5 font, drawn as rectangles ──────────────────────────── */

#define GLYPH_PIXEL 2

static const char *const sGlyphs[] = {
    "111101101101111", "010110010010111", "111001111100111", "111001111001111", "101101111001001",
    "111100111001111", "111100111101111", "111001001001001", "111101111101111", "111101111001111",
    "010101111101101", "110101110101110", "111100100100111", "110101101101110", "111100111100111",
    "111100111100100", "111100101101111", "101101111101101", "111010010010111", "001001001101111",
    "101101110101101", "100100100100111", "101111111101101", "110101101101101", "111101101101111",
    "111101111100100", "111101101111001", "110101110101101", "111100111001111", "111010010010010",
    "101101101101111", "101101101101010", "101101111111101", "101101010101101", "101101010010010",
    "111001010100111",
    /* . - */
    "000000000000010", "000000111000000",
};

static int GlyphOf(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'Z') return 10 + c - 'A';
    if (c == '.') return 36;
    if (c == '-') return 37;
    return -1;
}

static void DrawText(float x, float y, const char *text, uint32_t colour)
{
    for (; *text; ++text, x += 4 * GLYPH_PIXEL)
    {
        int g = GlyphOf(*text);

        if (g < 0) continue;
        for (unsigned p = 0; p < 15; ++p)
            if (sGlyphs[g][p] == '1')
                C2D_DrawRectSolid(x + (p % 3) * GLYPH_PIXEL, y + (p / 3) * GLYPH_PIXEL, 0, GLYPH_PIXEL, GLYPH_PIXEL,
                                  colour);
    }
}

/* ── The device ─────────────────────────────────────────────────────── */

/* This eye's shift of something `depth` screen pixels out of the screen
 * (behind it when negative). The two eyes' difference is rounded as one and
 * shared between them, so a small depth still shows at a low slider
 * (3ds_stereo_gate.h does the same for the planes). */
static float EyeShift(float sign, float slider, float depth)
{
    int n, l;

    if (sign == 0.0f) return 0.0f;
    n = (int)lroundf(2.0f * slider * depth);
    l = n >= 0 ? (n + 1) / 2 : -((-n) / 2);
    return sign > 0.0f ? (float)l : (float)-(n - l);
}

/* A disc of stacked two-pixel bars (the ellipse primitive draws a box in
 * the emulator), what of it is on the screen. */
static void Disc(float cx, float cy, float r, uint32_t colour)
{
    for (int dy = -(int)r; dy < (int)r; dy += 2)
    {
        float mid = dy + 1.0f, half;

        if (cy + dy + 2 <= 0 || cy + dy >= CTR_GAME_HEIGHT) continue;
        half = sqrtf(r * r - mid * mid);
        C2D_DrawRectSolid(cx - half, cy + dy, 0, 2 * half, 2, colour);
    }
}

/* Each concentric ring has its own disparity. Share vertices across both
 * eyes and let Citro2D interpolate light across the triangles. */
typedef struct { float r, y, depth; uint32_t colour; } DexRing;
#define DEX_SEG 24
static void Relief(float x, float y, float eye, const DexRing *rings, unsigned count)
{
    static float u[DEX_SEG + 1], v[DEX_SEG + 1];
    static bool ready;
    if (!ready)
    {
        for (int i = 0; i < DEX_SEG; ++i)
        {
            float a = i * (6.28318530718f / DEX_SEG);
            u[i] = cosf(a);
            v[i] = sinf(a);
        }
        u[DEX_SEG] = u[0];
        v[DEX_SEG] = v[0];
        ready = true;
    }
    for (unsigned j = 1; j < count; ++j)
    {
        DexRing a = rings[j - 1], b = rings[j];
        float ax = x + eye * a.depth, bx = x + eye * b.depth;
        float ay = y + a.y, by = y + b.y;
        const int step = rings[0].r <= 7 ? 2 : 1;
        for (int i = 0; i < DEX_SEG; i += step)
        {
            float x0 = ax + a.r*u[i], y0 = ay + a.r*v[i];
            float x1 = ax + a.r*u[i+step], y1 = ay + a.r*v[i+step];
            float x2 = bx + b.r*u[i], y2 = by + b.r*v[i];
            float x3 = bx + b.r*u[i+step], y3 = by + b.r*v[i+step];
            C2D_DrawTriangle(x0,y0,a.colour, x1,y1,a.colour, x2,y2,b.colour, 0);
            if (b.r > 0)
                C2D_DrawTriangle(x2,y2,b.colour, x1,y1,a.colour, x3,y3,b.colour, 0);
        }
    }
}

/* A lozenge: a bar with round ends. */
static void Pill(float x, float y, float w, float h, uint32_t colour)
{
    Disc(x + h / 2, y + h / 2, h / 2, colour);
    Disc(x + w - h / 2, y + h / 2, h / 2, colour);
    C2D_DrawRectSolid(x + h / 2, y, 0, w - h, h, colour);
}

/*
 * The Pokédex as the device itself, the Hoenn one lying open, seen from so
 * near that its screen takes most of the top screen: the red shell, the
 * dark panel across it with the screen window in it, the hinge down the
 * right edge; at the left the great white wheel with its blue middle,
 * most of it off the screen's edge, the small light above it and the green
 * button under it, and the two white keys on the shell below the panel. In
 * the window the species' terrain and its front picture, its name on a
 * strip along the bottom.
 *
 * Everything that stands out of the shell casts its own dark side under it
 * (the device is lit from the top left), and with the 3D slider up stands
 * out of the screen by its depth above; the window's content lies behind
 * its bezel.
 */
void CtrDexTop_DrawEye(float sign, float slider)
{
    const uint32_t red = C2D_Color32(226, 30, 40, 255), redDark = C2D_Color32(158, 16, 26, 255);
    const uint32_t redLight = C2D_Color32(246, 84, 78, 255);
    const uint32_t panel = C2D_Color32(36, 36, 40, 255), panelEdge = C2D_Color32(18, 18, 20, 255);
    const uint32_t panelLight = C2D_Color32(70, 70, 76, 255);
    const uint32_t black = C2D_Color32(16, 16, 18, 255), white = C2D_Color32(238, 238, 238, 255);
    const uint32_t whiteShade = C2D_Color32(200, 202, 208, 255);
    const int x0 = WIN_X, y0 = WIN_Y, w = WIN_W, h = WIN_H;
    /* The panel: from the shell's top strip down to above the keys. */
    const int panelY = 12, panelH = 198;

    if (!sActive) return;
    if (slider < 0.0f) slider = 0.0f;
    if (slider > 1.0f) slider = 1.0f;
    /* The shell, lit from the top left, a lighter edge along its top. */
    C2D_DrawRectangle(0, 0, 0, CTR_GAME_WIDTH, CTR_GAME_HEIGHT, redLight, red, red, redDark);
    C2D_DrawRectSolid(0, 0, 0, CTR_GAME_WIDTH, 2, redLight);
    /* The panel let into it: a dark lip above, a light one below. */
    C2D_DrawRectSolid(0, panelY - 2, 0, CTR_GAME_WIDTH, 2, redDark);
    C2D_DrawRectSolid(0, panelY, 0, CTR_GAME_WIDTH, panelH, panel);
    C2D_DrawRectSolid(0, panelY + panelH, 0, CTR_GAME_WIDTH, 2, redLight);
    /* The window's bezel, sunk into the panel: dark along its top and left
     * (the lip's shadow), lit along its bottom and right. */
    C2D_DrawRectSolid(x0 - 4, y0 - 4, 0, w + 8, h + 8, panelEdge);
    C2D_DrawRectSolid(x0 - 1, y0 + h, 0, w + 5, 4, panelLight);
    C2D_DrawRectSolid(x0 + w, y0 - 1, 0, 4, h + 5, panelLight);
    C2D_DrawRectSolid(x0, y0, 0, w, h, C2D_Color32(150, 190, 120, 255));
    {
        /* The hinge down the right edge: a red barrel standing a little
         * out of the shell. */
        const float hx = 382 + EyeShift(sign, slider, HINGE_DEPTH);

        C2D_DrawRectSolid(hx - 2, 0, 0, 3, CTR_GAME_HEIGHT, redDark);
        C2D_DrawRectSolid(hx + 1, 0, 0, 24, CTR_GAME_HEIGHT, red);
        C2D_DrawRectSolid(hx + 4, 0, 0, 4, CTR_GAME_HEIGHT, redLight);
        C2D_DrawRectSolid(hx + 14, 0, 0, 10, CTR_GAME_HEIGHT, redDark);
    }
    {
        /* Fixed sockets, continuous sidewalls and raised keycaps. */
        const float lift = sign * slider * PILL_DEPTH;
        for (int k = 0; k < 2; ++k)
        {
            const float x = 252 + k * 52, face = x + lift;
            Pill(x - 4, 217, 46, 18, redDark);
            Pill(x - 3, 218, 44, 16, panelEdge);
            Pill(x, 222, 38, 10, C2D_Color32(88,90,102,255));
            Pill(x + lift * 0.33f, 221, 38, 10, C2D_Color32(126,131,144,255));
            Pill(x + lift * 0.67f, 220, 38, 10, C2D_Color32(166,170,182,255));
            Pill(face, 219, 38, 10, whiteShade);
            Pill(face + 1, 219, 36, 8, white);
            C2D_DrawRectSolid(face + 5, 220, 0, 28, 1, C2D_Color32(255,255,255,255));
        }
    }
    {
        /* Leave a margin in both eyes, including at full slider travel.
         * The recessed socket sits at screen depth. */
        const float eye = sign * slider, wx = 51, wy = 110;
        const DexRing wheel[] = {
            {48, 3, 0, black}, {46, 1, 0.8f, panelLight},
            {44, 0, 1, black}, {41, 0, 1.4f, whiteShade},
            {35,-1, 1.4f, white}, {23,-1, WHEEL_DEPTH, C2D_Color32(255,255,255,255)},
            {0,-1, WHEEL_DEPTH, white}
        };
        const DexRing hub[] = {
            /* The rim and blue lip share the white surface. Only the
             * inside curves away, with the darkest point at the back. */
            {22,0,WHEEL_DEPTH,black}, {18,0,WHEEL_DEPTH,black},
            {17,0,WHEEL_DEPTH,C2D_Color32(77,178,248,255)},
            {14,0,WHEEL_DEPTH-1.65f,C2D_Color32(27,128,222,255)},
            {10,0,WHEEL_DEPTH-3.0f,C2D_Color32(16,87,177,255)},
            {5,0,WHEEL_DEPTH-3.75f,C2D_Color32(11,60,133,255)},
            {0,0,HUB_FLOOR_DEPTH,C2D_Color32(8,49,114,255)}
        };
        /* Same shallow lens profile as the green indicator, in miniature. */
        const DexRing redLens[] = {
            {7,0.65f,0,panelEdge}, {6.33f,0.33f,0.2f,panelLight}, {5.67f,0.33f,0.35f,black},
            {5.33f,0.33f,0.55f,C2D_Color32(84,9,8,255)},
            {5,0,BUTTON_DEPTH,C2D_Color32(149,17,12,255)},
            {4.33f,0,1.25f,C2D_Color32(208,33,19,255)},
            {3,0,1.4f,C2D_Color32(244,56,31,255)},
            {0,0,1.5f,C2D_Color32(255,87,56,255)}
        };
        const DexRing glass[] = {
            {21,2,0,panelEdge}, {19,1,0.2f,panelLight}, {17,1,0.35f,black},
            {16,1,0.55f,C2D_Color32(0,59,32,255)},
            {15,0,BUTTON_DEPTH,C2D_Color32(0,104,57,255)},
            {13,0,1.25f,C2D_Color32(0,153,76,255)},
            {9,0,1.4f,C2D_Color32(0,194,98,255)},
            {0,0,1.5f,C2D_Color32(36,207,111,255)}
        };
#define RELIEF(x,y,r) Relief(x,y,eye,r,sizeof(r)/sizeof((r)[0]))
        RELIEF(92,20,redLens);
        Disc(90+eye*1.35f,18,1,C2D_Color32(255,222,189,255));
        RELIEF(wx,wy,wheel);
        /* Connect the equator to the rim and hub at their own depths. */
        for (int side = -1; side <= 1; side += 2)
        {
            float a = wx + side*43 + eye*WHEEL_DEPTH, b = wx + side*19 + eye*WHEEL_DEPTH;
            if (a > b) { float tmp = a; a = b; b = tmp; }
            C2D_DrawRectSolid(a,wy-2.5f,0,b-a,5,black);
        }
        RELIEF(wx,wy,hub);
        Disc(wx-9+eye*(WHEEL_DEPTH-0.6f),wy-13,1,C2D_Color32(180,228,255,255));
        /* A short, softer reflection following the inner curve. */
        C2D_DrawRectSolid(wx-7+eye*(WHEEL_DEPTH-1.1f),wy-14,0,3,1,C2D_Color32(196,235,255,190));
        RELIEF(80,211,glass);
        Disc(74+eye*1.35f,205,2,C2D_Color32(189,255,223,255));
        Disc(78+eye*1.35f,203,1,white);
#undef RELIEF
    }
    if (!sTexAllocated || sNational == 0) return;
    C2D_Flush();
    /* The screen's picture, clipped to the window. The top screen's
     * framebuffer is turned: its x runs up the screen, its y across it from
     * the right (a window off the middle showed that; the centred one this
     * had before hid it). */
    C3D_SetScissor(GPU_SCISSOR_NORMAL, (unsigned)(CTR_GAME_HEIGHT - y0 - h), (unsigned)(CTR_GAME_WIDTH - x0 - w),
                   (unsigned)(CTR_GAME_HEIGHT - y0), (unsigned)(CTR_GAME_WIDTH - x0));
    if (sBackdropShown)
    {
        const Tex3DS_SubTexture whole = {BACKDROP_W, BACKDROP_H, 0.0f, 1.0f, 1.0f, 0.0f};
        /* The mound under the Pokémon's feet, a little above the window's
         * name strip; the sky fills what is left above the picture. Far
         * behind the bezel: the left eye sees it shifted left. */
        const float bx = WIN_CX - BACKDROP_MOUND_X * BACKDROP_SCALE + EyeShift(sign, slider, BACKDROP_DEPTH);
        const float by = (PICTURE_CY + DIM / 2 * PICTURE_SCALE - 6) - BACKDROP_MOUND_Y * BACKDROP_SCALE;

        C2D_DrawRectSolid(x0, y0, 0, w, h, sSky);
        C2D_DrawImageAt((C2D_Image){&sBackdropTex, &whole}, bx, by, 0, NULL, BACKDROP_SCALE, BACKDROP_SCALE);
    }
    {
        const unsigned frame = sFrames > 1 && sPose.second ? 1 : 0;
        const Tex3DS_SubTexture tile = {DIM, DIM, 0.0f, 1.0f - frame * DIM / (float)PICTURE_TEX_H,
                                        1.0f, 1.0f - (frame + 1) * DIM / (float)PICTURE_TEX_H};
        /* Whole pixels, so every texel stays an exact 2x2 in each eye. */
        const float x = WIN_CX - DIM / 2 * PICTURE_SCALE + EyeShift(sign, slider, PICTURE_DEPTH);
        const float y = PICTURE_CY - DIM / 2 * PICTURE_SCALE;

#ifdef CTR_STEREO_BATTLE
        if (sPlanesGroups >= 2 && sPlanesTexAllocated && sPlanesNational == sNational && sign != 0.0f
         && slider > 0.0f && CtrStereoBattle_Enabled())
        {
            /* The stack of planes, each a whole screen pixel (half a GBA
             * pixel at 2x) from where the eyes' difference puts it
             * (CtrStereoMon_PlaneShifts): apart at any slider position. */
            int shifts[CTR_STEREO_PLANE_SHIFTS] = {0};
            CtrStereoMon_PlaneShifts(sPlanesGroups, DEX_PIVOT * (sPlanesGroups - 1),
                                     2.0f * slider * DEX_SPREAD / (sPlanesGroups - 1),
                                     sign > 0.0f, shifts);
            for (unsigned g = 0; g < sPlanesGroups; ++g)
            {
                const unsigned t = frame * PLANE_GROUPS + g;
                const float tx = (t % 2) * DIM, ty = (t / 2) * DIM;
                const Tex3DS_SubTexture card = {DIM, DIM, tx / PLANES_TEX_W, 1.0f - ty / PLANES_TEX_H,
                                                (tx + DIM) / PLANES_TEX_W, 1.0f - (ty + DIM) / PLANES_TEX_H};

                DrawCard((C2D_Image){&sPlanesTex, &card}, x + shifts[g], y);
            }
        }
        else
#endif
        DrawCard((C2D_Image){&sPictureTex, &tile}, x, y);
    }
    C2D_Flush();
    C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
    /* The name strip (the bottom screen has the number, Hoenn's or the
     * national one as the list is ordered). */
    C2D_DrawRectSolid(x0, y0 + h - 16, 0, w, 16, C2D_Color32(20, 30, 20, 170));
    DrawText(x0 + 6 + EyeShift(sign, slider, GLASS_DEPTH), y0 + h - 12, sName, C2D_Color32(230, 245, 220, 255));
    /* The bezel's shadow on the glass, along its top and left. */
    C2D_DrawRectSolid(x0, y0, 0, w, 3, C2D_Color32(0, 0, 0, 70));
    C2D_DrawRectSolid(x0, y0 + 3, 0, 3, h - 3, C2D_Color32(0, 0, 0, 70));
}
