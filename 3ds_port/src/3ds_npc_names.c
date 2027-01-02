/*
 * NPC NAMES (off by default, 3ds_extras.c): who is talking, on a tag over the
 * field's message box instead of in the text.
 *
 * The game's own script says it: what a named character says starts with
 * "NAME: ", at the start of the message or of any of its pages. The name is
 * taken out of the text and put on the tag, for that page and the ones after
 * it until another speaker's. What nobody signs keeps no tag, and a page two
 * characters share (TATE and LIZA) stays as it is written. Where a character
 * goes on in a second message without signing it, or a trainer speaks, who
 * never does, data/text/ctr_same_speaker.inc says whose the text is.
 *
 * The box's functions come here first through the linker (--wrap, full.mk), so
 * src/ stays as it is. The Japanese script writes its speakers another way:
 * there is no option there.
 */
#include "global.h"
#include "bg.h"
#include "data.h"
#include "field_message_box.h"
#include "menu.h"
#include "pokemon.h"
#include "string_util.h"
#include "task.h"
#include "text.h"
#include "window.h"
#include "constants/trainers.h"
#include "3ds_extras.h"
#include "3ds_npc_names.h"

bool8 __real_ShowFieldMessage(const u8 *str);
bool8 __real_ShowFieldMessageFromBuffer(void);
bool8 __real_ShowFieldAutoScrollMessage(const u8 *str);
void __real_AddTextPrinterForMessage(bool8 allowSkippingDelayWithButtonPress);
void __real_HideFieldMessageBox(void);
s16 CtrText_PrinterPage(u8 windowId, const u8 *str); /* text.c */

/* The box's own tiles and palette (menu.c). */
#define BOX_CORNER_TILE 0x201
#define BOX_PALETTE 15
#define TAG_FILL 1     /* the palette's white */
#define TAG_EDGE 13    /* the box's edge */
#define TAG_SIDE 14    /* the thicker line inside it, at its sides */
#define TAG_SOFT 11    /* between that and the white */
/* Frames a message may take to draw its box (Task_DrawFieldMessage: two). */
#define BOX_WAIT 30

/* Pairs: a text nobody signs, and one its speaker signs; the same text twice
 * is a sign, with no speaker. Ends with NULL. */
extern const u8 gCtrSameSpeakerTexts[];
/* The same with a trainer's number for the second. */
extern const u8 gCtrTrainerTexts[];

static struct CtrNpcNames sNames;
static const u8 *sSpeaker;
static u8 sTagWindow = WINDOW_NONE;
static u8 sTagName = CTR_NPC_NONE;
static bool8 sForBox;          /* the tag goes over the message box (3ds_textbox.h) */
static u8 sPage, sWait;
static bool8 sFieldMessage;
static bool8 sSign;            /* the text is a sign, whatever its lines start with */

/* A capital, a digit or what stands between the words of a name, in the
 * game's characters. */
static bool8 IsNameChar(u8 c)
{
    return (c >= CHAR_A && c <= CHAR_Z) || (c >= CHAR_0 && c <= CHAR_9) || c == CHAR_SPACE || c == CHAR_PERIOD
        || c == CHAR_HYPHEN || c == CHAR_SGL_QUOTE_RIGHT || c == CHAR_AMPERSAND || c == CHAR_QUESTION_MARK
        || (c >= 0x01 && c <= 0x14) || c == 0x5A      /* À to Ñ, Í */
        || c == 0x2F || c == 0x30                     /* Ã Õ (the Portuguese build's) */
        || (c >= 0xF1 && c <= 0xF3);                  /* Ä Ö Ü */
}

/* The length of the "NAME: " s starts with, 0 for none. */
static u8 SpeakerLength(const u8 *s, u8 *nameLength)
{
    u8 n = 0;

    while (n <= CTR_NPC_NAME_MAX && IsNameChar(s[n]))
        ++n;
    if (n < 2 || n > CTR_NPC_NAME_MAX || s[n] != CHAR_COLON || s[n + 1] != CHAR_SPACE
     || s[0] == CHAR_SPACE || (s[0] >= CHAR_0 && s[0] <= CHAR_9))
        return 0;
    *nameLength = s[n - 1] == CHAR_SPACE ? n - 1 : n;   /* "NOM : " */
    return n + 2;
}

/* A page that tells about someone, not said by them: "WALLY received ...". */
static bool8 StartsWithWord(const u8 *s, const u8 *word)
{
    u8 n = 0;

    while (word[n] != EOS)
    {
        if (s[n] != word[n])
            return FALSE;
        ++n;
    }
    return n != 0 && s[n] == CHAR_SPACE;
}

