# Dusk Tweak: make -C tweak
DUSK := $(abspath ..)
OUT := $(DUSK)/build
$(OUT)/DUSKTWK.EXE: dusktwk.c resource.h dusktwk.rc dusktwk.ico
	i686-w64-mingw32-windres -I. dusktwk.rc -o $(OUT)/dusktwk.res.o
	$(DUSK)/toolchain/dusk-gcc -O2 -march=pentium -mwindows -Wall -Wno-unused-parameter dusktwk.c \
	  $(OUT)/dusktwk.res.o -o $@ -lcomctl32 -lversion -lshell32 -ladvapi32
	i686-w64-mingw32-strip $@
