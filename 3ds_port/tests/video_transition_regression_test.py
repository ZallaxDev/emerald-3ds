#!/usr/bin/env python3
"""Exercise actual frame routing and transition geometry in a ROM-free host harness."""
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PORT = Path(__file__).resolve().parents[1]


def definition(text, signature):
    start = text.index(signature)
    brace = text.index("{", start)
    end, depth = brace + 1, 1
    while depth:
        depth += (text[end] == "{") - (text[end] == "}")
        end += 1
    return text[start:end] + "\n"


def constants(text, names):
    return "".join(re.search(r"^#define " + name + r"\b[^\n]*", text, re.M)[0] + "\n"
                   for name in names)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc", default="gcc")
    args = parser.parse_args()
    present = (PORT / "src/video/present.inc").read_text()
    compose = (PORT / "src/video/compose.inc").read_text()
    transition = (PORT / "src/video/transition.inc").read_text()
    view = (PORT / "src/video/view.inc").read_text()
    video = (PORT / "include/3ds_video.h").read_text()
    source = constants(video, ["CTR_GAME_WIDTH", "CTR_GAME_HEIGHT", "CTR_GBA_LINES",
                               "CTR_LINE_REG_FIRST", "CTR_LINE_REGS"])
    source += constants(view, ["SCENE_ZOOM", "SCENE_W", "SCENE_H"])
    source += constants(compose, ["VOXEL_SWOOP_HOLD_FRAMES", "VOXEL_SWOOP_STEPS_MAX"])
    source += constants(transition, ["TRANSITION_ZOOM", "TRANSITION_X", "TRANSITION_HALF",
                                     "TRANSITION_HALF_X", "TRANSITION_HALF_TOP"])
    source += re.search(r"enum \{ FIELD_MODE_NONE[^\n]*", compose)[0] + "\n"
    source += re.search(r"typedef struct\n\{[^{}]*\} PresentFrame;", present, re.S)[0]
    source += "\n" + re.search(r"typedef struct\n\{[^{}]*\} TransitionBand;", transition, re.S)[0]
    frames = definition(present, "VIDEO_PIECE bool FieldZoomFrame(")
    frames += definition(present, "VIDEO_PIECE void FrameVoxel(")
    frames += definition(present, "VIDEO_PIECE void FrameOverlays(")
    geometry = "".join(definition(transition, name) for name in (
        "static int TransitionLine(", "static TransitionBand TransitionBandAt(",
        "static bool SameBand(", "static void TransitionField(",
        "static void TransitionHalf(", "static void TransitionPicture("))
    # All extracted code above is production text; only the host stubs/fixtures
    # are supplied by the checked-in C harness.
    with tempfile.TemporaryDirectory(prefix="transition-ci-") as tmp:
        folder = Path(tmp)
        (folder / "transition_constants.inc").write_text(source)
        (folder / "transition_frames.inc").write_text(frames)
        (folder / "transition_geometry.inc").write_text(geometry)
        exe = folder / "transition_test"
        subprocess.run([args.cc, "-std=c99", "-Wall", "-Wextra", "-Werror", "-O2",
                        "-I", str(folder), "-I", str(PORT / "src/voxel"), "-I", str(PORT / "include"),
                        str(PORT / "tests/video_transition_regression_test.c"),
                        str(PORT / "src/3ds_field_zoom.c"),
                        str(PORT / "src/voxel/voxel_swoop.c"),
                        str(PORT / "src/voxel/voxel_fly.c"), "-lm", "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)


if __name__ == "__main__":
    main()
