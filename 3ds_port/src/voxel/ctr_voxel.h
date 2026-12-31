#ifndef CTR_VOXEL_H
#define CTR_VOXEL_H

#include <stdbool.h>
#include <citro3d.h>

bool CtrVoxel_Init(void);
void CtrVoxel_Shutdown(void);

/* Cheap and side-effect free: decides which renderer composes this frame. */
bool CtrVoxel_IsAvailable(void);

/* Called after C3D_FrameBegin(), with the previous frame's GPU work finished:
 * everything it writes goes to linear memory that C3D_FrameEnd() then flushes. */
bool CtrVoxel_Update(void);
/*
 * Called after C3D_FrameEnd() of a frame the voxel world was drawn in, with
 * the tick C3D_FrameBegin() returned on: builds chunks and atlases while the
 * GPU draws that frame, in what is left of it before the next VBlank once the
 * game and the audio have had theirs. Nothing it does touches the GPU; what it
 * finishes is uploaded by the next Update.
 */
void CtrVoxel_AfterSubmit(uint64_t frameBeginTick);
/* Called just before the next C3D_FrameBegin() waits, with the tick: what ran
 * between the end of AfterSubmit and here (the game, the audio, the bottom
 * screen, the compositor's preparation, the log) is the share the next
 * AfterSubmit leaves free. */
void CtrVoxel_NoteFrameWait(uint64_t waitTick);
/* Called instead after a frame the world was not drawn in: what it holds only
 * to be drawn (the night lamps' buffers) goes once no queued frame reads it. */
void CtrVoxel_Idle(void);
/* Game VRAM animation transfer: tile numbers are relative to BG_VRAM. */
void CtrVoxel_NotifyTilesetAnimWrite(unsigned firstTile, unsigned tileCount);

/* Draws into the given target, from the middle camera (eye -1) or from one
 * eye of the stereo pair (0 left, 1 right; see CtrVoxel_SetStereo). Never
 * opens or closes a frame. */
void CtrVoxel_Draw(C3D_RenderTarget *target, int eye);
/* The swoop to and from the 2D field (voxel_swoop.c): how far the camera
 * stands towards its top-down pose this frame, 0..1, and the world's height
 * (1 as built, 0 flattened onto the map: the pop-up book), and whether the
 * sprite cards and their cast shadows are drawn at all. Before Update. */
void CtrVoxel_SetSwoop(float t, float height, bool cards, bool shadows);
/* How far the swoop has taken the world's light to neutral, 0..1 (the
 * grade, haze and bloom gone with it): 3ds_video.c eases its blur the same way. */
float CtrVoxel_SwoopNeutral(void);
/* The screen's tilt-shift bands (`topRows` rows from the top, `bottomRows`
 * from the bottom, the picture's columns 1 to 398) drawn in one pass into the
 * current screen target, from the logical surface, at blur `strength` 0..1;
 * what the compositor's four blended taps over the picture come to. False,
 * with nothing drawn, if it cannot (the caller composes the old way).
 * CtrVoxel_FusedBlurOn: whether this eye's bands are (-1: the one picture);
 * settings.txt voxel_fused_blur, 0 or 1 for all. */
bool CtrVoxel_DioramaFused(C3D_Tex *surface, float strength, int topRows, int bottomRows);
bool CtrVoxel_FusedBlurOn(int eye);
bool CtrVoxel_OpaqueCopyOn(void);
/* settings.txt voxel_cut=N, a measure for the console: the parts of the
 * picture left out of this frame, to tell what each costs the GPU. Zero
 * unless the setting is there. */
