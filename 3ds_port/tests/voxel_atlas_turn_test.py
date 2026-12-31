#!/usr/bin/env python3
"""No atlas job without its turn (src/voxel/ctr_voxel.c): AcquireAtlas, RunAtlasJob.

One composed ahead of time, in frames that leave no time at all, neither holds
back the tiles a map on screen is missing nor stays unfinished for ever; and
ids still missing once a request for them is settled are asked for again.
"""
import argparse
import subprocess
import tempfile
from pathlib import Path

from voxel_runtime_test import function

ROOT = Path(__file__).resolve().parents[1]

HEAD = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define VOXEL_ATLAS_SLOTS 6u
#define VOXEL_ATLAS_PAGES 2u
#define VOXEL_ATLAS_PIXELS 16u
#define VOXEL_ATLAS_MAX_SLOTS 512u
#define VOXEL_ATLAS_W 512u
#define VOXEL_ATLAS_H 256u
#define GPU_NEAREST 0
#define GPU_CLAMP_TO_EDGE 0
#define CTR_LOG_VIDEO 0
#define CTR_LOG_ERROR 0
#define VOXEL_SLICE_CAP_MS 5.0f
#define CtrLog_Write(...) ((void)0)
#define GSPGPU_FlushDataCache(p, n) ((void)0)
#define C3D_TexSetFilter(t, a, b) ((void)0)
#define C3D_TexSetWrap(t, a, b) ((void)0)
#define C3D_SyncTextureCopy(a, b, c, d, n, f) (++uploads)
typedef uint32_t u32;
typedef struct { void *data; } C3D_Tex;
typedef struct { const void *primaryTileset, *secondaryTileset; int mapGroup, mapNum; } VoxelMapInstance;
typedef struct { unsigned used; bool overflowed; } VoxelAtlasMap;
typedef struct { const void *primary, *secondary; int mapGroup, mapNum; bool active, extend, ok, pageReady;
    unsigned phase, page, left; VoxelAtlasMap map; } VoxelAtlasJob;
typedef struct { C3D_Tex tex, extra[1]; const void *primaryTileset, *secondaryTileset;
    uint32_t stamp, generation, extension; bool extendPending; uint32_t askFrame, extendRounds; bool valid;
    VoxelAtlasMap map; } VoxelAtlasSlot;
static VoxelAtlasSlot sAtlases[VOXEL_ATLAS_SLOTS];
static struct { VoxelAtlasJob job; VoxelAtlasSlot *slot; bool forView, ready; } sAtlasJob;
static uint16_t staging[VOXEL_ATLAS_PIXELS], *sAtlasStaging = staging, vram[VOXEL_ATLAS_SLOTS];
static uint32_t sFrame = 1000, sAtlasStamp, sRebuildStamp, sAtlasProgressFrame;
static bool sAtlasUploadPending, sHasFailed, sPrefetchBlocked, sAtlasWaitsForGap, sAtlasCapped, sAtlasCapacityBlocked;
static const void *sFailedPrimary, *sFailedSecondary;
static int sPrefetchBlockedGroup, sPrefetchBlockedNum;
static unsigned sAtlasExtensionsSkipped, uploads, composed;
static struct { unsigned errors, atlasRebuilds; } sStats;
static uint64_t tick;
static uint64_t svcGetSystemTick(void) { return tick; }
static float MsSince(uint64_t t) { return (float)(tick - t); }
static unsigned long vramSpaceFree(void) { return 0; }
static unsigned long linearSpaceFree(void) { return 0; }
static C3D_Tex *AtlasTex(VoxelAtlasSlot *s, unsigned p) { return p == 0 ? &s->tex : &s->extra[p - 1u]; }
static void AtlasPageRelease(C3D_Tex *t) { t->data = NULL; }
static bool AllocateAtlasPage(VoxelAtlasSlot *s, unsigned p, bool e)
{ (void)e; AtlasTex(s, p)->data = &vram[s - sAtlases]; return true; }
static unsigned CountAllocatedAtlases(void) { return 0; }
static VoxelAtlasSlot *LeastRecentlyUsedAllocated(void) { return NULL; }
static bool AtlasInView(const VoxelAtlasSlot *s) { (void)s; return false; }
static bool PairIsCurrent(const void *a, const void *b) { (void)a; (void)b; return true; }
static bool CtrVideo_TryVoxelUpload(void) { return true; }
static void CtrVideo_RequestPlaneRelease(void) {}
static void VoxelWorld_GetLocation(int *g, int *n) { *g = *n = 0; }
static void AnimForget(VoxelAtlasSlot *s) { (void)s; }
static void JobAtlasGone(const void *s) { (void)s; }
static void JobAwayHome(void) {}
static void AtlasFailed(int g, int n, const void *a, const void *b) { (void)g; (void)n; (void)a; (void)b; assert(0); }
/* The ids the view needs; one more than the atlas's own is an extension. */
static unsigned needed = 300;
static bool heap = true;
static void VoxelAtlas_JobCancel(VoxelAtlasJob *j) { j->active = false; }
static bool VoxelAtlas_JobNextPage(VoxelAtlasJob *j) { (void)j; return false; }
static bool VoxelAtlas_JobBegin(VoxelAtlasJob *j, const VoxelMapInstance *m, uint16_t *d, const VoxelAtlasMap *base)
{
    (void)d; memset(j, 0, sizeof(*j));
    j->primary = m->primaryTileset; j->secondary = m->secondaryTileset; j->extend = base != NULL;
    if (base != NULL && base->used >= needed) { j->ok = true; return false; }
    if (!heap) return false;
    j->left = 60; j->active = true;
    return true;
}
static bool VoxelAtlas_JobStep(VoxelAtlasJob *j, unsigned ids)
{
    (void)ids; tick += 2; ++composed;
    if (--j->left != 0) return false;
    j->active = false; j->ok = true; j->map.used = needed;
    return true;
}
'''

BODY = r'''
static int tiles[4];
static const VoxelMapInstance town = {&tiles[0], &tiles[1], 0, 1}, route = {&tiles[0], &tiles[2], 0, 24};

