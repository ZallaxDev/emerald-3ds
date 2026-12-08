#!/usr/bin/env python3
"""Run the actual stereo frame/allocation/UI guards with synthetic host stubs.

No SDK, ROM, or packs. The production functions are extracted intact; only
GPU, settings, sprite matching and drawing services are stubbed.
"""
from pathlib import Path
import os
import re
import subprocess
import tempfile

PORT = Path(__file__).resolve().parents[1]


def function(source, name):
    match = re.search(r"^(?:static )?(?:bool8|bool|unsigned|int|u16|void) " + name
                      + r"\([^;]*?\)\n\{", source, re.M)
    assert match, name
    end = source.index("{", match.start()) + 1
    depth = 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[match.start():end]


def main():
    battle = (PORT / "src/3ds_stereo_battle.c").read_text()
    extras = (PORT / "src/3ds_extras.c").read_text()
    ui = (PORT / "src/3ds_bottom_ui.c").read_text()
    options = (PORT / "src/3ds_bottom_options.inc").read_text()
    # Fixed placement must ignore legacy saves and have no editable rows.
    for key in ("battle_plane_spread", "battle_plane_pivot"):
        assert key not in options and key not in extras and key not in battle
        assert key not in (PORT / "src/3ds_dex_top.c").read_text()
    # Reuse the production Planes/Slot layouts, constants and enum.
    layouts = battle[battle.index("/* One picture's planes"):battle.index("/* Everything the compositor keeps")]
    constants = "\n".join(line for line in battle.splitlines()
                          if line.startswith("#define ") and "PROFILE" not in line)
    source = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "3ds_stereo_mon.h"
#include "3ds_stereo_cache.h"
#include "3ds_stereo_gate.h"
#include "3ds_extras.h"
typedef uint8_t u8, bool8;
typedef uint16_t u16;
#define TRUE 1
#define FALSE 0
#define CTR_STEREO_BATTLE 1
#define CTR_LOG_ERROR 0
#define CTR_LOG_VIDEO 0
#define GPU_RGBA5551 0
#define GPU_NEAREST 0
#define GPU_CLAMP_TO_EDGE 0
#define EOS 255
@CONSTANTS@
@LAYOUTS@
static Slot sSlotStore[SLOTS];
static Slot *sSlots = sSlotStore;
static unsigned sLogged, allocCalls, shownCalls, composeCalls, readyCalls;
static bool sTexAllocated, sTexFailed, sTexWritten, failAlloc;
static int enabled = 1;
static uint16_t pixels[TEX_W * TEX_H];
typedef struct { void *data; } C3D_Tex;
typedef struct { int width, height; float left, top, right, bottom; } Tex3DS_SubTexture;
static C3D_Tex sTex;
static Tex3DS_SubTexture sTiles[TEX_TILES];
typedef struct { uint16_t *regs, *oam, *palette; uint8_t *vram; } CtrVideoMemory;
static int CtrSettings_GetInt(const char *key, int fallback)
{ return strcmp(key, ENABLED_KEY) == 0 ? enabled : fallback; }
static bool CtrStereoMon_Load(void) { return true; }
static const CtrStereoMonHeader header = {.planes = 4};
static const CtrStereoMonHeader *CtrStereoMon_BacksHeader(void) { return &header; }
static const CtrStereoMonHeader *HeaderOf(const Planes *p) { (void)p; return &header; }
static void CtrLog_Write(int level, const char *fmt, ...) { (void)level; (void)fmt; }
static unsigned long linearSpaceFree(void) { return 0; }
static bool C3D_TexInit(C3D_Tex *tex, int w, int h, int format)
{ (void)w; (void)h; (void)format; ++allocCalls; tex->data = pixels; return !failAlloc; }
static void C3D_TexSetFilter(C3D_Tex *t, int a, int b) { (void)t; (void)a; (void)b; }
static void C3D_TexSetWrap(C3D_Tex *t, int a, int b) { (void)t; (void)a; (void)b; }
static void C3D_TexFlush(C3D_Tex *t) { (void)t; }
static bool SlotsReady(void) { ++readyCalls; return true; }
static unsigned Shown(Slot *s, const uint8_t *vram, int *frame, const Planes **p)
{ (void)vram; ++shownCalls; *frame = 0; *p = &s->mon; return SHOWS_BUFFER; }
static void Compose(Slot *s, const Planes *p, const uint16_t *pal, unsigned groups, unsigned base)
{
    ++composeCalls; s->composed = true; s->composedPlanes = p; s->composedId = p->id;
    s->composedFrame = s->frame; s->composedGroups = groups; s->composedBase = base;
    s->composedShows = s->shows; s->composedCut = s->cut;
    memcpy(s->composedPal, pal, sizeof(s->composedPal));
}
@ENABLED@
@FAILED@
@TEXTURE@
@FRAME@
@VALUE@
static bool CtrExtras_NeedsVoxel(const CtrExtra *e) { (void)e; return false; }
static bool CtrExtras_Available(const CtrExtra *e) { (void)e; return true; }
@LIVE@
@SHOWNVALUE@
/* Compile the actual note under the 3D Pokémon's rows (EXPERIMENTAL, or the
 * memory warning in its place), with drawing calls recorded. */
