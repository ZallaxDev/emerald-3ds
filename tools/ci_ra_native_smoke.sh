#!/usr/bin/env bash
# Build ROM-free ARM11 probes with the pinned SDK and supplied vendor
# sources. No dependency downloads, ROM/assets, network, or account access.
set -euo pipefail
if [ "$#" != 4 ]; then
    echo "usage: $0 RCHEEVOS MONOCYPHER TLS_PREFIX OUTPUT_DIRECTORY" >&2
    exit 2
fi
root=$(cd "$(dirname "$0")/.." && pwd)
cd "$root"
rc=$(cd "$1" && pwd)
mono=$(cd "$2" && pwd)/src
portlibs=$(cd "$3" && pwd)
mkdir -p "$4"
out=$(cd "$4" && pwd)
sdk=${DEVKITPRO:-/opt/devkitpro}
cc="$sdk/devkitARM/bin/arm-none-eabi-gcc"
tool="$sdk/tools/bin/3dsxtool"
[ -x "$cc" ] && [ -x "$tool" ]
[ -f "$rc/include/rc_client.h" ] && [ -f "$mono/monocypher.c" ]
arch=(-march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft -mword-relocations)
flags=("${arch[@]}" -O2 -std=gnu99 -D__3DS__ -DRC_NO_THREADS
       -I3ds_port/include -I3ds_port/tests -Itools -I"$sdk/libctru/include")
rcflags=(-I"$rc/include" -I"$rc/src/rcheevos")
libs=(-L"$sdk/libctru/lib" -lctru -lm)
rcsrc=("$rc/src/rc_client.c" "$rc/src/rc_compat.c" "$rc/src/rc_util.c"
       "$rc/src/rc_version.c" "$rc/src/rhash/md5.c")
