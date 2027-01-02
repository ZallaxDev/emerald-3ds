#!/usr/bin/env bash
# GCC path-sensitive analyzer on portable production modules. The only
# platform double is the existing, bounded host settings thread wrapper.
set -euo pipefail
port="$(cd "$(dirname "$0")/.." && pwd)"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
cc="${CC:-gcc}"
modules=(3ds_pak 3ds_save_io 3ds_settings 3ds_video_decode 3ds_input_decode
         3ds_daynight 3ds_clock_store 3ds_nuzlocke_core 3ds_nuzlocke_store
         3ds_randomizer_core 3ds_encounters)
for name in "${modules[@]}"; do
    "$cc" -std=gnu11 -Wall -Wextra -Werror -fanalyzer \
        -I"$port/tests/settings_host" -I"$port/include" -I"$port/src" \
        -c "$port/src/$name.c" -o "$tmp/$name.o"
    echo "Analyzer passed: $name"
done
