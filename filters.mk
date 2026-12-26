# Dusk Filters: MinGW build of LAV Filters for Windows 98/Me (i686, Pentium III).
# make -f filters.mk -j8
DUSK  := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
LAV   := $(DUSK)/lavfilters
OUT   := $(DUSK)/build/filters
CXX   := $(DUSK)/toolchain/dusk-g++
CC    := $(DUSK)/toolchain/dusk-gcc
WINDRES := i686-w64-mingw32-windres
AR    := i686-w64-mingw32-ar

ARCHFLAGS := -march=pentium3 -mtune=pentium3 -mfpmath=sse -mstackrealign
DEFS  := -DWIN32 -DNDEBUG -D_WINDOWS -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0601 -DWINVER=0x0601 \
         -DDUSK_W9X -DSTRSAFE_NO_DEPRECATE -D__STDC_CONSTANT_MACROS -D__STDC_LIMIT_MACROS
INCS  := -I$(DUSK)/include-w9x -I$(LAV)/include -I$(LAV)/common/includes -I$(LAV)/common/baseclasses \
         -I$(LAV)/ffmpeg -I$(LAV)/libbluray/src -I$(DUSK)/build/libbluray/src -I$(LAV)/common/DSUtilLite -I$(LAV)/demuxer/Demuxers -idirafter $(DUSK)/include-w9x/case
CXXFLAGS := -O2 -include $(DUSK)/include-w9x/dusk_prelude.h $(ARCHFLAGS) $(DEFS) $(INCS) -std=gnu++17 -fpermissive -fno-strict-aliasing \
         -Wno-write-strings -Wno-attributes -Wno-unknown-pragmas -Wno-multichar -Wno-narrowing \
         -Wno-deprecated-declarations -Wno-ignored-attributes -fno-asynchronous-unwind-tables
CFLAGS := -O2 $(ARCHFLAGS) $(DEFS) $(INCS) -std=gnu11
LDFLAGS := -shared -static -static-libgcc -static-libstdc++ -Wl,--enable-stdcall-fixup -Wl,--large-address-aware
SYSLIBS := -lstrmiids -luuid -lole32 -loleaut32 -lwinmm -luser32 -lgdi32 -ladvapi32 -lcomctl32 \
           -lshell32 -lversion -lshlwapi -lkernel32
FFLIBS := -L$(LAV)/ffmpeg/libavformat -L$(LAV)/ffmpeg/libavcodec -L$(LAV)/ffmpeg/libavutil \
          -L$(LAV)/ffmpeg/libswscale -L$(LAV)/ffmpeg/libswresample -L$(LAV)/ffmpeg/libavfilter

