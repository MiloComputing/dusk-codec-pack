// Dusk Player's video renderer: draws RGB frames into a window with GDI.
// It never touches DirectDraw, which keeps Dusk Player clear of the stale
// DirectDraw surface faults seen with Windows' own Video Renderer and Color
// Space Converter on Windows Me.
#pragma once
#include <streams.h>

#define WM_DUSK_VIDEOSIZE (WM_APP + 2) // wParam = MAKEWPARAM(width, height), lParam = MAKELPARAM(arx, ary)

class CDuskRenderer : public CBaseVideoRenderer
{
  public:
    CDuskRenderer(HWND video, HWND notify, HRESULT *phr);
    ~CDuskRenderer();

    // CBaseRenderer
    HRESULT CheckMediaType(const CMediaType *pmt);
    HRESULT SetMediaType(const CMediaType *pmt);
    HRESULT DoRenderSample(IMediaSample *pSample);
    void OnReceiveFirstSample(IMediaSample *pSample);

    // Called by the player (UI thread) for WM_PAINT and window changes.
    void Paint(HDC hdc);
    void SetAspectMode(int mode, int arx, int ary); // 0 = file's DAR, 1 = fixed arx:ary, 2 = stretch
    void GetVideoSize(int *w, int *h, int *arx, int *ary);
    BOOL HasFrame();

  private:
    void Draw(HDC hdc);
    void DestRect(const RECT &client, RECT *out);

    HWND m_video, m_notify;
    CCritSec m_lock;           // guards everything below
    BITMAPINFOHEADER m_bih;    // format of incoming samples
    RECT m_src;                // visible part of the image
    int m_arx, m_ary;          // display aspect ratio from the stream
    int m_mode, m_fixx, m_fixy;
    BYTE *m_frame;             // last frame, for repaints
    DWORD m_frameSize;
    BOOL m_haveFrame;
};
