#!/usr/bin/env python3
"""The field's larger message box (3ds_textbox.c): what it keeps of a window the
game writes in, line by line, when it gives the picture back to the GBA's box,
and that a letter printed is written once and only in its line's slot."""
import argparse
import re
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent.parent
parser = argparse.ArgumentParser()
parser.add_argument("--cc", default="cc")
parser.add_argument("--python", default=sys.executable)
args = parser.parse_args()

# The renderer's cells are the sheet's, and the option is there in full.
header = (HERE / "include/3ds_textbox.h").read_text(encoding="utf-8")
art = (HERE / "scripts/gen_textbox_art.py").read_text(encoding="utf-8")
define = lambda name: int(re.search(rf"#define CTR_TEXTBOX_{name} (\d+)", header)[1])
assert f"CELL_W, CELL_H = {define('CELL_W')}, {define('CELL_H')}" in art
assert f"HEIGHT, MARGIN, CAP = {define('H')}, " in art
assert (HERE / "src/3ds_bottom_options.inc").read_text(encoding="utf-8").count('EXTRA_ROW("text_box")') == 1
assert '{"text_box", 0, CTR_TEXT(' in (HERE / "src/3ds_bottom_options_help.inc").read_text(encoding="utf-8")
assert (HERE / "assets/textbox/OFL.txt").is_file()

