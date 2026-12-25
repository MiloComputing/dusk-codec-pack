// Dusk Filters smoke test: Dusk Splitter -> Dusk Video/Audio -> counting renderers.
// dstest.exe <dir with .ax files> <media file> [rgb|dsound|loadonly]
// "loadonly": load the three filters (and with them the FFmpeg DLLs), then exit.
// "rgb": the video sink accepts only RGB32, as a renderer without a YUV
// overlay would, so the timing includes Dusk Video's RGB conversion.
// "dsound": audio goes to the real DirectSound Renderer and the graph runs
// on its clock (real time), to put the audio path under test.
// Prints how many video and audio samples were rendered, the output formats,
// and how long decoding took (the graph runs without a clock, so this is the
// decoders' full speed).
#include <streams.h>
#include <stdio.h>

static const GUID CLSID_LAVSplitterSource = {0xB98D13E7, 0x55DB, 0x4385, {0xA3, 0x3D, 0x09, 0xFD, 0x1B, 0xA2, 0x63, 0x38}};
static const GUID CLSID_LAVVideo = {0xEE30215D, 0x164F, 0x4A92, {0xA4, 0xEB, 0x9D, 0x4C, 0x13, 0x39, 0x0F, 0x9F}};
static const GUID CLSID_LAVAudio = {0xE8E73B6B, 0x4CB3, 0x44A4, {0xBE, 0x99, 0x4F, 0x7B, 0xCB, 0x96, 0xE4, 0x91}};
static const GUID CLSID_CountRenderer = {0x1d0b5b2a, 0x7c1e, 0x4c2b, {0x9e, 0x11, 0x44, 0x55, 0x66, 0x77, 0x88, 0x99}};

static void vinfo(const char *what, const AM_MEDIA_TYPE *mt)
{
    if (mt->formattype == FORMAT_VideoInfo2)
    {
        const VIDEOINFOHEADER2 *v = (const VIDEOINFOHEADER2 *)mt->pbFormat;
        printf("  %s VIH2: target %ldx%ld, bi %ldx%ld size %lu, AR %lu:%lu, fps-time %I64d, interlace 0x%lx, ctrl 0x%lx\n",
               what, v->rcTarget.right, v->rcTarget.bottom, v->bmiHeader.biWidth, v->bmiHeader.biHeight,
               v->bmiHeader.biSizeImage, v->dwPictAspectRatioX, v->dwPictAspectRatioY, v->AvgTimePerFrame,
               v->dwInterlaceFlags, v->dwControlFlags);
    }
    else if (mt->formattype == FORMAT_VideoInfo)
    {
        const VIDEOINFOHEADER *v = (const VIDEOINFOHEADER *)mt->pbFormat;
        printf("  %s VIH: target %ldx%ld, bi %ldx%ld size %lu, fps-time %I64d\n", what, v->rcTarget.right,
               v->rcTarget.bottom, v->bmiHeader.biWidth, v->bmiHeader.biHeight, v->bmiHeader.biSizeImage,
               v->AvgTimePerFrame);
    }
}

static bool g_rgbOnly = false;
static bool g_dsound = false;

class CCountRenderer : public CBaseRenderer
{
  public:
    CCountRenderer(const GUID &major, HRESULT *phr)
        : CBaseRenderer(CLSID_CountRenderer, NAME("count"), NULL, phr), m_major(major), m_count(0), m_bytes(0),
          m_changes(0)
    {
    }
    HRESULT CheckMediaType(const CMediaType *pmt)
    {
        if (*pmt->Type() != m_major)
            return E_FAIL;
        if (g_rgbOnly && m_major == MEDIATYPE_Video && *pmt->Subtype() != MEDIASUBTYPE_RGB32)
            return E_FAIL;
        return S_OK;
    }
    HRESULT DoRenderSample(IMediaSample *s)
    {
        AM_MEDIA_TYPE *mt = NULL;
        if (s->GetMediaType(&mt) == S_OK && mt) // the decoder changed its output format mid-stream
        {
            if (m_changes == 0 && m_major == MEDIATYPE_Video)
                vinfo("first change to", mt);
            m_changes++;
            DeleteMediaType(mt);
        }
        m_count++;
        m_bytes += s->GetActualDataLength();
        return S_OK;
    }
    HRESULT ShouldDrawSampleNow(IMediaSample *, REFERENCE_TIME *, REFERENCE_TIME *) { return S_OK; } // no clock waits
    GUID m_major;
    LONG m_count;
    LONGLONG m_bytes;
    LONG m_changes;
};