enum
{
    CTR_VOXEL_CUT_GROUND = 1,     /* the terrain's pages */
    CTR_VOXEL_CUT_TREES = 2,
    CTR_VOXEL_CUT_BUILDINGS = 4,  /* and the static models */
    CTR_VOXEL_CUT_HALF = 8,       /* the world scissored to the picture's left half */
    CTR_VOXEL_CUT_DIORAMA = 16,
    CTR_VOXEL_CUT_BLOOM = 32,
    CTR_VOXEL_CUT_OVERLAY = 64,   /* the game's layers over the world */
};
unsigned CtrVoxel_MeasureCut(void);
/*
 * The Fly cinematic (voxel_fly.c): the camera's share this frame. `lift` how
 * far it stands from the player's pose to the high one over the world, 0..1;
 * `rise` how far on up into the cloud deck; `dirX, dirZ` the unit direction
 * of travel, which the view leads towards on the old map (`oldMap`) and
 * trails behind on the new; `wisps` the strength of the cloud sheets in the
 * scene; `noFade`: the world ignores the palette fade (the new map's fade-in
 * from black plays under the cloud cover). Before Update; `active` false
 * hands the camera back.
 */
typedef struct
{
    bool active, oldMap, noFade;
    float lift, rise, wisps;
    float travel; /* ahead of the player (+) or behind them (-), shares of VOXEL_FLY_TRAVEL */

    float dirX, dirZ;
} CtrVoxelFly;
void CtrVoxel_SetFly(const CtrVoxelFly *fly);
/* The tileable cloud (fog) coverage texture, A8, or NULL without one: the
 * compositor's cloud cover over the picture (3ds_video.c). */
C3D_Tex *CtrVoxel_CloudTexture(void);
/* The GBA brightness effect (BLDY) of the frame about to be drawn, as the
 * compositor reads it: on the backgrounds and on the sprites, towards white
 * or black. The palette fade is read by the voxel module itself. */
void CtrVoxel_SetBrightness(float backgrounds, float sprites, bool white);
/* How much glow the 2D compositor adds around the brightest parts of the
 * voxel picture this frame (0: none): the light's bloom, 0 indoors. */
float CtrVoxel_Bloom(void);
/* Whether the world draws the game's fog itself (in the scene, see
 * ctr_voxel.c): the compositor then leaves the fog's flat sprites out. */
bool CtrVoxel_DrawsFog(void);
/* Whether the world drew the rain, the sand or the ash itself this frame (in
 * the scene, see DrawWeather): the compositor then leaves their sprites out. */
bool CtrVoxel_DrawsWeather(void);
/* The same for the sandstorm alone (CtrBattle_Sandstorm). */
bool CtrVoxel_DrawsSand(void);
/* The dark of a cave over the frame just drawn: an alpha texture to lay in
 * black, centred on (x, y) of the logical surface, size pixels across, at
 * amount. NULL when there is none. */
const C3D_Tex *CtrVoxel_Gloom(float *x, float *y, float *size, float *amount);
/* A cave's veil over the frame just drawn (ctr_voxel.c, CaveLight): a
 * premultiplied RGBA texture to lay with (ONE, ONE - source alpha), its
 * colour x amount x light and its alpha x amount, centred on (x, y) of the
 * logical surface, 2 halfW x 2 halfH pixels; past it the rim, premultiplied,
 * x amount. False when there is none. */
typedef struct
{
    const C3D_Tex *tex;
    float x, y, halfW, halfH;
    float amount;   /* 0..1, the fades and the swoop taken in */
    float light;    /* 0..1, the warm light's flicker */
    float rim[3], rimAlpha;
} CtrVoxelCaveVeil;
bool CtrVoxel_CaveVeil(CtrVoxelCaveVeil *veil);

/*
 * Stereoscopy (3D slider): the world is drawn once per eye, each from its
 * own camera (see ctr_voxel.c). Before Update, with the frame's slider
 * (0: one picture): it sets the pair's separation, widens the frustum the
 * chunks are picked by, and makes Draw with eye 0 or 1 draw that eye. What
 * is placed over the world afterwards (CtrVoxel_ProjectPictureTile,
 * CtrVoxel_PlayerLightSpot, CtrVoxel_Gloom) is placed as the last Draw's
 * eye saw it.
 */
/* The world per eye, or with SHADOW QUALITY on HIGH: the pictures the GPU is
 * the last to finish, on an Old 3DS. After CtrVoxel_SetStereo. */
