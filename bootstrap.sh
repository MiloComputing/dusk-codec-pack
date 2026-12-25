#!/bin/bash
# Fetch the pinned sources, apply the Windows 9x patches and build everything.
#   ./bootstrap.sh            fetch, patch, build
#   ./bootstrap.sh build      build only (sources already fetched)
# Needs (Ubuntu 24.04): gcc-mingw-w64-i686-posix g++-mingw-w64-i686-posix
#   mingw-w64-i686-dev nasm meson ninja-build pkg-config nsis python3-pefile zip
set -e
cd "$(dirname "$0")"
. ./env.sh

LAV_COMMIT=fb89b32fd5f05e2bf3ac658449200d5e1af5f2a9      # LAV Filters 0.83-21
FFMPEG_COMMIT=3120b15a05d3753d8bd7dc161eaaf646fe282b77   # LAV's FFmpeg (9.1-git, 2026-12-10)
LIBBLURAY_COMMIT=f1312826d3de9e8804212734243f8692d6bc0b72
DAV1D_TAG=1.5.5
ZLIB_TAG=v1.3.1

fetch() {
  mkdir -p thirdparty/src
  if [ ! -d lavfilters ]; then
    git clone --filter=blob:none https://github.com/Nevcairiel/LAVFilters lavfilters
    git -C lavfilters checkout -q $LAV_COMMIT
    git -C lavfilters -c submodule.qsdecoder.update=none submodule update --init --filter=blob:none ffmpeg libbluray
    git -C lavfilters/ffmpeg checkout -q $FFMPEG_COMMIT
    git -C lavfilters/libbluray checkout -q $LIBBLURAY_COMMIT
    git -C lavfilters/libbluray submodule update --init --filter=blob:none contrib/libudfread
    git -C lavfilters apply ../patches/lavfilters-w9x.patch
    git -C lavfilters/ffmpeg apply ../../patches/ffmpeg-w9x.patch
    n=$(git -C lavfilters describe --long --abbrev=5 HEAD | awk -F- '{print $2}')
    echo "#define LAV_VERSION_BUILD ${n:-0}" > lavfilters/common/includes/version_rev.h
  fi
  [ -d thirdparty/src/zlib ] || git clone -q --depth 1 --branch $ZLIB_TAG https://github.com/madler/zlib thirdparty/src/zlib
  if [ ! -d thirdparty/src/dav1d ]; then
    git clone -q --depth 1 --branch $DAV1D_TAG https://github.com/videolan/dav1d thirdparty/src/dav1d
    git -C thirdparty/src/dav1d apply ../../../patches/dav1d-w9x.patch
  fi
}

build() {
  bash compat/build.sh
  python3 tools/fixcase.py include-w9x/case lavfilters lavfilters/include lavfilters/common/includes \
    lavfilters/common/baseclasses lavfilters/common/DSUtilLite lavfilters/demuxer/Demuxers lavfilters/ffmpeg \
    /usr/share/mingw-w64/include
  python3 tools/genuuids.py lavfilters include-w9x/dusk_uuids.h
  cat > thirdparty/cross-i686.meson <<EOT
[binaries]
c = '$DUSK/toolchain/dusk-gcc'
cpp = '$DUSK/toolchain/dusk-g++'
ar = 'i686-w64-mingw32-ar'
strip = 'i686-w64-mingw32-strip'
windres = 'i686-w64-mingw32-windres'
nasm = 'nasm'
pkg-config = 'pkg-config'
[built-in options]
c_args = ['-DDUSK_W9X', '-march=pentium3', '-mtune=pentium3', '-mfpmath=sse', '-mstackrealign']
cpp_args = ['-march=pentium3', '-mtune=pentium3', '-mfpmath=sse', '-mstackrealign']
[host_machine]
system = 'windows'
cpu_family = 'x86'
cpu = 'i686'
endian = 'little'
EOT
  mkdir -p $PREFIX/lib/pkgconfig $PREFIX/include
  # zlib
  make -C thirdparty/src/zlib -f win32/Makefile.gcc CC=dusk-gcc AR=i686-w64-mingw32-ar \
    RC=i686-w64-mingw32-windres CFLAGS="$DUSK_CFLAGS" libz.a -j$(nproc)
  cp thirdparty/src/zlib/libz.a $PREFIX/lib/
  cp thirdparty/src/zlib/zlib.h thirdparty/src/zlib/zconf.h $PREFIX/include/
  printf 'prefix=%s\nlibdir=${prefix}/lib\nincludedir=${prefix}/include\nName: zlib\nDescription: zlib\nVersion: 1.3.1\nLibs: -L${libdir} -lz\nCflags: -I${includedir}\n' \
    $PREFIX > $PREFIX/lib/pkgconfig/zlib.pc
  # dav1d (AV1)
  rm -rf build/dav1d
  meson setup build/dav1d thirdparty/src/dav1d --cross-file thirdparty/cross-i686.meson --prefix=$PREFIX \
    --default-library=static --buildtype=release -Denable_tools=false -Denable_tests=false
  ninja -C build/dav1d install
  # libbluray (Blu-ray folders), no BD-J
  rm -rf build/libbluray
  meson setup build/libbluray lavfilters/libbluray --cross-file thirdparty/cross-i686.meson --prefix=$PREFIX \
    --default-library=static --buildtype=release -Dbdj_jar=disabled -Dfreetype=disabled -Dfontconfig=disabled \
    -Dlibxml2=disabled -Denable_tools=false -Denable_examples=false
  ninja -C build/libbluray install
  # FFmpeg, then the filters
  ./build_ffmpeg_w9x.sh
  make -f filters.mk -j$(nproc) all
  make -C tweak
  python3 compat/me_imports.py lavfilters/ffmpeg/libavutil lavfilters/ffmpeg/libavcodec \
    lavfilters/ffmpeg/libavformat build/filters
  echo "built: $(ls build/filters/*.ax)"
}

[ "$1" = build ] || fetch
build