static HRESULT create(HMODULE dll, REFCLSID clsid, IBaseFilter **out)
{
    typedef HRESULT(STDAPICALLTYPE * GCO)(REFCLSID, REFIID, void **);
    GCO gco = (GCO)GetProcAddress(dll, "DllGetClassObject");
    if (!gco)
        return E_NOINTERFACE;
    IClassFactory *cf = NULL;
    HRESULT hr = gco(clsid, IID_IClassFactory, (void **)&cf);
    if (FAILED(hr))
        return hr;
    hr = cf->CreateInstance(NULL, IID_IBaseFilter, (void **)out);
    cf->Release();
    return hr;
}

static IPin *firstPin(IBaseFilter *f, PIN_DIRECTION want)
{
    IEnumPins *e;
    IPin *p;
    f->EnumPins(&e);
    while (e->Next(1, &p, NULL) == S_OK)
    {
        PIN_DIRECTION d;
        p->QueryDirection(&d);
        if (d == want)
        {
            e->Release();
            return p;
        }
        p->Release();
    }
    e->Release();
    return NULL;
}

static void describe(const char *what, IPin *p)
{
    AM_MEDIA_TYPE mt;
    if (SUCCEEDED(p->ConnectionMediaType(&mt)))
    {
        if (mt.formattype == FORMAT_VideoInfo2 || mt.formattype == FORMAT_VideoInfo)
        {
            BITMAPINFOHEADER *bih = mt.formattype == FORMAT_VideoInfo2 ? &((VIDEOINFOHEADER2 *)mt.pbFormat)->bmiHeader
                                                                       : &((VIDEOINFOHEADER *)mt.pbFormat)->bmiHeader;
            DWORD c = bih->biCompression;
            printf("  %s format: %ldx%ld %.4s\n", what, bih->biWidth, bih->biHeight, c > 255 ? (char *)&c : "RGB");
            vinfo("connected", &mt);
        }
        else if (mt.formattype == FORMAT_WaveFormatEx)
        {
            WAVEFORMATEX *wf = (WAVEFORMATEX *)mt.pbFormat;
            printf("  %s format: %lu Hz, %u ch, %u bit, tag 0x%04x, cbSize %u", what, wf->nSamplesPerSec, wf->nChannels,
                   wf->wBitsPerSample, wf->wFormatTag, wf->cbSize);
            if (wf->wFormatTag == WAVE_FORMAT_EXTENSIBLE && wf->cbSize >= 22)
                printf(", channel mask 0x%lx", ((WAVEFORMATEXTENSIBLE *)wf)->dwChannelMask);
            printf("\n");
        }
        FreeMediaType(*(CMediaType *)&mt);
    }
}

