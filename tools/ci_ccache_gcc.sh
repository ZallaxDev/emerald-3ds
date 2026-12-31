#!/usr/bin/env bash
# Port source only: no generated objects, game data, stdin-preprocessed
# upstream sources, or linker invocations go into the shared compiler cache.
# Profiling records invocation categories and elapsed time, not source data.
set -euo pipefail
compiler="${DEVKITARM:-/opt/devkitpro/devkitARM}/bin/arm-none-eabi-gcc"
compile=0
source=0
preprocess=0
stdin_source=0
for arg in "$@"; do
    case "$arg" in
        -c) compile=1 ;;
        -E) preprocess=1 ;;
        -) stdin_source=1 ;;
        src/*.c) source=1 ;;
    esac
done
command=("$compiler")
category="other compiler/link"
if [[ "$compile" = 1 && "$source" = 1 && "${PWD##*/}" = 3ds_port ]]; then
    command=(ccache "$compiler")
    category="port cacheable compile"
elif [[ "$preprocess" = 1 ]]; then
    category="upstream preprocessing"
elif [[ "$compile" = 1 && "$stdin_source" = 1 ]]; then
    category="upstream stdin compile"
elif [[ "$compile" = 1 ]]; then
    category="other compile"
fi
if [[ -z "${CI_COMPILER_PROFILE_PATH:-}" ]]; then
    exec "${command[@]}" "$@"
fi
# Bash's microsecond clock avoids launching two date processes for each
# translation unit (its separator is the locale's: a comma in many). Preserve the compiler's arguments, streams and status.
start=${EPOCHREALTIME/[^0-9]/}
status=0
"${command[@]}" "$@" || status=$?
end=${EPOCHREALTIME/[^0-9]/}
printf '%s\t%s\t%s\n' "$category" "$(( (end-start)/1000 ))" "$status" >> "$CI_COMPILER_PROFILE_PATH"
exit "$status"
