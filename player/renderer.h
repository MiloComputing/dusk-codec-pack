// Dusk Player's video renderer: draws RGB frames into a window with GDI.
// It never touches DirectDraw, which keeps Dusk Player clear of the stale
// DirectDraw surface faults seen with Windows' own Video Renderer and Color
// Space Converter on Windows Me.
#pragma once
#include <streams.h>
#include "subs.h"

#define WM_DUSK_VIDEOSIZE (WM_APP + 2) // wParam = MAKEWPARAM(width, height), lParam = MAKELPARAM(arx, ary)
#define WM_DUSK_STEPDONE (WM_APP + 3)  // a frame step has shown the next frame
#define WM_DUSK_VIDEOEOS (WM_APP + 4)  // the video stream has ended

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
    HRESULT ShouldDrawSampleNow(IMediaSample *pSample, REFERENCE_TIME *ptrStart, REFERENCE_TIME *ptrEnd);
    HRESULT EndOfStream();
    HRESULT BeginFlush();

    // Frame step: the player runs the graph after this; the renderer draws
    // frames at once and posts WM_DUSK_STEPDONE when one newer than the frame
    // on screen has been drawn. (Windows' frame stepping needs a renderer
    // that supports it, which a CBaseVideoRenderer does not.)
    DWORD LastFrameTick() { return m_lastFrameTick; } // GetTickCount of the last frame drawn
    // Media time of the frame on screen, if one was drawn since the last
    // seek. On a slow machine this can differ a lot from the graph's clock
    // position, which follows the sound renderer.
    BOOL PicturePos(LONGLONG *pos);
    LONG Flushes() { return m_flushes; } // seeks seen so far
    void BeginStep();
    void CancelStep();

    // Called by the player (UI thread) for WM_PAINT and window changes.
    void Paint(HDC hdc);
    void SetAspectMode(int mode, int arx, int ary); // 0 = file's DAR, 1 = fixed arx:ary, 2 = stretch
    void GetVideoSize(int *w, int *h, int *arx, int *ary);
    BOOL HasFrame();
    // subtitles drawn over the picture (NULL: none); delay in 100 ns, a
    // positive delay shows them later
    void SetSubtitles(CSubTrack *track, LONGLONG delay);
    // Colour controls, as MPC-HC's: brightness, contrast and saturation
    // -100..100, hue -180..180 degrees; all 0 leaves the picture alone.
    void SetColor(int brightness, int contrast, int hue, int saturation);

    // The picture on screen (colour controls applied, no subtitles) as a
    // top-down 24-bit RGB image of the visible area, scaled to the display
    // aspect ratio. Free *rgb with HeapFree(GetProcessHeap()). FALSE: none.
    BOOL GrabFrame(BYTE **rgb, int *w, int *h);

  private:
    void Draw(HDC hdc);
    void Adjust();         // m_frame through the colour controls into m_adj
    const BYTE *Picture(); // what to draw: m_adj when the controls are in use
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
    volatile DWORD m_lastFrameTick;
    LONGLONG m_mediaPos;
    volatile LONG m_flushes;
    BOOL m_posValid;
    BOOL m_stepping;
    BOOL m_skipFirst; // after a step: don't show the sample that arrives once paused
    REFERENCE_TIME m_lastStart, m_stepFrom; // start time of the frame on screen
    CSubTrack *m_subs;
    LONGLONG m_subDelay;
    HDC m_memDC; // the picture is put together here when there are subtitles
    HBITMAP m_memBmp, m_memOld;
    int m_memW, m_memH;
    // colour controls
    int m_bri, m_con, m_hue, m_sat;
    BOOL m_adjOn;          // any control away from 0
    BOOL m_matOn;          // hue or saturation in use: the matrix step too
    BYTE m_lut[256];       // brightness and contrast, per channel
    int m_mat[9];          // hue and saturation, 16.16, keeps luma
    BYTE *m_adj;           // m_frame adjusted
    DWORD m_adjSize;
};