/* The length of what is at s: a character, or a control code whole; 0 at the end. */
static u8 UnitLength(const u8 *s)
{
    if (s[0] == EOS || (s[0] == EXT_CTRL_CODE_BEGIN && s[1] == EOS))
        return 0;
    if (s[0] == EXT_CTRL_CODE_BEGIN)
        return 1 + GetExtCtrlCodeLength(s[1]);
    return s[0] == PLACEHOLDER_BEGIN || s[0] == CHAR_EXTRA_SYMBOL || s[0] == CHAR_KEYPAD_ICON ? 2 : 1;
}

/* tag holds CTR_NPC_TAG_MAX characters, the end's among them. */
static void Append(u8 *tag, const u8 *text)
{
    u32 n = 0;

    while (tag[n] != EOS)
        ++n;
    while (n < CTR_NPC_TAG_MAX - 1 && *text != EOS)
        tag[n++] = *text++;
    tag[n] = EOS;
}

void CtrNpcNames_Split(u8 *text, const u8 *player, const u8 *speaker, struct CtrNpcNames *names)
{
    const u8 *src = text;
    u8 *dst = text;
    u8 current = CTR_NPC_NONE;

    memset(names, 0, sizeof(*names));
    memset(names->page, CTR_NPC_NONE, sizeof(names->page));
    if (speaker != NULL)
    {
        names->name[0][0] = EOS;
        Append(names->name[0], speaker);
        names->count = 1;
        current = 0;
    }
    for (u32 page = 0;; ++page)
    {
        const u8 *end = src;
        u8 nameLength = 0, skip, unit, other;
        bool8 shared = FALSE;

        while ((unit = UnitLength(end)) != 0 && *end != CHAR_PROMPT_CLEAR)
        {
            if ((*end == CHAR_NEWLINE || *end == CHAR_PROMPT_SCROLL) && SpeakerLength(end + 1, &other))
                shared = TRUE;
            end += unit;
        }
        skip = SpeakerLength(src, &nameLength);
        if (page >= CTR_NPC_PAGES || shared)
        {
            current = CTR_NPC_NONE;
            skip = 0;
        }
        else if (skip)
        {
            for (current = 0; current < names->count; ++current)
                if (names->name[current][nameLength] == EOS && memcmp(names->name[current], src, nameLength) == 0)
                    break;
            if (current == names->count)
            {
                if (names->count == CTR_NPC_NAMES)
                {
                    current = CTR_NPC_NONE;
                    skip = 0;
                }
                else
                {
                    memcpy(names->name[current], src, nameLength);
                    names->name[current][nameLength] = EOS;
                    ++names->count;
                }
            }
        }
        if (page < CTR_NPC_PAGES && current != CTR_NPC_NONE
         && (skip || !(StartsWithWord(src, player) || StartsWithWord(src, names->name[current]))))
            names->page[page] = current;
        for (src += skip; src < end;)
            *dst++ = *src++;
        if (*end != CHAR_PROMPT_CLEAR)
            break;
        *dst++ = *src++;
    }
    /* A cut control code is the string's end, as the printer would have it. */
    *dst = EOS;
}

/* What a table has for str, NULL when it is not there. */
static const u8 *Lookup(const u8 *table, const u8 *str)
{
    const u8 *pair[2];

    for (;; table += sizeof(pair))
    {
        memcpy(pair, table, sizeof(pair));
        if (pair[0] == NULL)
            return NULL;
        if (pair[0] == str)
            return pair[1];
    }
}

/* Those the game's own texts sign by name alone. */
static bool8 IsKnownByName(u8 trainerClass)
{
    switch (trainerClass)
    {
    case TRAINER_CLASS_PKMN_TRAINER_1:
    case TRAINER_CLASS_PKMN_TRAINER_2:
    case TRAINER_CLASS_RIVAL:
    case TRAINER_CLASS_LEADER:
    case TRAINER_CLASS_ELITE_FOUR:
    case TRAINER_CLASS_CHAMPION:
    case TRAINER_CLASS_AQUA_ADMIN:
    case TRAINER_CLASS_AQUA_LEADER:
    case TRAINER_CLASS_MAGMA_ADMIN:
    case TRAINER_CLASS_MAGMA_LEADER:
        return TRUE;
    }
    return FALSE;
}

