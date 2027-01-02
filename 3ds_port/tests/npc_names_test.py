#!/usr/bin/env python3
"""NPC NAMES (3ds_npc_names.c): the production split of a message into its
speakers and what they say, and the tag's life over a box, against the tree's
own headers. Synthetic texts; no ROM or devkitARM needed."""
from pathlib import Path
import argparse
import os
import re
import subprocess
import tempfile

HERE = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument("--tree", type=Path, default=HERE.parent)
tree = parser.parse_args().tree.resolve()

options = (HERE / "src/3ds_bottom_options.inc").read_text(encoding="utf-8")
assert options.count('EXTRA_ROW("npc_names")') == 1
assert re.search(r'"npc_names", 2, 0, gCtrExtrasOffOn', (HERE / "src/3ds_extras.c").read_text(encoding="utf-8"))
assert '{"npc_names", 0, CTR_TEXT(' in (HERE / "src/3ds_bottom_options_help.inc").read_text(encoding="utf-8")
# Every wrapper is asked of the linker, and none is missing.
wrapped = re.search(r"TALK_WRAPPED := (.*?[^\\])\n", (HERE / "full.mk").read_text(encoding="utf-8"), re.S)[1]
source = (HERE / "src/3ds_npc_names.c").read_text(encoding="utf-8")
assert set(wrapped.replace("\\", " ").split()) == set(re.findall(r"__wrap_(\w+)", source))

