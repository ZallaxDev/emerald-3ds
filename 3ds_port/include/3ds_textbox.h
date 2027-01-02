#ifndef CTR_TEXTBOX_INCLUDED
#define CTR_TEXTBOX_INCLUDED

/*
 * The field's message box - dialogue, signs - and the PokeNav call's, 7/6 the
 * size of the GBA's (OPTIONS > GENERAL > SYSTEM > TEXT BOX).
 *
 * The game goes on writing its own window; text.c and window.c also tell this
 * module what they write in it: which characters, where, the arrow, the text
 * moving up, the window emptied. From that it keeps the letters of the larger
 * box in a texture, each one written once, when it is printed. The compositor
 * (video/textbox.inc) draws the box in the place of the GBA's as long as what
 * the window shows is known whole; with the option on CLASSIC nothing is
 * recorded, loaded or drawn, and the picture is the GBA's. A battle's messages
 * are in the new letters too, in the battle's own box (video/boxtext.inc).
 *
 * SDK-free: the game and the compositor both include it.
 */
#include <stdbool.h>
#include <stdint.h>

/* settings.txt text_box. The last two: the same with the GBA's letters. */
enum
{
    CTR_TEXTBOX_CLASSIC,
    CTR_TEXTBOX_LIGHT,
    CTR_TEXTBOX_DARK,
    CTR_TEXTBOX_LIGHT_GBA,
    CTR_TEXTBOX_DARK_GBA,
    CTR_TEXTBOX_STYLES
};
#define CTR_TEXTBOX_IS_DARK(style) ((style) == CTR_TEXTBOX_DARK || (style) == CTR_TEXTBOX_DARK_GBA)

/* The box on the screen, in pixels. */
#define CTR_TEXTBOX_W 292
#define CTR_TEXTBOX_H 54
#define CTR_TEXTBOX_X 54
#define CTR_TEXTBOX_Y 178

/* The first tile of the tag over the box (3ds_npc_names.h). */
#define CTR_TEXTBOX_TAG_BLOCK 0x151

enum { CTR_TEXTBOX_NONE, CTR_TEXTBOX_MESSAGE, CTR_TEXTBOX_CALL, CTR_TEXTBOX_BATTLE };

/* The letters' texture (RGBA4, CtrVideo_Texel's order): a line of text a slot. */
#define CTR_TEXTBOX_LINES 2
#define CTR_TEXTBOX_TEX_W 512
#define CTR_TEXTBOX_TEX_H 64
#define CTR_TEXTBOX_SLOT_H 32
/* A line's rows in its slot, its top one a pixel over the letters' cell. */
#define CTR_TEXTBOX_LINE_H 21
/* The tag's name, right of the first line, which never gets there. */
#define CTR_TEXTBOX_TAG_U 272

/* letters.png's cells, as the romfs has them: two pixels a byte. */
#define CTR_TEXTBOX_CELL_W 10
#define CTR_TEXTBOX_CELL_H 19
#define CTR_TEXTBOX_CELL_BYTES (CTR_TEXTBOX_CELL_W / 2 * CTR_TEXTBOX_CELL_H)

typedef struct
{
    uint8_t kind;
    uint8_t left, top, width, height, palette; /* the game's window, in tiles */
    uint16_t base;
    bool arrow;
    int16_t tag;        /* the speaker's name, this wide; 0: none */
    /* From the text's origin (a window's x 0, y 1), in screen pixels. */
    int16_t arrowX, arrowY;
    struct
    {
        bool used;
        int16_t y, width;
    } line[CTR_TEXTBOX_LINES];
} CtrTextboxState;

/* ---- Told by the game's window.c and text.c. ---- */
/* The window filled whole with one colour: what it shows from here on is known. */
void CtrTextbox_Cleared(uint8_t window, uint8_t fill);
/* The window gone, or another's; 0xFF: all of them. */
void CtrTextbox_Gone(uint8_t window);
/* A part of it filled. */
void CtrTextbox_Erased(uint8_t window, uint8_t fill, int x, int y, int width, int height);
void CtrTextbox_Scrolled(uint8_t window, uint8_t direction, uint8_t distance);
/* Something drawn in it that is not text: the GBA's box shows it. */
void CtrTextbox_Foreign(uint8_t window);
/* A character, whose 16x16 pixels (two tiles over two) hold colour indices. */
void CtrTextbox_Glyph(uint8_t window, int x, int y, uint16_t glyph, uint8_t font, bool japanese, int width,
                      const uint32_t *top, const uint32_t *bottom, uint8_t fg, uint8_t shadow);
/* The arrow, the GBA's raised by `up` pixels. */
void CtrTextbox_Arrow(uint8_t window, int x, int y, int up);

/* The tag over the box is this window; what is printed in it between `printing`
 * and not is the name on it. */
void CtrTextbox_Tag(uint8_t window, bool printing);

/* ---- For the compositor. ---- */
int CtrTextbox_Style(void);
/* What the window shows; NULL while it is not known whole. */
const CtrTextboxState *CtrTextbox_State(void);
/* Another number whenever what it shows is. */
uint32_t CtrTextbox_Version(void);
/* The letters' cells of the language's half (256), or NULL for the GBA's. */
void CtrTextbox_SetLetters(const uint8_t *latin, const uint8_t *japanese);
/* The letters printed since the last call into the texture: the slots written,
 * a bit each. */
unsigned CtrTextbox_Raster(uint16_t *texels, int style);

#endif