# per-file SIMD: only reached after a runtime CPU check
# (pixconv.cpp and convert_generic.cpp hold the plain C/swscale fallbacks).
# These objects go last on the link line, so that where a header's inline
# function is compiled in both kinds of file, the linker keeps the plain copy.
SSE2_SRCS := $(filter-out %/pixconv.cpp %/convert_generic.cpp,$(wildcard $(LAV)/decoder/LAVVideo/pixconv/*.cpp))

src = $(addprefix $(1)/,$(2))
obj = $(patsubst $(LAV)/%.cpp,$(OUT)/obj/%.o,$(1))

BASE_SRCS := $(call src,$(LAV)/common/baseclasses,amextra.cpp amfilter.cpp amvideo.cpp arithutil.cpp combase.cpp \
  cprop.cpp ctlutil.cpp ddmm.cpp dllentry.cpp dllsetup.cpp mtype.cpp outputq.cpp perflog.cpp pstream.cpp pullpin.cpp \
  refclock.cpp renbase.cpp schedule.cpp seekpt.cpp source.cpp strmctl.cpp sysclock.cpp transfrm.cpp transip.cpp \
  videoctl.cpp vtrans.cpp winctrl.cpp winutil.cpp wxdebug.cpp wxlist.cpp wxutil.cpp)
DSU_SRCS := $(call src,$(LAV)/common/DSUtilLite,BaseDSPropPage.cpp CueSheet.cpp DSMResourceBag.cpp \
  MediaSampleSideData.cpp PopupMenu.cpp BaseTrayIcon.cpp ByteParser.cpp DeCSS/CSSauth.cpp DeCSS/CSSscramble.cpp \
  DeCSS/DeCSSInputPin.cpp DShowUtil.cpp filterreg.cpp FontInstaller.cpp H264Nalu.cpp locale.cpp registry.cpp)
DMX_SRCS := $(call src,$(LAV)/demuxer/Demuxers,BaseDemuxer.cpp BDDemuxer.cpp ExtradataParser.cpp LAVFAudioHelper.cpp \
  LAVFDemuxer.cpp LAVFInputFormats.cpp LAVFVideoHelper.cpp LAVFStreamInfo.cpp LAVFUtils.cpp Packet.cpp StreamInfo.cpp)
SPL_SRCS := $(call src,$(LAV)/demuxer/LAVSplitter,dllmain.cpp InputPin.cpp LAVSplitterTrayIcon.cpp \
  PacketAllocator.cpp SettingsProp.cpp PacketQueue.cpp OutputPin.cpp LAVSplitter.cpp StreamParser.cpp)
AUD_SRCS := $(call src,$(LAV)/decoder/LAVAudio,Bitstream.cpp BitstreamMAT.cpp BitstreamParser.cpp dllmain.cpp \
  LAVAudio.cpp AudioSettingsProp.cpp Media.cpp parser/dts.cpp PostProcessor.cpp)
VID_SRCS := $(call src,$(LAV)/decoder/LAVVideo,CCOutputPin.cpp decoders/avcodec.cpp decoders/pixfmt.cpp decoders/dusk_nohwaccel.cpp \
  DecodeManager.cpp dllmain.cpp Filtering.cpp LAVPixFmtConverter.cpp LAVVideo.cpp Media.cpp \
  parsers/AnnexBConverter.cpp parsers/H264SequenceParser.cpp parsers/HEVCSequenceParser.cpp \
  parsers/MPEG2HeaderParser.cpp parsers/VC1HeaderParser.cpp $(notdir) \
  pixconv/convert_direct.cpp pixconv/convert_generic.cpp pixconv/interleave.cpp pixconv/pixconv.cpp \
  pixconv/rgb2rgb_unscaled.cpp pixconv/yuv2rgb.cpp pixconv/yuv2yuv_unscaled.cpp pixconv/yuv420_yuy2.cpp \
  pixconv/yuv444_ayuv.cpp subtitles/blend/blend_generic.cpp subtitles/LAVSubtitleConsumer.cpp \
  subtitles/LAVSubtitleFrame.cpp subtitles/LAVSubtitleProvider.cpp subtitles/LAVVideoSubtitleInputPin.cpp \
  subtitles/SubRenderOptionsImpl.cpp VideoInputPin.cpp VideoOutputPin.cpp VideoSettingsProp.cpp)

all: $(OUT)/LAVSplitter.ax $(OUT)/LAVAudio.ax $(OUT)/LAVVideo.ax

$(OUT)/libbase.a: $(call obj,$(BASE_SRCS))
	$(AR) rcs $@ $^
$(OUT)/libdsu.a: $(call obj,$(DSU_SRCS))
	$(AR) rcs $@ $^
$(OUT)/libdmx.a: $(call obj,$(DMX_SRCS))
	$(AR) rcs $@ $^

# Dusk's own icons in place of LAV's (tools/make_icons.py)
ICONMAP := s|../../resources/white.ico|$(DUSK)/res/dusk-splitter.ico|; \
  s|../../resources/red.ico|$(DUSK)/res/dusk-video.ico|; s|../../resources/blue.ico|$(DUSK)/res/dusk-audio.ico|
# .rc files use Windows paths: copy with forward slashes (keeping \n, \t
# and other string escapes), then compile.
$(OUT)/obj/%.res.o: $(LAV)/%.rc
	@mkdir -p $(dir $@)
	perl -pe 's|\\\\|/|g; s|\\(?![ntra"0-9])|/|g; $(ICONMAP)' $< > $(OUT)/obj/$*.fixed.rc
	for f in $(dir $<)*.rc2; do [ -f "$$f" ] && perl -pe 's|\\\\|/|g; s|\\(?![ntra"0-9])|/|g' "$$f" > $(dir $@)$$(basename "$$f"); done; true
	$(WINDRES) -DDUSK_W9X -I$(dir $@) -I$(dir $<) -I$(LAV)/include -I$(LAV)/common/includes -I$(DUSK)/include-w9x \
	  -I$(DUSK)/include-w9x/case -c 65001 $(OUT)/obj/$*.fixed.rc -o $@

$(OUT)/LAVSplitter.ax: $(call obj,$(SPL_SRCS)) $(OUT)/obj/demuxer/LAVSplitter/LAVSplitter.res.o $(OUT)/libdmx.a $(OUT)/libdsu.a $(OUT)/libbase.a
	$(CXX) $(LDFLAGS) -o $@ $^ $(LAV)/demuxer/LAVSplitter/LAVSplitter.def $(FFLIBS) -lavformat-lav -lavcodec-lav -lavutil-lav -L$(DUSK)/thirdparty/32/lib -lbluray $(SYSLIBS)
$(OUT)/LAVAudio.ax: $(call obj,$(AUD_SRCS)) $(OUT)/obj/decoder/LAVAudio/LAVAudio.res.o $(OUT)/libdsu.a $(OUT)/libbase.a
	$(CXX) $(LDFLAGS) -o $@ $^ $(LAV)/decoder/LAVAudio/LAVAudio.def $(FFLIBS) -lavformat-lav -lavcodec-lav -lavutil-lav -lswresample-lav -lavfilter-lav $(SYSLIBS)
VID_PLAIN := $(filter-out $(SSE2_SRCS),$(VID_SRCS))
$(OUT)/LAVVideo.ax: $(call obj,$(VID_PLAIN)) $(call obj,$(SSE2_SRCS)) $(OUT)/obj/decoder/LAVVideo/LAVVideo.res.o $(OUT)/libdsu.a $(OUT)/libbase.a
	$(CXX) $(LDFLAGS) -o $@ $^ $(LAV)/decoder/LAVVideo/LAVVideo.def $(FFLIBS) -lavformat-lav -lavcodec-lav -lavutil-lav -lswscale-lav -lavfilter-lav $(SYSLIBS)

$(call obj,$(SSE2_SRCS)): XFLAGS := -msse2

$(OUT)/obj/%.o: $(LAV)/%.cpp $(wildcard $(DUSK)/include-w9x/*.h)
	@mkdir -p $(dir $@)
	$(CXX) -I$(dir $<) -I$(LAV)/$(firstword $(subst /, ,$*))/$(word 2,$(subst /, ,$*)) $(CXXFLAGS) $(XFLAGS) -MMD -MP -c $< -o $@

.PHONY: all

# header dependencies (a changed class layout must rebuild every user)
-include $(shell find $(OUT)/obj -name '*.d' 2>/dev/null)
