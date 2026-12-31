"""The patches that put the Japanese game's text back where the pinned
English source writes it another way. The code under test is taken from the
patches; no game text or graphics is in here."""
import gzip
import json
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import localize_japanese  # noqa: E402

CC = shutil.which("cc") or shutil.which("gcc")
LANGUAGES = {"JAPANESE": 1, "ENGLISH": 2, "FRENCH": 3, "ITALIAN": 4, "GERMAN": 5, "SPANISH": 7}
PRELUDE = """
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32;
#define PORT_BRIDGE
#define CTR_LANG_PT_BR 0
""" + "".join("#define LANGUAGE_%s %d\n" % item for item in LANGUAGES.items())


def patched(number: str, path: str) -> str:
    """The new side of a patch's hunks of one file."""
    patch = next((ROOT / "patches/pokeemerald").glob(number + "-*.patch")).read_text(encoding="utf-8")
    section = re.search(r"^\+\+\+ b/%s\n(.*?)(?=^diff |\Z)" % re.escape(path), patch, re.M | re.S).group(1)
    return "".join(line[1:] + "\n" for line in section.splitlines() if line[:1] in ("+", " "))


def output(code: str, language: str) -> str:
    """What the program prints when built for a language."""
    with tempfile.TemporaryDirectory() as temp:
        source, program = Path(temp, "t.c"), Path(temp, "t.exe")
        source.write_text(PRELUDE + code, encoding="utf-8")
        subprocess.run([CC, "-std=c99", "-Wall", "-Wextra", "-Werror",
                        "-DGAME_LANGUAGE=%d" % LANGUAGES[language], str(source), "-o", str(program)], check=True)
        return subprocess.run([str(program)], check=True, capture_output=True, text=True).stdout.strip()


@unittest.skipUnless(CC, "requires a host C compiler")
class BattleTextTests(unittest.TestCase):
    def test_the_prefix_goes_in_front_of_the_name(self):
        guard = re.search(r"^#if .*LANGUAGE_JAPANESE.*\n(?=#define HANDLE_NICKNAME_STRING_CASE)",
                          patched("0112", "src/battle_message.c"), re.M).group(0)
        code = "int main(void) {\n" + guard + 'puts("front");\n#else\nputs("behind");\n#endif\nreturn 0; }\n'
        for language in LANGUAGES:
            with self.subTest(language=language):
                self.assertEqual(output(code, language),
                                 "front" if language in ("JAPANESE", "ENGLISH") else "behind")

    def test_the_exp_number_is_in_the_second_buffer(self):
        body = re.search(r"^#if defined\(PORT_BRIDGE\) && GAME_LANGUAGE == LANGUAGE_JAPANESE\n.*?^#endif\n",
                         patched("0112", "src/battle_script_commands.c"), re.M | re.S).group(0)
        # include/battle_message.h's buffers: name, text and 4-byte number.
        code = """
#define B_BUFF_STRING 0
#define B_BUFF_EOS 0xFF
#define PREPARE_MON_NICK_WITH_PREFIX_BUFFER(b, battler, mon) \\
    { b[0] = 0xFD; b[1] = 4; b[2] = battler; b[3] = mon; b[4] = 0xFF; }
#define PREPARE_STRING_BUFFER(b, id) \\
    { b[0] = 0xFD; b[1] = 0; b[2] = id; b[3] = ((id) & 0xFF00) >> 8; b[4] = 0xFF; }
#define PREPARE_WORD_NUMBER_BUFFER(b, digits, n) \\
    { b[0] = 0xFD; b[1] = 1; b[2] = 4; b[3] = digits; b[4] = (n); b[5] = ((n) & 0xFF00) >> 8; \\
      b[6] = ((n) & 0xFF0000) >> 16; b[7] = ((n) & 0xFF000000) >> 24; b[8] = 0xFF; }
static u8 gBattleTextBuff1[16], gBattleTextBuff2[16], gBattleTextBuff3[16];
static struct { u8 expGetterBattlerId, expGetterMonId; } sStruct = { 2, 3 }, *gBattleStruct = &sStruct;
static u32 gBattleMoveDamage = 0x12345;
static void Show(const u8 *b) { do printf("%02x", *b); while (*b++ != 0xFF); printf(" "); }
int main(void)
{
    u16 i = 0x149;
""" + body + """
    Show(gBattleTextBuff1); Show(gBattleTextBuff2);
    if (gBattleTextBuff3[0]) Show(gBattleTextBuff3);
    return 0;
}
"""
        name, text, number = "fd040203", "004901", "fd010405452301" + "00ff"
        self.assertEqual(output(code, "JAPANESE").split(), [name + text + "ff", number])
        for language in ("ENGLISH", "GERMAN"):
            with self.subTest(language=language):
                self.assertEqual(output(code, language).split(), [name + "ff", "fd" + text + "ff", number])


