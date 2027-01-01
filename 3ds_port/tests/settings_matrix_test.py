"""ROM-free native menu, settings and save-transaction regression matrix.

The test compiles the production bottom-screen option dispatch/readback and
the pinned game's text-speed and window-frame consumers, linked to the real
port settings, clock and save modules. With --tree, the consumers come from
the production bootstrap's patched tree instead. The upstream fetch is restricted to
two source files and their header; no ROM, graphics or game build is needed.
"""
import argparse
from pathlib import Path
import re
import subprocess
import tempfile
import tomllib

from rayquaza_transition_test import definition

ROOT = Path(__file__).resolve().parents[2]
PORT = ROOT / "3ds_port"
UPSTREAM = ("src/menu.c", "src/text_window.c", "include/text_window.h")


def prepare_sources(tree):
    pin = tomllib.loads((ROOT / "upstream.lock").read_text(encoding="utf-8"))["pokeemerald"]
    repo = re.fullmatch(r"https://github\.com/([\w.-]+/[\w.-]+)\.git", pin["repository"])
    commit = pin["commit"]
    if not repo or not re.fullmatch(r"[0-9a-f]{40}", commit):
        raise ValueError("Expected a pinned GitHub upstream commit")
    for path in UPSTREAM:
        dest = tree / path
        dest.parent.mkdir(parents=True, exist_ok=True)
        subprocess.run(["curl", "--fail", "--silent", "--show-error", "--location",
                        "--retry", "3", "--max-time", "30", "--output", str(dest),
                        f"https://raw.githubusercontent.com/{repo[1]}/{commit}/{path}"],
                       check=True, timeout=110)
    # Bootstrap's full patched tree is tested separately with --tree.
    # Do not apply partial patches: some menu hunks depend on bootstrapped
    # port-bridge changes outside the selected source files.


def generate(tree):
    def read(name):
        return (PORT / "src" / name).read_text(encoding="utf-8")

    ui = read("3ds_bottom_ui.c")
    options = read("3ds_bottom_options.inc")
    snapshot = read("3ds_bottom_snapshot.inc")
    extras = read("3ds_extras.c")
    menu = (tree / UPSTREAM[0]).read_text(encoding="utf-8")
    window = (tree / UPSTREAM[1]).read_text(encoding="utf-8")
    frame_count = re.search(r"^#define WINDOW_FRAMES_COUNT\s+(\d+)",
                            (tree / UPSTREAM[2]).read_text(encoding="utf-8"), re.M)
    if not frame_count:
        raise ValueError("Missing production frame count")
    # Keep the real frame lookup table and loader, but substitute a distinct
    # synthetic sentinel for every referenced original graphics/palette symbol.
    frame_table = definition(window, "static const struct TilesPal sWindowFrames[")
    assets = re.findall(r"\b([gs]TextWindowFrame(\d+)_(?:Gfx|Pal))\b", frame_table)
    if len(assets) != 2 * int(frame_count[1]) or len({name for name, _ in assets}) != len(assets):
        raise ValueError("Unexpected window-frame table; update the synthetic fixture")
    synthetic_assets = "\n".join(f"static const unsigned {name}[1] = {{{number}}};"
                                   for name, number in assets)
    snippets = [
        "#define WINDOW_FRAMES_COUNT " + frame_count[1],
        definition(ui, "static bool8 OptionExists("),
        definition(ui, "static bool8 OptionLive("),
        definition(ui, "static bool8 ExtraLive("),
        definition(snapshot, "static void ReadOptionValues("),
        definition(options, "static const OptRowDef sRowsBasics[] =") + ";",
        definition(options, "static const OptRowDef sRowsClock[] =") + ";",
        definition(options, "static const OptRowDef sRowsCamera[] =") + ";",
        definition(extras, "static void SyncClock("),
        definition(extras, "int CtrExtras_Value("),
        definition(extras, "void CtrExtras_Step("),
        definition(options, "static int RowKind("),
        definition(options, "static bool8 RowLive("),
        definition(options, "static bool8 RowOn("),
        definition(options, "static void StepGameOption("),
        definition(options, "static void StepRow("),
        definition(options, "static void SetRow("),
        definition(options, "static u8 OptionStep("),
        definition(options, "static void ActivateOption("),
        definition(options, "static void OptionKeys("),
        definition(menu, "static const u8 sTextSpeedFrameDelays[] =") + ";",
        definition(menu, "u32 GetPlayerTextSpeed("),
        definition(menu, "u8 GetPlayerTextSpeedDelay("),
        # Only code, table and synthetic sentinels, never the original frame art.
        synthetic_assets,
        frame_table + ";",
        definition(window, "void LoadWindowGfx(u8"),
        definition(window, "void LoadUserWindowBorderGfx(u8"),
        definition(window, "void LoadMessageBoxGfx(u8"),
    ]
    return "\n\n".join(snippets) + "\n"


def run(tree, cc, sanitize):
    with tempfile.TemporaryDirectory(prefix="settings-matrix-") as tmp:
        work = Path(tmp)
        (work / "settings_matrix_generated.h").write_text(generate(tree), encoding="utf-8")
        flags = ["-std=gnu99", "-O1", "-g", "-Wall", "-Wextra", "-Werror", "-pthread",
                 "-I", str(work), "-I", str(PORT / "include"),
                 "-I", str(PORT / "tests/settings_host")]
        if sanitize:
            flags += ["-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-fno-pie", "-no-pie"]
        save = work / "save.o"
        subprocess.run([cc, *flags, "-Drename=TestRename", "-Dremove=TestRemove",
                        "-Dfwrite=TestWrite", "-Dfflush=TestFlush", "-Dfclose=TestClose",
                        "-Dfopen=TestOpen", "-c", str(PORT / "src/3ds_save_io.c"),
                        "-o", str(save)], check=True, timeout=30)
        for fps in (0, 1):
            exe = work / f"settings-{fps}"
            subprocess.run([cc, *flags, f"-DCTR_SHOW_FPS={fps}",
                            str(PORT / "tests/settings_matrix_test.c"),
                            str(PORT / "src/3ds_settings.c"),
                            str(PORT / "src/3ds_daynight.c"),
                            str(PORT / "src/3ds_clock_store.c"),
                            str(PORT / "src/3ds_pak.c"), str(save), "-lm",
                            "-o", str(exe)], check=True, timeout=30)
            for name in ("menu", "recovery", "transactions", "migration", "freeze"):
                scenario = work / f"{fps}-{name}"
                scenario.mkdir()
                subprocess.run([str(exe), name], cwd=scenario, check=True, timeout=20)
    print("PASS settings matrix: both FPS build configurations, menu input/readback, text and frame consumers,"
          " clock action, legacy settings, interrupted/FAT writes and synthetic old save migration")


def main():
    parser = argparse.ArgumentParser()
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--tree", type=Path, default=ROOT / "build/upstream")
    mode.add_argument("--fetch-upstream", action="store_true")
    parser.add_argument("--cc", default="gcc")
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()
    if args.fetch_upstream:
        with tempfile.TemporaryDirectory(prefix="settings-upstream-") as tmp:
            tree = Path(tmp)
            prepare_sources(tree)
            run(tree, args.cc, args.sanitize)
    else:
        run(args.tree, args.cc, args.sanitize)


if __name__ == "__main__":
    main()
