#!/usr/bin/env bash
# Build the pinned, preview-only HTTPS stack without network access. The
# caller supplies official release archives. Standard game builds do not
# need these libraries and must not use them.
set -euo pipefail
if [ "$#" != 3 ]; then
    echo "usage: $0 CURL_8.24.0_ARCHIVE MBEDTLS_4.3.0_ARCHIVE NEW_PREFIX" >&2
    exit 2
fi
root=$(cd "$(dirname "$0")/.." && pwd)
curl_archive=$(realpath "$1")
mbed_archive=$(realpath "$2")
prefix=$(realpath -m "$3")
target=${RA_TLS_TARGET:-3ds}
case "$target" in
    3ds)
        sdk=$(realpath "${DEVKITPRO:-/opt/devkitpro}")
        export PATH="$sdk/devkitARM/bin:$PATH"
        cc="$sdk/devkitARM/bin/arm-none-eabi-gcc"
        test -x "$cc"
        ;;
    host)
        sdk=""
        cc=$(command -v gcc)
        ;;
    *) echo "RA_TLS_TARGET must be 3ds or host" >&2; exit 2 ;;
esac
cmake_bin=${CMAKE:-cmake}
command -v "$cmake_bin" >/dev/null
# Autoconf's generated makefiles cannot reliably quote whitespace in paths.
[[ "$prefix" != *[[:space:]]* && "$sdk" != *[[:space:]]* ]]
test ! -e "$prefix"
echo "fc2186817a3966cc99567da5d7284bcd5ed0538d654a634f666ebeeeebe4b174  $curl_archive" | sha256sum -c -
echo "1c87cba094cb40f097ebe0eba440a74939b71dab4e1d0d566bc90749ff381d18  $mbed_archive" | sha256sum -c -
mkdir -p "$(dirname "$prefix")"
work=$(mktemp -d "$(dirname "$prefix")/.ra-tls-build.XXXXXX")
success=0
trap 'rm -rf "$work"; if [ "$success" != 1 ]; then rm -rf "$prefix"; fi' EXIT
tar xf "$curl_archive" -C "$work"
tar xf "$mbed_archive" -C "$work"
python3 - "$work" "$target" <<'PY'
from pathlib import Path
import re
import sys
work = Path(sys.argv[1])
native = sys.argv[2] == "3ds"
base = work / "mbedtls-4.3.0"
changes = {
    "include/mbedtls/mbedtls_config.h": {
        "MBEDTLS_NET_C": False, "MBEDTLS_TIMING_C": False,
        "MBEDTLS_SSL_PROTO_DTLS": False, "MBEDTLS_SSL_DTLS_ANTI_REPLAY": False,
        "MBEDTLS_SSL_DTLS_CLIENT_PORT_REUSE": False,
        "MBEDTLS_SSL_DTLS_CONNECTION_ID": False, "MBEDTLS_SSL_DTLS_HELLO_VERIFY": False,
        "MBEDTLS_SSL_SRV_C": False,
    },
    "tf-psa-crypto/include/psa/crypto_config.h": {
        "MBEDTLS_PSA_BUILTIN_GET_ENTROPY": not native, "MBEDTLS_PSA_DRIVER_GET_ENTROPY": native,
        "MBEDTLS_PSA_CRYPTO_STORAGE_C": False, "MBEDTLS_PSA_ITS_FILE_C": False,
        "MBEDTLS_PLATFORM_MS_TIME_ALT": native,
    },
}
for file, opts in changes.items():
    path = base / file
    text = path.read_text()
    for option, value in opts.items():
        text, count = re.subn(r"^(?://)?#define " + option + r"(?=\s*$)",
                             ("#define " if value else "//#define ") + option,
                             text, flags=re.M)
        if count != 1:
            raise SystemExit(f"unexpected upstream config: {option}")
    path.write_text(text)
# The 3DS SDK lacks SO_KEEPALIVE. Keep the rest of socket validation intact.
p = work / "curl-8.24.0/lib/cf-socket.c"
s = p.read_text()
start = s.index("static void tcpkeepalive(")
op = s.index("{", start)
depth = 0
for i in range(op, len(s)):
    depth += (s[i] == "{") - (s[i] == "}")
    if not depth:
        break
else:
    raise SystemExit("unexpected tcpkeepalive body")
s = s[:op+1] + "\n#ifndef SO_KEEPALIVE\n  (void)cf; (void)data; (void)sockfd;\n#else" + s[op+1:i] + "#endif\n" + s[i:]
# CTR's socket fcntl supports nonblocking flags, not F_SETFD. The
# platform has no exec-style socket inheritance. Keep the normal host
# CLOEXEC guard and all connect/peer/TLS verification intact.
old = "#if defined(HAVE_FCNTL) && !defined(SOCK_CLOEXEC)"
if s.count(old) != 1:
    raise SystemExit("unexpected upstream socket flag guard")
s = s.replace(old, old + " && !defined(__3DS__)")
p.write_text(s)
# Verified on ARM11: a failed RNG init in curl 8.24.0 latches init_ssl
# and the next attempt skips the actual TLS backend initialization.
# Only latch successful init. No bypass of security checks.
p = work / "curl-8.24.0/lib/vtls/vtls.c"
s = p.read_text()
old = """  init_ssl = TRUE; /* never again */

  if(Curl_ssl->init)
    return Curl_ssl->init();
  return 1;"""
