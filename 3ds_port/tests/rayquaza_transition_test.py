"""Exercise the actual Rayquaza transition writes against the actual field
BG templates in a synthetic 64 KiB BG VRAM buffer. No ROM or artwork needed.

Issue #374: 3DS widened BG1-3 maps occupy screenblocks 25-30, whereas the
Rayquaza 256x512 map used the GBA's screenblocks 26-27. Keep every field map
intact during both initialization and the full transition map copy.
"""
import argparse
from pathlib import Path
import re
import subprocess
import tempfile
import tomllib

ROOT = Path(__file__).resolve().parents[2]


def definition(source, signature):
    # Skip forward declarations, then take the balanced body.
    cursor = 0
    while True:
        start = source.index(signature, cursor)
        if ";" not in source[start + len(signature):source.index("{", start)]:
            break
        cursor = start + len(signature)
    brace = source.index("{", start)
    depth, end = 1, brace + 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end]


def prepare_pinned_sources(tree):
    """Fetch just the two source files and apply their patches in order.

    This exercises production code without a ROM, a full upstream checkout,
    or the devkitARM build. The lock file is the same one bootstrap uses.
    """
    pin = tomllib.loads((ROOT / "upstream.lock").read_text())["pokeemerald"]
    repo = re.fullmatch(r"https://github\.com/([\w.-]+/[\w.-]+)\.git", pin["repository"])
    commit = pin["commit"]
    if not repo or not re.fullmatch(r"[0-9a-f]{40}", commit):
        raise ValueError("Expected a pinned GitHub upstream commit")
    sources = ("src/battle_transition.c", "src/overworld.c")
    (tree / "src").mkdir(parents=True)
    for name in sources:
        url = f"https://raw.githubusercontent.com/{repo[1]}/{commit}/{name}"
        subprocess.run(["curl", "--fail", "--silent", "--show-error", "--location",
                        "--retry", "3", "--max-time", "30", "--output", str(tree / name), url],
                       check=True)
    for patch in sorted((ROOT / "patches/pokeemerald").glob("*.patch")):
        contents = patch.read_bytes()
        if not any(f"diff --git a/{name} ".encode() in contents for name in sources):
            continue
        subprocess.run(["git", "apply", *(f"--include={name}" for name in sources),
                        str(patch)], cwd=tree, check=True)


def main():
    parser = argparse.ArgumentParser()
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--tree", type=Path, default=ROOT / "build/upstream")
    mode.add_argument("--fetch-upstream", action="store_true",
                      help="test the pinned, patched production sources without an engine build")
    parser.add_argument("--cc", default="gcc")
    args = parser.parse_args()
    if args.fetch_upstream:
        with tempfile.TemporaryDirectory() as tmp:
            tree = Path(tmp)
            prepare_pinned_sources(tree)
            run(tree, args.cc)
    else:
        run(args.tree, args.cc)


