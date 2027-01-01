#!/usr/bin/env bash
# Native memory checks with synthetic inputs only. Linux host, GCC or Clang.
set -euo pipefail
port="$(cd "$(dirname "$0")/.." && pwd)"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT

# The routine PR check is fast; release-candidate checks cover more mutations
# with four fixed, reported seeds. Every run has a finite iteration budget.
case "${1:-}" in
    "") extended=0 ;;
    --extended) extended=1 ;;
    *) echo "Usage: $0 [--extended]" >&2; exit 2 ;;
esac
if (( $# > 1 )); then
    echo "Usage: $0 [--extended]" >&2
    exit 2
fi

# Non-PIE avoids ASan shadow-memory collisions on hosts with aggressive ASLR.
# CI defaults to leak checking; restricted local environments may override.
export ASAN_OPTIONS="${ASAN_OPTIONS:-detect_leaks=1:halt_on_error=1}"
export UBSAN_OPTIONS="${UBSAN_OPTIONS:-halt_on_error=1:print_stacktrace=1}"
flags=(-std=gnu11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined
       -fno-sanitize-recover=all -fno-omit-frame-pointer -fno-pie -no-pie
       -I"$port/include")
cc="${CC:-cc}"

"$cc" "${flags[@]}" "$port/tests/pak_fuzz_test.c" "$port/src/3ds_pak.c" -o "$tmp/pak"
"$cc" "${flags[@]}" -I"$port/tests/settings_host" "$port/tests/settings_fuzz_test.c" \
    "$port/src/3ds_settings.c" -pthread -o "$tmp/settings"

if (( extended )); then
    for seed in 0x7b1a902d 0x352acb81 0x9e3779b9 0xc0ffee01; do
        "$tmp/pak" 5 "$seed"
        "$tmp/settings" 5 "$seed"
    done
else
    "$tmp/pak"
    "$tmp/settings"
fi

# Also execute the existing flash short-write/retry regression under sanitizers.
"$cc" "${flags[@]}" -Dfwrite=CtrTestWrite "$port/tests/flash_write_test.c" \
    "$port/src/3ds_save_io.c" -o "$tmp/flash"
"$tmp/flash" "$tmp/save.bin"