int main(int argc, char **argv)
{
    if (argc < 3)
    {
        printf("usage: dstest <filterdir> <file>\n");
        return 2;
    }
    g_rgbOnly = argc > 3 && !lstrcmpiA(argv[3], "rgb");
    g_dsound = argc > 3 && !lstrcmpiA(argv[3], "dsound");
    CoInitialize(NULL);
    char path[MAX_PATH];
    HMODULE spl, vid, aud;
    sprintf(path, "%s\\LAVSplitter.ax", argv[1]);
    spl = LoadLibraryA(path);
    sprintf(path, "%s\\LAVVideo.ax", argv[1]);
    vid = LoadLibraryA(path);
    sprintf(path, "%s\\LAVAudio.ax", argv[1]);
    aud = LoadLibraryA(path);
    printf("load: splitter %p video %p audio %p\n", spl, vid, aud);
    if (!spl || !vid || !aud)
        printf("load failed, err %lu\n", GetLastError());
    if (!spl || !vid || !aud)
        return 1;
    if (argc > 3 && !lstrcmpiA(argv[3], "loadonly"))
        return 0;

    IGraphBuilder *gb = NULL;
    HRESULT hr = CoCreateInstance(CLSID_FilterGraph, NULL, CLSCTX_INPROC_SERVER, IID_IGraphBuilder, (void **)&gb);
    printf("graph: 0x%08lx\n", hr);
    if (FAILED(hr))
        return 1;

    IBaseFilter *src, *vdec, *adec;
    printf("create: %08lx %08lx %08lx\n", create(spl, CLSID_LAVSplitterSource, &src), create(vid, CLSID_LAVVideo, &vdec),
           create(aud, CLSID_LAVAudio, &adec));
    WCHAR wfile[MAX_PATH];
    MultiByteToWideChar(CP_ACP, 0, argv[2], -1, wfile, MAX_PATH);
    IFileSourceFilter *fs;
    src->QueryInterface(IID_IFileSourceFilter, (void **)&fs);
    gb->AddFilter(src, L"Dusk Splitter Source");
    hr = fs->Load(wfile, NULL);
    printf("open %s: 0x%08lx\n", argv[2], hr);
    if (FAILED(hr))
        return 1;
    gb->AddFilter(vdec, L"Dusk Video");
    gb->AddFilter(adec, L"Dusk Audio");

    HRESULT h1 = S_OK, h2 = S_OK;
    CCountRenderer *vr = new CCountRenderer(MEDIATYPE_Video, &h1);
    CCountRenderer *ar = new CCountRenderer(MEDIATYPE_Audio, &h2);
    vr->AddRef();
    ar->AddRef();
    gb->AddFilter(vr, L"video sink");
    IBaseFilter *asink = ar;
    if (g_dsound)
    {
        hr = CoCreateInstance(CLSID_DSoundRender, NULL, CLSCTX_INPROC_SERVER, IID_IBaseFilter, (void **)&asink);
        printf("dsound renderer: 0x%08lx\n", hr);
        if (FAILED(hr))
            return 1;
    }
    gb->AddFilter(asink, L"audio sink");

    IEnumPins *e;
    IPin *p;
    src->EnumPins(&e);
    while (e->Next(1, &p, NULL) == S_OK)
    {
        IEnumMediaTypes *em;
        AM_MEDIA_TYPE *mt;
        GUID major = GUID_NULL;
        if (SUCCEEDED(p->EnumMediaTypes(&em)) && em->Next(1, &mt, NULL) == S_OK)
        {
            major = mt->majortype;
            DeleteMediaType(mt);
            em->Release();
        }
        IBaseFilter *dec = major == MEDIATYPE_Video ? vdec : major == MEDIATYPE_Audio ? adec : NULL;
        IPin *sinkPin = major == MEDIATYPE_Video ? vr->GetPin(0) : firstPin(asink, PINDIR_INPUT);
        if (dec)
        {
            IPin *in = firstPin(dec, PINDIR_INPUT), *out = firstPin(dec, PINDIR_OUTPUT);
            HRESULT c1 = gb->ConnectDirect(p, in, NULL);
            HRESULT c2 = gb->ConnectDirect(out, sinkPin, NULL);
            printf("%s: splitter->decoder 0x%08lx, decoder->sink 0x%08lx\n",
                   major == MEDIATYPE_Video ? "video" : "audio", c1, c2);
            if (SUCCEEDED(c2))
                describe(major == MEDIATYPE_Video ? "video" : "audio", out);
        }
        p->Release();
    }
    e->Release();

    IMediaControl *mc;
    IMediaEvent *me;
    gb->QueryInterface(IID_IMediaControl, (void **)&mc);
    gb->QueryInterface(IID_IMediaEvent, (void **)&me);
    IMediaFilter *mf;
    gb->QueryInterface(IID_IMediaFilter, (void **)&mf);
    if (!g_dsound)
        mf->SetSyncSource(NULL); // decode as fast as possible
    LARGE_INTEGER freq, t0, t1;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);
    hr = mc->Run();
    long code = 0;
    HRESULT w = me->WaitForCompletion(INFINITE, &code);
    QueryPerformanceCounter(&t1);
    mc->Stop();
    double secs = (double)(t1.QuadPart - t0.QuadPart) / (double)freq.QuadPart;
    REFERENCE_TIME dur = 0;
    IMediaSeeking *ms;
    if (SUCCEEDED(gb->QueryInterface(IID_IMediaSeeking, (void **)&ms)))
    {
        ms->GetDuration(&dur);
        ms->Release();
    }
    double media = dur / 10000000.0;
    printf("run 0x%08lx, wait 0x%08lx, event %ld\n", hr, w, code);
    printf("RESULT video_samples=%ld video_bytes=%I64d audio_samples=%ld audio_bytes=%I64d\n", vr->m_count, vr->m_bytes,
           ar->m_count, ar->m_bytes);
    printf("FORMAT_CHANGES video=%ld audio=%ld\n", vr->m_changes, ar->m_changes);
    printf("TIMING decode_seconds=%.2f media_seconds=%.2f video_fps=%.2f speed=%.2fx\n", secs, media,
           secs > 0 ? vr->m_count / secs : 0.0, secs > 0 ? media / secs : 0.0);
    mc->Release();
    me->Release();
    mf->Release();
    gb->Release(); // tear the graph down here, as a player does, rather than at exit
    return (vr->m_count > 0 || ar->m_count > 0 || (g_dsound && SUCCEEDED(w))) ? 0 : 1;
}
