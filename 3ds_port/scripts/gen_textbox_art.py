#!/usr/bin/env python3
"""The field's larger message box (3ds_textbox.c): the port's own art.

The box, the PokeNav call's box, the speaker's tag and the arrow are drawn here
as rounded rectangles and polygons, at 5x (the last two 8x) and averaged down; the colours
are those of the GBA's boxes, which they stand for. Each box is kept as its two
caps and one column of the middle, which the renderer stretches.

The letters are assets/textbox/letters.png, Noto Sans Mono CJK set for the
screen (SIL Open Font License 1.1, assets/textbox/OFL.txt): a grid of 16x32
cells of 10x19 pixels, the Latin character codes of the game's text, then the
Japanese ones. An empty cell is a character Noto has no letter for, or one that
is the game's own sign: the game draws it from its own font. Made once by hand:

    gen_textbox_art.py --letters <NotoSansCJK-Regular.ttc>

Nothing here comes from the game's art.

Output (little endian): b"EM3DTBX1", u8 cap width, u8 height, u8 margin,
u8 arrow width, u8 arrow height, u8 tag's cap width, u8 tag's height, 0; for the light and then the dark
style: the message box and the call's box ((2 * cap + 1) * height RGBA8 each,
straight alpha: left cap, middle column, right cap), the arrow and the tag (as
the boxes); then the 512 letters, 5 * 19 bytes each, two pixels a byte, the left one low.
"""

import argparse
import re
import struct
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter

HERE = Path(__file__).resolve().parent.parent
LETTERS = HERE / "assets/textbox/letters.png"
MAGIC = b"EM3DTBX1"
SS = 5
HEIGHT, MARGIN, CAP = 54, 4, 24
CELL_W, CELL_H = 10, 19

TEAL = [(0, 9, (20, 120, 104), (10, 84, 80), .9), (1, 8, (40, 246, 172), (0, 206, 138), 1),
        ((3.2, 3.2), 6.5, (20, 214, 200), (0, 166, 156), 1)]
CALL = [(0, 8, (70, 74, 96), (48, 52, 72), 1), (1, 7, (178, 255, 214), (106, 226, 172), 1),
        (3, 5.5, (32, 206, 140), (22, 170, 116), 1), (4, 5, (214, 172, 24), (176, 136, 0), 1)]
LIGHT = ((255, 255, 255), (244, 250, 248), .90)
DARK = ((30, 58, 70), (16, 34, 46), .80)
# The same frames round both fills (inset, radius, top colour, bottom colour, alpha).
STYLES = [[TEAL + [((7, 3.2), 7, *fill)], CALL + [(5.2, 4.2, *fill)]] for fill in (LIGHT, DARK)]
# Fill and edge of the arrow; its shine.
ARROWS = [((232, 44, 40), (150, 16, 22), (255, 150, 120)), ((255, 92, 84), (120, 10, 20), (255, 150, 120))]
ARROW_W, ARROW_H = 13, 12
# The tag's layers, of the light and of the dark style: inset, top colour, bottom colour.
TAG_CAP, TAG_H = 18, 20
TAGS = [[(0, (12, 92, 84), (6, 60, 60)), (1, (150, 255, 222), (20, 214, 170)), (2, (20, 196, 178), (0, 128, 128))],
        [(0, (12, 92, 84), (6, 60, 60)), (1, (40, 246, 172), (0, 206, 138)), (2.2, (24, 70, 80), (12, 40, 52))]]


