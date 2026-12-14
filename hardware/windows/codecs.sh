#!/usr/bin/env bash
# Run on Ubuntu with gcc-mingw-w64-x86-64, make, nasm and curl.
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build/codecs
cd build
archive=ffmpeg-8.1.4.tar.xz
curl --retry 3 --fail --location "https://ffmpeg.org/releases/$archive" -o "codecs/$archive"
echo "8155bdaf6640bfcec206d543a152832d1737a225eb64edf7d9e4f912f0f04bac  codecs/$archive" | sha256sum -c -
tar xf "codecs/$archive"
cd ffmpeg-8.1.4
./configure --target-os=mingw32 --arch=x86_64 --cross-prefix=x86_64-w64-mingw32- \
  --disable-autodetect --disable-doc --disable-debug --disable-network --disable-ffplay \
  --disable-everything --enable-ffmpeg --enable-ffprobe --enable-protocol=file,pipe \
  --enable-demuxer=gif,mov --enable-muxer=rawvideo --enable-encoder=rawvideo \
  --enable-parser=gif,h264,hevc,mpeg4video,vp9,av1 \
  --enable-decoder=gif,h264,hevc,mpeg4,mjpeg,prores,vp9,rawvideo,png \
  --enable-filter=scale,pad,crop,setsar,fps,format,trim,transpose,hflip,vflip,rotate \
  --extra-ldflags=-static
make -j"$(nproc)" ffmpeg.exe ffprobe.exe
cp ffmpeg.exe ffprobe.exe COPYING.LGPLv2.1 ../codecs/
cp ../../windows/codecs.sh ../codecs/