/* Who says str, for a text without a name of its own; NULL when not known. */
static const u8 *Speaker(const u8 *str)
{
    static const u8 space[] = {CHAR_SPACE, EOS};
    static u8 tag[CTR_NPC_TAG_MAX];
    const u8 *found = Lookup(gCtrSameSpeakerTexts, str);
    u8 length;

    tag[0] = EOS;
    if (found != NULL)
    {
        if (!SpeakerLength(found, &length))
            return NULL;
        memcpy(tag, found, length);
        tag[length] = EOS;
        return tag;
    }
    found = Lookup(gCtrTrainerTexts, str);
    if (found == NULL)
        return NULL;
    if (!IsKnownByName(gTrainers[(uintptr_t)found].trainerClass))
    {
        Append(tag, GetTrainerClassNameFromId((uintptr_t)found));
        Append(tag, space);
    }
    Append(tag, GetTrainerNameFromId((uintptr_t)found));
    return tag;
}

/* The windows may have been reset with the map, and the number be nobody's. */
bool8 CtrTag_IsUp(u8 windowId)
{
    return windowId < WINDOWS_MAX && gWindows[windowId].tileData != NULL
        && gWindows[windowId].window.bg == 0 && gWindows[windowId].window.baseBlock == CTR_TAG_BLOCK;
}

void CtrTag_Hide(u8 windowId)
{
    if (!CtrTag_IsUp(windowId))
        return;
    ClearWindowTilemap(windowId);
    CopyWindowToVram(windowId, COPYWIN_MAP);
    RemoveWindow(windowId);
}

/* A tab of the message box, in its frame's own colours: the compositor puts
 * it down on the box's edge (video/textbox.inc), which is its lower side. */
static void DrawTab(u8 id, int width)
{
    /* Colour, and how far its left end is at the rows 1 to 6 and below. */
    static const u8 layers[][7] = {
        {TAG_EDGE, 4, 2, 1, 1, 0, 0}, {TAG_SIDE, 0xFF, 0xFF, 4, 3, 2, 2},
        {TAG_SOFT, 0xFF, 0xFF, 6, 5, 5, 5}, {TAG_FILL, 0xFF, 0xFF, 0xFF, 7, 6, 6},
    };

    for (u32 layer = 0; layer < ARRAY_COUNT(layers); ++layer)
        for (int row = 1; row <= 6; ++row)
        {
            int inset = layers[layer][row];

            if (inset != 0xFF)
                FillWindowPixelRect(id, PIXEL_FILL(layers[layer][0]), inset, row, width - 2 * inset, row < 6 ? 1 : 10);
        }
    /* On the box's own edge when it is down; it closes the tab when it is not. */
    FillWindowPixelRect(id, PIXEL_FILL(TAG_EDGE), 0, 15, width, 1);
}

u8 CtrTag_Show(const u8 *text, u8 left, u8 top)
{
    /* The ground is drawn already, the tab's edge behind the letters' cells. */
    static const u8 colours[3] = {TEXT_COLOR_TRANSPARENT, TEXT_COLOR_DARK_GRAY, TEXT_COLOR_LIGHT_GRAY};
    struct WindowTemplate window = {0};
    u8 fg, bg, shadow, id, font = sForBox ? FONT_NORMAL : FONT_SMALL;
    /* Over the box the name begins where the message does, a tile further. */
    const u8 x = sForBox ? 8 : 6, y = sForBox ? 1 : 2, room = sForBox ? 15 : 12;
    int width = GetStringWidth(font, text, 0) + room;

    if (width > CTR_TAG_TILES_MAX * 8)
    {
        font = FONT_SMALL_NARROW;
        width = GetStringWidth(font, text, 0) + room;
    }
    if (width > CTR_TAG_TILES_MAX * 8)
        width = CTR_TAG_TILES_MAX * 8;
    window.bg = 0;
    window.tilemapLeft = left;
    window.tilemapTop = top;
    window.width = (width + 7) / 8;
    window.height = 2;
    window.paletteNum = BOX_PALETTE;
    window.baseBlock = CTR_TAG_BLOCK;
    id = AddWindow(&window);
    if (!CtrTag_IsUp(id))
        return WINDOW_NONE;
    FillWindowPixelBuffer(id, PIXEL_FILL(0));
    if (sForBox)
        DrawTab(id, width);
    else
    {
        FillWindowPixelRect(id, PIXEL_FILL(TAG_EDGE), 2, 1, width - 4, 15);
        FillWindowPixelRect(id, PIXEL_FILL(TAG_EDGE), 1, 2, width - 2, 13);
        FillWindowPixelRect(id, PIXEL_FILL(TAG_EDGE), 0, 3, width, 11);
        FillWindowPixelRect(id, PIXEL_FILL(TAG_FILL), 2, 3, width - 4, 11);
    }
    /* The message's printer keeps its colours in the same table. */
    SaveTextColors(&fg, &bg, &shadow);
    /* The larger box takes note of the name as it is printed. */
    if (sForBox && CtrTextbox_Style() != CTR_TEXTBOX_CLASSIC)
        CtrTextbox_Tag(id, true);
    AddTextPrinterParameterized3(id, font, x, y, colours, TEXT_SKIP_DRAW, text);
    CtrTextbox_Tag(id, false);
    RestoreTextColors(&fg, &bg, &shadow);
    PutWindowTilemap(id);
    CopyWindowToVram(id, COPYWIN_FULL);
    return id;
}

