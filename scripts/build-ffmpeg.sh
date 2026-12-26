#!/usr/bin/env bash
# Builds the minimal, audio-only, static FFmpeg that WimAnp links.
#
# Run from Git Bash or an MSYS2 shell (any folder):
#   bash scripts/build-ffmpeg.sh
#
# Result: third_party/ffmpeg/install/{include,lib} (static .a files + pkg-config files).
# The source tarball, the source tree and the build tree all live under
# third_party/ffmpeg/, which is ignored by git. Delete that folder to start over.
#
# Requires MSYS2 UCRT64 with: gcc, make (msys), nasm, pkgconf, zlib, curl, tar, xz.
set -euo pipefail

# FFmpeg's configure needs MSYS2's own sed/make; Git Bash's tools break it.
# Re-run this script inside an MSYS2 UCRT64 login shell when started elsewhere.
if [ "${MSYSTEM:-}" != "UCRT64" ] || [ "$(command -v sed)" != "/usr/bin/sed" ] || [ ! -x /ucrt64/bin/gcc ]; then
  SELF="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/$(basename "${BASH_SOURCE[0]}")"
  exec env MSYSTEM=UCRT64 /c/msys64/usr/bin/bash -lc '"$0" "$@"' "$(cygpath -m "$SELF" 2>/dev/null || echo "$SELF")" "$@"
fi

FFMPEG_VERSION=9.1
FFMPEG_URL="https://ffmpeg.org/releases/ffmpeg-${FFMPEG_VERSION}.tar.xz"

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BASE="$ROOT/third_party/ffmpeg"
SRC="$BASE/ffmpeg-${FFMPEG_VERSION}"
BUILD="$BASE/build"
PREFIX="$(cygpath -m "$BASE/install")"   # C:/... form so the .pc files work for CMake too

mkdir -p "$BASE"
if [ ! -f "$SRC/configure" ]; then
  if [ ! -f "$BASE/ffmpeg-${FFMPEG_VERSION}.tar.xz" ]; then
    curl -fL --retry 3 -o "$BASE/ffmpeg-${FFMPEG_VERSION}.tar.xz.part" "$FFMPEG_URL"
    mv "$BASE/ffmpeg-${FFMPEG_VERSION}.tar.xz.part" "$BASE/ffmpeg-${FFMPEG_VERSION}.tar.xz"
  fi
  tar -xJf "$BASE/ffmpeg-${FFMPEG_VERSION}.tar.xz" -C "$BASE"
fi

# Two small source changes (both idempotent):
#
# 1. libavutil's FFT/MDCT registry lists the double and int32 transforms
#    unconditionally, which drags ~0.9 MB of codelets into every build. None of the
#    decoders enabled below uses them (only the fixed-point AAC/AC-3 decoders and some
#    encoders do), so drop them from the registry; the linker then discards them.
sed -i -e '/^    ff_tx_codelet_list_double_c,$/d' -e '/^    ff_tx_codelet_list_int32_c,$/d' "$SRC/libavutil/tx.c"
if grep -q 'ff_tx_codelet_list_\(double\|int32\)_c,' "$SRC/libavutil/tx.c"; then
  echo "tx.c patch failed" >&2; exit 1
fi
# 2. Schannel certificate checks: FFmpeg asks Windows for a hard-fail revocation check,
#    so HTTPS fails outright (CRYPT_E_REVOCATION_OFFLINE) whenever the CA's CRL/OCSP
#    server cannot be reached (firewalls, captive networks). Keep full chain and host
#    name verification and the revocation check, but soft-fail when the revocation
#    server is unreachable, like browsers and curl's --ssl-revoke-best-effort.
#    (The previous GnuTLS-based build did no revocation checking at all.)
sed -i 's/^\( *\)SCH_CRED_REVOCATION_CHECK_CHAIN;$/\1SCH_CRED_REVOCATION_CHECK_CHAIN |\n\1SCH_CRED_IGNORE_NO_REVOCATION_CHECK |\n\1SCH_CRED_IGNORE_REVOCATION_OFFLINE;/' \
  "$SRC/libavformat/tls_schannel.c"
if ! grep -A2 'SCH_CRED_REVOCATION_CHECK_CHAIN |' "$SRC/libavformat/tls_schannel.c" | grep -q 'SCH_CRED_IGNORE_REVOCATION_OFFLINE;'; then
  echo "tls_schannel.c patch failed" >&2; exit 1
fi

DECODERS=(
  # MPEG audio
  mp1 mp1float mp2 mp2float mp3 mp3float mp3adu mp3adufloat mp3on4 mp3on4float
  # AAC (LC, HE-AAC v1/v2 via SBR/PS, LATM/LOAS)
  aac aac_latm
  # Lossless
  flac alac ape tta wavpack tak mlp truehd
  # Xiph
  vorbis opus speex
  # Windows Media Audio
  wmav1 wmav2 wmapro wmalossless wmavoice
  # Musepack
  mpc7 mpc8
  # Dolby / DTS
  ac3 eac3 dca
  # Speech / mobile
  amrnb amrwb gsm gsm_ms
  # RealAudio
  ra_144 ra_288 cook sipr atrac3 ralf
  # PCM and common ADPCM in WAV/AIFF/CAF/AU
  pcm_alaw pcm_mulaw pcm_s8 pcm_u8 pcm_s16le pcm_s16be pcm_u16le pcm_u16be
  pcm_s24le pcm_s24be pcm_u24le pcm_u24be pcm_s32le pcm_s32be pcm_u32le pcm_u32be
  pcm_s64le pcm_s64be pcm_f16le pcm_f24le pcm_f32le pcm_f32be pcm_f64le pcm_f64be
  pcm_s8_planar pcm_s16le_planar pcm_s16be_planar pcm_s24le_planar pcm_s32le_planar
  adpcm_ms adpcm_ima_wav adpcm_ima_qt adpcm_g722 adpcm_g726 adpcm_g726le adpcm_yamaha
)
DEMUXERS=(
  mp3 aac loas ac3 eac3 dts dtshd truehd flac ogg mov matroska asf xwma wav w64 aiff
  ape wv tta mpc mpc8 caf amr amrnb amrwb au rm tak gsm hls mpegts
)
PARSERS=(
  aac aac_latm ac3 dca flac mpegaudio opus vorbis mlp gsm amr tak cook sipr
)
# HLS playlists are handled by the hls demuxer (there is no separate hls protocol).
PROTOCOLS=( file http https tcp tls icecast crypto )

join() { local IFS=,; echo "$*"; }

CONFIGURE_ARGS=(
  --prefix="$PREFIX"
  --target-os=mingw32 --arch=x86_64
  --enable-static --disable-shared
  --disable-autodetect --disable-everything
  --disable-programs --disable-doc
  --disable-avdevice --disable-avfilter --disable-swscale
  --disable-debug --disable-iconv
  --enable-small --enable-lto
  --enable-swresample
  --enable-network --enable-schannel --enable-zlib
  --enable-decoder="$(join "${DECODERS[@]}")"
  --enable-demuxer="$(join "${DEMUXERS[@]}")"
  --enable-parser="$(join "${PARSERS[@]}")"
  --enable-protocol="$(join "${PROTOCOLS[@]}")"
  --extra-cflags="-Os -ffunction-sections -fdata-sections"
)

mkdir -p "$BUILD"
cd "$BUILD"
echo "configure ${CONFIGURE_ARGS[*]}" > "$BASE/configure-line.txt"
"$SRC/configure" "${CONFIGURE_ARGS[@]}"
make -j"$(nproc)"
make install
echo "FFmpeg ${FFMPEG_VERSION} installed to $PREFIX"