@unittest.skipUnless(CC, "requires a host C compiler")
class PokedexTests(unittest.TestCase):
    def test_the_decimal_point_is_the_fonts_point(self):
        guards = re.findall(r"^#if .*LANGUAGE_JAPANESE\n    \*end\+\+ = CHAR_COMMA;\n#else\n"
                            r"    \*end\+\+ = CHAR_PERIOD;\n", patched("0113", "src/pokedex.c"), re.M)
        self.assertEqual(len(guards), 2)  # the height and the weight
        for guard in guards:
            code = ("enum { CHAR_PERIOD = 0xAD, CHAR_COMMA = 0xB8 };\nint main(void) {\n"
                    "u8 text[1], *end = text;\n" + guard + '#endif\nprintf("%02x", text[0]);\nreturn end - text - 1; }\n')
            for language in LANGUAGES:
                with self.subTest(language=language):
                    self.assertEqual(output(code, language), "ad" if language in ("ENGLISH", "SPANISH") else "b8")


    def test_the_labels_are_not_drawn_over_the_background(self):
        # The Japanese page's background has them; only the other languages print them.
        guard = re.search(r"^#if [^\n]*LANGUAGE_JAPANESE\n(?=[^#]*gText_HTHeight[^#]*gText_WTWeight[^#]*^#endif)",
                          patched("0115", "src/pokedex.c"), re.M).group(0)
        code = "int main(void) {\n" + guard + 'puts("printed");\n#endif\nreturn 0; }\n'
        for language in LANGUAGES:
            with self.subTest(language=language):
                self.assertEqual(output(code, language), "" if language == "JAPANESE" else "printed")

    def test_the_description_is_where_the_japanese_game_puts_it(self):
        body = re.search(r"^#if [^\n]*LANGUAGE_JAPANESE\n[^#]*PrintInfoScreenText\(description,.*?^#endif\n",
                         patched("0116", "src/pokedex.c"), re.M | re.S).group(0)
        code = """
#define FONT_NORMAL 1
#define DISPLAY_WIDTH 240
#define GetStringCenterAlignXOffset(font, text, width) ((void)(text), (width) / 2)
static void PrintInfoScreenText(const char *text, int x, int y) { printf("%s %d %d", text, x, y); }
int main(void) {
    const char *description = "text";
""" + body + "return 0; }\n"
        for language in LANGUAGES:
            with self.subTest(language=language):
                self.assertEqual(output(code, language), "text 24 106" if language == "JAPANESE" else "text 120 95")

    def test_the_columns_are_the_japanese_games(self):
        block = re.search(r"^#if [^\n]*LANGUAGE_JAPANESE\n// The Japanese page:.*?^#endif\n",
                          patched("0117", "src/pokedex.c"), re.M | re.S).group(0)
        # (one byte a character here, as in the game's text: 5 of the category and 4 of the suffix at most)
        code = """
enum { CHAR_QUESTION_MARK = 0xAC, CHAR_COMMA = 0xB8, CHAR_g = 0xDB, CHAR_k = 0xDF, CHAR_m = 0xE1, EOS = 0xFF };
#define NATIVE_DEX_MEASUREMENT_X 0x81
#define StringLength(text) ((int)strlen(text))
const u8 gText_UnkHeight[] = {1, EOS}, gText_UnkWeight[] = {2, EOS};
const char gText_EmptyString2[] = "", gText_NumberClear01[] = "No.";
static void Show(const u8 *b) { do printf("%02x", *b); while (*b++ != EOS); printf(" "); }
""" + block + """
int main(void) {
    static const int values[] = {3, 99, 100, 999, 1000, 9999};
    printf("[%s] %d %d %d ", DEX_NUMBER_PREFIX, DEX_NUMBER_X, DEX_NAME_X, DEX_ROW_Y(25));
    printf("%d %d ", DEX_CATEGORY_X("birdPOKE"), DEX_CATEGORY_X("?????POKE"));
    for (int i = 0; i < 6; i++) printf("%d ", DEX_MEASUREMENT_X(values[i]));
    (void)values;
    printf("%d ", DEX_UNKNOWN_X);
    Show(DEX_UNKNOWN_HEIGHT); Show(DEX_UNKNOWN_WEIGHT);
    return 0;
}
"""
        for language in LANGUAGES:
            with self.subTest(language=language):
                self.assertEqual(output(code, language).split(), (
                    "[] 104 136 26 112 104 144 144 136 136 128 128 128 acacacb8ace1ff acacacb8acdfdbff"
                    if language == "JAPANESE" else
                    "[No.] 96 132 25 100 100 129 129 129 129 129 129 129 01ff 02ff").split())

    def test_the_unit_follows_the_number(self):
        guards = re.findall(r"^#if [^\n]*\n    \*end\+\+ = CHAR_SPACE;\n#endif\n",
                            patched("0117", "src/pokedex.c"), re.M)
        self.assertEqual(len(guards), 2)  # the height and the weight
        for guard in guards:
            code = ("enum { CHAR_SPACE = 0 };\nint main(void) {\nu8 text[1], *end = text;\n" + guard
                    + '(void)CHAR_SPACE; printf("%d", (int)(end - text));\nreturn 0; }\n')
            for language in LANGUAGES:
                with self.subTest(language=language):
                    self.assertEqual(output(code, language), "0" if language == "JAPANESE" else "1")

    def test_the_bottom_screen_labels(self):
        source = (ROOT / "3ds_port/src/3ds_bottom_game.inc").read_text(encoding="utf-8")
        labels = re.search(r"^#if GAME_LANGUAGE == LANGUAGE_JAPANESE\n#define DEX_LABEL_HEIGHT.*?^#endif\n",
                           source, re.M | re.S).group(0)
        code = ('#define Ascii(text) text\nstatic const char gText_HTHeight[] = "HT", gText_WTWeight[] = "WT";\n'
                + labels + 'int main(void) { printf("%d %d", !strcmp(DEX_LABEL_HEIGHT, "\u305f\u304b\u3055"),'
                ' !strcmp(DEX_LABEL_WEIGHT, "\u304a\u3082\u3055"));\n'
                "(void)gText_HTHeight; (void)gText_WTWeight; return 0; }\n")
        for language in LANGUAGES:
            with self.subTest(language=language):
                self.assertEqual(output(code, language), "1 1" if language == "JAPANESE" else "0 0")
        self.assertEqual(source.count("gText_HTHeight"), 1)  # the label's own definition only
        self.assertEqual(source.count("gText_WTWeight"), 1)


