#!/usr/bin/env bash
# Builds every dependency that WimAnp compiles from source, in order. CMake runs the
# individual scripts automatically when their output is missing; this is for doing
# it up front (or again after deleting third_party/<name>/install).
#   bash scripts/build-deps.sh
set -euo pipefail
DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
bash "$DIR/build-ffmpeg.sh"
bash "$DIR/build-sdl3.sh"
bash "$DIR/build-openmpt.sh"
bash "$DIR/build-harfbuzz.sh"
bash "$DIR/build-freetype.sh"   # after HarfBuzz: FreeType's auto-hinter links against it