FIXTURE = r'''
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "3ds_textbox.c"
struct Window gWindows[WINDOWS_MAX];
u16 ALIGNED(4) gPlttBufferUnfaded[PLTT_BUFFER_ALLOC];
static int sStyle = CTR_TEXTBOX_LIGHT;
int CtrExtras_Get(const char *k) { assert(!strcmp(k, "text_box")); return sStyle; }
static uint16_t sTexels[CTR_TEXTBOX_TEX_W * CTR_TEXTBOX_TEX_H];
static u8 sPixels[1];
static const u32 sBlock[16] = {0x22222, 0x22222, 0x22222, 0x22222, 0x22222, 0x22222, 0x22222, 0x22222};
static void Print(int x, int y, int n)
{
    for (int i = 0; i < n; ++i, x += 6) CtrTextbox_Glyph(0, x, y, 0xBB + i % 26, FONT_NORMAL, false, 6, sBlock, sBlock, 2, 3);
}
static int Ink(int slot, int x0, int x1)
{
    int n = 0;
    for (int y = slot * CTR_TEXTBOX_SLOT_H; y < (slot + 1) * CTR_TEXTBOX_SLOT_H; ++y)
        for (int x = x0; x < x1; ++x) n += sTexels[CtrVideo_Texel(x, y, CTR_TEXTBOX_TEX_W)] != 0;
    return n;
}
int main(int argc, char **argv)
{
    const CtrTextboxState *s;
    FILE *f = fopen(argv[1], "rb");
    static uint8_t bin[1 << 17];
    size_t size = fread(bin, 1, sizeof(bin), f), letters = 512 * CTR_TEXTBOX_CELL_BYTES;

    (void)argc;
    fclose(f);
    assert(!memcmp(bin, "EM3DTBX1", 8) && bin[9] == CTR_TEXTBOX_H + 2 * bin[10]);
    assert(size == 16 + 2 * (2 * (2 * bin[8] + 1) * bin[9] * 4 + bin[11] * bin[12] * 4 + (2 * bin[13] + 1) * bin[14] * 4) + letters);
    CtrTextbox_SetLetters(bin + size - letters, bin + size - letters / 2);
    for (int i = 0; i < 16; ++i) gPlttBufferUnfaded[240 + i] = i == 2 ? 0x318C : i == 3 ? 0x6318 : i == 4 ? 0x1C : 0x7FFF;
    gWindows[0].window = (struct WindowTemplate){.bg = 0, .tilemapLeft = 2, .tilemapTop = 24, .width = 27, .height = 4, .paletteNum = 15, .baseBlock = 0x194};
    gWindows[0].tileData = sPixels;
    gWindows[1].window = (struct WindowTemplate){.bg = 0, .tilemapLeft = 2, .tilemapTop = 1, .width = 7, .height = 2, .paletteNum = 15};
    gWindows[1].tileData = sPixels;

    /* Nothing is known before the window is filled whole; other windows never are. */
    Print(0, 1, 3);
    assert(!CtrTextbox_State());
    CtrTextbox_Cleared(1, 0x11);
    assert(!CtrTextbox_State());
    CtrTextbox_Cleared(0, 0x11);
    s = CtrTextbox_State();
    assert(s && s->kind == CTR_TEXTBOX_MESSAGE && !s->line[0].used && !s->arrow);
    CtrTextbox_Raster(sTexels, sStyle);

    /* A letter is written once, in its slot; words keep whole steps. */
    Print(0, 1, 10);
    assert(CtrTextbox_Raster(sTexels, sStyle) == 1);
    assert(CtrTextbox_Raster(sTexels, sStyle) == 0);
    assert(Ink(0, 0, 70) > 300 && Ink(0, 73, 512) == 0 && Ink(1, 0, 512) == 0);
    s = CtrTextbox_State();
    assert(s->line[0].used && s->line[0].width == 72 && s->line[0].y == 0);
    Print(0, 17, 36); /* the window's width */
    assert(CtrTextbox_Raster(sTexels, sStyle) == 2);
    s = CtrTextbox_State();
    assert(s->line[1].y == 19 && s->line[1].width == 36 * 7 + 2 && s->line[1].width < CTR_TEXTBOX_W - 30);
    Print(216, 17, 3); /* what does not fit is cut, as on the GBA */
    assert(CtrTextbox_State()->line[1].width <= CTR_TEXTBOX_W - 28);

    /* The arrow after the text, gone with the part of the window it was in. */
    CtrTextbox_Arrow(0, 60, 1, 1);
    s = CtrTextbox_State();
    assert(s->arrow && s->arrowX == 70 && s->arrowY == -1);
    CtrTextbox_Erased(0, 0x11, 60, 1, 8, 16);
    assert(!CtrTextbox_State()->arrow && CtrTextbox_Raster(sTexels, sStyle) == 2);

    /* The speaker's tag: its own window, in the first slot's other end. */
    gWindows[3].window = (struct WindowTemplate){.bg = 0, .tilemapLeft = 1, .tilemapTop = 21, .width = 9, .height = 2, .paletteNum = 15, .baseBlock = 0x151};
    gWindows[3].tileData = sPixels;
    assert(CtrTextbox_State()->tag == 0);
    CtrTextbox_Tag(3, true);
    for (int i = 0; i < 10; ++i) CtrTextbox_Glyph(3, i * 6, 0, 0xBB + i, FONT_NORMAL, false, 6, sBlock, sBlock, 2, 3);
    CtrTextbox_Tag(3, false);
    CtrTextbox_Glyph(3, 0, 2, 0xBB, FONT_SMALL, false, 5, sBlock, sBlock, 2, 3);
    assert(CtrTextbox_State()->tag == 70 && CtrTextbox_Raster(sTexels, sStyle) == 1);
    assert(Ink(0, CTR_TEXTBOX_TAG_U, CTR_TEXTBOX_TAG_U + 73) > 300 && Ink(0, CTR_TEXTBOX_TAG_U + 73, 512) == 0);

    /* The text goes up: the first line leaves, the second is the first. */
    for (int i = 0; i < 4; ++i) CtrTextbox_Scrolled(0, 0, 4);
    s = CtrTextbox_State();
    assert(s && !s->line[0].used && s->line[1].used && s->line[1].y == 0);
    Print(0, 17, 4);
    assert(CtrTextbox_Raster(sTexels, sStyle) == 1);
    s = CtrTextbox_State();
    assert(s->line[0].used && s->line[0].y == 19 && s->line[0].width == 30);
    assert(Ink(0, 31, CTR_TEXTBOX_TAG_U) == 0 && Ink(0, CTR_TEXTBOX_TAG_U, 512) > 300);
    CtrTextbox_Gone(3);
    assert(CtrTextbox_State()->tag == 0);

    /* Another style, or the palette changed: all of it again. */
    assert(CtrTextbox_Raster(sTexels, CTR_TEXTBOX_DARK_GBA) == 3);
    gPlttBufferUnfaded[242] = 0x1C;
    assert(CtrTextbox_Raster(sTexels, CTR_TEXTBOX_DARK_GBA) == 3);

    /* A picture in it, a third line, or another window in its place: the GBA's. */
    CtrTextbox_Foreign(0);
    assert(!CtrTextbox_State());
    CtrTextbox_Cleared(0, 0x11);
    assert(CtrTextbox_State());
    Print(0, 1, 1); Print(0, 9, 1); Print(0, 17, 1);
    assert(!CtrTextbox_State());
    CtrTextbox_Cleared(0, 0x11);
    CtrTextbox_Gone(1);
    assert(CtrTextbox_State());
    CtrTextbox_Gone(0);
    assert(!CtrTextbox_State());

    /* A battle's messages: the game's own colours, whatever the style. */
    gWindows[2].window = (struct WindowTemplate){.bg = 0, .tilemapLeft = 2, .tilemapTop = 15, .width = 26, .height = 4, .baseBlock = 0x90};
    gWindows[2].tileData = sPixels;
    gPlttBufferUnfaded[1] = 0x7FFF;
    CtrTextbox_Cleared(2, 0xFF);
    {
        uint32_t version = CtrTextbox_Version();

        CtrTextbox_Glyph(2, 0, 1, 0xBB, FONT_NORMAL, false, 6, sBlock, sBlock, 1, 6);
        CtrTextbox_Glyph(2, 0, 17, 0xBB, FONT_NORMAL, false, 6, sBlock, sBlock, 1, 6);
        assert(CtrTextbox_Version() != version);
    }
    s = CtrTextbox_State();
    assert(s && s->kind == CTR_TEXTBOX_BATTLE && s->line[1].y == 18);
    assert(CtrTextbox_Raster(sTexels, CTR_TEXTBOX_LIGHT) == 3 && InkColour(1, false).r == 255);
    CtrTextbox_Cleared(0, 0x11);
    assert(CtrTextbox_Raster(sTexels, CTR_TEXTBOX_LIGHT) == 3);

    /* CLASSIC keeps nothing. */
    sStyle = CTR_TEXTBOX_CLASSIC;
    CtrTextbox_Cleared(0, 0x11);
    Print(0, 1, 3);
    assert(!CtrTextbox_State() && !sLines[0].count);

    /* Both colours of text stand out of both boxes. */
    for (int dark = 0; dark < 2; ++dark)
        for (unsigned c = 2; c <= 4; c += 2)
        {
            Rgb ink = Readable(FromGba(c == 2 ? 0x318C : 0x1C), dark);
            float own = Luminance(ink.r, ink.g, ink.b), ground = dark ? Luminance(69, 86, 96) : Luminance(225, 228, 227);
            float contrast = dark ? (own + .05f) / (ground + .05f) : (ground + .05f) / (own + .05f);
            assert(contrast > 4.5f);
        }
    puts("textbox: ok");
    return 0;
}
'''

with tempfile.TemporaryDirectory() as tmp:
    tmp = Path(tmp)
    subprocess.run([args.python, str(HERE / "scripts/gen_textbox_art.py"), "--output", str(tmp / "box.bin")], check=True)
    (tmp / "test.c").write_text(FIXTURE, encoding="utf-8")
    subprocess.run([args.cc, "-std=gnu99", "-O1", "-w", "-DPLATFORM_3DS", "-DPORT_BRIDGE", "-DMODERN=1", f"-I{HERE / 'src'}", f"-I{HERE / 'include'}",
                    "-iquote", str(HERE.parent / 'include'), str(tmp / "test.c"),
                    str(HERE / "src/3ds_video_decode.c"), "-o", str(tmp / "test"), "-lm"], check=True)
    subprocess.run([str(tmp / "test"), str(tmp / "box.bin")], check=True)
