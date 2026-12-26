#!/usr/bin/env bash
# Builds HarfBuzz as a size-optimised (-Os) static library for WimAnp.
#
# Run from Git Bash or an MSYS2 shell (any folder):
#   bash scripts/build-harfbuzz.sh
#
# Same version as MSYS2's harfbuzz package, with the same text-shaping set-up
# that SDL3_ttf uses: the built-in OpenType shaper and Unicode tables, FreeType
# integration and the Graphite2 shaper (linked from MSYS2's static archives).
# Left out: the subset/raster/vector/GPU side libraries and the GLib, GDI,
# Uniscribe and DirectWrite helpers, none of which SDL3_ttf calls (HarfBuzz uses
# its own Unicode tables before GLib's, and its OpenType shaper before the
# Windows ones, so shaping results are unchanged).
# Result: third_party/harfbuzz/install. Source and build trees live under
# third_party/harfbuzz/, which is ignored by git.
set -euo pipefail

HB_VERSION=15.2.0
HB_URL="https://github.com/harfbuzz/harfbuzz/releases/download/${HB_VERSION}/harfbuzz-${HB_VERSION}.tar.xz"

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BASE="$ROOT/third_party/harfbuzz"
SRC="$BASE/harfbuzz-${HB_VERSION}"
BUILD="$BASE/build"
PREFIX="$BASE/install"

export PATH="/c/msys64/ucrt64/bin:$PATH"

mkdir -p "$BASE"
if [ ! -f "$SRC/CMakeLists.txt" ]; then
  if [ ! -f "$BASE/harfbuzz-${HB_VERSION}.tar.xz" ]; then
    curl -fL --retry 3 -o "$BASE/harfbuzz-${HB_VERSION}.tar.xz.part" "$HB_URL"
    mv "$BASE/harfbuzz-${HB_VERSION}.tar.xz.part" "$BASE/harfbuzz-${HB_VERSION}.tar.xz"
  fi
  tar -xJf "$BASE/harfbuzz-${HB_VERSION}.tar.xz" -C "$BASE"
fi

cmake -S "$SRC" -B "$BUILD" -G Ninja \
  -DCMAKE_BUILD_TYPE=MinSizeRel \
  -DCMAKE_INSTALL_PREFIX="$PREFIX" \
  -DCMAKE_C_FLAGS="-ffunction-sections -fdata-sections" \
  -DCMAKE_CXX_FLAGS="-ffunction-sections -fdata-sections -DGRAPHITE2_STATIC" \
  -DBUILD_SHARED_LIBS=OFF \
  -DHB_HAVE_FREETYPE=ON -DHB_HAVE_GRAPHITE2=ON \
  -DHB_HAVE_GLIB=OFF -DHB_HAVE_ICU=OFF -DHB_HAVE_CAIRO=OFF \
  -DHB_HAVE_UNISCRIBE=OFF -DHB_HAVE_GDI=OFF -DHB_HAVE_DIRECTWRITE=OFF \
  -DHB_BUILD_UTILS=OFF -DHB_BUILD_SUBSET=OFF -DHB_BUILD_RASTER=OFF \
  -DHB_BUILD_VECTOR=OFF -DHB_BUILD_GPU=OFF -DHB_HAVE_GOBJECT=OFF -DHB_HAVE_INTROSPECTION=OFF
cmake --build "$BUILD"
cmake --install "$BUILD"
echo "HarfBuzz ${HB_VERSION} installed to $PREFIX"
