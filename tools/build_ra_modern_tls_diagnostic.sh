#!/usr/bin/env bash
# Build only the public HEAD diagnostic; does not fetch anything or connect.
# Arguments: pinned rcheevos path, verified CA input (DER or PEM), SHA256, output.
set -euo pipefail
if [ "$#" != 5 ]; then echo "usage: $0 RCHEEVOS CA_FILE CA_SHA256 TLS_PREFIX OUTPUT_3DSX" >&2; exit 2; fi
root=$(cd "$(dirname "$0")/.." && pwd)
rc=$(cd "$1" && pwd)
ca=$(realpath "$2");hash=$3;portlibs=$(realpath "$4");out=$(realpath -m "$5")
cd "$root"
sdk=${DEVKITPRO:-/opt/devkitpro}
grep -qx "target=3ds" "$portlibs/ra-tls-versions.txt"
cc="$sdk/devkitARM/bin/arm-none-eabi-gcc"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
python3 tools/gen_ra_root_header.py "$ca" "$hash" "$tmp/ca.h"
"$cc" -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft -mword-relocations \
    -O2 -std=gnu99 -Wall -Wextra -Werror -D__3DS__ -DCTR_RA_PREVIEW=1 -DCTR_RA_TLS_DIAGNOSTIC=1 -DCTR_RA_TLS_PINNED=1 \
    "-DRA_TLS_CA_HEADER=\"$tmp/ca.h\"" -I3ds_port/include -I"$rc/include" \
    -I"$sdk/libctru/include" -I"$portlibs/include" -specs=3dsx.specs \
    tools/ra_hardware_modern_tls.c 3ds_port/src/3ds_ra_http.c \
    3ds_port/src/3ds_ra_async.c 3ds_port/src/3ds_ra_entropy.c \
    -L"$sdk/libctru/lib" "$portlibs/lib/libcurl.a" "$portlibs/lib/libmbedtls.a" \
    "$portlibs/lib/libmbedx509.a" "$portlibs/lib/libtfpsacrypto.a" -lctru -lm -o "$tmp/probe.elf"
"$sdk/devkitARM/bin/arm-none-eabi-nm" "$tmp/probe.elf" | grep ' T mbedtls_platform_get_entropy$' >/dev/null
mkdir -p "$(dirname "$out")"
"$sdk/tools/bin/3dsxtool" "$tmp/probe.elf" "$out"
