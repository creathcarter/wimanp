#!/usr/bin/env bash
# Stages the portable release in dist/WimAnp from a finished static build.
#
#   cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
#   cmake --build build
#   bash scripts/make-release.sh            # optional: path to the build folder
#
# dist/WimAnp is deleted and recreated. It holds wimanp.exe, any DLL the build still
# needs (none with the default static build), the font, icons, README, the
# portable.txt marker and a licenses folder with the licence texts of everything
# compiled into the exe, copied from the dependency sources (third_party/) and the
# MSYS2 packages they were linked from.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD="${1:-$ROOT/build}"
DIST="$ROOT/dist/WimAnp"
TP="$ROOT/third_party"
MSYS_LIC="/c/msys64/ucrt64/share/licenses"
export PATH="/c/msys64/ucrt64/bin:$PATH"

[ -f "$BUILD/wimanp.exe" ] || { echo "no $BUILD/wimanp.exe; build first" >&2; exit 1; }

# libvorbis is linked from MSYS2's static archive, but its package ships no licence
# file, so take COPYING from the matching upstream release.
VORBIS_VERSION=1.3.7
VORBIS_SRC="$TP/libvorbis/libvorbis-${VORBIS_VERSION}"
if [ ! -f "$VORBIS_SRC/COPYING" ]; then
  mkdir -p "$TP/libvorbis"
  if [ ! -f "$TP/libvorbis/libvorbis-${VORBIS_VERSION}.tar.xz" ]; then
    curl -fL --retry 3 -o "$TP/libvorbis/libvorbis-${VORBIS_VERSION}.tar.xz.part" \
      "https://downloads.xiph.org/releases/vorbis/libvorbis-${VORBIS_VERSION}.tar.xz"
    mv "$TP/libvorbis/libvorbis-${VORBIS_VERSION}.tar.xz.part" "$TP/libvorbis/libvorbis-${VORBIS_VERSION}.tar.xz"
  fi
  tar -xJf "$TP/libvorbis/libvorbis-${VORBIS_VERSION}.tar.xz" -C "$TP/libvorbis" "libvorbis-${VORBIS_VERSION}/COPYING"
fi

rm -rf "$DIST"
mkdir -p "$DIST/licenses"

cp "$BUILD/wimanp.exe" "$DIST/"
strip "$DIST/wimanp.exe"
for dll in "$BUILD"/*.dll; do [ -e "$dll" ] && cp "$dll" "$DIST/"; done
cp "$ROOT/assets/fonts/NotoSans-Regular.ttf" "$ROOT/assets/fonts/OFL.txt" \
   "$ROOT/assets/icons/wimanp.png" "$ROOT/assets/icons/wimanp.ico" \
   "$ROOT/assets/icons/logo_text.png" "$ROOT/README.md" "$DIST/"
printf '%s\r\n' "Delete this file to make WimAnp store its settings in %APPDATA%\\WimAnp instead of the config folder beside the executable." \
  > "$DIST/portable.txt"

L="$DIST/licenses"
lic() { cp "$1" "$L/$2"; }
lic "$ROOT/LICENSE"                                      WimAnp-GPL-3.0.txt
lic "$TP/ffmpeg/ffmpeg-9.1/LICENSE.md"                   FFmpeg-LICENSE.md
lic "$TP/ffmpeg/ffmpeg-9.1/COPYING.LGPLv2.1"             FFmpeg-COPYING.LGPLv2.1.txt
lic "$TP/sdl3/SDL3-3.4.20/LICENSE.txt"                   SDL3-LICENSE.txt
lic "$MSYS_LIC/SDL3_ttf/LICENSE.txt"                     SDL3_ttf-LICENSE.txt
lic "$TP/freetype/freetype-2.15.0/LICENSE.TXT"           FreeType-LICENSE.txt
lic "$TP/freetype/freetype-2.15.0/docs/FTL.TXT"          FreeType-FTL.txt
lic "$TP/freetype/freetype-2.15.0/docs/GPLv2.TXT"        FreeType-GPLv2.txt
lic "$TP/harfbuzz/harfbuzz-15.2.0/COPYING"               HarfBuzz-COPYING.txt
lic "$MSYS_LIC/graphite2/LICENSE"                        Graphite2-LICENSE.txt
lic "$MSYS_LIC/graphite2/COPYING"                        Graphite2-COPYING.txt
lic "$MSYS_LIC/libpng/LICENSE"                           libpng-LICENSE.txt
lic "$TP/openmpt/libopenmpt-0.8.10+release.autotools/LICENSE" libopenmpt-LICENSE.txt
lic "$MSYS_LIC/mpg123/COPYING"                           mpg123-COPYING.txt
lic "$VORBIS_SRC/COPYING"                                libvorbis-COPYING.txt
lic "$MSYS_LIC/libogg/COPYING"                           libogg-COPYING.txt
lic "$MSYS_LIC/zlib/LICENSE"                             zlib-LICENSE.txt
lic "$ROOT/third_party/miniaudio/LICENSE"                miniaudio-LICENSE.txt
lic "$ROOT/assets/fonts/OFL.txt"                         NotoSans-OFL.txt
lic "$MSYS_LIC/gcc/COPYING.RUNTIME"                      GCC-RUNTIME-LIBRARY-EXCEPTION.txt
lic "$MSYS_LIC/gcc/COPYING3"                             GCC-COPYING3.txt
lic "$MSYS_LIC/crt/COPYING.MinGW-w64-runtime.txt"        mingw-w64-runtime-COPYING.txt
lic "$MSYS_LIC/winpthreads/COPYING"                      winpthreads-COPYING.txt
cp "$ROOT/THIRD-PARTY.txt" "$L/THIRD-PARTY.txt"

echo "Staged $DIST:"
(cd "$DIST" && find . -type f | sort)
du -sh "$DIST"