/* An update: the town on screen, the route in the ring if `ring`; then the
 * time after the frame, `after` ms of it (CtrVoxel_AfterSubmit's floor). */
static VoxelAtlasSlot *Update(bool ring, float after)
{
    VoxelAtlasSlot *slot;

    ++sFrame; sAtlasUploadPending = false;
    RunAtlasJob(tick, 0.0f, true);
    sRebuildStamp = sAtlasStamp;
    slot = AcquireAtlas(&town, true);
    if (ring) AcquireAtlas(&route, false);
    if (after >= 0.5f) RunAtlasJob(tick, after, false);
    return slot;
}

int main(void)
{
    VoxelAtlasSlot *slot = NULL;
    unsigned frames = 0;

    while (slot == NULL && ++frames < 200) slot = Update(false, 6.0f);
    assert(slot != NULL && slot->map.used == 300);
    /* An atlas ahead of time, and from then on no time after any frame ... */
    Update(true, 1.0f);
    assert(AtlasJobBusy() && !sAtlasJob.forView);
    for (unsigned i = 0; i < 20; ++i) Update(true, 0.0f);
    assert(AtlasJobBusy() && !sAtlasJob.forView);
    /* ... and the town misses tiles: its turn at once. */
    needed = 420; slot->extendPending = true;
    Update(true, 0.0f);
    assert(AtlasJobBusy() && sAtlasJob.forView && sAtlasJob.slot == slot);
    for (frames = 0; slot->map.used != 420 && frames < 1000; ++frames) Update(true, 0.0f);
    assert(slot->map.used == 420 && slot->extension == 1);
    /* The other, asked for again, ends as well, in frames without time. */
    for (frames = 0; !(sAtlases[0].valid && sAtlases[1].valid) && frames < 1000; ++frames) Update(true, 0.0f);
    assert(sAtlases[0].valid && sAtlases[1].valid && !AtlasJobBusy());
    /* A request the heap turned down is made again; one with nothing to add
     * is not made every frame. */
    heap = false; needed = 430; slot->extendPending = true;
    Update(true, 0.0f);
    assert(!AtlasJobBusy() && !slot->extendPending && slot->askFrame != 0);
    heap = true;
    for (frames = 0; slot->map.used != 430 && frames < 1000; ++frames) Update(true, 6.0f);
    assert(slot->map.used == 430 && slot->askFrame == 0);
    composed = 0; sAtlasExtensionsSkipped = 0; slot->extendPending = true;
    for (unsigned i = 0; i < 900; ++i) Update(true, 6.0f);
    assert(composed == 0 && sAtlasExtensionsSkipped >= 3 && sAtlasExtensionsSkipped <= 4);
    printf("PASS voxel atlas turn: a visible map's tiles before one composed ahead, neither ever left waiting\n");
    return 0;
}
'''


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--cc', default='gcc')
    args = parser.parse_args()
    voxel = (ROOT / 'src/voxel/ctr_voxel.c').read_text(encoding='utf-8', errors='surrogateescape')
    source = HEAD
    for name in ('VOXEL_STARVE_AHEAD_FRAMES', 'VOXEL_STARVE_AHEAD_IDS', 'VOXEL_ASK_FRAMES', 'VOXEL_ASK_AGAIN_FRAMES'):
        source += next(l for l in voxel.splitlines() if l.startswith('#define ' + name + ' ')) + '\n'
    for signature in ('static bool AtlasJobBusy(void)\n', 'static void AtlasJobCancel(void)\n',
                      'static VoxelAtlasSlot *FindAtlas(const VoxelMapInstance *inst)\n',
                      'static VoxelAtlasSlot *AcquireAtlas(const VoxelMapInstance *inst, bool mayEvict)\n',
                      'static void RunAtlasJob(uint64_t started, float budget, bool inFrame)\n'):
        source += function(voxel, signature)
    source += BODY
    (ROOT / 'build').mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='voxel-atlas-turn-', dir=ROOT / 'build') as tmp:
        path, exe = Path(tmp) / 'test.c', Path(tmp) / 'test.exe'
        path.write_text(source, encoding='utf-8', errors='surrogateescape')
        subprocess.run([args.cc, '-std=c99', '-O1', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function',
                        str(path), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)


if __name__ == '__main__':
    main()