bool CtrVoxel_GpuBound(void);
/* `target` is cleared and the GPU running: the coming Update may draw the
 * first picture's terrain into it as soon as the camera is placed. Whether
 * what it drew there still is Draw's for `eye` (true too if it drew nothing);
 * if not, or if the target is cleared again, it is to be forgotten. */
void CtrVoxel_EarlyOn(C3D_RenderTarget *target);
/* Each frame before C3D_FrameBegin: what of the coming Update and of the first
 * picture's state is the CPU's alone, done while it would wait for the GPU.
 * `target` as EarlyOn's to come, NULL if the frame may not be the world's;
 * `waitMs`, what the last frame waited. */
void CtrVoxel_Ahead(C3D_RenderTarget *target, float waitMs);
bool CtrVoxel_EarlyFits(int eye);
void CtrVoxel_EarlyForget(void);
/* The GPU was reset under the voxel world (video/stall.inc). */
void CtrVoxel_GpuWasReset(void);
/* What the world keeps in VRAM went with it: nothing of it is drawn until it
 * is parked and claimed again (VoxelVramManage). */
bool CtrVoxel_VramLost(void);
/* SHADOW QUALITY HIGH's map as it lies in VRAM, NULL without one. */
const void *CtrVoxel_ShadowMemory(unsigned *bytes);
/* How the picture is drawn, for gpu_ops: 1, two eyes; 2, SHADOW QUALITY on HIGH. */
unsigned CtrVoxel_GpuKind(void);
void CtrVoxel_SetStereo(float slider); /* 0..2: above 1 is deeper than the slider's full travel */
/* The horizontal shift, in whole pixels of the logical surface, that puts
 * the game's text windows and prompts over the world in front of the nearest
 * world the last Draw's eye can see (3ds_video.c, ComposeVoxelOverlay):
 * 0 from the middle camera or with the slider down. */
float CtrVoxel_OverlayParallax(void);

typedef struct
{
    unsigned chunks;
    unsigned visibleChunks;
    unsigned vertices;
    unsigned atlasRebuilds;
    unsigned meshRebuilds;
    unsigned animationUploads, animatedMetatiles;
    /* Animated tile passes written out, the frames the longest took from its
     * first write to its last copy, and the frames passes waited, composed,
     * for the staging buffer or the queue. */
    unsigned animationPasses, animationKept, animationBegins, animationPeakFrames, animationWaits;
    unsigned reflections;
    unsigned errors;
    /* Vertices the last chunk build could not fit. */
    unsigned dropped;
    /*
     * Chunks the view needed this frame and did not get, because the per-frame
     * build budget ran out before reaching them. A steady non-zero number is
     * the cache thrashing rather than filling, which on screen is a black
     * square-edged hole - so it is worth a number of its own.
     */
    unsigned chunksMissing;
    /* Milliseconds the last frame spent visiting the view and building
     * chunks and atlases, and the worst seen. The steady frame is fine; what
     * the overlay could not show was the spike. */
    float meshMs, meshPeakMs;
    /* The whole update, billboards and page streaming included. */
    float updateMs, updatePeakMs;
    /* Where the rest of the update went: the maps on screen and the lighting
     * reset that follows a change to them (region layouts come off RomFS
     * there), the atlas job, and the billboards. */
    float worldMs, atlasMs, spritesMs;
    /* Of spritesMs: the slots gathered from OBJ VRAM, compared and decoded
     * (voxel_entities.c), and the packing of the frame's dynamic vertices.
     * Measured with the profiler on only (Port_ProfTick); 0 without. */
    float gatherMs, packMs;
    /* The CPU time of this frame's Draws, both eyes summed, and of their
     * passes: the chunks (terrain, trees, buildings, static models), the
     * dynamic buffer (lamps, reflections, shadows, cards), the light in the
     * air (fog and sand banks, motes, rays) and the weather's particles.
     * Measure only, with the profiler on; 0 without (weather aside). */
    float drawMs, drawChunksMs, drawCardsMs, drawAirMs, drawWeatherMs;
    /* ... and of what no other figure holds: the building pages' stream, the
     * animated tiles' recomposition, the drafts. */
    float streamMs, animMs, draftMs;
    /* Spent building after the last FrameEnd (CtrVoxel_AfterSubmit), and the
     * budget it had. */
    float afterMs, afterBudgetMs;
    /* Of afterMs, the slice owed a static model missing from the picture,
     * run first whatever the budget: the draw that found it missing once
     * converted it inside the frame, so it is the drawn path's work rather
     * than the builds' elastic time. 0 when no such slice ran. */
    float afterOwedMs;
    /* From the end of those builds to the next FrameBegin (the game, the
     * audio, the bottom screen, and whatever else ran), and what the budget
     * expected of it. */
    float tailMs, tailExpectedMs;
    /* Chunks still waiting for a later frame. */
    unsigned pendingBuilds;
    /* Squares drawn this frame as their draft only, and drafts made in all. */
    unsigned draftsVisible, draftsMade;
    /* In all: chunks built ahead of time and thrown away for want of VRAM
     * (BUILD_NO_VRAM), and builds ahead of time not started because the
     * arena could not have made room for the smallest of those either. */
    unsigned aheadLost, aheadSkipped;
} CtrVoxelStats;

