#!/usr/bin/env python3
"""ROM-free host regression suite for the production NDSP audio transport."""
import argparse
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

PORT = Path(__file__).resolve().parents[1]
CASES = (
    "init", "queue", "new", "new-fallback", "old", "unknown",
    "no-core", "refused", "no-dsp", "dsp-clock", "idle-clock",
    "stalled-clock", "clock-resume", "busy-worker", "slow-core", "restart",
)
# Stress only concurrency-sensitive cases when requested.
WORKER_CASES = CASES[8:]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc", default=os.environ.get("HOSTCC", "cc"))
    parser.add_argument("--sanitize", action="store_true",
                        help="enable address/undefined-behavior sanitizers (Linux)")
    parser.add_argument("--repeat", type=int, default=1,
                        help="repeat concurrency-sensitive scenarios (1–100)")
    args = parser.parse_args()
    if not 1 <= args.repeat <= 100:
        parser.error("--repeat must be between 1 and 100")
    with tempfile.TemporaryDirectory(prefix="emerald-audio-") as work:
        binary = Path(work) / "audio-regression"
        flags = ["-std=c11", "-O2", "-Wall", "-Wextra", "-Werror"]
        if args.sanitize:
            # A deterministic executable address also avoids occasional ASan
            # shadow-memory startup collisions on Linux with PIE enabled.
            flags += ["-O1", "-g", "-fsanitize=address,undefined",
                      "-fno-sanitize-recover=all", "-fno-omit-frame-pointer", "-no-pie"]
        subprocess.run(
            shlex.split(args.cc) + flags
            + ["-I" + str(PORT / "tests/audio_host"), "-I" + str(PORT / "include"),
               str(PORT / "tests/audio_regression_test.c"), str(PORT / "src/3ds_audio.c"),
               "-pthread", "-lm", "-o", str(binary)],
            check=True, timeout=60,
        )
        for case in CASES:
            # Catch the exact symptom this suite guards against: hung waits
            # on a dead DSP clock or worker/clock handoff.
            subprocess.run([str(binary), case], check=True, timeout=10)
        for _ in range(args.repeat - 1):
            for case in WORKER_CASES:
                subprocess.run([str(binary), case], check=True, timeout=10,
                               stdout=subprocess.DEVNULL)
        print(f"PASS: {len(CASES)} production audio cases; "
              f"{len(WORKER_CASES) * (args.repeat - 1)} repeated worker cases.")


if __name__ == "__main__":
    main()