for f in "$rc/src/rcheevos/"*.c; do
    # Authoring-only validator is not part of the native client.
    [[ ${f##*/} = rc_validate.c ]] || rcsrc+=("$f")
done
rcsrc+=("$rc/src/rapi/"*.c)
session=(tools/ra_native_session_probe.c 3ds_port/src/3ds_ra_async.c
         3ds_port/src/3ds_ra_memory.c 3ds_port/src/3ds_ra_preview.c 3ds_port/src/3ds_ra_session.c)
vault=(tools/ra_native_vault_probe.c tools/ra_hardware_vault.c
       3ds_port/src/3ds_ra_vault.c 3ds_port/src/3ds_save_io.c)
vaultflags=(-Itools/ra_hardware_vault_stub "${flags[@]}" -I"$mono")
# Strictly check our code without imposing local warnings on vendor code.
"$cc" "${flags[@]}" "${rcflags[@]}" -Wall -Wextra -Werror -fsyntax-only "${session[@]}"
"$cc" "${vaultflags[@]}" -Wall -Wextra -Werror -fsyntax-only "${vault[@]}"
"$cc" "${flags[@]}" "${rcflags[@]}" -specs=3dsx.specs "${session[@]}" "${rcsrc[@]}" "${libs[@]}" -o "$out/session.elf"
"$tool" "$out/session.elf" "$out/session.3dsx"
"$cc" "${vaultflags[@]}" -specs=3dsx.specs "${vault[@]}" "$mono/monocypher.c" "${libs[@]}" -o "$out/vault.elf"
"$tool" "$out/vault.elf" "$out/vault.3dsx"
# Native modern TLS probe, exact separately pinned static libraries.
grep -qx "target=3ds" "$portlibs/ra-tls-versions.txt"
tls=(tools/ra_native_tls_probe.c 3ds_port/src/3ds_ra_http.c
     3ds_port/src/3ds_ra_entropy.c 3ds_port/src/3ds_ra_async.c)
tlsflags=("${flags[@]}" "${rcflags[@]}" -DCTR_RA_PREVIEW=1 -DCTR_RA_TLS_PINNED=1 -I"$portlibs/include")
"$cc" "${tlsflags[@]}" -Wall -Wextra -Werror -specs=3dsx.specs \
    -Wl,--wrap=PS_GenerateRandomBytes "${tls[@]}" \
    "$portlibs/lib/libcurl.a" "$portlibs/lib/libmbedtls.a" \
    "$portlibs/lib/libmbedx509.a" "$portlibs/lib/libtfpsacrypto.a" "${libs[@]}" -o "$out/tls.elf"
"$sdk/devkitARM/bin/arm-none-eabi-nm" "$out/tls.elf" | grep ' T mbedtls_platform_get_entropy$' >/dev/null
"$tool" "$out/tls.elf" "$out/tls.3dsx"
test -s "$out/tls.3dsx"
rm "$out/tls.elf"
# Private loopback fixture uses synthetic SD trust/ports supplied by the
# host runner; no public endpoint or real account.
"$cc" "${tlsflags[@]}" -DCTR_RA_HTTP_LOCAL_TEST=1 -Wall -Wextra -Werror -specs=3dsx.specs \
    tools/ra_native_tls_loopback.c 3ds_port/src/3ds_ra_http.c \
    3ds_port/src/3ds_ra_entropy.c 3ds_port/src/3ds_ra_async.c \
    "$portlibs/lib/libcurl.a" "$portlibs/lib/libmbedtls.a" \
    "$portlibs/lib/libmbedx509.a" "$portlibs/lib/libtfpsacrypto.a" "${libs[@]}" -o "$out/tls-loopback.elf"
"$tool" "$out/tls-loopback.elf" "$out/tls-loopback.3dsx"
test -s "$out/tls-loopback.3dsx"
rm "$out/tls-loopback.elf"
test -s "$out/session.3dsx"
test -s "$out/vault.3dsx"
rm "$out/session.elf" "$out/vault.elf"

# Real native account lifecycle uses the same async/session code and pinned
# TLS as production, but a strictly local test-only transport endpoint.
account=(tools/ra_native_account_tls.c "${session[@]:1}"
         3ds_port/src/3ds_ra_http.c 3ds_port/src/3ds_ra_entropy.c)
"$cc" "${tlsflags[@]}" -DCTR_RA_HTTP_LOCAL_TEST=1 -Wall -Wextra -Werror \
    -fsyntax-only "${account[@]}"
"$cc" "${tlsflags[@]}" -DCTR_RA_HTTP_LOCAL_TEST=1 -specs=3dsx.specs \
    "${account[@]}" "${rcsrc[@]}" \
    "$portlibs/lib/libcurl.a" "$portlibs/lib/libmbedtls.a" \
    "$portlibs/lib/libmbedx509.a" "$portlibs/lib/libtfpsacrypto.a" "${libs[@]}" \
    -o "$out/account-tls.elf"
"$tool" "$out/account-tls.elf" "$out/account-tls.3dsx"
test -s "$out/account-tls.3dsx"
rm "$out/account-tls.elf"

# Link the actual device controller, native vault, profile path, and new TLS
# libraries in one ROM-free executable. Only the game memory, keyboard and
# HTTP responses are supplied by fixtures; no production vault paths.
mkdir -p "$out/device-include"
cp tools/ra_hardware_vault_stub/3ds_data.h "$out/device-include/3ds_data.h"
printf '%s\n' 'static const unsigned char sRaRootDer[]={0};' > "$out/device-include/ra-device-root.h"
deviceflags=(-I"$out/device-include" "${tlsflags[@]}" -I"$mono"
             -DCTR_RA_VAULT=1 -DCTR_RA_PROFILE=1
             "-DCTR_RA_ROOT_HEADER=\"ra-device-root.h\"")
device=(tools/ra_native_device_probe.c "${session[@]:1}"
        3ds_port/src/3ds_ra_device.c 3ds_port/src/3ds_ra_vault.c
        3ds_port/src/3ds_save_io.c 3ds_port/src/3ds_ra_http.c
        3ds_port/src/3ds_ra_entropy.c)
"$cc" "${deviceflags[@]}" -Wall -Wextra -Werror -fsyntax-only "${device[@]}"
"$cc" "${deviceflags[@]}" -specs=3dsx.specs \
    -Wl,--wrap=swkbdInputText -Wl,--wrap=CtrRaHttp_Post \
    "${device[@]}" "${rcsrc[@]}" "$mono/monocypher.c" \
    "$portlibs/lib/libcurl.a" "$portlibs/lib/libmbedtls.a" \
    "$portlibs/lib/libmbedx509.a" "$portlibs/lib/libtfpsacrypto.a" "${libs[@]}" \
    -o "$out/device.elf"
"$tool" "$out/device.elf" "$out/device.3dsx"
test -s "$out/device.3dsx"
rm "$out/device.elf"
