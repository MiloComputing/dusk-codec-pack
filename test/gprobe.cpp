// GPROBE: do what a media player does. IGraphBuilder::RenderFile on a file,
// then list the filters DirectShow chose and how their pins connected, and
// optionally play it for a few seconds.
// Usage: GPROBE file [play|full]   (play: up to 15 s; full: until the end)
#include <windows.h>
#define STRSAFE_NO_DEPRECATE
#include <dshow.h>
#include <mmreg.h>
#include <stdio.h>

static void guid_str(const GUID &g, char *out)
{
    sprintf(out, "%08lX-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X",
            g.Data1, g.Data2, g.Data3, g.Data4[0], g.Data4[1], g.Data4[2],
            g.Data4[3], g.Data4[4], g.Data4[5], g.Data4[6], g.Data4[7]);
}

static void fourcc_or_guid(const GUID &g, char *out)
{
    // FOURCC subtypes are XXXXXXXX-0000-0010-8000-00AA00389B71
    static const BYTE tail[8] = {0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71};
    if (g.Data2 == 0 && g.Data3 == 0x10 && !memcmp(g.Data4, tail, 8)) {
        char c[5];
        memcpy(c, &g.Data1, 4);
        c[4] = 0;
        int printable = 1;
        for (int i = 0; i < 4; i++)
            if (c[i] < 32 || c[i] > 126) printable = 0;
        if (printable) { sprintf(out, "'%s'", c); return; }
        sprintf(out, "0x%08lX", g.Data1);
        return;
    }
    guid_str(g, out);
}

static void name_of(IBaseFilter *f, char *out, int n)
{
    FILTER_INFO fi;
    out[0] = 0;
    if (SUCCEEDED(f->QueryFilterInfo(&fi))) {
        WideCharToMultiByte(CP_ACP, 0, fi.achName, -1, out, n, 0, 0);
        if (fi.pGraph) fi.pGraph->Release();
    }
}

static void dump_graph(IGraphBuilder *g)
{
    IEnumFilters *ef = 0;
    if (FAILED(g->EnumFilters(&ef))) return;
    IBaseFilter *f;
    while (ef->Next(1, &f, 0) == S_OK) {
        char name[256];
        CLSID cls = GUID_NULL;
        char cs[64];
        name_of(f, name, sizeof name);
        f->GetClassID(&cls);
        guid_str(cls, cs);
        printf("filter \"%s\" {%s}\n", name, cs);
        IEnumPins *ep = 0;
        if (SUCCEEDED(f->EnumPins(&ep))) {
            IPin *p;
            while (ep->Next(1, &p, 0) == S_OK) {
                PIN_DIRECTION d;
                PIN_INFO pi;
                char pn[128] = "";
                p->QueryDirection(&d);
                if (SUCCEEDED(p->QueryPinInfo(&pi))) {
                    WideCharToMultiByte(CP_ACP, 0, pi.achName, -1, pn, sizeof pn, 0, 0);
                    if (pi.pFilter) pi.pFilter->Release();
                }
                IPin *to = 0;
                if (p->ConnectedTo(&to) == S_OK) {
                    AM_MEDIA_TYPE mt;
                    char peer[256] = "", sub[64] = "", fmt[96] = "";
                    PIN_INFO tpi;
                    if (SUCCEEDED(to->QueryPinInfo(&tpi)) && tpi.pFilter) {
                        name_of(tpi.pFilter, peer, sizeof peer);
                        tpi.pFilter->Release();
                    }
                    if (SUCCEEDED(p->ConnectionMediaType(&mt))) {
                        fourcc_or_guid(mt.subtype, sub);
                        // PCM audio: channels, rate, bits (and the channel mask)
                        if (mt.formattype == FORMAT_WaveFormatEx && mt.pbFormat && mt.cbFormat >= sizeof(WAVEFORMATEX)) {
                            const WAVEFORMATEX *w = (const WAVEFORMATEX *)mt.pbFormat;
                            DWORD mask = 0;
                            if (w->wFormatTag == WAVE_FORMAT_EXTENSIBLE && mt.cbFormat >= sizeof(WAVEFORMATEXTENSIBLE))
                                mask = ((const WAVEFORMATEXTENSIBLE *)w)->dwChannelMask;
                            sprintf(fmt, " (%u ch, %lu Hz, %u bit, tag 0x%04X, mask 0x%lX)", w->nChannels,
                                    w->nSamplesPerSec, w->wBitsPerSample, w->wFormatTag, mask);
                        }
                        if (mt.pbFormat) CoTaskMemFree(mt.pbFormat);
                        if (mt.pUnk) mt.pUnk->Release();
                    }
                    printf("  %s pin \"%s\" -> \"%s\" subtype %s%s\n",
                           d == PINDIR_INPUT ? "in " : "out", pn, peer, sub, fmt);
                    to->Release();
                } else {
                    printf("  %s pin \"%s\" not connected\n",
                           d == PINDIR_INPUT ? "in " : "out", pn);
                }
                p->Release();
            }
            ep->Release();
        }
        f->Release();
    }
    ef->Release();
}

int main(int argc, char **argv)
{
    if (argc < 2) { printf("usage: GPROBE file [play|full]\n"); return 2; }
    WCHAR path[MAX_PATH];
    MultiByteToWideChar(CP_ACP, 0, argv[1], -1, path, MAX_PATH);
    int full = argc > 2 && !lstrcmpiA(argv[2], "full");
    int play = full || (argc > 2 && !lstrcmpiA(argv[2], "play"));

    HRESULT hr = CoInitialize(0);
    printf("CoInitialize 0x%08lX\n", hr);
    IGraphBuilder *g = 0;
    hr = CoCreateInstance(CLSID_FilterGraph, 0, CLSCTX_INPROC_SERVER, IID_IGraphBuilder, (void **)&g);
    printf("FilterGraph 0x%08lX\n", hr);
    if (FAILED(hr)) return 3;

    DWORD t = GetTickCount();
    hr = g->RenderFile(path, 0);
    printf("RenderFile(%s) = 0x%08lX  (%lu ms)\n", argv[1], hr, GetTickCount() - t);
    fflush(stdout);
    dump_graph(g);
    fflush(stdout);

    if (SUCCEEDED(hr) && play) {
        IMediaControl *mc = 0;
        IMediaEvent *me = 0;
        g->QueryInterface(IID_IMediaControl, (void **)&mc);
        g->QueryInterface(IID_IMediaEvent, (void **)&me);
        if (mc && me) {
            hr = mc->Run();
            printf("Run 0x%08lX\n", hr);
            fflush(stdout);
            long code = 0;
            hr = me->WaitForCompletion(full ? INFINITE : 15000, &code);
            printf("WaitForCompletion 0x%08lX event %ld\n", hr, code);
            mc->Stop();
        }
        if (mc) mc->Release();
        if (me) me->Release();
    }
    g->Release();
    CoUninitialize();
    return SUCCEEDED(hr) ? 0 : 1;
}
