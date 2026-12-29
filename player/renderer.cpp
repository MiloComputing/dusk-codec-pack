// Dusk Player's GDI video renderer. See renderer.h.
#include "renderer.h"
#include <dvdmedia.h>

static const GUID CLSID_DuskRenderer = {0x3c1f5a7e, 0x2b6d, 0x4e8a, {0x9d, 0x41, 0x7a, 0x52, 0x0e, 0x6b, 0x13, 0xd9}};

CDuskRenderer::CDuskRenderer(HWND video, HWND notify, HRESULT *phr)
    : CBaseVideoRenderer(CLSID_DuskRenderer, NAME("Dusk Video Renderer"), NULL, phr), m_video(video),
      m_notify(notify), m_arx(0), m_ary(0), m_mode(0), m_fixx(4), m_fixy(3), m_frame(NULL), m_frameSize(0),
      m_haveFrame(FALSE), m_lastFrameTick(0), m_mediaPos(0), m_flushes(0), m_posValid(FALSE), m_stepping(FALSE), m_skipFirst(FALSE), m_lastStart(0), m_stepFrom(0),
      m_subs(NULL), m_subDelay(0), m_memDC(NULL), m_memBmp(NULL), m_memOld(NULL), m_memW(0), m_memH(0)
{
    ZeroMemory(&m_bih, sizeof m_bih);
    SetRectEmpty(&m_src);
}

CDuskRenderer::~CDuskRenderer()
{
    if (m_frame)
        HeapFree(GetProcessHeap(), 0, m_frame);
    if (m_memDC)
    {
        SelectObject(m_memDC, m_memOld);
        DeleteObject(m_memBmp);
        DeleteDC(m_memDC);
    }
}

void CDuskRenderer::SetSubtitles(CSubTrack *track, LONGLONG delay)
{
    {
        CAutoLock l(&m_lock);
        m_subs = track;
        m_subDelay = delay;
    }
    InvalidateRect(m_video, NULL, FALSE);
}

static BITMAPINFOHEADER *header_of(const CMediaType *pmt, RECT *src, int *arx, int *ary)
{
    if (pmt->formattype == FORMAT_VideoInfo && pmt->cbFormat >= sizeof(VIDEOINFOHEADER))
    {
        VIDEOINFOHEADER *v = (VIDEOINFOHEADER *)pmt->pbFormat;
        if (src)
            *src = v->rcSource;
        if (arx)
            *arx = *ary = 0;
        return &v->bmiHeader;
    }
    if (pmt->formattype == FORMAT_VideoInfo2 && pmt->cbFormat >= sizeof(VIDEOINFOHEADER2))
    {
        VIDEOINFOHEADER2 *v = (VIDEOINFOHEADER2 *)pmt->pbFormat;
        if (src)
            *src = v->rcSource;
        if (arx)
        {
            *arx = v->dwPictAspectRatioX;
            *ary = v->dwPictAspectRatioY;
        }
        return &v->bmiHeader;
    }
    return NULL;
}

// RGB32 and RGB24 only: GDI draws them on any 9x display, in any colour depth.
HRESULT CDuskRenderer::CheckMediaType(const CMediaType *pmt)
{
    if (*pmt->Type() != MEDIATYPE_Video)
        return E_FAIL;
    if (*pmt->Subtype() != MEDIASUBTYPE_RGB32 && *pmt->Subtype() != MEDIASUBTYPE_RGB24)
        return E_FAIL;
    BITMAPINFOHEADER *bih = header_of(pmt, NULL, NULL, NULL);
    if (!bih || bih->biCompression != BI_RGB || (bih->biBitCount != 32 && bih->biBitCount != 24) ||
        bih->biWidth <= 0 || bih->biHeight == 0)
        return E_FAIL;
    return S_OK;
}

