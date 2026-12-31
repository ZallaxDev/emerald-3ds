#ifndef CTR_LOCALE_CHARS_H
#define CTR_LOCALE_CHARS_H
#include "3ds_locale.h"
#include "constants/characters.h"

/*
 * The signs the port writes by their game code, not through CtrLocale_ToGame.
 * The Japanese charmap has kana where the Latin one has some of them ("Lv" is
 * its ゃ, "+" its ん, "%" its サ) and a full stop, 。, in the place of the
 * point; the Japanese game takes "Lv" and "+" from its extra symbols and its
 * point from the Latin comma's code, and writes 円 after an amount.
 *
 * Each function writes at `out`, ends the string there and returns its end.
 */
#if GAME_LANGUAGE == LANGUAGE_JAPANESE
#define CTR_CHAR_POINT CHAR_COMMA
/* The extra symbol the port draws "%" in: blank in the game's fonts, which
 * have no "%" (3ds_compat.c). */
#define CTR_CHAR_PERCENT_2 0x0B
#else
#define CTR_CHAR_POINT CHAR_PERIOD
/* The glyph of "Lv" in the Latin fonts, for what draws the fonts
 * (3ds_compat.c); a text takes the sign from CtrChars_Lv. */
#define CTR_GLYPH_LV CHAR_LV
#endif

static inline unsigned char *CtrChars_Put(unsigned char *out, unsigned char latin, unsigned char japanese)
{
#if GAME_LANGUAGE == LANGUAGE_JAPANESE
    (void)latin;
    *out++ = CHAR_EXTRA_SYMBOL;
    *out++ = japanese;
#else
    (void)japanese;
    *out++ = latin;
#endif
    *out = EOS;
    return out;
}

static inline unsigned char *CtrChars_Lv(unsigned char *out)
{
    return CtrChars_Put(out, CHAR_LV, CHAR_LV_2);
}

static inline unsigned char *CtrChars_Plus(unsigned char *out)
{
    return CtrChars_Put(out, CHAR_PLUS, CHAR_PLUS_2);
}

static inline unsigned char *CtrChars_Percent(unsigned char *out)
{
#if GAME_LANGUAGE == LANGUAGE_JAPANESE
    return CtrChars_Put(out, 0, CTR_CHAR_PERCENT_2);
#else
    return CtrChars_Put(out, CHAR_PERCENT, 0);
#endif
}

/* An amount of money from its digits. */
static inline unsigned char *CtrChars_Money(unsigned char *out, const unsigned char *digits)
{
#if GAME_LANGUAGE != LANGUAGE_JAPANESE
    *out++ = CHAR_CURRENCY;
#endif
    while (*digits != EOS)
        *out++ = *digits++;
#if GAME_LANGUAGE == LANGUAGE_JAPANESE
    *out++ = CHAR_CURRENCY;
#endif
    *out = EOS;
    return out;
}

#endif