static void HideTag(void)
{
    CtrTag_Hide(sTagWindow);
    sTagWindow = WINDOW_NONE;
    sTagName = CTR_NPC_NONE;
}

static void ShowTag(u8 name)
{
    const struct WindowTemplate *box = &gWindows[0].window;

    if (sTagName == name && CtrTag_IsUp(sTagWindow))
        return;
    HideTag();
    sForBox = TRUE;
    sTagWindow = CtrTag_Show(sNames.name[name], box->tilemapLeft - 1, box->tilemapTop - 3);
    sForBox = FALSE;
    if (sTagWindow != WINDOW_NONE)
        sTagName = name;
}

/* Whether the message box is drawn: whoever takes it away, the tag goes too. */
static bool8 BoxShown(void)
{
    const struct WindowTemplate *box = &gWindows[0].window;
    const u16 *map = GetBgTilemapBuffer(0);

    return map != NULL && gWindows[0].tileData != NULL && box->bg == 0 && box->tilemapLeft >= 2 && box->tilemapTop >= 3
        && (map[(box->tilemapTop - 1) * 32 + box->tilemapLeft - 2] & 0x3FF) == BOX_CORNER_TILE;
}

/* After the box's own task, whose priority is 0x50. */
static void Task_NpcNames(u8 taskId)
{
    s16 page;

    if (!BoxShown())
    {
        if (sWait == 0 || --sWait == 0)
        {
            HideTag();
            DestroyTask(taskId);
        }
        return;
    }
    sWait = 0;
    /* Once all is printed, the last page stays on show. */
    page = CtrText_PrinterPage(0, gStringVar4);
    if (page >= 0)
        sPage = page < CTR_NPC_PAGES ? page : CTR_NPC_PAGES - 1;
    if (sNames.page[sPage] != CTR_NPC_NONE)
        ShowTag(sNames.page[sPage]);
    else
        HideTag();
}

/* The Japanese game has no row for it: a settings.txt from another one may. */
static bool8 NamesOn(void)
{
    return GAME_LANGUAGE != LANGUAGE_JAPANESE && CtrExtras_Get("npc_names");
}

void __wrap_AddTextPrinterForMessage(bool8 allowSkippingDelayWithButtonPress)
{
    if (sFieldMessage)
    {
        u8 taskId = FindTaskIdByFunc(Task_NpcNames);
        bool8 on = NamesOn() && !sSign;

        /* Another speaker's words are not in the box yet, nor its tag. */
        sTagName = CTR_NPC_NONE;
        sPage = 0;
        sWait = BOX_WAIT;
        if (on)
            CtrNpcNames_Split(gStringVar4, gSaveBlock2Ptr->playerName, sSpeaker, &sNames);
        if (on && sNames.count != 0)
        {
            if (taskId == TASK_NONE)
                CreateTask(Task_NpcNames, 0x51);
        }
        else
        {
            HideTag();
            if (taskId != TASK_NONE)
                DestroyTask(taskId);
        }
    }
    __real_AddTextPrinterForMessage(allowSkippingDelayWithButtonPress);
}

bool8 __wrap_ShowFieldMessage(const u8 *str)
{
    bool8 shown;

    sFieldMessage = TRUE;
    sSign = NamesOn() && Lookup(gCtrSameSpeakerTexts, str) == str;
    sSpeaker = NamesOn() && !sSign ? Speaker(str) : NULL;
    shown = __real_ShowFieldMessage(str);
    sSpeaker = NULL;
    sSign = FALSE;
    sFieldMessage = FALSE;
    return shown;
}

bool8 __wrap_ShowFieldMessageFromBuffer(void)
{
    bool8 shown;

    sFieldMessage = TRUE;
    shown = __real_ShowFieldMessageFromBuffer();
    sFieldMessage = FALSE;
    return shown;
}

bool8 __wrap_ShowFieldAutoScrollMessage(const u8 *str)
{
    bool8 shown;

    sFieldMessage = TRUE;
    shown = __real_ShowFieldAutoScrollMessage(str);
    sFieldMessage = FALSE;
    return shown;
}

void __wrap_HideFieldMessageBox(void)
{
    HideTag();
    __real_HideFieldMessageBox();
}