@unittest.skipUnless(CC, "requires a host C compiler")
class MoneyWindowTests(unittest.TestCase):
    def test_six_digits_and_the_yen_fit(self):
        sizes = re.search(r"^#if defined\(PORT_BRIDGE\).*?^#endif\n", patched("0114", "include/money.h"),
                          re.M | re.S).group(0)
        code = sizes + ('int main(void) { printf("%d %d %d", MONEY_WINDOW_WIDTH, MONEY_AMOUNT_X, MONEY_PRICE_X);'
                        " return 0; }\n")
        width, amount, price = map(int, output(code, "JAPANESE").split())
        self.assertLessEqual(amount + 7 * 8, width * 8)
        self.assertLessEqual(price + 7 * 8, 11 * 8)  # the ROM's window of the shop's price
        for language in LANGUAGES:
            if language != "JAPANESE":
                with self.subTest(language=language):
                    self.assertEqual(output(code, language), "10 38 38")

    def test_every_amount_uses_them(self):
        self.assertIn("PrintMoneyAmount(windowId, MONEY_AMOUNT_X,", patched("0114", "src/item_menu.c"))
        self.assertIn("PrintMoneyAmount(WIN_QUANTITY_PRICE, MONEY_PRICE_X,", patched("0114", "src/shop.c"))
        money = patched("0114", "src/money.c")
        self.assertIn("PrintMoneyAmount(windowId, MONEY_AMOUNT_X,", money)
        self.assertIn("MONEY_WINDOW_WIDTH, 2, 15, 8)", money)


