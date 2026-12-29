# Dusk Player: make -C player
DUSK := $(abspath ..)
OUT := $(DUSK)/build
LAV := $(DUSK)/lavfilters
FLAGS := -O2 -march=pentium3 -mtune=pentium3 -mfpmath=sse -mstackrealign -include $(DUSK)/include-w9x/dusk_prelude.h \
  -DUNICODE -D_UNICODE -DSTRSAFE_NO_DEPRECATE -D_WIN32_WINNT=0x0601 -DWINVER=0x0601 -DDUSK_W9X \
  -I$(DUSK)/include-w9x -I$(LAV)/common/baseclasses -idirafter $(DUSK)/include-w9x/case \
  -std=gnu++17 -fpermissive -Wno-write-strings -Wno-attributes -Wno-unknown-pragmas -Wno-deprecated-declarations
$(OUT)/DPLAYER.EXE: dplayer.cpp renderer.cpp renderer.h subs.cpp subs.h resource.h dplayer.rc dplayer.ico toolbar.bmp toolbar_dis.bmp logo96.bmp $(OUT)/filters/libbase.a
	i686-w64-mingw32-windres -I. dplayer.rc -o $(OUT)/dplayer.res.o
	$(DUSK)/toolchain/dusk-g++ $(FLAGS) -mwindows dplayer.cpp renderer.cpp subs.cpp $(OUT)/dplayer.res.o $(OUT)/filters/libbase.a \
	  -o $@ -static -static-libgcc -static-libstdc++ -lstrmiids -luuid -lole32 -loleaut32 -lolepro32 -lwinmm \
	  -lcomctl32 -lcomdlg32 -lshell32 -luser32 -lgdi32 -ladvapi32
	cp $@ $(OUT)/DPLAYER.dbg.exe
	i686-w64-mingw32-strip $@