def down(image, times):
    """Averaged down, colours weighted by their alpha."""
    size = (image.width // times, image.height // times)
    return image.convert("RGBa").resize(size, Image.BOX).convert("RGBA")


def rounded(size, box, radius):
    mask = Image.new("L", size)
    x0, y0, x1, y1 = (int(v * SS) for v in box)
    ImageDraw.Draw(mask).rounded_rectangle([x0, y0, x1 - 1, y1 - 1], radius=int(radius * SS), fill=255)
    return mask


def gradient(size, top, bottom, alpha):
    column = Image.new("RGBA", (1, size[1]))
    for y in range(size[1]):
        t = y / (size[1] - 1)
        column.putpixel((0, y), tuple(round(a + (b - a) * t) for a, b in zip(top, bottom)) + (round(alpha * 255),))
    return column.resize(size, Image.NEAREST)


def panel(layers):
    """Left cap, one column of the middle, right cap, with the shadow's margin."""
    width = 2 * CAP + 1
    size = (width * SS, (HEIGHT + 2 * MARGIN) * SS)
    right, bottom = width - MARGIN, MARGIN + HEIGHT
    shadow = rounded(size, (MARGIN + 1, MARGIN + 2, right - 1, bottom + 2), 8).filter(
        ImageFilter.GaussianBlur(1.5 * SS))
    art = Image.new("RGBA", size, (16, 32, 36, 0))
    art.putalpha(shadow.point(lambda v: round(v * .35)))
    for inset, radius, top, low, alpha in layers:
        ix, iy = inset if isinstance(inset, tuple) else (inset, inset)
        art.paste(gradient(size, top, low, alpha), (0, 0),
                  rounded(size, (MARGIN + ix, MARGIN + iy, right - ix, bottom - iy), radius))
    return down(art, SS)


def arrow(fill, edge, shine):
    times = 8
    size = (ARROW_W * times, ARROW_H * times)

    def shape(grow):
        mask = Image.new("L", size)
        points = [(1.2 + grow, 1.2 + grow), (11 - grow, 1.2 + grow), (11 - grow, 4.6), (6.1, 9.6 - grow * 1.3),
                  (1.2 + grow, 4.6)]
        ImageDraw.Draw(mask).polygon([(x * .8 * times, y * .8 * times) for x, y in points], fill=255)
        return mask.filter(ImageFilter.GaussianBlur(times * .55)).point(lambda v: 255 if v > 120 else 0)

    outer, inner = shape(0), shape(1.15)
    art = Image.new("RGBA", size, (40, 50, 54, 0))
    art.paste((40, 50, 54, 77), (times, times), outer)
    art.paste(edge + (255,), (0, 0), outer)
    art.paste(fill + (255,), (0, 0), inner)
    top = size[1] * 33 // 100
    mixed = tuple(round(a + (b - a) * .75) for a, b in zip(fill, shine))
    art.paste(mixed + (255,), (0, 0), inner.crop((0, 0, size[0], top)))
    return down(art, times)


def tag(layers):
    """The speaker's: a slanted tab whose lower edge lies over the box's."""
    times, width = 8, 2 * TAG_CAP + 1
    size = (width * times, (TAG_H + 2 * MARGIN) * times)
    right, bottom = width - MARGIN, MARGIN + TAG_H

    def shape(inset):
        mask, along = Image.new("L", size), inset * 1.2
        points = [(MARGIN + 7 + along * .8, MARGIN + inset), (right - along * 1.3, MARGIN + inset),
                  (right - 7 - along * .8, bottom - inset), (MARGIN + along * 1.3, bottom - inset)]
        ImageDraw.Draw(mask).polygon([(x * times, y * times) for x, y in points], fill=255)
        return mask.filter(ImageFilter.GaussianBlur(times * 1.5)).point(lambda v: 255 if v > 127 else 0)

    shadow = Image.new("L", size)
    shadow.paste(shape(0).filter(ImageFilter.GaussianBlur(1.3 * times)), (0, times * 3 // 2))
    art = Image.new("RGBA", size, (16, 32, 36, 0))
    art.putalpha(shadow.point(lambda v: round(v * .4)))
    for inset, top, low in layers:
        art.paste(gradient(size, top, low, 1), (0, 0), shape(inset))
    return down(art, times)


def letters():
    """assets/textbox/letters.png, two pixels a byte."""
    sheet = Image.open(LETTERS).convert("L")
    if sheet.size != (16 * CELL_W, 32 * CELL_H):
        raise SystemExit(f"{LETTERS}: {sheet.size}")
    out = bytearray()
    for code in range(512):
        x, y = code % 16 * CELL_W, code // 16 * CELL_H
        cell = sheet.crop((x, y, x + CELL_W, y + CELL_H)).tobytes()
        levels = [(v * 15 + 127) // 255 for v in cell]
        out += bytes(levels[i] | levels[i + 1] << 4 for i in range(0, len(levels), 2))
    return bytes(out)


def generate():
    out = bytearray(MAGIC + struct.pack("<8B", CAP, HEIGHT + 2 * MARGIN, MARGIN, ARROW_W, ARROW_H, TAG_CAP, TAG_H + 2 * MARGIN, 0))
    for style, colours, layers in zip(STYLES, ARROWS, TAGS):
        for box in style:
            out += panel(box).tobytes()
        out += arrow(*colours).tobytes() + tag(layers).tobytes()
    return bytes(out + letters())


# ------------------------------------------------------------------ letters.png

# The codes drawn from the game's own font: its signs, not letters
# (the superscripts and ligatures of its names, arrows, LV., PP, ID, No, ...).
OWN = {0x34, 0x53, 0x54, 0xB0, 0xEF, 0xB5, 0xB6, *range(0x55, 0x5A), *range(0x79, 0x7D), *range(0xF7, 0x100)}


def character_codes():
    """{code: character}, Latin and Japanese, as charmap.txt has them."""
    latin, kana, chars = {}, {}, {}
    for line in (HERE.parent / "charmap.txt").read_text(encoding="utf-8").splitlines():
        match = re.match(r"^'(\\?.)'\s*=\s*([0-9A-Fa-f]{2})\s*(@.*)?$", line.strip())
        if not match:
            continue
        char, code = match[1][-1], int(match[2], 16)
        if 0x3040 <= ord(char) < 0x3100 or char == "ー":
            kana[code] = char
        elif char not in chars:
            chars[char] = code
            latin.setdefault(code, char)
    latin.update({0x2F: "Ã", 0x30: "Õ", 0x31: "ã", 0x32: "õ"})   # the Portuguese game's
    return latin, kana


def advances():
    """How far the game's font moves on after each Latin character."""
    text = (HERE.parent / "src/fonts.c").read_text(encoding="utf-8")
    table = re.search(r"gFontNormalLatinGlyphWidths\[\] = \{(.*?)\};", text, re.S)[1]
    return [int(v) for v in re.findall(r"\d+", table)]


def make_letters(font):
    from PIL import ImageFont

    k = 7 / 6
    faces = [ImageFont.truetype(font, int(size * k * 8), index=5) for size in (12.24, 10.15)]
    latin, kana = character_codes()
    widths = advances()
    sheet = Image.new("L", (16 * CELL_W, 32 * CELL_H))
    for code in range(512):
        japanese, low = code >= 256, code & 255
        char = (kana.get(low) if japanese else None) or latin.get(low)
        if char is None or (low in OWN and not (japanese and low in kana)) or char.isspace():
            continue
        advance = 8 if japanese else widths[low]
        big = Image.new("L", (480, 8 * CELL_H))
        ImageDraw.Draw(big).text((120, 14 * 8), char, font=faces[japanese], fill=255, anchor="ls")
        box = big.getbbox()
        if not box:
            continue
        glyph = big.crop((box[0], 0, box[2], big.height))
        # No wider than the original's advance leaves it, and centred in it.
        room = int((advance * k - (1.0 if advance > 4 else .6)) * 8)
        if glyph.width > room:
            glyph = glyph.resize((room, glyph.height), Image.LANCZOS)
        left = 3 if char in ".," else max(0, round((advance * k - 1 - glyph.width / 8) / 2 * 8))
        cell = Image.new("L", (CELL_W * 8, CELL_H * 8))
        cell.paste(glyph, (left, 0))
        sheet.paste(cell.resize((CELL_W, CELL_H), Image.BOX), (code % 16 * CELL_W, code // 16 * CELL_H))
    LETTERS.parent.mkdir(parents=True, exist_ok=True)
    sheet.save(LETTERS, optimize=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--output", type=Path)
    parser.add_argument("--letters", type=Path, help="make letters.png anew from this Noto Sans CJK collection")
    args = parser.parse_args()
    if args.letters:
        make_letters(str(args.letters))
    if args.output:
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_bytes(generate())


if __name__ == "__main__":
    main()