class SummaryScreenTests(unittest.TestCase):
    # The ROM's texts, in one run: OT/, TYPE/, STATUS, EXP. POINTS, NEXT LV., INFO.
    LABELS = (0x5CA38E, 0x5CA39B, 0x5CA3B5, 0x5CA3BB, 0x5CA3C6, 0x5CA407)

    def test_each_label_has_its_own_text(self):
        """The EXP. rows once took the moves page's texts, and others none."""
        manifest = json.loads(gzip.decompress((ROOT / "tools/locales/japanese.json.gz").read_bytes()))
        offsets = [edit[2] for edit in manifest["files"]["src/strings.c"]["edits"]]
        for label in self.LABELS:
            with self.subTest(label=hex(label)):
                self.assertEqual(offsets.count(label), 1)

    @unittest.skipUnless(CC, "requires a host C compiler")
    def test_only_the_japanese_game_has_its_layout(self):
        guard = re.search(r"^#if .*\n#define JAPANESE_LAYOUT.*?^#endif\n",
                          patched("0134", "src/pokemon_summary_screen.c"), re.M | re.S).group(0)
        code = guard + 'int main(void) { printf("%d", JAPANESE_LAYOUT); return 0; }\n'
        for language in LANGUAGES:
            with self.subTest(language=language):
                self.assertEqual(output(code, language), "1" if language == "JAPANESE" else "0")

    def test_the_untranslated_mark_has_no_latin_brackets(self):
        """Their codes are katakana in the Japanese font."""
        self.assertNotRegex(localize_japanese.UNTRANSLATED, "[()]")


class SharedTextTests(unittest.TestCase):
    # The ROM texts several texts of a file are right to share, and by how many:
    # the menus' one word to leave them (EXIT and CANCEL), and the space the
    # Japanese game puts for ", ", " and " and " ".
    SHARED = {"src/strings.c": {0x5C93C8: 2}, "src/battle_message.c": {0x5ABC6C: 3},
              "data/text/trick_house_mechadolls.inc": {}, "data/text/match_call.inc": {}}

    def test_no_text_takes_its_neighbours(self):
        """Menu items, the TRICK HOUSE's answers and the BATTLE DOME calls had others' texts."""
        manifest = json.loads(gzip.decompress((ROOT / "tools/locales/japanese.json.gz").read_bytes()))
        for source, shared in self.SHARED.items():
            offsets = [edit[2] for edit in manifest["files"][source]["edits"] if edit[4] in ("c", "asm", "cfixed")]
            with self.subTest(source=source):
                self.assertEqual({at: offsets.count(at) for at in offsets if offsets.count(at) > 1}, shared)


if __name__ == "__main__":
    unittest.main()
