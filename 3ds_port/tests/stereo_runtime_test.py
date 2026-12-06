#!/usr/bin/env python3
"""Run the actual stereo frame/allocation/UI guards with synthetic host stubs.

No SDK, ROM, or packs. The production functions are extracted intact; only
GPU, settings, sprite matching and drawing services are stubbed.
"""
from pathlib import Path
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
    # Reuse the production Planes/Slot layouts, constants and enum.
    layouts = battle[battle.index("/* One picture's planes"):battle.index("static Slot sSlots")]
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
static Slot sSlots[SLOTS];
static unsigned sLogged, allocCalls, shownCalls, composeCalls;
static bool sTexAllocated, sTexFailed, failAlloc;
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
static void SlotsInit(void) {}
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
/* Compile the actual options warning, with drawing calls recorded. */
typedef struct { int unused; } ViewState;
typedef struct { const CtrExtra *extra; } OptRow;
static const CtrExtra extra = {.key = "battle_mon_3d", .count = 2};
#define OPT_ROWS_MAX 6
#define OPTION_ROWS 1
#define OPTION_SHOWN 0
#define OPT_VOXEL 0
#define OPT_PANEL_Y 0
#define OPT_PANEL_H 120
#define OPT_ROW_H 20
#define OPT_ROW_Y(n) ((n) * OPT_ROW_H)
#define AREA_X 0
#define AREA_W 320
#define PLATE_STATE_NORMAL 0
#define STYLE_INK 0
#define CTR_TEXT(first, ...) first
static int sCreamPlate, sSmall;
static unsigned texts;
static int ShownRows(OptRow *rows) { rows[0].extra = &extra; return 1; }
static void DrawOptionTabs(const ViewState *s) { (void)s; }
static void DrawGroupTabs(const ViewState *s) { (void)s; }
static void Plate(int x, int y, int w, int h, int c, int state)
{ (void)x; (void)y; (void)w; (void)h; (void)c; (void)state; }
static void DrawOptionRow(const ViewState *s, int i, const OptRow *r, const u8 *o, bool8 v)
{ (void)s; (void)i; (void)r; (void)o; (void)v; }
static const char *Ascii(const char *s) { return s; }
static void TextIn(const char *s, int x, int y, int w, int h, const int *font, int align, int style, int pad)
{
    (void)x; (void)y; (void)w; (void)h; (void)font; (void)align; (void)style; (void)pad;
    assert(strstr(s, "NOT ENOUGH MEMORY") || strstr(s, "RESTART TO RETRY")); ++texts;
}
@OPTIONS@
int main(void)
{
    uint16_t regs[1] = {0x1040}, oam[512] = {0}, pal[512] = {0};
    uint8_t vram[0x18000] = {0};
    CtrVideoMemory mem = {regs, oam, pal, vram};
    uint32_t skip[4] = {0};
    ViewState view = {0};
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
    DrawOptions(&view); assert(texts == 0);
    sTexAllocated = false; failAlloc = true;
    assert(CtrStereoBattle_Frame(&mem, true, 1.0f, skip) == 0);
    assert(sTexFailed && allocCalls == 2 && composeCalls == 2 && skip[0] == 0);
    assert(!CtrStereoBattle_Enabled() && !CtrExtras_Value(&extra));
    assert(!ExtraLive(&extra, true) && ExtraShownValue(&extra) == 0x100);
    DrawOptions(&view); assert(texts == 2);
    CtrExtra spread = {.key = "battle_plane_spread", .count = 6};
    CtrExtra pivot = {.key = "battle_plane_pivot", .count = 3};
    CtrExtra unrelated = {.key = "unrelated", .count = 2};
    assert(!ExtraLive(&spread, true) && !ExtraLive(&pivot, true));
    assert(ExtraLive(&unrelated, true));
    assert(!TextureReady() && allocCalls == 2); /* no per-frame allocation retry */
    enabled = 0; assert(!CtrStereoBattle_Enabled());
    puts("PASS stereo slider transitions, cache revalidation, allocation failure and visible warning");
}
'''
    # Give this stub the one field DrawOptions reads.
    source = source.replace('typedef struct { int unused; } ViewState;',
                            'typedef struct { u8 options[1]; } ViewState;')
    replacements = {"CONSTANTS": constants, "LAYOUTS": layouts}
    for token, name, body in (
        ("ENABLED", "CtrStereoBattle_Enabled", battle),
        ("FAILED", "CtrStereoBattle_TextureFailed", battle),
        ("TEXTURE", "TextureReady", battle),
        ("FRAME", "CtrStereoBattle_Frame", battle),
        ("VALUE", "CtrExtras_Value", extras),
        ("LIVE", "ExtraLive", ui),
        ("SHOWNVALUE", "ExtraShownValue", ui),
        ("OPTIONS", "DrawOptions", options),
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
        subprocess.run(["cc", "-std=c99", "-O2", "-Wall", "-Wextra", "-Werror",
                        "-I" + str(PORT / "include"), str(cfile), "-lm", "-o", str(binary)], check=True)
        subprocess.run([str(binary)], check=True)


if __name__ == "__main__":
    main()
