#!/usr/bin/env bash
# Build three ROM-free ARM11 probes with the pinned SDK and supplied vendor
# sources. No dependency downloads, ROM/assets, network, or account access.
set -euo pipefail
if [ "$#" != 3 ]; then
    echo "usage: $0 RCHEEVOS MONOCYPHER OUTPUT_DIRECTORY" >&2
    exit 2
fi
root=$(cd "$(dirname "$0")/.." && pwd)
cd "$root"
rc=$(cd "$1" && pwd)
mono=$(cd "$2" && pwd)/src
mkdir -p "$3"
out=$(cd "$3" && pwd)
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
# Native modern TLS probe: compile the exact transport and use the
# checked entropy strong symbol against the SDK's weakened archive.
portlibs="$sdk/portlibs/3ds"
crypto="$out/libmbedcrypto-checked.a"
"$sdk/devkitARM/bin/arm-none-eabi-objcopy" --weaken-symbol=mbedtls_hardware_poll     "$portlibs/lib/libmbedcrypto.a" "$crypto"
"$sdk/devkitARM/bin/arm-none-eabi-nm" "$crypto" | grep ' [Ww] mbedtls_hardware_poll$' >/dev/null
tls=(tools/ra_native_tls_probe.c 3ds_port/src/3ds_ra_http.c
     3ds_port/src/3ds_ra_entropy.c 3ds_port/src/3ds_ra_async.c)
tlsflags=("${flags[@]}" "${rcflags[@]}" -DCTR_RA_PREVIEW=1 -I"$portlibs/include")
"$cc" "${tlsflags[@]}" -Wall -Wextra -Werror -specs=3dsx.specs     -Wl,--wrap=PS_GenerateRandomBytes "${tls[@]}" -L"$portlibs/lib"     -lcurl -lmbedtls -lmbedx509 "$crypto" -lz "${libs[@]}" -o "$out/tls.elf"
"$sdk/devkitARM/bin/arm-none-eabi-nm" "$out/tls.elf" | grep ' T mbedtls_hardware_poll$' >/dev/null
"$tool" "$out/tls.elf" "$out/tls.3dsx"
test -s "$out/tls.3dsx"
rm "$out/tls.elf" "$crypto"
test -s "$out/session.3dsx"
test -s "$out/vault.3dsx"
rm "$out/session.elf" "$out/vault.elf"
