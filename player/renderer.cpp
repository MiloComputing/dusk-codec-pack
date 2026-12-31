// Dusk Player's GDI video renderer. See renderer.h.
#include "renderer.h"
#include <dvdmedia.h>
#include <math.h>

static const GUID CLSID_DuskRenderer = {0x3c1f5a7e, 0x2b6d, 0x4e8a, {0x9d, 0x41, 0x7a, 0x52, 0x0e, 0x6b, 0x13, 0xd9}};

CDuskRenderer::CDuskRenderer(HWND video, HWND notify, HRESULT *phr)
    : CBaseVideoRenderer(CLSID_DuskRenderer, NAME("Dusk Video Renderer"), NULL, phr), m_video(video),
      m_notify(notify), m_arx(0), m_ary(0), m_mode(0), m_fixx(4), m_fixy(3), m_frame(NULL), m_frameSize(0),
      m_haveFrame(FALSE), m_lastFrameTick(0), m_mediaPos(0), m_flushes(0), m_posValid(FALSE), m_stepping(FALSE), m_skipFirst(FALSE), m_lastStart(0), m_stepFrom(0),
      m_subs(NULL), m_subDelay(0), m_memDC(NULL), m_memBmp(NULL), m_memOld(NULL), m_memW(0), m_memH(0),
      m_bri(0), m_con(0), m_hue(0), m_sat(0), m_adjOn(FALSE), m_matOn(FALSE), m_adj(NULL), m_adjSize(0)
{
    for (int i = 0; i < 256; i++)
        m_lut[i] = (BYTE)i;
    ZeroMemory(&m_bih, sizeof m_bih);
    SetRectEmpty(&m_src);
}

