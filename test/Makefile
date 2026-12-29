# Test tools for the Windows Me VM kit: make -C test  (after bootstrap.sh)
DUSK := $(abspath ..)
OUT := $(DUSK)/build/testtools
LAV := $(DUSK)/lavfilters
CPU := -O2 -march=pentium3 -mtune=pentium3 -mfpmath=sse -mstackrealign
DSFLAGS := $(CPU) -include $(DUSK)/include-w9x/dusk_prelude.h -DUNICODE -D_UNICODE -DSTRSAFE_NO_DEPRECATE \
  -D_WIN32_WINNT=0x0601 -DWINVER=0x0601 -DDUSK_W9X -I$(DUSK)/include-w9x -I$(LAV)/common/baseclasses \
  -idirafter $(DUSK)/include-w9x/case -std=gnu++17 -fpermissive -Wno-write-strings -Wno-attributes \
  -Wno-unknown-pragmas -Wno-deprecated-declarations
DSLIBS := -static -static-libgcc -static-libstdc++ -lstrmiids -luuid -lole32 -loleaut32 -lwinmm -luser32 -lgdi32 -ladvapi32
CC := $(DUSK)/toolchain/dusk-gcc
CXX := $(DUSK)/toolchain/dusk-g++

all: $(OUT)/DSTEST.EXE $(OUT)/GPROBE.EXE $(OUT)/FPROBE.EXE $(OUT)/MEMPRESS.EXE $(OUT)/WMPRUN.EXE

$(OUT)/DSTEST.EXE: dstest.cpp $(DUSK)/build/filters/libbase.a
	@mkdir -p $(OUT)
	$(DUSK)/toolchain/dusk-g++ $(DSFLAGS) dstest.cpp $(DUSK)/build/filters/libbase.a -o $@ $(DSLIBS)
	i686-w64-mingw32-strip $@
$(OUT)/GPROBE.EXE: gprobe.cpp
	@mkdir -p $(OUT)
	$(CXX) $(CPU) gprobe.cpp -o $@ -static -static-libgcc -static-libstdc++ -lstrmiids -luuid -lole32 -loleaut32
	i686-w64-mingw32-strip $@
$(OUT)/FPROBE.EXE: fprobe.c
	@mkdir -p $(OUT)
	$(CC) $(CPU) fprobe.c -o $@ -static
	i686-w64-mingw32-strip $@
$(OUT)/MEMPRESS.EXE: mempress.c
	@mkdir -p $(OUT)
	$(CC) $(CPU) mempress.c -o $@ -static
	i686-w64-mingw32-strip $@
$(OUT)/WMPRUN.EXE: wmprun.c
	@mkdir -p $(OUT)
	$(CC) $(CPU) wmprun.c -o $@ -static
	i686-w64-mingw32-strip $@
