#!/usr/bin/env bash
# Builds libopenmpt as a size-optimised (-Os) static library for WimAnp.
#
# Run from Git Bash or an MSYS2 shell (any folder):
#   bash scripts/build-openmpt.sh
#
# Same version and same decoders as the MSYS2 package (zlib, mpg123, Ogg/Vorbis
# for compressed samples in MO3 and similar modules, linked from MSYS2's static
# archives); only the optimisation level differs (-Os instead of -O2), which
# makes the library roughly a third smaller.
# Result: third_party/openmpt/install. Source and build trees live under
# third_party/openmpt/, which is ignored by git.
set -euo pipefail

if [ "${MSYSTEM:-}" != "UCRT64" ] || [ "$(command -v sed)" != "/usr/bin/sed" ] || [ ! -x /ucrt64/bin/gcc ]; then
  SELF="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/$(basename "${BASH_SOURCE[0]}")"
  exec env MSYSTEM=UCRT64 /c/msys64/usr/bin/bash -lc '"$0" "$@"' "$(cygpath -m "$SELF" 2>/dev/null || echo "$SELF")" "$@"
fi

OPENMPT_VERSION=0.8.10
OPENMPT_NAME="libopenmpt-${OPENMPT_VERSION}+release.autotools"
OPENMPT_URL="https://lib.openmpt.org/files/libopenmpt/src/${OPENMPT_NAME}.tar.gz"

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BASE="$ROOT/third_party/openmpt"
SRC="$BASE/${OPENMPT_NAME}"
BUILD="$BASE/build"
PREFIX="$(cygpath -m "$BASE/install")"

mkdir -p "$BASE"
if [ ! -f "$SRC/configure" ]; then
  if [ ! -f "$BASE/${OPENMPT_NAME}.tar.gz" ]; then
    curl -fL --retry 3 -o "$BASE/${OPENMPT_NAME}.tar.gz.part" "$OPENMPT_URL"
    mv "$BASE/${OPENMPT_NAME}.tar.gz.part" "$BASE/${OPENMPT_NAME}.tar.gz"
  fi
  tar -xzf "$BASE/${OPENMPT_NAME}.tar.gz" -C "$BASE"
fi

mkdir -p "$BUILD"
cd "$BUILD"
"$SRC/configure" --prefix="$PREFIX" \
  --enable-static --disable-shared \
  --disable-openmpt123 --disable-examples --disable-tests --disable-doxygen-doc \
  --with-zlib --with-mpg123 --with-ogg --with-vorbis --with-vorbisfile \
  --without-portaudio --without-portaudiocpp --without-sndfile --without-flac \
  --without-pulseaudio --without-sdl2 \
  CFLAGS="-Os -ffunction-sections -fdata-sections" \
  CXXFLAGS="-Os -ffunction-sections -fdata-sections"
make -j"$(nproc)"
make install
echo "libopenmpt ${OPENMPT_VERSION} installed to $PREFIX"