fixture = r'''
#include <stdio.h>
#include <stdlib.h>
static unsigned char sPair[2][64];
static const unsigned char *sPairs[4] = {sPair[0], sPair[1]};
static unsigned char sFoe[2][32];
static const unsigned char *const sFoes[6] = {sFoe[0], (void *)1, sFoe[1], (void *)2};
#include "3ds_npc_names.c"
#include "3ds_locale_text.h"
struct Window gWindows[WINDOWS_MAX];
u8 gStringVar4[0x3E8];
static struct SaveBlock2 sSave;
struct SaveBlock2 *gSaveBlock2Ptr = &sSave;
static u16 sMap[1024];
static u8 sPixels[16];
static int sOn = 1, sRemoved, sPrinted;
static s16 sPrinter;
static TaskFunc sTask;
int CtrTextbox_Style(void) { return 0; }
void CtrTextbox_Tag(u8 w, bool p) { (void)w; (void)p; }
void *GetBgTilemapBuffer(u8 bg) { (void)bg; return sMap; }
int CtrExtras_Get(const char *k) { (void)k; return sOn; }
s16 CtrText_PrinterPage(u8 w, const u8 *s) { (void)w; (void)s; return sPrinter; }
u8 CreateTask(TaskFunc f, u8 p) { (void)p; sTask = f; return 3; }
void DestroyTask(u8 t) { (void)t; sTask = NULL; }
u8 FindTaskIdByFunc(TaskFunc f) { return sTask == f ? 3 : TASK_NONE; }
u16 AddWindow(const struct WindowTemplate *t) { gWindows[5].window = *t; gWindows[5].tileData = sPixels; return 5; }
void RemoveWindow(u8 w) { memset(&gWindows[w], 0, sizeof(gWindows[w])); ++sRemoved; }
void PutWindowTilemap(u8 w) { (void)w; }
void ClearWindowTilemap(u8 w) { (void)w; }
void CopyWindowToVram(u8 w, u8 m) { (void)w; (void)m; }
void FillWindowPixelBuffer(u8 w, u8 v) { (void)w; (void)v; }
void FillWindowPixelRect(u8 w, u8 v, u16 x, u16 y, u16 a, u16 b) { (void)w; (void)v; (void)x; (void)y; (void)a; (void)b; }
s32 GetStringWidth(u8 f, const u8 *s, s16 l) { s32 n = 0; (void)f; (void)l; while (s[n] != EOS) ++n; return n * 6; }
void SaveTextColors(u8 *a, u8 *b, u8 *c) { *a = *b = *c = 0; }
void RestoreTextColors(u8 *a, u8 *b, u8 *c) { (void)a; (void)b; (void)c; }
void AddTextPrinterParameterized3(u8 w, u8 f, u8 l, u8 t, const u8 *c, s8 s, const u8 *str) { (void)w; (void)f; (void)l; (void)t; (void)c; (void)s; (void)str; ++sPrinted; }
u8 GetExtCtrlCodeLength(u8 c) { return c == EXT_CTRL_CODE_PLAY_BGM ? 3 : 2; }
bool8 __real_ShowFieldMessage(const u8 *s) { u32 n = 0; do gStringVar4[n] = s[n]; while (s[n++] != EOS); __wrap_AddTextPrinterForMessage(TRUE); return TRUE; }
bool8 __real_ShowFieldMessageFromBuffer(void) { __wrap_AddTextPrinterForMessage(TRUE); return TRUE; }
bool8 __real_ShowFieldAutoScrollMessage(const u8 *s) { return __real_ShowFieldMessage(s); }
void __real_AddTextPrinterForMessage(bool8 a) { (void)a; }
void __real_HideFieldMessageBox(void) {}

/* | a page, ~ a line, ^ a scroll, @ a pause whose length is the end's code. */
static u8 *Enc(const char *t)
{
    static u8 b[4][1024]; static int k; u8 *o = b[k++ & 3], *d = o; char one[8];
    while (*t) {
        int n = (*t & 0x80) ? ((*t & 0x20) ? 3 : 2) : 1;
        if (*t == '|') *d++ = CHAR_PROMPT_CLEAR; else if (*t == '~') *d++ = CHAR_NEWLINE;
        else if (*t == '^') *d++ = CHAR_PROMPT_SCROLL;
        else if (*t == '@') { *d++ = EXT_CTRL_CODE_BEGIN; *d++ = EXT_CTRL_CODE_PAUSE; *d++ = EOS; }
        else { memcpy(one, t, n); one[n] = 0; CtrLocale_ToGame(d, 8, one); ++d; }
        t += n;
    }
    *d = EOS; return o;
}
static int sBad;
const struct Trainer gTrainers[] = {{0}, {.trainerClass = TRAINER_CLASS_YOUNGSTER}, {.trainerClass = TRAINER_CLASS_LEADER}};
const u8 *GetTrainerClassNameFromId(u16 i) { static u8 b[16]; memcpy(b, Enc(i == 1 ? "YOUNGSTER" : "LEADER"), 12); return b; }
const u8 *GetTrainerNameFromId(u16 i) { static u8 b[16]; memcpy(b, Enc(i == 1 ? "LEO" : "RITA"), 12); return b; }
static int Same(const u8 *a, const u8 *b) { for (int i = 0;; ++i) { if (a[i] == EXT_CTRL_CODE_BEGIN && b[i] == a[i]) { i += 2; continue; } if (a[i] != b[i]) return 0; if (a[i] == EOS) return 1; } }
/* pages: the speaker's index of each, - for none. */
static void Case(int line, const char *in, const char *out, const char *pages, const char *first)
{
    struct CtrNpcNames n; u8 *t = Enc(in); int bad;
    CtrNpcNames_Split(t, Enc("ANA"), NULL, &n);
    bad = !Same(t, Enc(out)) || (first && !Same(n.name[0], Enc(first)));
    for (int i = 0; pages[i]; ++i) bad |= n.page[i] != (pages[i] == '-' ? CTR_NPC_NONE : pages[i] - '0');
    if (bad) { ++sBad; printf("case at line %d: %s\n", line, in); }
}
#define CASE(...) Case(__LINE__, __VA_ARGS__)
#define CHECK(x) do { if (!(x)) { ++sBad; printf("line %d: %s\n", __LINE__, #x); } } while (0)
static void Frame(int box, int page) { sMap[23 * 32] = box ? 0xF201 : 0; sPrinter = page; if (sTask) sTask(3); }

int main(void)
{
    CASE("BIA: Hello.~How are you?|I am well.", "Hello.~How are you?|I am well.", "00", "BIA");
    CASE("BIA: One.|LEO: Two.|BIA: Three.", "One.|Two.|Three.", "010", "BIA");
    CASE("PROF. ÉRICO: Hm@.", "Hm@.", "0", "PROF. ÉRICO");
    CASE("MAMÃE: Oi.", "Oi.", "0", "MAMÃE");
    CASE("BIA : Salut.", "Salut.", "0", "BIA");
    CASE("???: Who?", "Who?", "0", "???");
    CASE("Nobody signs this.", "Nobody signs this.", "-", NULL);
    CASE("Listen: no name.", "Listen: no name.", "-", NULL);
    CASE("A: too short.", "A: too short.", "-", NULL);
    CASE("1ST FLOOR: a sign.", "1ST FLOOR: a sign.", "-", NULL);
    CASE("A NAME FAR TOO LONG: no.", "A NAME FAR TOO LONG: no.", "-", NULL);
    CASE("BIA:~no space.", "BIA:~no space.", "-", NULL);
    CASE("Hi.|BIA: Yes.", "Hi.|Yes.", "-0", "BIA");
    /* Two in one page: as written, and nobody's after it. */
    CASE("BIA: Us.|BIA: One~LEO: Two|Three.", "Us.|BIA: One~LEO: Two|Three.", "0--", "BIA");
    CASE("BIA: One^LEO: Two", "BIA: One^LEO: Two", "-", NULL);
    /* Told, not said. */
    CASE("BIA: Take it.|ANA received it!|ANA, bye.", "Take it.|ANA received it!|ANA, bye.", "0-0", "BIA");
    CASE("BIA: Thanks.|BIA received it!", "Thanks.|BIA received it!", "0-", "BIA");
    CASE("BIA: |", "|", "00", "BIA");
    CASE("", "", "-", NULL);
    CASE("AA: 1|BB: 2|CC: 3|DD: 4|EE: 5|FF: 6|GG: 7|AA: 8", "1|2|3|4|5|6|GG: 7|8", "012345-0", "AA");
    {
        char big[1000] = "BIA: x"; struct CtrNpcNames n; u8 *t;
        for (int i = 0; i < 200; ++i) strcat(big, "|LEO");
        t = Enc(big); CtrNpcNames_Split(t, Enc("ANA"), NULL, &n);
        CHECK(Same(t, Enc(big + 5)) && n.page[CTR_NPC_PAGES - 1] == 0);
    }

    {
        /* Not signed, and another text says whose it is. */
        struct CtrNpcNames n; u8 *t = Enc("ANA, thanks.|More.|ANA received it!|LEO: Bye.");
        CtrNpcNames_Split(t, Enc("ANA"), Enc("BIA"), &n);
        CHECK(Same(t, Enc("ANA, thanks.|More.|ANA received it!|Bye.")) && n.count == 2 && Same(n.name[0], Enc("BIA")));
        CHECK(n.page[0] == 0 && n.page[1] == 0 && n.page[2] == CTR_NPC_NONE && n.page[3] == 1);
    }

    /* The tag: up with the box, changed with the page, gone with either. */
    gWindows[0].window.tilemapLeft = 2; gWindows[0].window.tilemapTop = 24; gWindows[0].tileData = sPixels;
    sSave.playerName[0] = EOS;
    __wrap_ShowFieldMessage(Enc("BIA: One.|LEO: Two."));
    Frame(0, 0); CHECK(sTagWindow == WINDOW_NONE && sTask);
    Frame(1, 0); CHECK(sTagWindow == 5 && sTagName == 0 && sPrinted == 1);
    CHECK(gWindows[5].window.tilemapTop == 21 && gWindows[5].window.width * 2 + CTR_TAG_BLOCK <= 0x194);
    Frame(1, 0); CHECK(sPrinted == 1);
    Frame(1, 1); CHECK(sTagName == 1 && sPrinted == 2);
    Frame(1, -1); CHECK(sTagName == 1 && sPrinted == 2);
    __wrap_ShowFieldMessage(Enc("Nobody.")); CHECK(sTagWindow == WINDOW_NONE && !sTask);
    __wrap_ShowFieldMessage(Enc("BIA: One.")); Frame(1, 0); CHECK(sTagWindow == 5);
    Frame(0, -1); CHECK(sTagWindow == WINDOW_NONE && !sTask);
    __wrap_ShowFieldMessage(Enc("BIA: One.")); Frame(1, 0); __wrap_HideFieldMessageBox(); CHECK(sTagWindow == WINDOW_NONE);
    Frame(0, -1); CHECK(!sTask);
    /* The map's windows reset under it: the number is not freed again. */
    __wrap_ShowFieldMessage(Enc("BIA: One.")); Frame(1, 0); sTask = NULL; sRemoved = 0;
    memset(&gWindows[5], 0, sizeof(gWindows[5])); gWindows[5].tileData = sPixels;
    __wrap_ShowFieldMessage(Enc("Nobody.")); CHECK(sRemoved == 0 && sTagWindow == WINDOW_NONE);
    /* A box that never comes, and a printer that is not a field message's. */
    __wrap_ShowFieldMessage(Enc("BIA: One.")); for (int i = 0; i < 60; ++i) Frame(0, 0); CHECK(!sTask);
    memcpy(gStringVar4, Enc("BIA: One."), 16); __wrap_AddTextPrinterForMessage(TRUE); CHECK(!sTask && Same(gStringVar4, Enc("BIA: One.")));
    memcpy(sPair[1], Enc("BIA: Hi."), 10); memcpy(sPair[0], Enc("Go on."), 8);
    __wrap_ShowFieldMessage(sPair[0]); Frame(1, 0); CHECK(sTagWindow == 5 && Same(sNames.name[0], Enc("BIA")));
    __wrap_ShowFieldMessage(Enc("Go on.")); CHECK(sTagWindow == WINDOW_NONE && !sTask);
    /* A sign (paired with itself): as written, with no tag. */
    memcpy(sPair[0], Enc("PC: FULL."), 10); sPairs[1] = sPair[0];
    __wrap_ShowFieldMessage(sPair[0]); CHECK(sTagWindow == WINDOW_NONE && !sTask && Same(gStringVar4, Enc("PC: FULL.")));
    __wrap_ShowFieldMessage(Enc("BIA: One.")); Frame(1, 0); CHECK(sTagWindow == 5);
    sPairs[1] = sPair[1]; memcpy(sPair[0], Enc("Go on."), 8);
    /* Trainers: with the class, and the known ones without it. */
    memcpy(sFoe[0], Enc("Fight!|Now."), 16); memcpy(sFoe[1], Enc("Fight me!"), 16);
    __wrap_ShowFieldMessage(sFoe[0]); Frame(1, 1); CHECK(sTagWindow == 5 && Same(sNames.name[0], Enc("YOUNGSTER LEO")));
    __wrap_ShowFieldMessage(sFoe[1]); Frame(1, 0); CHECK(sTagWindow == 5 && Same(sNames.name[0], Enc("RITA")));
    { u8 tag[CTR_NPC_TAG_MAX + 1]; tag[0] = EOS; tag[CTR_NPC_TAG_MAX] = 7; for (int i = 0; i < 9; ++i) Append(tag, Enc("ABCDE")); CHECK(tag[CTR_NPC_TAG_MAX - 1] == EOS && tag[CTR_NPC_TAG_MAX] == 7); }
    sOn = 0; __wrap_ShowFieldMessage(Enc("BIA: One.")); CHECK(!sTask && Same(gStringVar4, Enc("BIA: One.")));
    if (!sBad) puts("npc names: ok");
    return sBad != 0;
}
'''
for symbol, stub in (("gCtrSameSpeakerTexts", "sPairs"), ("gCtrTrainerTexts", "sFoes")):
    source = source.replace("extern const u8 %s[];" % symbol, "#define %s ((const u8 *)%s)" % (symbol, stub))
