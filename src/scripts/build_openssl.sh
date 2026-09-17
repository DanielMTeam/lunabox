#!/usr/bin/env bash
# Rebuilds OpenSSL 1.0.2u (final XP-compatible release) as static libraries
# for the i686-w64-mingw32 cross toolchain and installs them into
# ../third_party/openssl. Run from this directory:  bash build_openssl.sh
set -euo pipefail

VER=1.0.2u
TARBALL="openssl-${VER}.tar.gz"
URL="https://github.com/openssl/openssl/releases/download/OpenSSL_1_0_2u/${TARBALL}"
WORK="$(mktemp -d)"
DEST="$(cd "$(dirname "$0")/.." && pwd)"

command -v i686-w64-mingw32-gcc >/dev/null 2>&1 || { echo "error: i686-w64-mingw32-gcc not found"; exit 1; }

trap 'rm -rf "$WORK"' EXIT
curl -fsSL -o "$WORK/$TARBALL" "$URL"
tar -xzf "$WORK/$TARBALL" -C "$WORK"

cd "$WORK/openssl-${VER}"
./Configure mingw -static no-shared no-asm no-dso no-zlib \
    --cross-compile-prefix=i686-w64-mingw32- \
    --prefix="$WORK/out" >/dev/null
make -j"$(nproc)" >/dev/null

mkdir -p "$DEST/openssl/lib" "$DEST/openssl/include"
cp libcrypto.a libssl.a "$DEST/openssl/lib/"
rm -rf "$DEST/openssl/include/openssl"
cp -rL include/openssl "$DEST/openssl/include/"
cp LICENSE "$DEST/openssl/LICENSE"

echo "OpenSSL $VER static libraries installed into $DEST/openssl"