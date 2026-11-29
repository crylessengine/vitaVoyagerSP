#!/bin/bash
# Build a minimal static FFmpeg for PS Vita with only what sp/bink_ff.c needs to play
# EF1's Bink (.bik) cutscenes: bink video + binkaudio decoders, bink demuxer, swscale.
#
# vitasdk's own FFmpeg package has no Bink support, and it is built with the toolchain's
# default short enums while this engine uses -fno-short-enums (enum-containing structs such
# as AVCodecContext must have the same layout on both sides), so we build our own.
#
# Output: build/ffmpeg/{include,lib}  (the Makefile links from there)
# Usage:  tools/build_ffmpeg_bink.sh            (needs $VITASDK, curl, make)
set -e
VER=7.1.1
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
WORK="${FFMPEG_WORK:-$HOME/.cache/vitasp-ffmpeg}"
OUT="$ROOT/build/ffmpeg"
export PATH="$VITASDK/bin:$PATH"

mkdir -p "$WORK" "$OUT"
cd "$WORK"
[ -f ffmpeg-$VER.tar.xz ] || curl -sSLO "https://ffmpeg.org/releases/ffmpeg-$VER.tar.xz"
[ -d ffmpeg-$VER ] || tar xf ffmpeg-$VER.tar.xz
cd ffmpeg-$VER

./configure \
  --prefix="$OUT" \
  --enable-cross-compile --cross-prefix=arm-vita-eabi- \
  --arch=arm --cpu=cortex-a9 --target-os=none \
  --extra-cflags="-mfpu=neon -mcpu=cortex-a9 -fno-short-enums -O2 -D__PSP2__" \
  --enable-static --disable-shared \
  --disable-programs --disable-doc --disable-network --disable-debug \
  --disable-everything --disable-autodetect --disable-runtime-cpudetect \
  --disable-pthreads --disable-os2threads --disable-w32threads \
  --enable-avcodec --enable-avformat --enable-swscale --enable-avutil \
  --disable-avdevice --disable-avfilter --disable-swresample --disable-postproc \
  --enable-decoder=bink,binkaudio_rdft,binkaudio_dct \
  --enable-demuxer=bink \
  --enable-protocol=file \
  --enable-neon

make -j"$(nproc)"
make install
echo "FFmpeg (bink-only) installed to $OUT"