static const CtrExtra extra = {.key = "battle_mon_3d", .count = 2};
#define OPT_PANEL_Y 0
#define OPT_PANEL_H 120
#define OPT_ROW_H 20
#define OPT_ROW_Y(n) ((n) * OPT_ROW_H)
#define AREA_X 0
#define AREA_W 320
#define STYLE_INK 0
#define STYLE_RED 1
#define CTR_TEXT(first, ...) first
static int sSmall, sRule;
static unsigned texts, experimental, notes;
static const char *const sStereoExperimental = "EXPERIMENTAL";
static const char *const sStereoNote = "NOTE";
static void FillRgb(int x, int y, int w, int h, int c)
{ (void)x; (void)y; (void)w; (void)h; (void)c; }
static size_t CtrLocale_ToGame(u8 *out, size_t capacity, const char *text)
{ strncpy((char *)out, text, capacity - 1); out[capacity - 1] = 0; return strlen((char *)out); }
static int TextLines(const u8 *str, int x, int y, int w, int lineH, int max, const int *font, int style, bool8 draw)
{
    (void)x; (void)y; (void)w; (void)lineH; (void)max; (void)font; (void)style; (void)draw;
    assert(strcmp((const char *)str, "NOTE") == 0); ++notes; return 1;
}
static const char *Ascii(const char *s) { return s; }
static void TextIn(const char *s, int x, int y, int w, int h, const int *font, int align, int style, int pad)
{
    (void)x; (void)y; (void)w; (void)h; (void)font; (void)align; (void)style; (void)pad;
    if (strcmp(s, "EXPERIMENTAL") == 0)
    {
        ++experimental;
        return;
    }
    assert(strstr(s, "NOT ENOUGH MEMORY") || strstr(s, "RESTART TO RETRY")); ++texts;
}
@OPTIONS@
int main(void)
{
    uint16_t regs[1] = {0x1040}, oam[512] = {0}, pal[512] = {0};
    uint8_t vram[0x18000] = {0};
    CtrVideoMemory mem = {regs, oam, pal, vram};
    uint32_t skip[4] = {0};
    oam[1] = 3u << 14; sSlots[0].set = true; sSlots[0].mon.id = 1;
    assert(CtrStereoBattle_Frame(&mem, true, 1.0f, skip) == 1);
    assert(skip[0] == 1 && composeCalls == 1 && allocCalls == 1);
    assert(CtrStereoBattle_Frame(&mem, true, 1.0f, skip) == 1);
    assert(composeCalls == 1); /* cache reused */
    unsigned matches = shownCalls;
    memset(skip, 255, sizeof(skip));
    pal[256] = 7; /* palette changes while the slider is down */
    assert(CtrStereoBattle_Frame(&mem, true, 0.0f, skip) == 0);
    assert(!(skip[0] | skip[1] | skip[2] | skip[3]));
    assert(sSlots[0].oam == -1 && shownCalls == matches && composeCalls == 1 && allocCalls == 1);
    assert(CtrStereoBattle_Frame(&mem, true, 1.0f, skip) == 1 && composeCalls == 2);
    /* Off: the frame never asks for the compositor's memory. */
    unsigned ready = readyCalls;
    enabled = 0;
    assert(CtrStereoBattle_Frame(&mem, true, 1.0f, skip) == 0 && readyCalls == ready);
    assert(sSlots[0].oam == -1 && !(skip[0] | skip[1] | skip[2] | skip[3]));
    enabled = 1;
    DrawStereoNote(1); assert(texts == 0 && experimental == 1 && notes == 1);
    sTexAllocated = false; failAlloc = true;
    assert(CtrStereoBattle_Frame(&mem, true, 1.0f, skip) == 0);
    assert(sTexFailed && allocCalls == 2 && composeCalls == 2 && skip[0] == 0);
    assert(!CtrStereoBattle_Enabled() && !CtrExtras_Value(&extra));
    assert(!ExtraLive(&extra, true) && ExtraShownValue(&extra) == 0x100);
    DrawStereoNote(1); assert(texts == 2 && experimental == 1 && notes == 1);
    CtrExtra unrelated = {.key = "unrelated", .count = 2};
    assert(ExtraLive(&unrelated, true));
    assert(!TextureReady() && allocCalls == 2); /* no per-frame allocation retry */
    enabled = 0; assert(!CtrStereoBattle_Enabled());
    puts("PASS stereo slider transitions, cache revalidation, no memory while off, allocation failure and visible warning");
}
'''
    replacements = {"CONSTANTS": constants, "LAYOUTS": layouts}
    for token, name, body in (
        ("ENABLED", "CtrStereoBattle_Enabled", battle),
        ("FAILED", "CtrStereoBattle_TextureFailed", battle),
        ("TEXTURE", "TextureReady", battle),
        ("FRAME", "CtrStereoBattle_Frame", battle),
        ("VALUE", "CtrExtras_Value", extras),
        ("LIVE", "ExtraLive", ui),
        ("SHOWNVALUE", "ExtraShownValue", ui),
        ("OPTIONS", "DrawStereoNote", options),
    ):
        replacements[token] = function(body, name)
    # These library declarations are externally linked in the production header.
    for name in ("CtrStereoMon_Load", "CtrStereoMon_BacksHeader", "CtrExtras_NeedsVoxel", "CtrExtras_Available"):
        source = re.sub(r"static (bool|const CtrStereoMonHeader \*) ?" + name,
                        lambda m: m.group(0).removeprefix("static "), source)
    for key, value in replacements.items():
        source = source.replace("@" + key + "@", value)
    with tempfile.TemporaryDirectory() as folder:
        cfile = Path(folder) / "runtime.c"
        binary = Path(folder) / "runtime"
        cfile.write_text(source)
        subprocess.run([os.environ.get("HOSTCC", "cc"), "-std=c99", "-O2", "-Wall", "-Wextra", "-Werror",
                        "-I" + str(PORT / "include"), str(cfile), "-lm", "-o", str(binary)], check=True)
        subprocess.run([str(binary)], check=True)


if __name__ == "__main__":
    main()