const CtrVoxelStats *CtrVoxel_GetStats(void);
/* For the frame profiler, counts in all: model draws left out because the
 * model was not ready, and sprites in sight left out for want of a slot. */
void CtrVoxel_FrameCounts(unsigned *modelsSkipped, unsigned *spritesLeftOut);
#ifdef CTR_FRAME_DUMP
/* What the picture still lacks of the world, as text for a test's log:
 * squares not built, drafts, models with no mesh or no page. */
void CtrVoxel_ViewFaults(char *text, unsigned size);
#endif

/*
 * Gives back the VRAM of atlases the overworld is not using right now - every
 * tileset pair but the current map's. For the 2D compositor, on a frame the
 * overworld does not draw. Returns the bytes released.
 */
unsigned long CtrVoxel_ReleaseIdleVram(void);

/*
 * As CtrVoxel_ReleaseIdleVram, for one allocation of `bytes`: the atlases of
 * maps out of view go first, least recently used first, one at a time until
 * VRAM has a block that large; with `inView`, the ones in view too if that
 * was not enough. Returns the bytes released.
 */
unsigned long CtrVoxel_ReleaseIdleVramFor(uint32_t bytes, bool inView);
/* One atlas out of view, only if its going makes a block of bytes alone. */
unsigned long CtrVoxel_ReleaseAtlasMaking(uint32_t bytes);
/*
 * For a 2D stage in 3D short of VRAM, with the world not drawn for two
 * frames: the shadow map and every atlas, the current map's too; they come
 * back on their own with the world. Returns the bytes released.
 */
unsigned long CtrVoxel_ReleaseForStage(void);

/*
 * All the world's VRAM - arenas, chunks, building pages, atlases - given back
 * while the world is off, and claimed again (false: no room yet, free other
 * surfaces and retry). Parked, the world is unavailable; back, it is built
 * again as a map just entered.
 */
bool CtrVoxel_HoldsVram(void);
void CtrVoxel_ParkVram(void);
/* The chunks' cold meshes given back to the heap: none is kept through a
 * battle (the voxel world's own update does it for one over the world). */
void CtrVoxel_ColdRelease(void);
bool CtrVoxel_UnparkVram(void);
/*
 * The world up without its building pages (the unpark gave up on them after
 * a few tries): the arena still wanted, and asked for again with the world
 * up (true once nothing is missing any more, false while there is no room).
 */
bool CtrVoxel_PagesMissing(void);
bool CtrVoxel_ClaimPages(void);
/* SHADOW QUALITY HIGH chosen with the world up, its map still to be made:
 * claimed outside the frame (false while there is no room). */