fixture = fixture.replace('#include "3ds_npc_names.c"', source)
# Each pair: a text that is not signed, and one that is.
table = (tree / "data/text/ctr_same_speaker.inc").read_text(encoding="utf-8")
texts, label = {}, None
for path in (tree / "data").rglob("*.inc"):
    for line in path.read_text(encoding="utf-8").splitlines():
        if m := re.match(r"(\w+)::?", line):
            label = m[1]
        elif label and (m := re.match(r'\s*\.string "(.*)"', line)):
            texts[label] = texts.get(label, "") + m[1]
table, foes = table.split("gCtrTrainerTexts::")
foes = re.findall(r"\.4byte (\w+), (\w+)", foes)
assert len(foes) > 1000 and foes.pop() == ("0", "0") and len(dict(foes)) == len(foes)
# What is said just before a battle without an intro is the challenger's, not
# the one's who has just lost (the WINSTRATE family comes out one by one).
whose = dict(foes)
for path in (tree / "data/maps").glob("*/scripts.inc"):
    for text, trainer in re.findall(r"\tmsgbox (\w+Intro), MSGBOX_DEFAULT\n\ttrainerbattle_no_intro (TRAINER_\w+),", path.read_text(encoding="utf-8")):
        assert whose.get(text, trainer) == trainer, (text, whose[text], trainer)
opponents = set(re.findall(r"#define (TRAINER_\w+)", (tree / "include/constants/opponents.h").read_text(encoding="utf-8")))
pairs = re.findall(r"\.4byte (\w+), (\w+)", table)
signed = re.compile(r"[^:\\]{2,15}: ")
assert len(pairs) > 50 and pairs.pop() == ("0", "0") and len(dict(pairs)) == len(pairs)
for text, by in pairs:
    assert text == by and text in texts or not signed.match(texts[text]) and signed.match(texts[by]), (text, by)
for text, foe in foes:
    assert text in texts and text not in dict(pairs) and foe in opponents, (text, foe)
with tempfile.TemporaryDirectory() as tmp:
    c, exe = Path(tmp) / "t.c", Path(tmp) / "t.exe"
    c.write_text(fixture, encoding="utf-8")
    subprocess.run([os.environ.get("HOSTCC") or "gcc", "-std=gnu99", "-w", "-DPORTABLE", "-DPLATFORM_3DS", "-DMODERN=1",
                    "-DUBFIX", "-D__INTELLISENSE__", "-fsigned-char", "-I", str(HERE / "src"), "-iquote", str(HERE / "include"),
                    "-iquote", str(tree / "include"), "-iquote", str(tree), str(c), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
