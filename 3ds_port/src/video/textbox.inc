/* The field's larger message box (3ds_textbox.h), in the place of the GBA's.
 *
 * Seven quads on top of what BG0 has besides the box: the box's two caps and
 * its middle (scripts/gen_textbox_art.py), a line of text each from a texture
 * the letters are written in once, and the arrow. The GBA's box was 174 tiles.
 * Both textures are made the first time the field is shown with the option on.
 */
#define BOX_ART_DIM 128
#define BOX_ART_CALL_X 52   /* the call's box beside the message's */
#define BOX_ART_ICON_Y 72   /* the PokeNav turning, its ground clear */
#define BOX_ART_ARROW_X 40
#define BOX_ICON_DIM 32
#define BOX_ART_TAG_X 60
#define BOX_TAG_X 12         /* the speaker's tag, from the box's corner */
#define BOX_TAG_Y (-15)
#define BOX_TAG_TEXT_X 13
#define BOX_TEXT_X 20
#define BOX_CALL_TEXT_X 9   /* the call's text starts at 32 of its window */
#define BOX_TEXT_Y 8
/* The corner of the GBA's frame: menu.c's box, match_call.c's. */
#define BOX_CORNER 0x201
#define CALL_CORNER 0x078
#define CALL_FRAME_PALETTE 14

static C3D_Tex sFieldBoxArt, sFieldBoxText;
static uint8_t *sFieldBoxLetters;
static bool sFieldBoxFailed;
static int sFieldBoxArtDark = -1;
static int sFieldBoxCap, sFieldBoxArtH, sFieldBoxMargin, sFieldBoxArrowW, sFieldBoxArrowH, sFieldBoxTagCap, sFieldBoxTagH;
static uint16_t sFieldBoxIcon;      /* the icon's first tile, as it was read */
static uint32_t sFieldBoxFrame = ~0u;
static const CtrTextboxState *sFieldBoxState; /* of sFieldBoxFrame */
static int sFieldBoxStyle;
static float sFieldBoxDown;         /* the call's box, sliding in and out */
static int sFieldBoxTag;            /* columns of the NPC NAMES tag over it */
/* The plane being composed was given what lies behind it (RenderBands). */
static bool sPlaneBehind;

static void FieldBoxCopy(uint32_t *texels, const uint8_t *from, int x, int y, int width, int height)
{
    for (int row = 0; row < height; ++row)
        for (int column = 0; column < width; ++column, from += 4)
            texels[CtrVideo_Texel((unsigned)(x + column), (unsigned)(y + row), BOX_ART_DIM)]
                = (uint32_t)from[0] << 24 | (uint32_t)from[1] << 16 | (uint32_t)from[2] << 8 | from[3];
}