HRESULT CDuskRenderer::SetMediaType(const CMediaType *pmt)
{
    RECT src;
    int arx = 0, ary = 0;
    BITMAPINFOHEADER *bih = header_of(pmt, &src, &arx, &ary);
    if (!bih)
        return E_FAIL;
    int w, h;
    {
        CAutoLock l(&m_lock);
        m_bih = *bih;
        m_bih.biSize = sizeof(BITMAPINFOHEADER);
        int height = m_bih.biHeight < 0 ? -m_bih.biHeight : m_bih.biHeight;
        if (IsRectEmpty(&src))
            SetRect(&src, 0, 0, m_bih.biWidth, height);
        m_src = src;
        w = src.right - src.left;
        h = src.bottom - src.top;
        if (arx <= 0 || ary <= 0)
        {
            arx = w;
            ary = h;
        }
        m_arx = arx;
        m_ary = ary;
        DWORD stride = ((m_bih.biWidth * m_bih.biBitCount / 8) + 3) & ~3u;
        DWORD size = stride * height;
        if (size > m_frameSize)
        {
            if (m_frame)
                HeapFree(GetProcessHeap(), 0, m_frame);
            m_frame = (BYTE *)HeapAlloc(GetProcessHeap(), 0, size);
            m_frameSize = m_frame ? size : 0;
        }
        m_haveFrame = FALSE;
    }
    PostMessageA(m_notify, WM_DUSK_VIDEOSIZE, MAKEWPARAM(w, h), MAKELPARAM(arx > 65535 ? 65535 : arx, ary > 65535 ? 65535 : ary));
    return CBaseVideoRenderer::SetMediaType(pmt);
}

HRESULT CDuskRenderer::DoRenderSample(IMediaSample *pSample)
{
    BYTE *data = NULL;
    if (FAILED(pSample->GetPointer(&data)) || !data)
        return E_POINTER;
    REFERENCE_TIME start = 0, stop = 0;
    BOOL timed = SUCCEEDED(pSample->GetTime(&start, &stop));
    BOOL stepDone = FALSE;
    {
        CAutoLock l(&m_lock);
        if (timed)
        {
            if (m_stepping && start > m_stepFrom)
            {
                m_stepping = FALSE;
                // The player pauses now. The next sample then arrives while
                // paused and would be drawn as the paused frame, making each
                // step two frames: hold it back instead (it is shown by the
                // next step or by Play).
                m_skipFirst = TRUE;
                stepDone = TRUE;
            }
            m_lastStart = start;
            // sample times are stream time: media time = segment start + time x rate
            m_mediaPos = m_pInputPin->CurrentStartTime() + (LONGLONG)(start * m_pInputPin->CurrentRate());
            m_posValid = TRUE;
        }
        DWORD n = (DWORD)pSample->GetActualDataLength();
        if (n > m_frameSize)
            n = m_frameSize;
        if (m_frame && n)
        {
            CopyMemory(m_frame, data, n);
            m_haveFrame = TRUE;
        }
    }
    HDC hdc = GetDC(m_video);
    if (hdc)
    {
        Draw(hdc);
        ReleaseDC(m_video, hdc);
    }
    m_lastFrameTick = GetTickCount();
    if (stepDone)
        PostMessageA(m_notify, WM_DUSK_STEPDONE, 0, 0);
    return S_OK;
}

HRESULT CDuskRenderer::ShouldDrawSampleNow(IMediaSample *pSample, REFERENCE_TIME *ptrStart, REFERENCE_TIME *ptrEnd)
{
    {
        CAutoLock l(&m_lock);
        if (m_stepping)
            return S_OK; // stepping: draw now, don't wait for the clock
    }
    return CBaseVideoRenderer::ShouldDrawSampleNow(pSample, ptrStart, ptrEnd);
}

HRESULT CDuskRenderer::EndOfStream()
{
    HRESULT hr = CBaseVideoRenderer::EndOfStream();
    PostMessageA(m_notify, WM_DUSK_VIDEOEOS, 0, 0);
    return hr;
}

BOOL CDuskRenderer::PicturePos(LONGLONG *pos)
{
    CAutoLock l(&m_lock);
    if (!m_posValid)
        return FALSE;
    *pos = m_mediaPos;
    return TRUE;
}

void CDuskRenderer::BeginStep()
{
    CAutoLock l(&m_lock);
    m_stepFrom = m_lastStart;
    m_stepping = TRUE;
    m_skipFirst = FALSE;
}

void CDuskRenderer::CancelStep()
{
    CAutoLock l(&m_lock);
    m_stepping = FALSE;
    m_skipFirst = FALSE;
}

// Show the first frame while paused (after open, or after a seek).
void CDuskRenderer::OnReceiveFirstSample(IMediaSample *pSample)
{
    {
        CAutoLock l(&m_lock);
        if (m_skipFirst)
        {
            m_skipFirst = FALSE;
            return;
        }
    }
    DoRenderSample(pSample);
}

HRESULT CDuskRenderer::BeginFlush()
{
    {
        CAutoLock l(&m_lock);
        m_skipFirst = FALSE; // a seek: show its first frame
        m_posValid = FALSE;
        m_flushes++;
    }
    return CBaseVideoRenderer::BeginFlush();
}