bool CtrVoxel_ShadowMapMissing(void);
bool CtrVoxel_ClaimShadowMap(bool hard);
void CtrVoxel_DropShadowMap(void);
/* Bytes used and largest gap of the chunk and building-page arenas. */
void CtrVoxel_ArenaUse(uint32_t *chunkUsed, uint32_t *chunkLargest, uint32_t *pageUsed, uint32_t *pageLargest);
/*
 * A gap of the building pages' arena lent to the battle, for a large layer's
 * texture or, without the world, its kept scenery (3ds_video.c, BattleLayerMake,
 * SlotsMakeForKeeper), as an atlas page borrows one: memory the world holds
 * anyway, so a voxel battle may have it too. One at a time, NULL without a gap
 * of `bytes`. It stays where it is (no slide moves it). The arena wants it back
 * (CtrVoxel_PagesGapWanted) once a page drawn from, a window mask or an atlas
 * page finds no room and the gap is what would make it; the borrower gives it
 * back outside the frame, after the GPU has stopped reading it
 * (CtrVoxel_ReturnPagesGap). Parking the world asks for it first
 * (CtrVideo_PagesGapRevoke).
 */
void *CtrVoxel_LendPagesGap(uint32_t bytes);
bool CtrVoxel_PagesGapWanted(void);
void CtrVoxel_ReturnPagesGap(void *block);

/* A map just entered by a cut is still being built (see VOXEL_WARMUP_MS). */
bool CtrVoxel_IsWarmingUp(void);

/* The wide view (ctr_voxel.c, see there): a caller whose camera sees more
 * squares than a frame can build - the Fly's high camera - says so, and the
 * streaming degrades in rings (full builds, drafts, flat fills in the
 * ground's colour) instead of leaving black squares. The swoop sets it by
 * itself. Before Update; off again as the camera comes down. */
void CtrVoxel_SetWideView(bool on);
/* Under the wide view, the colour the frame should be cleared to behind the
 * world - the map's own ground, not the GBA's black - as C2D_Color32 packs
 * it; false (keep the backdrop) when the view is not wide or the colour is
 * not known yet. After Update. */
bool CtrVoxel_WideBackdrop(uint32_t *rgba);

/*
 * Where the camera shows a point of the 240x160 picture the game lays out
 * around the player: `tileX`, `tileY` are tiles from the player's tile
 * centre (right, down), the point standing a tile up in the air - the top of
 * a counter. The result is on the 400x240 screen. False without a world.
 */
bool CtrVoxel_ProjectPictureTile(float tileX, float tileY, float *screenX, float *screenY);
/* The player on the logical surface, for the circle of light of a dark cave,
 * and how many surface pixels one GBA pixel of the ground covers there. */
bool CtrVoxel_PlayerLightSpot(float *x, float *y, float *scaleX, float *scaleY);

/*
 * The 3D battle (3ds_video.c, RenderBattleWorld). From Begin to End, Update
 * draws the world as the battle's scenery: seen from a camera of its own on
 * a stage chosen near the player (voxel_battle.c), with nobody in it. Begin
 * once per battle, on its first frame; Update ends it by itself, giving the
 * field its camera back, once the game has left the battle.
 */
bool CtrVoxel_IsAvailableForBattle(void);
void CtrVoxel_BeginBattle(void);
void CtrVoxel_EndBattle(void);
bool CtrVoxel_InBattle(void);
/* Before each battle Update: whether the intro is sliding its scenery in
 * (the camera glides in meanwhile), and how far BG3 is scrolled from rest in
 * GBA pixels (a move shaking the scenery shakes the camera). */
void CtrVoxel_SetBattleFrame(bool introSliding, float shakeX, float shakeY);
/*
 * The battle's entrance as of the last Update, for the effects laid over the
 * world (3ds_video.c, BattleIntroEffects); all zero outside a battle and once
 * the camera has landed. Each 0..1 but `time`, the battle's frames so far.
 */
typedef struct
{
    float flight; /* the camera's arc: up and away mid-flight */
    float speed;  /* how fast it travels */
    float impact; /* the landing, dying away */
    float bars;   /* the cinema bars, closed in */
    float time;
} CtrVoxelBattleIntro;
void CtrVoxel_BattleIntro(CtrVoxelBattleIntro *intro);

#endif