/* The art of one style, and at first the letters, from the romfs. */
static bool FieldBoxLoad(bool dark)
{
    uint8_t header[16], *art = NULL;
    const size_t letters = 512 * CTR_TEXTBOX_CELL_BYTES;
    size_t box, arrow, tag, style;
    bool done = false;
    FILE *f = fopen("romfs:/textbox/box.bin", "rb");

    if (f && fread(header, 1, sizeof(header), f) == sizeof(header) && !memcmp(header, "EM3DTBX1", 8))
    {
        sFieldBoxCap = header[8];
        sFieldBoxArtH = header[9];
        sFieldBoxMargin = header[10];
        sFieldBoxArrowW = header[11];
        sFieldBoxArrowH = header[12];
        sFieldBoxTagCap = header[13];
        sFieldBoxTagH = header[14];
        box = (size_t)(2 * sFieldBoxCap + 1) * sFieldBoxArtH * 4;
        arrow = (size_t)sFieldBoxArrowW * sFieldBoxArrowH * 4;
        tag = (size_t)(2 * sFieldBoxTagCap + 1) * sFieldBoxTagH * 4;
        style = 2 * box + arrow + tag;
        art = malloc(style);
        if (2 * sFieldBoxCap + 1 <= BOX_ART_CALL_X && sFieldBoxArtH <= BOX_ART_ICON_Y && art
            && BOX_ART_TAG_X + 2 * sFieldBoxTagCap + 1 <= BOX_ART_DIM && BOX_ART_ICON_Y + sFieldBoxTagH <= BOX_ART_DIM
            && fseek(f, (long)(sizeof(header) + (dark ? style : 0)), SEEK_SET) == 0
            && fread(art, 1, style, f) == style)
        {
            uint32_t *texels = sFieldBoxArt.data;

            memset(texels, 0, BOX_ART_DIM * BOX_ART_DIM * 4);
            for (int kind = 0; kind < 2; ++kind)
                FieldBoxCopy(texels, art + kind * box, kind * BOX_ART_CALL_X, 0, 2 * sFieldBoxCap + 1, sFieldBoxArtH);
            FieldBoxCopy(texels, art + 2 * box, BOX_ART_ARROW_X, BOX_ART_ICON_Y, sFieldBoxArrowW, sFieldBoxArrowH);
            FieldBoxCopy(texels, art + 2 * box + arrow, BOX_ART_TAG_X, BOX_ART_ICON_Y, 2 * sFieldBoxTagCap + 1,
                         sFieldBoxTagH);
            TexFilled(&sFieldBoxArt);
            sFieldBoxIcon = 0;
            done = true;
            if (!sFieldBoxLetters && (sFieldBoxLetters = malloc(letters)) != NULL)
            {
                if (fseek(f, (long)(sizeof(header) + 2 * style), SEEK_SET) == 0
                    && fread(sFieldBoxLetters, 1, letters, f) == letters)
                    CtrTextbox_SetLetters(sFieldBoxLetters, sFieldBoxLetters + 256 * CTR_TEXTBOX_CELL_BYTES);
                else
                {
                    free(sFieldBoxLetters);
                    sFieldBoxLetters = NULL;
                }
            }
        }
    }
    free(art);
    if (f) fclose(f);
    return done;
}

/* Called on every frame of the field, so that the first one of a map, behind
 * its fade, reads the art and not the first one that talks. */
