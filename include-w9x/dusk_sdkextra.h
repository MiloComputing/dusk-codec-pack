/* Windows SDK DirectShow definitions missing from MinGW-w64's headers.
   Values from Wine's headers, MinGW's KS_/MF equivalents, or Microsoft's docs
   (noted where not). Included from dusk_prelude.h. */
#pragma once
#include <windows.h>
#include <mmreg.h>
#include <ks.h>
#include <ksmedia.h>
#include <dvdmedia.h>
#include <oaidl.h>
#include <intsafe.h>
#include <float.h>

/* GUIDs defined here are per-file constants: no INITGUID unit needed. */
#define DUSK_GUID(name, l, w1, w2, b1, b2, b3, b4, b5, b6, b7, b8) \
    static const GUID name = {l, w1, w2, {b1, b2, b3, b4, b5, b6, b7, b8}}

#ifndef DWORD_MAX
#define DWORD_MAX 0xffffffffUL
#endif

/* MPEG video info sizes (SDK dvdmedia.h / amvideo.h) */
#define SIZE_MPEG1VIDEOINFO(pv) (FIELD_OFFSET(MPEG1VIDEOINFO, bSequenceHeader[0]) + (pv)->cbSequenceHeader)
#define SIZE_MPEG2VIDEOINFO(pv) (FIELD_OFFSET(MPEG2VIDEOINFO, dwSequenceHeader[0]) + (pv)->cbSequenceHeader)

/* AM_SAMPLE2_PROPERTIES video flags (SDK amvideo.h) */
#define AM_VIDEO_FLAG_FIELD_MASK 0x0003L
#define AM_VIDEO_FLAG_INTERLEAVED_FRAME 0x0000L
#define AM_VIDEO_FLAG_FIELD1 0x0001L
#define AM_VIDEO_FLAG_FIELD2 0x0002L
#define AM_VIDEO_FLAG_FIELD1FIRST 0x0004L
#define AM_VIDEO_FLAG_WEAVE 0x0008L
#define AM_VIDEO_FLAG_IPB_MASK 0x0030L
#define AM_VIDEO_FLAG_I_SAMPLE 0x0000L
#define AM_VIDEO_FLAG_P_SAMPLE 0x0010L
#define AM_VIDEO_FLAG_B_SAMPLE 0x0020L
#define AM_VIDEO_FLAG_REPEAT_FIELD 0x0040L

/* Rate-change property set (SDK dvdmedia.h; 1-4 match MinGW's KS_AM_RATE_*) */
typedef enum {
    AM_RATE_SimpleRateChange = 1,
    AM_RATE_ExactRateChange = 2,
    AM_RATE_MaxFullDataRate = 3,
    AM_RATE_Step = 4,
    AM_RATE_UseRateVersion = 5,
    AM_RATE_QueryFullFrameRate = 6,
    AM_RATE_QueryLastRateSegPTS = 7,
    AM_RATE_CorrectTS = 8,
    AM_RATE_ReverseMaxFullDataRate = 9,
    AM_RATE_ResetOnTimeDisc = 10,
    AM_RATE_QueryMapping = 11
} AM_PROPERTY_TS_RATE_CHANGE;
typedef KS_AM_SimpleRateChange AM_SimpleRateChange;
typedef KS_AM_ExactRateChange AM_ExactRateChange;
typedef LONG AM_MaxFullDataRate;
typedef DWORD AM_Step;
typedef struct { LONG lMaxForwardFullFrame; LONG lMaxReverseFullFrame; } AM_QueryRate;

/* DVD subpicture property set (SDK dvdmedia.h; same as KSPROPERTY_DVDSUBPIC_*) */
typedef enum {
    AM_PROPERTY_DVDSUBPIC_PALETTE = 0,
    AM_PROPERTY_DVDSUBPIC_HLI = 1,
    AM_PROPERTY_DVDSUBPIC_COMPOSIT_ON = 2
} AM_PROPERTY_DVDSUBPIC;
typedef KS_DVD_YUV AM_DVD_YUV;
typedef KS_COLCON AM_COLCON;
typedef struct _AM_PROPERTY_SPPAL { AM_DVD_YUV sppal[16]; } AM_PROPERTY_SPPAL;
typedef struct _AM_PROPERTY_SPHLI {
    USHORT HLISS;
    USHORT Reserved;
    ULONG StartPTM;
    ULONG EndPTM;
    USHORT StartX;
    USHORT StartY;
    USHORT StopX;
    USHORT StopY;
    AM_COLCON ColCon;
} AM_PROPERTY_SPHLI;
typedef BOOL AM_PROPERTY_COMPOSIT_ON;

