#!/usr/bin/env bash
# Builds the trimmed, static SDL3 that WimAnp links.
#
# Run from Git Bash or an MSYS2 shell (any folder):
#   bash scripts/build-sdl3.sh
#
# Result: third_party/sdl3/install (static libSDL3.a + CMake/pkg-config files).
# Source and build trees live under third_party/sdl3/, which is ignored by git.
#
# WimAnp uses SDL only for the window, events, the 2D renderer, clipboard, file
# dialogs, PNG loading and opening URLs (audio goes through miniaudio), so the
# audio, joystick, haptic, HIDAPI, sensor, camera, power, tray and GPU subsystems
# are left out, as are the OpenGL/GLES/Vulkan/D3D12 back ends. The renderer that
# SDL picks first on Windows (Direct3D 11) is kept, with Direct3D 9 and the
# software renderer as fallbacks. SDL's built-in UTF-8/16/32 converter replaces
# GNU libiconv (about 1 MB).
set -euo pipefail

SDL_VERSION=3.4.20
SDL_URL="https://github.com/libsdl-org/SDL/releases/download/release-${SDL_VERSION}/SDL3-${SDL_VERSION}.tar.gz"

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BASE="$ROOT/third_party/sdl3"
SRC="$BASE/SDL3-${SDL_VERSION}"
BUILD="$BASE/build"
PREFIX="$BASE/install"

export PATH="/c/msys64/ucrt64/bin:$PATH"

mkdir -p "$BASE"
if [ ! -f "$SRC/CMakeLists.txt" ]; then
  if [ ! -f "$BASE/SDL3-${SDL_VERSION}.tar.gz" ]; then
    curl -fL --retry 3 -o "$BASE/SDL3-${SDL_VERSION}.tar.gz.part" "$SDL_URL"
    mv "$BASE/SDL3-${SDL_VERSION}.tar.gz.part" "$BASE/SDL3-${SDL_VERSION}.tar.gz"
  fi
  tar -xzf "$BASE/SDL3-${SDL_VERSION}.tar.gz" -C "$BASE"
fi

cmake -S "$SRC" -B "$BUILD" -G Ninja \
  -DCMAKE_BUILD_TYPE=MinSizeRel \
  -DCMAKE_INSTALL_PREFIX="$PREFIX" \
  -DCMAKE_C_FLAGS="-ffunction-sections -fdata-sections" \
  -DSDL_SHARED=OFF -DSDL_STATIC=ON \
  -DSDL_TEST_LIBRARY=OFF -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF -DSDL_INSTALL_DOCS=OFF \
  -DSDL_AUDIO=OFF -DSDL_GPU=OFF -DSDL_CAMERA=OFF -DSDL_JOYSTICK=OFF -DSDL_HAPTIC=OFF \
  -DSDL_HIDAPI=OFF -DSDL_SENSOR=OFF -DSDL_POWER=OFF -DSDL_TRAY=OFF \
  -DSDL_VIDEO=ON -DSDL_RENDER=ON -DSDL_DIALOG=ON \
  -DSDL_OPENGL=OFF -DSDL_OPENGLES=OFF -DSDL_VULKAN=OFF \
  -DSDL_RENDER_D3D=ON -DSDL_RENDER_D3D11=ON -DSDL_RENDER_D3D12=OFF \
  -DSDL_XINPUT=OFF -DSDL_OFFSCREEN=OFF \
  -DSDL_SYSTEM_ICONV=OFF -DSDL_LIBICONV=OFF
cmake --build "$BUILD"
cmake --install "$BUILD"
echo "SDL3 ${SDL_VERSION} installed to $PREFIX"
