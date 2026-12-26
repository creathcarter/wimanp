#!/usr/bin/env bash
# Builds FreeType as a size-optimised (-Os) static library for WimAnp.
#
# Run from Git Bash or an MSYS2 shell (any folder), after build-harfbuzz.sh:
#   bash scripts/build-freetype.sh
#
# Same version and options as MSYS2's freetype package (subpixel rendering, zlib,
# PNG colour bitmaps, HarfBuzz-assisted auto-hinting) but registering only the
# font drivers WimAnp can reach: it opens .ttf, .otf and .ttc files only, so the
# sfnt-based drivers (TrueType, CFF/OpenType, Apple HVF) with the auto-hinter,
# PostScript hinter and the smooth and monochrome renderers are kept, and the
# Type 1, CID, Type 42, PFR, Windows FNT, PCF and BDF drivers, the SDF and SVG
# renderers, the validators and bzip2/Brotli (only used by PCF.bz2 and WOFF2)
# are left out.
# Result: third_party/freetype/install. Source and build trees live under
# third_party/freetype/, which is ignored by git.
set -euo pipefail

FT_VERSION=2.15.0
FT_URL="https://download.savannah.gnu.org/releases/freetype/freetype-${FT_VERSION}.tar.xz"

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BASE="$ROOT/third_party/freetype"
SRC="$BASE/freetype-${FT_VERSION}"
BUILD="$BASE/build"
PREFIX="$BASE/install"
HB_PREFIX="$ROOT/third_party/harfbuzz/install"

export PATH="/c/msys64/ucrt64/bin:$PATH"

mkdir -p "$BASE"
if [ ! -f "$SRC/CMakeLists.txt" ]; then
  if [ ! -f "$BASE/freetype-${FT_VERSION}.tar.xz" ]; then
    curl -fL --retry 3 -o "$BASE/freetype-${FT_VERSION}.tar.xz.part" "$FT_URL"
    mv "$BASE/freetype-${FT_VERSION}.tar.xz.part" "$BASE/freetype-${FT_VERSION}.tar.xz"
  fi
  tar -xJf "$BASE/freetype-${FT_VERSION}.tar.xz" -C "$BASE"
fi

# Module list (replaces the stock "all modules" list).
cat > "$SRC/include/freetype/config/ftmodule.h" <<'EOF'
/* WimAnp: sfnt-based fonts only (see scripts/build-freetype.sh). */
FT_USE_MODULE( FT_Driver_ClassRec, tt_driver_class )
FT_USE_MODULE( FT_Driver_ClassRec, cff_driver_class )
FT_USE_MODULE( FT_Driver_ClassRec, hvf_driver_class )
FT_USE_MODULE( FT_Module_Class, sfnt_module_class )
FT_USE_MODULE( FT_Module_Class, autofit_module_class )
FT_USE_MODULE( FT_Module_Class, pshinter_module_class )
FT_USE_MODULE( FT_Renderer_Class, ft_smooth_renderer_class )
FT_USE_MODULE( FT_Renderer_Class, ft_raster1_renderer_class )
FT_USE_MODULE( FT_Module_Class, psaux_module_class )
FT_USE_MODULE( FT_Module_Class, psnames_module_class )
/* EOF */
EOF
# Subpixel (ClearType-style) LCD filtering, as in the MSYS2 build.
sed -i 's|^/\* #define FT_CONFIG_OPTION_SUBPIXEL_RENDERING \*/|#define FT_CONFIG_OPTION_SUBPIXEL_RENDERING|' \
  "$SRC/include/freetype/config/ftoption.h"
grep -q '^#define FT_CONFIG_OPTION_SUBPIXEL_RENDERING' "$SRC/include/freetype/config/ftoption.h"

cmake -S "$SRC" -B "$BUILD" -G Ninja \
  -DCMAKE_BUILD_TYPE=MinSizeRel \
  -DCMAKE_INSTALL_PREFIX="$PREFIX" \
  -DCMAKE_PREFIX_PATH="$HB_PREFIX" \
  -DCMAKE_C_FLAGS="-ffunction-sections -fdata-sections" \
  -DBUILD_SHARED_LIBS=OFF \
  -DFT_REQUIRE_ZLIB=ON -DFT_REQUIRE_PNG=ON -DFT_REQUIRE_HARFBUZZ=ON -DFT_DYNAMIC_HARFBUZZ=OFF \
  -DFT_DISABLE_BZIP2=ON -DFT_DISABLE_BROTLI=ON
cmake --build "$BUILD"
cmake --install "$BUILD"
echo "FreeType ${FT_VERSION} installed to $PREFIX"