/* Speaker layouts (SDK ksmedia.h) */
#ifndef KSAUDIO_SPEAKER_3POINT0
#define KSAUDIO_SPEAKER_3POINT0 (SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT | SPEAKER_FRONT_CENTER)
#define KSAUDIO_SPEAKER_3POINT1 (KSAUDIO_SPEAKER_3POINT0 | SPEAKER_LOW_FREQUENCY)
#define KSAUDIO_SPEAKER_5POINT0 (KSAUDIO_SPEAKER_3POINT0 | SPEAKER_SIDE_LEFT | SPEAKER_SIDE_RIGHT)
#define KSAUDIO_SPEAKER_7POINT0 (KSAUDIO_SPEAKER_5POINT0 | SPEAKER_BACK_LEFT | SPEAKER_BACK_RIGHT)
#endif

/* IAMExtendedSeeking (SDK qnetwork.h). Capability values from Microsoft's
   AMExtendedSeekingCapabilities docs; method order as LAV implements it. */
typedef enum AMExtendedSeekingCapabilities {
    AM_EXSEEK_CANSEEK = 1,
    AM_EXSEEK_CANSCAN = 2,
    AM_EXSEEK_MARKERSEEK = 4,
    AM_EXSEEK_SCANWITHOUTCLOCK = 8,
    AM_EXSEEK_NOSTANDARDREPAINT = 16,
    AM_EXSEEK_BUFFERING = 32,
    AM_EXSEEK_SENDS_VIDEOFRAMEREADY = 64
} AMExtendedSeekingCapabilities;
#ifdef __cplusplus
DUSK_GUID(IID_IAMExtendedSeeking, 0xfa2aa8f9, 0x8b62, 0x11d0, 0xa5, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00);
struct __declspec(uuid("FA2AA8F9-8B62-11d0-A520-000000000000")) IAMExtendedSeeking;
struct IAMExtendedSeeking : public IDispatch {
    virtual HRESULT STDMETHODCALLTYPE get_ExSeekCapabilities(long *pExCapabilities) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_MarkerCount(long *pMarkerCount) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_CurrentMarker(long *pCurrentMarker) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetMarkerTime(long MarkerNum, double *pMarkerTime) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetMarkerName(long MarkerNum, BSTR *pbstrMarkerName) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_PlaybackSpeed(double Speed) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_PlaybackSpeed(double *pSpeed) = 0;
};
__CRT_UUID_DECL(IAMExtendedSeeking, 0xfa2aa8f9, 0x8b62, 0x11d0, 0xa5, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00)
#endif

/* Media subtypes. FOURCC/format-tag GUIDs follow the documented
   {xxxxxxxx-0000-0010-8000-00AA00389B71} rule. */
