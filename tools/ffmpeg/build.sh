#!/bin/sh
# The small ffmpeg uDream bundles (~4 MB, not 217): PNG frames in, x264 in AVI out, and decode to null for the
# frame check. Nothing else is built in. GPL-2.0 or later (x264).
#
# Run in MSYS2's MINGW64 shell:  C:\msys64\usr\bin\env MSYSTEM=MINGW64 /usr/bin/bash -l tools/ffmpeg/build.sh
# Needs: pacman -S mingw-w64-x86_64-gcc mingw-w64-x86_64-nasm mingw-w64-x86_64-zlib make git
# Out: tools/ffmpeg/out/ffmpeg.exe and out/VERSIONS.txt (the sources it was built from).
set -eu
FFMPEG=8.1.1
HERE=$(cd "$(dirname "$0")" && pwd)
# x264's and FFmpeg's makefiles break on spaces in paths: build outside the project (UDREAM_FFMPEG_WORK).
WORK=${UDREAM_FFMPEG_WORK:-/tmp/udream-ffmpeg}
SRC=$WORK/src PREFIX=$WORK/prefix OUT=$HERE/out
mkdir -p "$SRC" "$PREFIX" "$OUT"
JOBS=$(nproc)

cd "$SRC"
[ -d x264 ] || git clone --depth 1 -b stable https://code.videolan.org/videolan/x264.git
[ -f "ffmpeg-$FFMPEG.tar.xz" ] || curl -fLO "https://ffmpeg.org/releases/ffmpeg-$FFMPEG.tar.xz"
[ -d "ffmpeg-$FFMPEG" ] || tar xf "ffmpeg-$FFMPEG.tar.xz"

cd "$SRC/x264"
./configure --prefix="$PREFIX" --enable-static --disable-cli --enable-strip --bit-depth=8 --chroma-format=420 \
    --disable-opencl --disable-avs --disable-swscale --disable-lavf --disable-ffms --disable-gpac --disable-lsmash
make -j"$JOBS"
make install

cd "$SRC/ffmpeg-$FFMPEG"
PKG_CONFIG_PATH="$PREFIX/lib/pkgconfig" ./configure --prefix="$PREFIX" --pkg-config-flags=--static \
    --enable-gpl --enable-libx264 --enable-zlib --disable-autodetect --disable-everything \
    --disable-shared --enable-static --disable-doc --disable-debug --disable-network --disable-ffplay --disable-ffprobe \
    --enable-protocol=file,pipe --enable-demuxer=image2,avi --enable-decoder=png,h264 --enable-parser=png,h264 \
    --enable-encoder=libx264,wrapped_avframe --enable-muxer=avi,null --enable-filter=format,scale,null \
    --extra-cflags="-I$PREFIX/include" --extra-ldflags="-L$PREFIX/lib -static"
make -j"$JOBS" ffmpeg.exe
strip -o "$OUT/ffmpeg.exe" ffmpeg.exe

{
    echo "ffmpeg.exe for uDream, built by tools/ffmpeg/build.sh"
    echo "FFmpeg $FFMPEG: https://ffmpeg.org/releases/ffmpeg-$FFMPEG.tar.xz"
    echo "x264 $(cd "$SRC/x264" && ./version.sh | sed -n 's/.*X264_POINTVER "\(.*\)"/\1/p') (stable, commit $(git -C "$SRC/x264" rev-parse HEAD)): https://code.videolan.org/videolan/x264"
    echo "gcc: $(gcc -dumpfullversion) (MSYS2 mingw-w64)"
} > "$OUT/VERSIONS.txt"
cat "$OUT/VERSIONS.txt"
ls -l "$OUT/ffmpeg.exe"
