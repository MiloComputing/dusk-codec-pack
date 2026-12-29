# Dusk Info: make -C info
DUSK := $(abspath ..)
OUT := $(DUSK)/build
PREFIX := $(DUSK)/thirdparty/32
$(OUT)/DUSKINFO.EXE: $(OUT)/dusk_version.h duskinfo.cpp resource.h duskinfo.rc duskinfo.ico
	i686-w64-mingw32-windres -I. -I$(OUT) duskinfo.rc -o $(OUT)/duskinfo.res.o
	$(DUSK)/toolchain/dusk-g++ -O2 -march=pentium3 -mfpmath=sse -mstackrealign -mwindows -DUNICODE_MI -D_UNICODE \
	  -DUNICODE -I$(OUT) -I$(PREFIX)/include duskinfo.cpp $(OUT)/duskinfo.res.o -o $@ \
	  -static -static-libgcc -static-libstdc++ -Wl,--gc-sections -L$(PREFIX)/lib -lmediainfo -lzen -lz \
	  -lcomdlg32 -lcomctl32 -lshell32 -luser32 -lgdi32 -lws2_32
	cp $@ $(OUT)/DUSKINFO.dbg.exe; i686-w64-mingw32-strip $@

.PHONY: FORCE
$(OUT)/dusk_version.h: FORCE
	$(DUSK)/tools/version_h.sh $(DUSK)/VERSION $@
