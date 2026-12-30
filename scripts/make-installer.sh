#!/usr/bin/env bash
# Builds the Windows installer and the portable zip from the staged release.
#
#   cmake --build build
#   bash scripts/make-release.sh      # stages dist/WimAnp (the portable folder)
#   bash scripts/make-installer.sh
#
# Results, named after the version in src/core/version.h:
#   dist/WimAnp-<version>-portable.zip   the dist/WimAnp folder, zipped
#   dist/WimAnp-<version>-setup.exe      per-user installer (installer/wimanp.nsi)
#
# Requires NSIS: pacman -S mingw-w64-ucrt-x86_64-nsis
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
DIST="$ROOT/dist"
SRC="$DIST/WimAnp"
MAKENSIS="${MAKENSIS:-/c/msys64/ucrt64/bin/makensis.exe}"

[ -f "$SRC/wimanp.exe" ] || { echo "no $SRC/wimanp.exe; run scripts/make-release.sh first" >&2; exit 1; }
[ -x "$MAKENSIS" ] || { echo "makensis not found at $MAKENSIS" >&2; exit 1; }

MAJOR="$(sed -n 's/^#define WIMANP_VERSION_MAJOR \([0-9]*\).*/\1/p' "$ROOT/src/core/version.h")"
MINOR="$(sed -n 's/^#define WIMANP_VERSION_MINOR \([0-9]*\).*/\1/p' "$ROOT/src/core/version.h")"
VERSION="$MAJOR.$MINOR"

ZIP="$DIST/WimAnp-$VERSION-portable.zip"
SETUP="$DIST/WimAnp-$VERSION-setup.exe"
rm -f "$ZIP" "$SETUP"

# Portable zip: the staged folder as it is (with portable.txt, without any config folder).
powershell.exe -NoProfile -Command \
  "Compress-Archive -Path '$(cygpath -w "$SRC")' -DestinationPath '$(cygpath -w "$ZIP")' -CompressionLevel Optimal"

# Installer. MSYS2_ARG_CONV_EXCL keeps Git Bash / MSYS from rewriting the /D switches as paths.
MSYS2_ARG_CONV_EXCL='*' "$MAKENSIS" -V2 \
  "-DVERSION=$VERSION" "-DSRC=$(cygpath -w "$SRC")" "-DOUT=$(cygpath -w "$SETUP")" "-DROOT=$(cygpath -w "$ROOT")" \
  "$(cygpath -w "$ROOT/installer/wimanp.nsi")"

ls -l "$ZIP" "$SETUP"