CDuskRenderer::~CDuskRenderer()
{
    if (m_frame)
        HeapFree(GetProcessHeap(), 0, m_frame);
    if (m_adj)
        HeapFree(GetProcessHeap(), 0, m_adj);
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
            if (m_adjOn)
                Adjust();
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
        StretchDIBits(m_memDC, 0, 0, dw, dh, m_src.left, sy, sw, sh, Picture(), (BITMAPINFO *)&m_bih, DIB_RGB_COLORS,
                      SRCCOPY);
        RECT area = {0, 0, dw, dh};
        m_subs->Draw(m_memDC, area, m_mediaPos - m_subDelay);
        BitBlt(hdc, dst.left, dst.top, dw, dh, m_memDC, 0, 0, SRCCOPY);
        return;
    }
    SetStretchBltMode(hdc, COLORONCOLOR); // HALFTONE does not exist on 9x
    StretchDIBits(hdc, dst.left, dst.top, dw, dh, m_src.left, sy, sw, sh, Picture(), (BITMAPINFO *)&m_bih,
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

// ---- colour controls ----
// Brightness and contrast work on each channel through a table (cheap on a
// Pentium III); hue and saturation turn and scale the colour around the grey
// of the same brightness (BT.601 weights), one 3x3 matrix per pixel, only
// while one of them is in use.
void CDuskRenderer::SetColor(int brightness, int contrast, int hue, int saturation)
{
    {
        CAutoLock l(&m_lock);
        m_bri = brightness;
        m_con = contrast;
        m_hue = hue;
        m_sat = saturation;
        double c = (contrast + 100) / 100.0, b = brightness * 1.28;
        for (int i = 0; i < 256; i++)
        {
            double v = (i - 128) * c + 128 + b;
            m_lut[i] = (BYTE)(v < 0 ? 0 : v > 255 ? 255 : (int)(v + 0.5));
        }
        m_matOn = hue != 0 || saturation != 0;
        if (m_matOn)
        {
            const double wr = 0.299, wg = 0.587, wb = 0.114;
            double a = hue * 3.14159265358979 / 180, sa = (saturation + 100) / 100.0;
            double cs = cos(a) * sa, sn = sin(a) * sa;
            // each column: where a pure red, green or blue input goes
            for (int k = 0; k < 3; k++)
            {
                double r = k == 0, g = k == 1, bl = k == 2;
                double y = wr * r + wg * g + wb * bl, u = bl - y, v = r - y;
                double u2 = u * cs - v * sn, v2 = u * sn + v * cs;
                double ro = y + v2, bo = y + u2, go = y - (wr * v2 + wb * u2) / wg;
                m_mat[0 + k] = (int)(ro * 65536 + (ro < 0 ? -0.5 : 0.5));
                m_mat[3 + k] = (int)(go * 65536 + (go < 0 ? -0.5 : 0.5));
                m_mat[6 + k] = (int)(bo * 65536 + (bo < 0 ? -0.5 : 0.5));
            }
        }
        m_adjOn = brightness || contrast || m_matOn;
        if (m_adjOn && m_haveFrame)
            Adjust();
    }
    InvalidateRect(m_video, NULL, FALSE);
}

static inline BYTE clamp8(int v)
{
    return (BYTE)(v < 0 ? 0 : v > 255 ? 255 : v);
}

void CDuskRenderer::Adjust() // m_lock held
{
    if (!m_frame || !m_frameSize)
        return;
    if (m_adjSize < m_frameSize)
    {
        if (m_adj)
            HeapFree(GetProcessHeap(), 0, m_adj);
        m_adj = (BYTE *)HeapAlloc(GetProcessHeap(), 0, m_frameSize);
        m_adjSize = m_adj ? m_frameSize : 0;
        if (!m_adj)
            return;
    }
    int bpp = m_bih.biBitCount / 8, width = m_bih.biWidth;
    int height = m_bih.biHeight < 0 ? -m_bih.biHeight : m_bih.biHeight;
    DWORD stride = ((width * bpp) + 3) & ~3u;
    const BYTE *lut = m_lut;
    const int *m = m_mat;
    for (int y = 0; y < height; y++)
    {
        const BYTE *s = m_frame + y * stride;
        BYTE *d = m_adj + y * stride;
        if (!m_matOn)
        {
            for (int x = 0; x < width; x++, s += bpp, d += bpp)
            {
                d[0] = lut[s[0]];
                d[1] = lut[s[1]];
                d[2] = lut[s[2]];
            }
            continue;
        }
        for (int x = 0; x < width; x++, s += bpp, d += bpp)
        {
            int b = lut[s[0]], g = lut[s[1]], r = lut[s[2]];
            d[2] = clamp8((m[0] * r + m[1] * g + m[2] * b + 32768) >> 16);
            d[1] = clamp8((m[3] * r + m[4] * g + m[5] * b + 32768) >> 16);
            d[0] = clamp8((m[6] * r + m[7] * g + m[8] * b + 32768) >> 16);
        }
    }
}

const BYTE *CDuskRenderer::Picture() // m_lock held
{
    return m_adjOn && m_adj ? m_adj : m_frame;
}

BOOL CDuskRenderer::GrabFrame(BYTE **rgb, int *w, int *h)
{
    CAutoLock l(&m_lock);
    *rgb = NULL;
    if (!m_haveFrame || !m_frame)
        return FALSE;
    const BYTE *pic = Picture();
    int bpp = m_bih.biBitCount / 8;
    int height = m_bih.biHeight < 0 ? -m_bih.biHeight : m_bih.biHeight;
    DWORD stride = ((m_bih.biWidth * bpp) + 3) & ~3u;
    int sw = m_src.right - m_src.left, sh = m_src.bottom - m_src.top;
    if (sw <= 0 || sh <= 0)
        return FALSE;
    // the width the picture is shown at for this height
    int ax = m_mode == 1 ? m_fixx : m_arx, ay = m_mode == 1 ? m_fixy : m_ary;
    int ow = sw;
    if (m_mode != 2 && ax > 0 && ay > 0)
        ow = MulDiv(sh, ax, ay);
    if (ow < 1 || ow > 8192)
        ow = sw;
    DWORD ostride = (DWORD)ow * 3;
    BYTE *out = (BYTE *)HeapAlloc(GetProcessHeap(), 0, ostride * sh);
    if (!out)
        return FALSE;
    for (int y = 0; y < sh; y++)
    {
        int row = m_bih.biHeight > 0 ? height - 1 - (m_src.top + y) : m_src.top + y;
        const BYTE *s = pic + row * stride + m_src.left * bpp;
        BYTE *d = out + y * ostride;
        for (int x = 0; x < ow; x++, d += 3)
        {
            // linear between the two nearest source pixels, 8-bit fraction
            int fx = ow == sw ? x << 8 : (int)(((LONGLONG)x * 2 + 1) * sw * 128 / ow) - 128;
            if (fx < 0)
                fx = 0;
            int x0 = fx >> 8, f = fx & 255, x1 = x0 + 1 < sw ? x0 + 1 : x0;
            const BYTE *p0 = s + x0 * bpp, *p1 = s + x1 * bpp;
            d[0] = (BYTE)((p0[2] * (256 - f) + p1[2] * f) >> 8); // R
            d[1] = (BYTE)((p0[1] * (256 - f) + p1[1] * f) >> 8);
            d[2] = (BYTE)((p0[0] * (256 - f) + p1[0] * f) >> 8);
        }
    }
    *rgb = out;
    *w = ow;
    *h = sh;
    return TRUE;
}
