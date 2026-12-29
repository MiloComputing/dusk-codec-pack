#!/bin/bash
# Configure and build LAV's FFmpeg for Windows 98/Me (i686, Pentium III, no KernelEx).
set -e
. "$(dirname "$0")/env.sh"
cd $DUSK/lavfilters/ffmpeg
# From the offline source tarball (no FFmpeg history): keep the version string git would give
[ -f .dusk_revision ] && export revision=$(cat .dusk_revision)
OPTIONS="
  --enable-cross-compile --target-os=mingw32 --arch=x86 --cpu=pentium3
  --cross-prefix=i686-w64-mingw32- --cc=dusk-gcc --cxx=dusk-g++ --pkg-config=pkg-config
  --enable-shared --disable-static --enable-gpl --enable-version3
  --disable-autodetect --enable-w32threads
  --disable-demuxer=matroska
  --disable-filters --enable-filter=scale,yadif,w3fdif,bwdif
  --disable-protocol=async,cache,concat,httpproxy,icecast,md5,subfile
  --disable-muxers --enable-muxer=spdif
  --disable-bsfs --enable-bsf=extract_extradata,dovi_split
  --disable-avdevice --disable-encoders --disable-devices --disable-programs
  --disable-debug --disable-doc
  --enable-zlib --enable-libdav1d
  --build-suffix=-lav"
./configure $OPTIONS \
  --extra-cflags="-I$PREFIX/include -DDUSK_W9X -mfpmath=sse -mstackrealign -fno-tree-vectorize" \
  --extra-ldflags="-L$PREFIX/lib -static-libgcc -static" \
  --pkg-config-flags=--static "$@"
make -j$(nproc)