def run(tree, cc):
    transition = (tree / "src/battle_transition.c").read_text()
    overworld = (tree / "src/overworld.c").read_text()
    tilemap_size = re.search(r"^#define RAYQUAZA_TILEMAP_SIZE\s+(0x[0-9a-fA-F]+)", transition, re.M).group(1)
    source = r"""
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint8_t bool8;
typedef uint16_t u16;
#define FALSE 0
#define DISPLAY_HEIGHT 160
#define BG_SCREEN_SIZE 0x800
#define REG_OFFSET_BG0CNT 8
#define BGCNT_CHARBASE(n) ((n) << 2)
#define BGCNT_SCREENBASE(n) ((n) << 8)
#define BGCNT_TXT256x512 (2u << 14)
#define PLTT_SIZEOF(n) ((n) * sizeof(u16))
#define BG_PLTT_ID(n) ((n) * 16)
#define PLTT_SIZE_4BPP 32
static u16 REG_BG0CNT;
static u16 vram[0x10000 / sizeof(u16)];
#define BG_VRAM ((uintptr_t)vram)
struct Task { unsigned tState; };
struct BgTemplate {
    unsigned bg, charBaseIndex, mapBaseIndex, screenSize, paletteMode, priority, baseTile;
};
static struct { unsigned counter; } transitionData, *sTransitionData = &transitionData;
static u16 sRayquaza_Tileset[0x2000 / sizeof(u16)];
static u16 sRayquaza_Tilemap[0x1000 / sizeof(u16)];
static u16 sRayquaza_Palette[256];
static u16 gScanlineEffectRegBuffers[2][DISPLAY_HEIGHT];
static void InitTransitionData(void) {}
static void ScanlineEffect_Clear(void) {}
static void SetGpuReg(unsigned reg, u16 value) { (void)reg; REG_BG0CNT = value; }
static void CpuFill16(u16 value, u16 *dst, unsigned n) {
    for (unsigned i = 0; i < n / sizeof(u16); i++) dst[i] = value;
}
#define CpuCopy16(src, dst, bytes) memcpy(dst, src, bytes)
static void LoadPaletteWithOffset(const u16 *p, unsigned offset, unsigned index, unsigned size) {
    (void)p; (void)offset; (void)index; (void)size;
}
static void VBlankCB_Rayquaza(void) {}
static void SetVBlankCallback(void (*callback)(void)) { (void)callback; }
""" + "\n#define RAYQUAZA_TILEMAP_SIZE " + tilemap_size + "\n"

    source += definition(overworld, "static const struct BgTemplate sOverworldBgTemplates[] =") + ";\n"
    for signature in ("void GetBg0TilesDst(u16 **tilemap, u16 **tileset)",
                      "static bool8 Rayquaza_Init(struct Task *task)",
                      "static bool8 Rayquaza_SetGfx(struct Task *task)"):
        source += definition(transition, signature) + "\n"
    source += r"""
static unsigned blocks(unsigned size) {
    static const unsigned counts[] = {1, 2, 2, 4};
    return counts[size];
}

static int check_field(const char *phase) {
    for (unsigned bg = 1; bg < 4; bg++) {
        const struct BgTemplate *t = &sOverworldBgTemplates[bg];
        unsigned start = t->mapBaseIndex * BG_SCREEN_SIZE / sizeof(u16);
        unsigned count = blocks(t->screenSize) * BG_SCREEN_SIZE / sizeof(u16);
        for (unsigned n = 0; n < count; n++) {
            if (vram[start + n] != 0x1100 + bg) {
                fprintf(stderr, "%s: BG%u map corrupted at VRAM offset 0x%04X\n",
                        phase, bg, (unsigned)((start + n) * sizeof(u16)));
                return 1;
            }
        }
    }
    for (unsigned n = 0; n < 0x8000 / sizeof(u16); n++)
        if (vram[n] != 0x7777) {
            fprintf(stderr, "%s: field character data corrupted\n", phase);
            return 1;
        }
    return 0;
}

int main(void) {
    struct Task task = {0};
    for (unsigned n = 0; n < 0x8000 / sizeof(u16); n++) vram[n] = 0x7777;
    for (unsigned bg = 1; bg < 4; bg++) {
        const struct BgTemplate *t = &sOverworldBgTemplates[bg];
        CpuFill16(0x1100 + bg, vram + t->mapBaseIndex * BG_SCREEN_SIZE / sizeof(u16),
                  blocks(t->screenSize) * BG_SCREEN_SIZE);
    }
    memset(sRayquaza_Tileset, 0xAA, sizeof(sRayquaza_Tileset));
    memset(sRayquaza_Tilemap, 0xBB, sizeof(sRayquaza_Tilemap));

    Rayquaza_Init(&task);
    if (check_field("Rayquaza_Init")) return 1;
    Rayquaza_SetGfx(&task);
    if (check_field("Rayquaza_SetGfx")) return 1;

    u16 *tilemap, *tileset;
    GetBg0TilesDst(&tilemap, &tileset);
    if (task.tState != 2 || (REG_BG0CNT >> 14) != 2
        || memcmp(tilemap, sRayquaza_Tilemap, sizeof(sRayquaza_Tilemap))
        || memcmp(tileset, sRayquaza_Tileset, sizeof(sRayquaza_Tileset))) {
        fprintf(stderr, "Transition graphics or initialization incomplete\n");
        return 1;
    }
    printf("Rayquaza transition: field maps intact, full image loaded (screenblocks %u-%u)\n",
           (REG_BG0CNT >> 8) & 31, ((REG_BG0CNT >> 8) & 31) + 1);
    return 0;
}
"""
    with tempfile.TemporaryDirectory() as tmp:
        cfile = Path(tmp) / "rayquaza.c"
        exe = Path(tmp) / "rayquaza"
        cfile.write_text(source)
        for flags in (["-DPORT_BRIDGE"], []):
            subprocess.run([cc, "-std=c11", "-Wall", "-Wextra", "-Werror",
                            *flags, str(cfile), "-o", str(exe)], check=True)
            subprocess.run([str(exe)], check=True)


if __name__ == "__main__":
    main()
