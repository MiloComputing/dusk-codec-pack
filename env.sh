# Source this before building: sets paths and flags for the Windows 9x toolchain.
export DUSK=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
export PREFIX=$DUSK/thirdparty/32
export PATH=$DUSK/toolchain:$PATH
export DUSK_CFLAGS="-O2 -march=pentium3 -mtune=pentium3 -mfpmath=sse -mstackrealign"
export PKG_CONFIG_LIBDIR=$PREFIX/lib/pkgconfig
