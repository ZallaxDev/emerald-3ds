#!/usr/bin/env bash
# Port source only: no generated objects, game data, stdin-preprocessed
# upstream sources, or linker invocations go into the shared compiler cache.
set -euo pipefail
compiler="${DEVKITARM:-/opt/devkitpro/devkitARM}/bin/arm-none-eabi-gcc"
compile=0
source=0
for arg in "$@"; do
    case "$arg" in
        -c) compile=1 ;;
        src/*.c) source=1 ;;
    esac
done
if [[ "$compile" = 1 && "$source" = 1 && "${PWD##*/}" = 3ds_port ]]; then
    exec ccache "$compiler" "$@"
fi
exec "$compiler" "$@"