#define DUSK_FOURCC_GUID(name, v) DUSK_GUID(name, v, 0x0000, 0x0010, 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71)
DUSK_FOURCC_GUID(MEDIASUBTYPE_WVC1, 0x31435657);
DUSK_FOURCC_GUID(MEDIASUBTYPE_wvc1, 0x31637677);
DUSK_FOURCC_GUID(MEDIASUBTYPE_WMVA, 0x41564d57);
DUSK_FOURCC_GUID(MEDIASUBTYPE_wmva, 0x61766d77);
DUSK_FOURCC_GUID(MEDIASUBTYPE_WVP2, 0x32505657);
DUSK_FOURCC_GUID(MEDIASUBTYPE_wvp2, 0x32707677);
DUSK_FOURCC_GUID(MEDIASUBTYPE_WMVP, 0x50564d57);
DUSK_FOURCC_GUID(MEDIASUBTYPE_wmvp, 0x70766d77);
DUSK_FOURCC_GUID(MEDIASUBTYPE_WMV3, 0x33564d57);
DUSK_FOURCC_GUID(MEDIASUBTYPE_wmv3, 0x33766d77);
DUSK_FOURCC_GUID(MEDIASUBTYPE_WMV2, 0x32564d57);
DUSK_FOURCC_GUID(MEDIASUBTYPE_wmv2, 0x32766d77);
DUSK_FOURCC_GUID(MEDIASUBTYPE_WMV1, 0x31564d57);
DUSK_FOURCC_GUID(MEDIASUBTYPE_wmv1, 0x31766d77);
DUSK_FOURCC_GUID(MEDIASUBTYPE_MPG4, 0x3447504d);
DUSK_FOURCC_GUID(MEDIASUBTYPE_mpg4, 0x3467706d);
DUSK_FOURCC_GUID(MEDIASUBTYPE_MP42, 0x3234504d);
DUSK_FOURCC_GUID(MEDIASUBTYPE_mp42, 0x3234706d);
DUSK_FOURCC_GUID(MEDIASUBTYPE_MP43, 0x3334504d);
DUSK_FOURCC_GUID(MEDIASUBTYPE_mp43, 0x3334706d);
DUSK_FOURCC_GUID(MEDIASUBTYPE_MP4S, 0x5334504d);
DUSK_FOURCC_GUID(MEDIASUBTYPE_mp4s, 0x7334706d);
DUSK_FOURCC_GUID(MEDIASUBTYPE_M4S2, 0x3253344d);
DUSK_FOURCC_GUID(MEDIASUBTYPE_m4s2, 0x3273346d);
DUSK_FOURCC_GUID(MEDIASUBTYPE_v210, 0x30313276);
DUSK_FOURCC_GUID(MEDIASUBTYPE_P010, 0x30313050);
DUSK_FOURCC_GUID(MEDIASUBTYPE_P016, 0x36313050);
DUSK_FOURCC_GUID(MEDIASUBTYPE_P210, 0x30313250);
DUSK_FOURCC_GUID(MEDIASUBTYPE_P216, 0x36313250);
DUSK_FOURCC_GUID(MEDIASUBTYPE_MSAUDIO1, 0x0160);
DUSK_FOURCC_GUID(MEDIASUBTYPE_WMAUDIO2, 0x0161);
DUSK_FOURCC_GUID(MEDIASUBTYPE_WMAUDIO3, 0x0162);
DUSK_FOURCC_GUID(MEDIASUBTYPE_WMAUDIO_LOSSLESS, 0x0163);
DUSK_FOURCC_GUID(MEDIASUBTYPE_MPEG_ADTS_AAC, 0x1600);
DUSK_FOURCC_GUID(MEDIASUBTYPE_MPEG_RAW_AAC, 0x1601);
DUSK_FOURCC_GUID(MEDIASUBTYPE_MPEG_LOAS, 0x1602);
DUSK_FOURCC_GUID(MEDIASUBTYPE_MPEG_HEAAC, 0x1610);
/* Same GUIDs as MFAudioFormat_Dolby_DDPlus / MFAudioFormat_DTS_HD (MinGW mfapi.h) */
DUSK_GUID(MEDIASUBTYPE_DOLBY_DDPLUS, 0xa7fb87af, 0x2d02, 0x42fb, 0xa4, 0xd4, 0x05, 0xcd, 0x93, 0x84, 0x3b, 0xdd);
DUSK_GUID(MEDIASUBTYPE_DTS_HD, 0xa2e58eb7, 0x0fa9, 0x48bb, 0xa4, 0x0c, 0xfa, 0x0e, 0x15, 0x6d, 0x06, 0x45);
/* SDK wmcodecdsp.h; not cross-checked against a second source */
DUSK_GUID(MEDIASUBTYPE_DOLBY_TRUEHD, 0xeb27cec4, 0x163e, 0x4ca3, 0x8b, 0x74, 0x8e, 0x25, 0xf9, 0x1b, 0x51, 0x7e);
/* Wine uuids.h */
DUSK_GUID(MEDIASUBTYPE_DVB_SUBTITLES, 0x34ffcbc3, 0xd5b3, 0x4171, 0x90, 0x02, 0xd4, 0xc6, 0x03, 0x01, 0x69, 0x7f);
DUSK_GUID(MEDIATYPE_DTVCCData, 0xfb77e152, 0x53b2, 0x499c, 0xb4, 0x6b, 0x50, 0x9f, 0xc3, 0x3e, 0xdf, 0xd7);
DUSK_GUID(CLSID_EnhancedVideoRenderer, 0xfa10746c, 0x9b63, 0x4b6c, 0xbc, 0x49, 0xfc, 0x30, 0x0e, 0xa5, 0xf2, 0x56);
/* IEC 61937 subtypes (Microsoft "Representing Formats for IEC 61937 Transmissions") */
#define DUSK_IEC_GUID(name, v) DUSK_GUID(name, v, 0x0cea, 0x0010, 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71)
DUSK_IEC_GUID(KSDATAFORMAT_SUBTYPE_IEC61937_DOLBY_DIGITAL_PLUS, 0x0000000a);
DUSK_IEC_GUID(KSDATAFORMAT_SUBTYPE_IEC61937_DTS_HD, 0x0000000b);
DUSK_IEC_GUID(KSDATAFORMAT_SUBTYPE_IEC61937_DOLBY_MLP, 0x0000000c);

/* ks.h defines these as macros; the base classes' reftime.h declares them. */
#undef NANOSECONDS
#undef MILLISECONDS
#undef UNITS

/* __uuidof for SDK interfaces MinGW declares without a UUID
   (values read from MinGW's libstrmiids.a). */
#ifdef __cplusplus
__CRT_UUID_DECL(IAMStreamSelect, 0xc1960960, 0x17f5, 0x11d1, 0xab, 0xe1, 0x00, 0xa0, 0xc9, 0x05, 0xf3, 0x75)
__CRT_UUID_DECL(IAMOpenProgress, 0x8e1c39a1, 0xde53, 0x11cf, 0xaa, 0x63, 0x00, 0x80, 0xc7, 0x44, 0x52, 0x8d)
#endif
