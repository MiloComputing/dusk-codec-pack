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
ZENLIB_TAG=v0.4.42
MEDIAINFOLIB_TAG=v26.12

# Offline: DUSK_SOURCES=/path/dusk-sources.tar.xz ./bootstrap.sh uses the pinned,
# unpatched trees from that tarball (made with tools/make_sources.sh) instead of
# cloning. Use it where gitea.1f0.de (LAV's FFmpeg and libbluray) is unreachable.
fetch_tarball() {
  tar -xJf "$DUSK_SOURCES"
  # each tree becomes its own git repo at the pristine state, so
  # "git -C lavfilters diff --ignore-submodules" still regenerates the patches
  for d in lavfilters/ffmpeg lavfilters/libbluray thirdparty/src/dav1d lavfilters; do
    git -C $d init -q && git -C $d add -A >/dev/null 2>&1 &&
      git -C $d -c user.name=dusk -c user.email=dusk@localhost commit -qm pristine
  done
  git -C lavfilters apply ../patches/lavfilters-w9x.patch
  git -C lavfilters/ffmpeg apply ../../patches/ffmpeg-w9x.patch
  git -C thirdparty/src/dav1d apply ../../../patches/dav1d-w9x.patch
  echo "#define LAV_VERSION_BUILD $(cat lavfilters/.dusk_version_build)" > lavfilters/common/includes/version_rev.h
}

fetch() {
  mkdir -p thirdparty/src
  if [ -n "$DUSK_SOURCES" ] && [ ! -d lavfilters ]; then fetch_tarball; return; fi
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
  [ -d thirdparty/src/ZenLib ] || git clone -q --depth 1 --branch $ZENLIB_TAG https://github.com/MediaArea/ZenLib thirdparty/src/ZenLib
  [ -d thirdparty/src/MediaInfoLib ] || git clone -q --depth 1 --branch $MEDIAINFOLIB_TAG https://github.com/MediaArea/MediaInfoLib thirdparty/src/MediaInfoLib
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
  # ZenLib + MediaInfoLib for Dusk Info
  cat > thirdparty/mingw-i686.cmake <<EOT
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR i686)
set(CMAKE_C_COMPILER $DUSK/toolchain/dusk-gcc)
set(CMAKE_CXX_COMPILER $DUSK/toolchain/dusk-g++)
set(CMAKE_RC_COMPILER i686-w64-mingw32-windres)
set(CMAKE_FIND_ROOT_PATH /usr/i686-w64-mingw32 $PREFIX)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_C_FLAGS_INIT "-DDUSK_W9X -march=pentium3 -mtune=pentium3 -mfpmath=sse -mstackrealign")
set(CMAKE_CXX_FLAGS_INIT "-DDUSK_W9X -march=pentium3 -mtune=pentium3 -mfpmath=sse -mstackrealign")
EOT
  cmake -S thirdparty/src/ZenLib/Project/CMake -B build/zenlib -DCMAKE_TOOLCHAIN_FILE=$DUSK/thirdparty/mingw-i686.cmake \
    -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF -DCMAKE_INSTALL_PREFIX=$PREFIX -DENABLE_UNICODE=ON
  cmake --build build/zenlib -j$(nproc) && cmake --install build/zenlib
  # -Os and section GC: a smaller DUSKINFO.EXE loads much faster on 9x
  cmake -S thirdparty/src/MediaInfoLib/Project/CMake -B build/mediainfolib \
    -DCMAKE_TOOLCHAIN_FILE=$DUSK/thirdparty/mingw-i686.cmake -DCMAKE_BUILD_TYPE=MinSizeRel -DBUILD_SHARED_LIBS=OFF \
    -DCMAKE_CXX_FLAGS="-ffunction-sections -fdata-sections" \
    -DCMAKE_INSTALL_PREFIX=$PREFIX -DBUILD_ZLIB=OFF -DBUILD_ZENLIB=OFF -DENABLE_BROTLI=OFF -DBUILD_BROTLI=OFF \
    -DCMAKE_PREFIX_PATH=$PREFIX
  cmake --build build/mediainfolib -j$(nproc) && cmake --install build/mediainfolib
  make -C info
  make -C player
  python3 compat/me_imports.py lavfilters/ffmpeg/libavutil lavfilters/ffmpeg/libavcodec \
    lavfilters/ffmpeg/libavformat build/filters
  echo "built: $(ls build/filters/*.ax)"
}

[ "$1" = build ] || fetch
build