void CDuskRenderer::DestRect(const RECT &client, RECT *out)
{
    int cw = client.right - client.left, ch = client.bottom - client.top;
    int ax = m_arx, ay = m_ary;
    if (m_mode == 1)
    {
        ax = m_fixx;
        ay = m_fixy;
    }
    if (m_mode == 2 || ax <= 0 || ay <= 0 || cw <= 0 || ch <= 0)
    {
        *out = client;
        return;
    }
    int w = cw, h = MulDiv(cw, ay, ax);
    if (h > ch)
    {
        h = ch;
        w = MulDiv(ch, ax, ay);
    }
    out->left = client.left + (cw - w) / 2;
    out->top = client.top + (ch - h) / 2;
    out->right = out->left + w;
    out->bottom = out->top + h;
}

void CDuskRenderer::Draw(HDC hdc)
{
    CAutoLock l(&m_lock);
    RECT client, dst;
    GetClientRect(m_video, &client);
    if (!m_haveFrame || !m_frame)
    {
        FillRect(hdc, &client, (HBRUSH)GetStockObject(BLACK_BRUSH));
        return;
    }
    DestRect(client, &dst);
    // black bars around the picture
    HBRUSH black = (HBRUSH)GetStockObject(BLACK_BRUSH);
    RECT r;
    SetRect(&r, client.left, client.top, client.right, dst.top);
    FillRect(hdc, &r, black);
    SetRect(&r, client.left, dst.bottom, client.right, client.bottom);
    FillRect(hdc, &r, black);
    SetRect(&r, client.left, dst.top, dst.left, dst.bottom);
    FillRect(hdc, &r, black);
    SetRect(&r, dst.right, dst.top, client.right, dst.bottom);
    FillRect(hdc, &r, black);

    int height = m_bih.biHeight < 0 ? -m_bih.biHeight : m_bih.biHeight;
    int sw = m_src.right - m_src.left, sh = m_src.bottom - m_src.top;
    // StretchDIBits counts YSrc from the bottom row of a bottom-up DIB
    int sy = m_bih.biHeight > 0 ? height - m_src.bottom : m_src.top;
    int dw = dst.right - dst.left, dh = dst.bottom - dst.top;
    if (m_subs && !m_subs->IsEmpty() && dw > 0 && dh > 0)
    {
        // picture and subtitles put together off screen, then copied in one
        // go: drawn straight onto the window the text would flicker
        if (!m_memDC || m_memW != dw || m_memH != dh)
        {
            if (m_memDC)
            {
                SelectObject(m_memDC, m_memOld);
                DeleteObject(m_memBmp);
                DeleteDC(m_memDC);
            }
            m_memDC = CreateCompatibleDC(hdc);
            m_memBmp = CreateCompatibleBitmap(hdc, dw, dh);
            m_memOld = (HBITMAP)SelectObject(m_memDC, m_memBmp);
            m_memW = dw;
            m_memH = dh;
        }
        SetStretchBltMode(m_memDC, COLORONCOLOR);
        StretchDIBits(m_memDC, 0, 0, dw, dh, m_src.left, sy, sw, sh, m_frame, (BITMAPINFO *)&m_bih, DIB_RGB_COLORS,
                      SRCCOPY);
        RECT area = {0, 0, dw, dh};
        m_subs->Draw(m_memDC, area, m_mediaPos - m_subDelay);
        BitBlt(hdc, dst.left, dst.top, dw, dh, m_memDC, 0, 0, SRCCOPY);
        return;
    }
    SetStretchBltMode(hdc, COLORONCOLOR); // HALFTONE does not exist on 9x
    StretchDIBits(hdc, dst.left, dst.top, dw, dh, m_src.left, sy, sw, sh, m_frame, (BITMAPINFO *)&m_bih,
                  DIB_RGB_COLORS, SRCCOPY);
}

void CDuskRenderer::Paint(HDC hdc)
{
    Draw(hdc);
}

void CDuskRenderer::SetAspectMode(int mode, int arx, int ary)
{
    {
        CAutoLock l(&m_lock);
        m_mode = mode;
        if (arx > 0 && ary > 0)
        {
            m_fixx = arx;
            m_fixy = ary;
        }
    }
    InvalidateRect(m_video, NULL, FALSE);
}

void CDuskRenderer::GetVideoSize(int *w, int *h, int *arx, int *ary)
{
    CAutoLock l(&m_lock);
    *w = m_src.right - m_src.left;
    *h = m_src.bottom - m_src.top;
    *arx = m_mode == 1 ? m_fixx : m_arx;
    *ary = m_mode == 1 ? m_fixy : m_ary;
}

BOOL CDuskRenderer::HasFrame()
{
    CAutoLock l(&m_lock);
    return m_haveFrame;
}
