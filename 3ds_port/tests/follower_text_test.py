#!/usr/bin/env python3
"""The follower's messages: every one the game can pick (the sMsg lists of
src/follower_mon.c) has its Brazilian Portuguese text, with a glyph for every
letter and room for the longest names; and BuildMessage lays the Portuguese
and the Japanese ones out as the message box needs."""
import argparse
import os
from pathlib import Path
import re
import subprocess
import tempfile

PORT = Path(__file__).resolve().parents[1]
GLOBAL_H = "#define LANGUAGE_JAPANESE 1\n#define LANGUAGE_ENGLISH 2\n#define LANGUAGE_FRENCH 3\n" \
           "#define LANGUAGE_GERMAN 5\n#define LANGUAGE_ITALIAN 4\n#define LANGUAGE_SPANISH 7\n"

DUMP = r'''
#include <stdio.h>
#include <stdlib.h>
#include "3ds_follower_text.h"
int main(int argc, char **argv)
{
    uint8_t text[400];
    for (int i = 1; i < argc; i++)
    {
        printf("%s", argv[i]);
        if (CtrFollowerPtBr_Message(atoi(argv[i]), text, sizeof(text)))
        {
            size_t n = 0;
            do printf(" %02x", text[n]); while (text[n++] != 0xFF);
            /* it fits exactly, and not in a byte less */
            uint8_t exact[400];
            if (!CtrFollowerPtBr_Message(atoi(argv[i]), exact, n) || CtrFollowerPtBr_Message(atoi(argv[i]), exact, n - 1))
                return 1;
        }
        printf("\n");
    }
    return 0;
}
'''

LAYOUT = r'''
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef int32_t s32;
#define EOS 0xFF
#define CHAR_SPACE 0
#define CHAR_NEWLINE 0xFE
#define CHAR_PROMPT_SCROLL 0xFA
#define CHAR_PROMPT_CLEAR 0xFB
#define FONT_NORMAL 1
%(defines)s
static u8 sRaw[TEXT_MAX];
static const u8 *RawMessage(u16 id) { return id ? NULL : sRaw; }
static void StringExpandPlaceholders(u8 *dest, const u8 *src) { while ((*dest++ = *src++) != EOS) ; }
static s32 GetStringWidth(u8 font, const u8 *s, s32 spacing)
{ s32 n = 0; (void)font; (void)spacing; while (*s++ != EOS) n += 8; return n; }
%(build)s
int main(void)
{
    u8 out[TEXT_MAX];
    int c;
    u32 n = 0;
    while ((c = getchar()) != -1) sRaw[n++] = c;
    BuildMessage(out, 0);
    for (n = 0; out[n] != EOS; n++) putchar(out[n]);
    BuildMessage(out, 1);
    return out[0] == EOS ? 0 : 1;
}
'''


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--tree", type=Path, default=PORT.parent)
    ap.add_argument("--cc", default=os.environ.get("HOSTCC", "cc"))
    args = ap.parse_args()
    game = (args.tree / "src" / "follower_mon.c").read_text(encoding="utf-8")
    lists = re.findall(r"static const u16 sMsg\w+\[\] = \{([^}]*)\}", game)
    found = re.findall(r"#define MSG_FOUND_\w+\s+(\d+)", game)
    used = sorted({int(n) for body in lists for n in body.split(",") if n.strip()} | set(map(int, found)))
    assert len(lists) > 40 and len(found) == 3
    source = (PORT / "src" / "3ds_follower_ptbr.inc").read_text(encoding="utf-8")
    texts = [(int(n), t) for n, t in re.findall(r'^MSG\((\d+), "(.*)"\)$', source, re.M)]
    ids = [n for n, _ in texts]
    assert len(ids) == len(re.findall(r"^MSG", source, re.M)), "a MSG line that does not read as one"
    assert len(ids) == len(set(ids)), "a message twice"
    assert sorted(ids) == used, "missing %s, unused %s" % (sorted(set(used) - set(ids)), sorted(set(ids) - set(used)))

    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)
        (tmp / "constants").mkdir()
        (tmp / "constants" / "global.h").write_text(GLOBAL_H)

        def build(name, code, *extra):
            (tmp / (name + ".c")).write_text(code, encoding="utf-8")
            exe = tmp / (name + ".exe")
            subprocess.run([args.cc, "-std=gnu99", "-Wall", "-Wextra", "-Werror", "-I", str(tmp), "-I",
                            str(PORT / "include"), "-DGAME_LANGUAGE=2", "-DCTR_LANG_PT_BR=1",
                            str(tmp / (name + ".c")), *extra, "-o", str(exe)], check=True)
            return exe

        dump = build("dump", DUMP, str(PORT / "src" / "3ds_follower_ptbr.c"))
        out = subprocess.run([str(dump), *map(str, used), "2"], check=True, capture_output=True, text=True).stdout
        coded = {int(line.split()[0]): bytes.fromhex("".join(line.split()[1:])) for line in out.splitlines()}
        assert coded.pop(2) == b"", "a message that is not there"
        for number, text in texts:
            data = coded[number]
            plain = re.sub(r"\{\w+\}", "", text)
            assert data.count(0xAC) == plain.count("?"), "%d: a letter without its glyph: %s" % (number, text)
            assert (data.count(b"\xFD\x02"), data.count(b"\xFD\x01"), data.count(b"\xFD\x03"), data.count(0xFB)) == \
                tuple(text.count(m) for m in ("{MON}", "{PLAYER}", "{ITEM}", "{P}")), text
            # The longest names (a Pokemon's 10, the player's 7, an item's 13) and the line breaks.
            assert len(data) + 10 * text.count("{MON}") + 7 * text.count("{PLAYER}") + 13 * text.count("{ITEM}") < 390, text
            assert "  " not in text and text == text.strip(), text
        held = re.search(r"sMsgHeldItem\[\] = \{([^}]*)\}", game).group(1)
        items = {n for n, t in texts if "{ITEM}" in t}
        assert items == {int(n) for n in held.split(",")}, "{ITEM} where there is no item"

        start = game.index("static void BuildMessage(")
        layout = build("layout", LAYOUT % {
            "defines": "\n".join(re.findall(r"^#define TEXT_(?:WIDTH|MAX) .*$", game, re.M)),
            "build": game[start:game.index("\n}\n", start) + 3]})

        def lay(raw):
            return subprocess.run([str(layout)], input=raw + b"\xFF", check=True, capture_output=True).stdout
        a, b = b"\x01" * 10, b"\x02" * 14
        assert lay(a + b"\0" + b"\x02" * 15) == a + b"\0" + b"\x02" * 15                # 26 letters: a line
        assert lay(a + b"\0" + b"\x02" * 16) == a + b"\xFE" + b"\x02" * 16
        assert lay(a + b"\xFE" + a + b"\xFE" + b) == a + b"\xFE" + a + b"\xFA" + b      # its own breaks, then scroll
        assert lay(a + b"\0" + a + b"\0" + a + b"\xFE" + b) == a + b"\0" + a + b"\xFE" + a + b"\xFA" + b
        assert lay(a + b"\xFE" + b + b"\xFB" + a + b"\xFE" + b) == a + b"\xFE" + b + b"\xFB" + a + b"\xFE" + b
        assert lay(b"\xFE" + a) == a
        assert len(lay(b"\x01\xFE" * 199)) < 400
    print("follower texts: %d Portuguese messages, layout ok" % len(texts))


if __name__ == "__main__":
    main()
