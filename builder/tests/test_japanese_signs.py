"""The signs the port writes by code (3ds_locale_chars.h) in the Japanese
charmap, where the Latin codes of "Lv", "+" and "%" are the kana ゃ, ん and サ
and the point's is the full stop 。, and in the Latin one, where they stay."""
import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PORT = ROOT / "3ds_port"
CC = shutil.which("cc") or shutil.which("gcc")

# pret/pokeemerald's include/constants/characters.h, the codes used here.
CHARACTERS = """
#define CHAR_SPACE 0x00
#define CHAR_PLUS 0x2E
#define CHAR_LV 0x34
#define CHAR_PERCENT 0x5B
#define CHAR_0 0xA1
#define CHAR_PERIOD 0xAD
#define CHAR_CURRENCY 0xB7
#define CHAR_COMMA 0xB8
#define CHAR_KEYPAD_ICON 0xF8
#define CHAR_EXTRA_SYMBOL 0xF9
#define CHAR_DYNAMIC 0xF7
#define CHAR_PROMPT_SCROLL 0xFA
#define CHAR_PROMPT_CLEAR 0xFB
#define EXT_CTRL_CODE_BEGIN 0xFC
#define PLACEHOLDER_BEGIN 0xFD
#define CHAR_NEWLINE 0xFE
#define EOS 0xFF
#define CHAR_PLUS_2 0x04
#define CHAR_LV_2 0x05
#define EXT_CTRL_CODE_JPN 0x15
#define EXT_CTRL_CODE_ENG 0x16
"""
GLOBAL = """
#define LANGUAGE_JAPANESE 1
#define LANGUAGE_ENGLISH 2
#define LANGUAGE_FRENCH 3
#define LANGUAGE_GERMAN 5
#define LANGUAGE_ITALIAN 4
#define LANGUAGE_SPANISH 7
#define GAME_LANGUAGE LANGUAGE_%s
"""
PRELUDE = """
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32;
#include "3ds_locale_chars.h"
#include "3ds_locale_text.h"
#define IS(...) do { static const u8 want[] = {__VA_ARGS__}; assert(!memcmp(out, want, sizeof(want))); } while (0)
"""


def function(path, signature):
    source = (PORT / path).read_text(encoding="utf-8")
    start = source.index(signature)
    end = source.index("\n}\n", start) + 3
    return source[start:end]


@unittest.skipUnless(CC, "requires a host C compiler")
class SignTests(unittest.TestCase):
    def run_c(self, language, code):
        with tempfile.TemporaryDirectory() as temporary:
            folder = Path(temporary)
            (folder / "constants").mkdir()
            (folder / "constants/characters.h").write_text(CHARACTERS, encoding="utf-8")
            (folder / "constants/global.h").write_text(GLOBAL % language, encoding="utf-8")
            (folder / "test.c").write_text(PRELUDE + code, encoding="utf-8")
            subprocess.run([CC, "-std=c99", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function",
                            "-I", str(folder), "-I", str(PORT / "include"),
                            str(folder / "test.c"), "-o", str(folder / "test.exe")], check=True)
            subprocess.run([str(folder / "test.exe")], check=True)

    def test_japanese_codes(self):
        self.run_c("JAPANESE", """
int main(void) {
    static const u8 digits[] = {0xA2, 0xA3, EOS};
    u8 out[16];
    assert(CtrChars_Lv(out) == out + 2); IS(0xF9, 0x05, EOS);
    assert(CtrChars_Plus(out) == out + 2); IS(0xF9, 0x04, EOS);
    assert(CtrChars_Percent(out) == out + 2); IS(0xF9, 0x0B, EOS);
    assert(CtrChars_Money(out, digits) == out + 3); IS(0xA2, 0xA3, 0xB7, EOS);
    assert(CTR_CHAR_POINT == 0xB8);
    /* the sentences' full stop, and IDNo.'s point as the game has it */
    CtrLocale_ToGame(out, sizeof(out), "です."); IS(0x44, 0x0D, 0xAD, EOS);
    CtrLocale_ToGame(out, sizeof(out), "です。"); IS(0x44, 0x0D, 0xAD, EOS);
    CtrLocale_ToGame(out, sizeof(out), "IDNo．"); IS(0xC3, 0xBE, 0xC8, 0xE3, 0xB8, EOS);
    return 0;
}
""")

    def test_latin_codes_stay(self):
        for language in ("ENGLISH", "FRENCH", "GERMAN"):
            with self.subTest(language):
                self.run_c(language, """
int main(void) {
    static const u8 digits[] = {0xA2, 0xA3, EOS};
    u8 out[16];
    assert(CtrChars_Lv(out) == out + 1); IS(0x34, EOS);
    assert(CtrChars_Plus(out) == out + 1); IS(0x2E, EOS);
    assert(CtrChars_Percent(out) == out + 1); IS(0x5B, EOS);
    assert(CtrChars_Money(out, digits) == out + 3); IS(0xB7, 0xA2, 0xA3, EOS);
    assert(CTR_CHAR_POINT == 0xAD);
    return 0;
}
""")

    def test_battle_hud_reads_the_level_sign(self):
        """The HUD's own string walk draws 'Lv' from the sheet's second half
        in the Japanese game, and skips an extra symbol in the others."""
        walk = ("#define GLYPH_JAPANESE 0x200\n"
                "static int GetExtCtrlCodeLength(u8 c) { (void)c; return 1; }\n"
                + function("src/3ds_battle_hud.c", "static int NextGlyph("))
        for language, first in (("JAPANESE", "0x105"), ("ENGLISH", "0x34")):
            with self.subTest(language):
                self.run_c(language, walk + """
int main(void) {
    u8 text[8]; const u8 *p = text; bool japanese = false;
    u8 *end = CtrChars_Lv(text); *end++ = 0xA6; *end = EOS;
    assert(NextGlyph(&p, &japanese) == %s);
    assert(NextGlyph(&p, &japanese) == 0xA6);
    assert(NextGlyph(&p, &japanese) == -1);
    return 0;
}
""" % first)

    def test_percent_sign_fills_only_its_blank_glyph(self):
        self.run_c("JAPANESE", function("src/3ds_compat.c", "static void DrawPercentSign(") + """
int main(void) {
    static u16 sheet[0x2000];
    for (int small = 0; small < 2; ++small) {
        int inked = 0;
        memset(sheet, 0, sizeof(sheet));
        DrawPercentSign((u8 *)sheet, sizeof(sheet), small);
        for (unsigned g = 0; g < 0x200; ++g)
            for (int row = 0; row < 16; ++row) {
                u16 bits = sheet[0x100 * (g >> 4) + 8 * (g & 15) + (row >= 8 ? 0x80 : 0) + (row & 7)];
                if (bits) { assert(g == 0x10B); assert(row >= (small ? 5 : 2) && row <= 11); ++inked; }
            }
        assert(inked == (small ? 7 : 10));
    }
    DrawPercentSign((u8 *)sheet, 0x1000, false); /* a shorter sheet is left alone */
    return 0;
}
""")

    def test_port_sources_write_the_signs_through_the_header(self):
        direct = re.compile(r"\bCHAR_(?:LV|PLUS|PERCENT|CURRENCY)\b")
        for path in sorted((PORT / "src").rglob("*")):
            if path.suffix in (".c", ".inc", ".h"):
                with self.subTest(path.name):
                    self.assertIsNone(direct.search(path.read_text(encoding="utf-8")))


if __name__ == "__main__":
    unittest.main()
