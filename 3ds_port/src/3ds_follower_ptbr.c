/*
 * The follower's messages in the Brazilian Portuguese build. The other
 * languages' are HeartGold/SoulSilver's, fetched by the builder
 * (followers/text/LL.bin, src/follower_mon.c); those games have no Portuguese,
 * so these are the project's own and are part of the executable.
 */
#include <string.h>
#include "3ds_follower_text.h"
#include "3ds_locale.h"
#include "3ds_locale_text.h"

#if CTR_LANG_PT_BR
static const struct
{
    uint16_t id;
    const char *text;
} sMessages[] = {
#define MSG(id, text) {id, text},
#include "3ds_follower_ptbr.inc"
#undef MSG
};

static const struct
{
    const char *name;
    uint8_t code[2];
    uint8_t length;
} sMarks[] = {
    {"{MON}", {0xFD, 0x02}, 2},
    {"{PLAYER}", {0xFD, 0x01}, 2},
    {"{ITEM}", {0xFD, 0x03}, 2},
    {"{P}", {0xFB, 0}, 1},
};
#define MARKS (sizeof(sMarks) / sizeof(sMarks[0]))

static bool Encode(const char *p, uint8_t *out, size_t size)
{
    size_t n = 0;

    while (*p != '\0')
    {
        char run[128];
        uint8_t letters[128];
        size_t length = strcspn(p, "{"), coded;

        if (length != 0)
        {
            if (length >= sizeof(run))
                return false;
            memcpy(run, p, length);
            run[length] = '\0';
            coded = CtrLocale_ToGame(letters, sizeof(letters), run);
            if (n + coded + 1 > size)
                return false;
            memcpy(out + n, letters, coded);
            n += coded;
        }
        else
        {
            size_t i;

            for (i = 0; i < MARKS && strncmp(p, sMarks[i].name, strlen(sMarks[i].name)) != 0; i++)
                ;
            if (i == MARKS || n + sMarks[i].length + 1 > size)
                return false;
            memcpy(out + n, sMarks[i].code, sMarks[i].length);
            n += sMarks[i].length;
            length = strlen(sMarks[i].name);
        }
        p += length;
    }
    out[n] = 0xFF;
    return true;
}

bool CtrFollowerPtBr_Message(unsigned id, uint8_t *out, size_t size)
{
    size_t i;

    for (i = 0; i < sizeof(sMessages) / sizeof(sMessages[0]); i++)
        if (sMessages[i].id == id && Encode(sMessages[i].text, out, size))
            return true;
    if (size != 0)
        out[0] = 0xFF;
    return false;
}
#endif
