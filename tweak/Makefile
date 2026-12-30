# Dusk Tweak: make -C tweak
DUSK := $(abspath ..)
OUT := $(DUSK)/build
$(OUT)/DUSKTWK.EXE: $(OUT)/dusk_version.h dusktwk.c resource.h dusktwk.rc dusktwk.ico ../common/assoc.c ../common/assoc.h
	i686-w64-mingw32-windres -I. -I$(OUT) -I../common dusktwk.rc -o $(OUT)/dusktwk.res.o
	$(DUSK)/toolchain/dusk-gcc -O2 -march=pentium -mwindows -Wall -Wno-unused-parameter -I$(OUT) -I../common dusktwk.c ../common/assoc.c \
	  $(OUT)/dusktwk.res.o -o $@ -lcomctl32 -lversion -lshell32 -ladvapi32
	i686-w64-mingw32-strip $@

.PHONY: FORCE
$(OUT)/dusk_version.h: FORCE
	$(DUSK)/tools/version_h.sh $(DUSK)/VERSION $@