new = """  if(Curl_ssl->init && !Curl_ssl->init())
    return 0;
  init_ssl = TRUE;
  return 1;"""
if s.count(old) != 1:
    raise SystemExit("unexpected upstream TLS init body")
p.write_text(s.replace(old, new))
PY
arch=""
platform_flags=""
cmake_cross=()
curl_cross=()
if [ "$target" = 3ds ]; then
    arch="-march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft -mword-relocations"
    platform_flags="-D__3DS__ -I$sdk/libctru/include"
    cmake_cross=(-DCMAKE_SYSTEM_NAME=Generic -DCMAKE_SYSTEM_PROCESSOR=arm -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY)
    curl_cross=(--host=arm-none-eabi)
fi
flags="$arch -O2 -ffunction-sections -fdata-sections"
jobs=${RA_BUILD_JOBS:-4}
[[ "$jobs" =~ ^[1-9][0-9]*$ ]]
"$cmake_bin" -S "$work/mbedtls-4.3.0" -B "$work/mbed-build" \
    "${cmake_cross[@]}" -DCMAKE_C_COMPILER="$cc" \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$prefix" \
    -DCMAKE_C_FLAGS="$flags $platform_flags" \
    -DENABLE_PROGRAMS=OFF -DENABLE_TESTING=OFF -DMBEDTLS_FATAL_WARNINGS=OFF
"$cmake_bin" --build "$work/mbed-build" -j"$jobs"
"$cmake_bin" --install "$work/mbed-build"
# Only for configure's native link checks; actual application supplies
# this exact source itself, with the same pinned header configuration.
if [ "$target" = 3ds ]; then
    "$cc" $flags -D__3DS__ -DCTR_RA_TLS_PINNED=1 \
        -I"$prefix/include" -I"$sdk/libctru/include" \
        -c "$root/3ds_port/src/3ds_ra_entropy.c" -o "$work/entropy.o"
fi
(
    cd "$work/curl-8.24.0"
    export PKG_CONFIG_LIBDIR="$prefix/lib/pkgconfig"
    export CFLAGS="$flags"
    export CPPFLAGS="$platform_flags -I$prefix/include"
    export LDFLAGS="$arch -L$prefix/lib"
    if [ "$target" = 3ds ]; then
        export CPPFLAGS="$CPPFLAGS -D_3DS"
        export LDFLAGS="$LDFLAGS -L$sdk/libctru/lib -specs=3dsx.specs"
        export LIBS="$work/entropy.o -lctru"
    else
        export LIBS=""
    fi
    ./configure --prefix="$prefix" "${curl_cross[@]}" --disable-shared --enable-static \
        --disable-ipv6 --disable-unix-sockets --disable-threaded-resolver \
        --disable-manual --disable-socketpair --disable-proxy --disable-netrc \
        --disable-cookies --disable-alt-svc --disable-hsts --disable-websockets \
        --disable-ftp --disable-file --disable-ldap --disable-ldaps --disable-rtsp \
        --disable-dict --disable-telnet --disable-tftp --disable-pop3 --disable-imap \
        --disable-smtp --disable-gopher --disable-mqtt --disable-ipfs \
        --disable-aws --disable-negotiate-auth --without-libpsl --without-libidn2 \
        --without-nghttp2 --without-brotli --without-zstd --without-zlib \
        --without-ca-bundle --without-ca-path --with-mbedtls="$prefix"
    # Do not embed the configure-only shim or leave an invalid .la dependency.
    sed -i 's@ /[^ ]*entropy\.o@@g' Makefile lib/Makefile
    for guard in CURL_DISABLE_PROXY CURL_DISABLE_NETRC CURL_DISABLE_COOKIES CURL_DISABLE_IPFS; do
        grep -qx "#define $guard 1" lib/curl_config.h
    done
    make -C lib -j"$jobs"
    make -C lib install
    make -C include install
)
for archive in libcurl.a libmbedtls.a libmbedx509.a libtfpsacrypto.a; do
    test -s "$prefix/lib/$archive"
done
grep -Eq '^#define LIBCURL_VERSION[[:space:]]+"8\.24\.0"$' "$prefix/include/curl/curlver.h"
grep -Eq '^#define MBEDTLS_VERSION_NUMBER[[:space:]]+0x04030000$' "$prefix/include/mbedtls/build_info.h"
grep -qx '#define MBEDTLS_HAVE_TIME_DATE' "$prefix/include/psa/crypto_config.h"
if [ "$target" = 3ds ]; then
    grep -qx '#define MBEDTLS_PSA_DRIVER_GET_ENTROPY' "$prefix/include/psa/crypto_config.h"
else
    grep -qx '#define MBEDTLS_PSA_BUILTIN_GET_ENTROPY' "$prefix/include/psa/crypto_config.h"
fi
printf 'curl=8.24.0\nmbedtls=4.3.0\ntarget=%s\n' "$target" > "$prefix/ra-tls-versions.txt"
success=1