static bool FieldBoxReady(int style)
{
    bool dark = CTR_TEXTBOX_IS_DARK(style);

    if (style == CTR_TEXTBOX_CLASSIC || sFieldBoxFailed) return false;
    if (sFieldBoxArtDark == (int)dark) return true;
    if (!sFieldBoxArt.data)
    {
        if (!C3D_TexInit(&sFieldBoxArt, BOX_ART_DIM, BOX_ART_DIM, GPU_RGBA8)
            || !C3D_TexInit(&sFieldBoxText, CTR_TEXTBOX_TEX_W, CTR_TEXTBOX_TEX_H, GPU_RGBA4))
        {
            if (sFieldBoxArt.data) C3D_TexDelete(&sFieldBoxArt);
            memset(&sFieldBoxArt, 0, sizeof(sFieldBoxArt));
            memset(&sFieldBoxText, 0, sizeof(sFieldBoxText));
            sFieldBoxFailed = true;
            CtrLog_Write(CTR_LOG_ERROR, "video: no memory for the message box (linear free=%lu); the GBA's is shown",
                         (unsigned long)linearSpaceFree());
            return false;
        }
        C3D_TexSetFilter(&sFieldBoxArt, GPU_NEAREST, GPU_NEAREST);
        C3D_TexSetWrap(&sFieldBoxArt, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
        C3D_TexSetFilter(&sFieldBoxText, GPU_NEAREST, GPU_NEAREST);
        C3D_TexSetWrap(&sFieldBoxText, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
        memset(sFieldBoxText.data, 0, sFieldBoxText.size);
        TexFilled(&sFieldBoxText);
    }
    if (!FieldBoxLoad(dark))
    {
        sFieldBoxFailed = true;
        CtrLog_Write(CTR_LOG_ERROR, "video: textbox/box.bin missing or unreadable, the message box stays the GBA's");
        return false;
    }
    sFieldBoxArtDark = dark;
    return true;
}

/* The PokeNav of a call, its white ground (colour 8) left out. */
static void FieldBoxIconSync(unsigned chars, unsigned first)
{
    uint32_t *texels = sFieldBoxArt.data;

    if (first == sFieldBoxIcon) return;
    sFieldBoxIcon = (uint16_t)first;
    for (unsigned y = 0; y < BOX_ICON_DIM; ++y)
        for (unsigned x = 0; x < BOX_ICON_DIM; ++x)
        {
            unsigned address = chars + (first + (y / 8) * 4 + x / 8) * 32 + (y & 7) * 4 + (x & 7) / 2;
            unsigned index = address < 0x10000 ? (sMemory.vram[address] >> ((x & 1) * 4)) & 15 : 8;

            texels[CtrVideo_Texel(x, BOX_ART_ICON_Y + y, BOX_ART_DIM)]
                = index == 8 || index == 0 ? 0 : CtrVideo_RGBA8(gPlttBufferUnfaded[15 * 16 + index], true);
        }
    TexFilled(&sFieldBoxArt);
}

/* Whether BG0's tilemap has the window of `s` whole, in its frame. */
static bool FieldBoxMapped(const CtrTextboxState *s, unsigned map, unsigned size)
{
    bool call = s->kind == CTR_TEXTBOX_CALL;
    unsigned corner = call ? (unsigned)(CALL_FRAME_PALETTE << 12 | CALL_CORNER) : (unsigned)(15u << 12 | BOX_CORNER);

    if (MapEntry(map, size, s->left - (call ? 1u : 2u), s->top - 1u) != corner) return false;
    for (unsigned y = 0; y < s->height; ++y)
        for (unsigned x = call ? 4 : 0; x < s->width; ++x)
            if (MapEntry(map, size, s->left + x, s->top + y)
                != ((unsigned)s->palette << 12 | (s->base + y * s->width + x)))
                return false;
    return true;
}

/* The letters printed since the last time into their texture. */
static bool FieldBoxLetters(int style)
{
    const unsigned bytes = CTR_TEXTBOX_SLOT_H * CTR_TEXTBOX_TEX_W * 2;
    unsigned written = CtrTextbox_Raster(sFieldBoxText.data, style);

    for (unsigned i = 0; i < CTR_TEXTBOX_LINES; ++i)
        if (written & (1u << i)) GSPGPU_FlushDataCache((uint8_t *)sFieldBoxText.data + i * bytes, bytes);
    if (written) TexelsWritten();
    return written != 0;
}

/* The box shown in this frame, or NULL for the GBA's. Looked up once a frame. */
static const CtrTextboxState *FieldBox(void)
{
    unsigned control = Reg(8), size = control >> 14, map = ((control >> 8) & 31) * 0x800;
    unsigned chars = ((control >> 2) & 3) * 0x4000;
    unsigned scrollX = Reg(0x10) & 511, scrollY = Reg(0x12) & 511;
    const CtrTextboxState *s;

    if (!(sFieldUi || sFieldVoxel) || sFieldBanner || sTransitionCompose) return NULL;
    if (sFieldBoxFrame == sStats.frames) return sFieldBoxState;
    sFieldBoxFrame = sStats.frames;
    sFieldBoxState = NULL;
    sFieldBoxStyle = TextBoxStyle();
    if (!FieldBoxReady(sFieldBoxStyle) || !(Reg(0) & 0x100) || (control & 128) || scrollX) return NULL;
    s = CtrTextbox_State();
    if (!s || s->kind == CTR_TEXTBOX_BATTLE || (scrollY && s->kind != CTR_TEXTBOX_CALL) || (scrollY && scrollY < 448)) return NULL;
    if (!FieldBoxMapped(s, map, size)) return NULL;
    /* The call slides in from 32 lines down; this box is further from the edge. */
    sFieldBoxDown = scrollY ? roundf((float)(512 - scrollY) * (CTR_GAME_HEIGHT - CTR_TEXTBOX_Y + 4) / 32.0f) : 0.0f;
    if (s->kind == CTR_TEXTBOX_CALL) FieldBoxIconSync(chars, MapEntry(map, size, s->left, s->top) & 1023);
    sFieldBoxTag = 0;
    if (s->kind == CTR_TEXTBOX_MESSAGE)
        while (sFieldBoxTag < 28 && (MapEntry(map, size, s->left - 1u + (unsigned)sFieldBoxTag, s->top - 3u) & 1023)
                                    == (unsigned)(CTR_TEXTBOX_TAG_BLOCK + sFieldBoxTag))
            ++sFieldBoxTag;
    FieldBoxLetters(sFieldBoxStyle);
    return sFieldBoxState = s;
}

/* The rectangle [x0, x1) x [y0, y1) of BG0 drawn (dx, dy) away. */
static void FieldBoxRest(unsigned bg, int x0, int x1, int y0, int y1, int dx, int dy)
{
    int clipX0 = sClipX0, clipX1 = sClipX1, clipY0 = sClipY0, clipY1 = sClipY1, viewY = sViewY;
    float shift = sLayerShift;

    if (x0 > sClipX0) sClipX0 = x0;
    if (x1 < sClipX1) sClipX1 = x1;
    if (y0 > sClipY0) sClipY0 = y0;
    if (y1 < sClipY1) sClipY1 = y1;
    if (sClipX0 < sClipX1 && sClipY0 < sClipY1)
    {
        sLayerShift += (float)dx;
        sViewY += dy;
        if (!DrawFieldBgTex(bg)) DrawTextBg(bg);
    }
    sClipX0 = clipX0;
    sClipX1 = clipX1;
    sClipY0 = clipY0;
    sClipY1 = clipY1;
    sViewY = viewY;
    sLayerShift = shift;
}

static void FieldBoxQuad(C3D_Tex *tex, int u, int v, int width, int height, float x, float y, float stretch,
                         const C2D_ImageTint *tint)
{
    const float w = tex->width, h = tex->height;
    const Tex3DS_SubTexture part = {(u16)width, (u16)height, u / w, 1 - v / h, (u + width) / w, 1 - (v + height) / h};

    C2D_DrawImageAt((C2D_Image){tex, &part}, x, y, 0, tint, stretch, 1);
    ++sStats.tiles;
}

/* The lines and the arrow, which stays left of `last`. */
static void FieldBoxText(const CtrTextboxState *s, float textX, float textY, float last, const C2D_ImageTint *tint)
{
    for (int i = 0; i < CTR_TEXTBOX_LINES; ++i)
    {
        /* The slot's first row is one over the line; going up, it is cut at
         * the box's inside. */
        int top = s->line[i].y - 1, cut = top < -2 ? -2 - top : 0;

        if (!s->line[i].used || cut >= CTR_TEXTBOX_LINE_H) continue;
        FieldBoxQuad(&sFieldBoxText, 0, i * CTR_TEXTBOX_SLOT_H + cut, s->line[i].width, CTR_TEXTBOX_LINE_H - cut,
                     textX, textY + top + cut, 1, tint);
    }
    if (s->arrow)
    {
        float ax = textX + s->arrowX + 3;

        FieldBoxQuad(&sFieldBoxArt, BOX_ART_ARROW_X, BOX_ART_ICON_Y, sFieldBoxArrowW, sFieldBoxArrowH,
                     ax < last ? ax : last, textY + s->arrowY + 6, 1, tint);
    }
}

/* The rows of the frame's tiles to its edge: the tag comes down by them, its
 * last one on the edge. */
#define BOX_FRAME_CLEAR 4
/* The tag's, three over menu.c's box. */
#define BOX_TAG_ROW 21

/*
 * The GBA's box under the tag of who is talking (3ds_npc_names.c): the tag's
 * window ends where the frame's tiles begin, some rows over the box, and is
 * drawn down on its edge. False when there is none.
 */
static bool DrawFieldTag(unsigned bg)
{
    unsigned control = Reg(8), size = control >> 14, map = ((control >> 8) & 31) * 0x800;
    const int top = BOX_TAG_ROW * 8, below = top + 16;
    int columns = 0, right;

    if (bg != 0 || !(sFieldUi || sFieldVoxel) || sFieldBanner || sTransitionCompose || (control & 128)
        || ((Reg(0x10) | Reg(0x12)) & 511) || (MapEntry(map, size, 1, BOX_TAG_ROW) & 1023) != CTR_TEXTBOX_TAG_BLOCK
        || (MapEntry(map, size, 0, BOX_TAG_ROW + 2) & 1023) != BOX_CORNER)
        return false;
    while (columns < 28 && (MapEntry(map, size, 1u + (unsigned)columns, BOX_TAG_ROW) & 1023) == (unsigned)(CTR_TEXTBOX_TAG_BLOCK + columns))
        ++columns;
    right = (1 + columns) * 8;
    FieldBoxRest(bg, 0, CTR_GAME_WIDTH, 0, top, 0, 0);
    FieldBoxRest(bg, right, CTR_GAME_WIDTH, top, below, 0, 0);
    FieldBoxRest(bg, 0, right, top, below, 0, BOX_FRAME_CLEAR);
    FieldBoxRest(bg, 0, CTR_GAME_WIDTH, below, CTR_GAME_HEIGHT, 0, 0);
    return true;
}

/* BG0 with the larger box in it; false to draw it as the GBA's. */
static bool DrawFieldBox(unsigned bg, bool effects)
{
    const CtrTextboxState *s = bg == 0 ? FieldBox() : NULL;
    const int cap = sFieldBoxCap, h = sFieldBoxArtH, m = sFieldBoxMargin;
    C2D_ImageTint tint;
    float x, y, textX, textY;
    int art, above;

    if (!s) return DrawFieldTag(bg);
    /* What else the layer has: windows over the box, and the tag of who is
     * talking, drawn anew. */
    above = s->top * 8 - 8;
    if (sFieldBoxTag)
    {
        int right = (s->left - 1 + sFieldBoxTag) * 8;

        FieldBoxRest(bg, 0, CTR_GAME_WIDTH, 0, above - 16, 0, 0);
        FieldBoxRest(bg, right, CTR_GAME_WIDTH, above - 16, above, 0, 0);
    }
    else if (s->kind == CTR_TEXTBOX_MESSAGE)
        FieldBoxRest(bg, 0, CTR_GAME_WIDTH, 0, above, 0, 0);

    x = roundf(sLayerShift - CTR_FIELD_UI_SHIFT) + CTR_TEXTBOX_X + CTR_VIEW_X;
    y = CTR_TEXTBOX_Y + sFieldBoxDown + CTR_VIEW_Y;
    art = s->kind == CTR_TEXTBOX_CALL ? BOX_ART_CALL_X : 0;
    HudBlend(bg, effects);
    ViewBase();
    /* The fade the box's own palette is under; its art and letters are unfaded. */
    PaletteFadeTint(&tint, s->palette, s->kind == CTR_TEXTBOX_CALL ? 8 : 1, s->kind == CTR_TEXTBOX_CALL ? 8 : 1);
    FieldBoxQuad(&sFieldBoxArt, art, 0, cap, h, x - m, y - m, 1, &tint);
    FieldBoxQuad(&sFieldBoxArt, art + cap, 0, 1, h, x - m + cap, y - m, CTR_TEXTBOX_W + 2 * m - 2 * cap, &tint);
    FieldBoxQuad(&sFieldBoxArt, art + cap + 1, 0, cap, h, x + CTR_TEXTBOX_W + m - cap, y - m, 1, &tint);
    if (sFieldBoxTag && s->tag)
    {
        const float tx = x + BOX_TAG_X - m, ty = y + BOX_TAG_Y - m;
        const int tagCap = sFieldBoxTagCap, wide = s->tag + 2 * BOX_TAG_TEXT_X + 2 * m - 2 * tagCap;

        FieldBoxQuad(&sFieldBoxArt, BOX_ART_TAG_X, BOX_ART_ICON_Y, tagCap, sFieldBoxTagH, tx, ty, 1, &tint);
        FieldBoxQuad(&sFieldBoxArt, BOX_ART_TAG_X + tagCap, BOX_ART_ICON_Y, 1, sFieldBoxTagH, tx + tagCap, ty, wide, &tint);
        FieldBoxQuad(&sFieldBoxArt, BOX_ART_TAG_X + tagCap + 1, BOX_ART_ICON_Y, tagCap, sFieldBoxTagH, tx + tagCap + wide,
                     ty, 1, &tint);
        FieldBoxQuad(&sFieldBoxText, CTR_TEXTBOX_TAG_U, 0, s->tag + 2, CTR_TEXTBOX_LINE_H, x + BOX_TAG_X + BOX_TAG_TEXT_X,
                     y + BOX_TAG_Y, 1, &tint);
    }
    if (s->kind == CTR_TEXTBOX_CALL)
        FieldBoxQuad(&sFieldBoxArt, 0, BOX_ART_ICON_Y, BOX_ICON_DIM, BOX_ICON_DIM, x + 10,
                     y + (CTR_TEXTBOX_H - BOX_ICON_DIM) / 2, 1, &tint);
    textX = x + (s->kind == CTR_TEXTBOX_CALL ? BOX_CALL_TEXT_X : BOX_TEXT_X);
    textY = y + BOX_TEXT_Y;
    FieldBoxText(s, textX, textY, x + CTR_TEXTBOX_W - 9 - sFieldBoxArrowW, &tint);
    C2D_Flush();
    /* In a plane of the 3D screen that was given what lies behind it, the box's
     * pixels are blended already: the plane hides what is behind it there. */
    if (sPlaneBehind)
    {
        C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_ALPHA);
        C2D_DrawRectSolid(x + 4, y + 4, 0, CTR_TEXTBOX_W - 8, CTR_TEXTBOX_H - 8, C2D_Color32(0, 0, 0, 255));
        if (sFieldBoxTag && s->tag)
            C2D_DrawRectSolid(x + BOX_TAG_X + 7, y + BOX_TAG_Y + 1, 0, s->tag + 2 * BOX_TAG_TEXT_X - 14, 18,
                              C2D_Color32(0, 0, 0, 255));
        C2D_Flush();
        C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
    }
    BlendForget();
    return true;
}

/* ---- A battle's messages, in the battle's own box (boxtext.inc). ---- */
/* The message window's text in the new letters, made ready; `any`: there is some. */
static bool BattleLettersReady(bool *any)
{
    int style = TextBoxStyle();
    const CtrTextboxState *s;

    if (!FieldBoxReady(style)) return false;
    s = CtrTextbox_State();
    if (!s || s->kind != CTR_TEXTBOX_BATTLE) return false;
    FieldBoxLetters(style);
    *any = s->line[0].used || s->line[1].used;
    return true;
}

/* Right of the GBA's text: the box is far wider than its longest line. */
#define BATTLE_LETTERS_X 8

/* (x, y): the top left of the GBA's text, 32 rows of it. */
static void DrawBattleLetters(float x, float y, const C2D_ImageTint *tint)
{
    FieldBoxText(CtrTextbox_State(), x + BATTLE_LETTERS_X, y - 1, x + 340, tint);
}

/* What of it the kept text is drawn from (btext.inc). */
static uint32_t BattleLettersKey(void)
{
    int style = TextBoxStyle();

    return style == CTR_TEXTBOX_CLASSIC ? 0 : CtrTextbox_Version() * CTR_TEXTBOX_STYLES + (uint32_t)style;
}
