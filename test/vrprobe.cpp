// VRPROBE: host Windows' Video Renderer the way a player with its own window
// Build: ../toolchain/dusk-g++ -O2 -march=pentium3 -mfpmath=sse -mstackrealign vrprobe.cpp -o VRPROBE.EXE -static -static-libgcc -static-libstdc++ -lstrmiids -luuid -lole32 -loleaut32 -lgdi32 -luser32
// does (WMP7): the renderer's window is a child of ours, sized and placed by
// us, optionally with a destination rectangle inside it (letterbox).
//   VRPROBE <file> <winW> <winH> [dstX dstY dstW dstH] [seconds]
// Our window is 700x500 at 0,0; the child goes at 10,10. Prints what it set
// and what the renderer reports. ANSI Win32, runs on 95/98/Me.
#include <windows.h>
#include <dshow.h>
#include <stdio.h>
#include <stdlib.h>

static LRESULT CALLBACK WP(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_ERASEBKGND) { RECT r; GetClientRect(h, &r); FillRect((HDC)w, &r, (HBRUSH)GetStockObject(GRAY_BRUSH)); return 1; }
    return DefWindowProcA(h, m, w, l);
}

int main(int argc, char **argv)
{
    if (argc < 4) { printf("usage: VRPROBE file winW winH [dstX dstY dstW dstH] [seconds]\n"); return 1; }
    int ww = atoi(argv[2]), wh = atoi(argv[3]);
    int dst = argc >= 8, secs = argc == 9 ? atoi(argv[8]) : (argc == 5 ? atoi(argv[4]) : 20);
    WNDCLASSA wc = {0}; wc.lpfnWndProc = WP; wc.hInstance = GetModuleHandle(0); wc.lpszClassName = "vrprobe";
    wc.hCursor = LoadCursor(0, IDC_ARROW); RegisterClassA(&wc);
    HWND host = CreateWindowA("vrprobe", "VRPROBE", WS_OVERLAPPEDWINDOW | WS_VISIBLE | WS_CLIPCHILDREN, 0, 0, 700, 500, 0, 0, wc.hInstance, 0);
    CoInitialize(0);
    IGraphBuilder *g = 0; IMediaControl *mc = 0; IVideoWindow *vw = 0; IBasicVideo *bv = 0;
    HRESULT hr = CoCreateInstance(CLSID_FilterGraph, 0, CLSCTX_INPROC_SERVER, IID_IGraphBuilder, (void **)&g);
    WCHAR path[MAX_PATH]; MultiByteToWideChar(CP_ACP, 0, argv[1], -1, path, MAX_PATH);
    DWORD t = GetTickCount();
    hr = g->RenderFile(path, 0);
    printf("RenderFile = 0x%08lX (%lu ms)\n", hr, GetTickCount() - t);
    g->QueryInterface(IID_IMediaControl, (void **)&mc);
    g->QueryInterface(IID_IVideoWindow, (void **)&vw);
    g->QueryInterface(IID_IBasicVideo, (void **)&bv);
    long vwid = 0, vhei = 0;
    if (bv) bv->GetVideoSize(&vwid, &vhei);
    printf("video %ldx%ld\n", vwid, vhei);
    if (vw) {
        printf("put_Owner 0x%08lX\n", vw->put_Owner((OAHWND)host));
        printf("put_WindowStyle 0x%08lX\n", vw->put_WindowStyle(WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN));
        printf("SetWindowPosition(10,10,%d,%d) 0x%08lX\n", ww, wh, vw->SetWindowPosition(10, 10, ww, wh));
    }
    if (dst && bv) {
        int x = atoi(argv[4]), y = atoi(argv[5]), w = atoi(argv[6]), h = atoi(argv[7]);
        printf("SetDestinationPosition(%d,%d,%d,%d) 0x%08lX\n", x, y, w, h, bv->SetDestinationPosition(x, y, w, h));
    }
    if (bv) { long a, b, c, d; bv->GetDestinationPosition(&a, &b, &c, &d); printf("dest now %ld,%ld %ldx%ld\n", a, b, c, d); }
    fflush(stdout);
    if (mc) printf("Run 0x%08lX\n", mc->Run());
    fflush(stdout);
    DWORD end = GetTickCount() + secs * 1000;
    while (GetTickCount() < end) { MSG msg; while (PeekMessageA(&msg, 0, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageA(&msg); } Sleep(20); }
    if (mc) mc->Stop();
    if (vw) { vw->put_Visible(OAFALSE); vw->put_Owner(0); vw->Release(); }
    if (bv) bv->Release(); if (mc) mc->Release(); if (g) g->Release();
    CoUninitialize();
    printf("done\n");
    return 0;
}
