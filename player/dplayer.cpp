// Dusk Player: a DirectShow media player for Windows 98/Me, part of Dusk
// Codec Pack. Plain Win32 (ANSI windows, no MFC). Its layout, menus, command
// IDs and default keys follow MPC-HC (GPL v3); the code is Dusk's own.
//
// Video goes through Dusk's GDI renderer (renderer.cpp), never through
// DirectDraw. Audio goes to the DirectSound renderer DirectShow picks.
//
// Usage: DPLAYER [file]
// Copyright (C) 2026 Milo Software. GPL v3 or later.
#include <streams.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <olectl.h>
#include <stdio.h>
#include <math.h>
#include <string>
#include <vector>
#include <algorithm>
#include "renderer.h"
#include "resource.h"

#define APPNAME "Dusk Player"
#define REGKEY "Software\\Dusk\\Player"
#define WM_GRAPHNOTIFY (WM_APP + 1)
#define WM_DUSK_OPENDONE (WM_APP + 5) // wParam = HRESULT of RenderFile
#define TIMER_UI 1

enum { IDC_SEEK = 2001, IDC_VOLUME = 2004, IDC_STATUSBAR };

// ---- state ----
static HINSTANCE g_inst;
static HWND g_main, g_video, g_seek, g_toolbar, g_mutebar, g_volume, g_status;
static double g_rate = 1.0;
static HMENU g_menu;
static std::string g_file;
static std::vector<std::string> g_recent;

static IGraphBuilder *g_graph;
static IMediaControl *g_control;
static IMediaSeeking *g_seeking;
static IMediaEventEx *g_events;
static IBasicAudio *g_audio;
static CDuskRenderer *g_renderer; // NULL when the file has no video
static LONGLONG g_duration;       // 100 ns units
static BOOL g_seekDragging;

static int g_volumePct = 80;
static BOOL g_muted;
static BOOL g_showSeek = TRUE, g_showControls = TRUE, g_showStatus = TRUE;
static BOOL g_fullscreen;
static RECT g_restoreRect;
static LONG g_restoreStyle;
static int g_onTop;      // 0 default, 1 always, 2 while playing
static int g_frameMode;  // 0 from inside (DAR), 1 stretch
static int g_aspect;     // 0 DAR, 1 4:3, 2 16:9
static BOOL g_repeat;
static int g_zoomSel; // 0 auto fit, else percent: checked in View > Zoom, used for new files
static BOOL g_multiInstance;  // MPC-HC's default: one player for every file
static int g_winX = CW_USEDEFAULT, g_winY = CW_USEDEFAULT;

// open in progress (RenderFile runs on a worker thread so the window keeps
// painting and answering while a slow file opens)
static HANDLE g_openThread;
static std::string g_opening;
// end of file: Windows' EC_COMPLETE waits for every renderer, and a slow
// sound path can deliver it long after the picture has ended
static BOOL g_videoEOS, g_ended;
static LONGLONG g_endPos; // the time shown once finished
static int g_eosTicks;
static BOOL g_closing;
static int g_endTicks;    // UI ticks with the clock at the end and no end notice
static BOOL g_stoppedUI;  // "Stopped": MPC-HC style, the graph stays paused at 0:00
static BOOL g_starting;   // Play pressed, the clock has not moved yet
static LONGLONG g_startPos;
static DWORD g_startTick;

// ---- small helpers ----
static void msgbox(const char *text, UINT icon = MB_ICONEXCLAMATION)
{
    MessageBoxA(g_main, text, APPNAME, MB_OK | icon);
}

static std::wstring widen(const std::string &s)
{
    int n = MultiByteToWideChar(CP_ACP, 0, s.c_str(), -1, NULL, 0);
    std::wstring w(n > 0 ? n - 1 : 0, L'\0');
    if (n > 1)
        MultiByteToWideChar(CP_ACP, 0, s.c_str(), -1, &w[0], n);
    return w;
}

static std::string narrow(const WCHAR *w)
{
    int n = WideCharToMultiByte(CP_ACP, 0, w, -1, NULL, 0, NULL, NULL);
    std::string s(n > 0 ? n - 1 : 0, '\0');
    if (n > 1)
        WideCharToMultiByte(CP_ACP, 0, w, -1, &s[0], n, NULL, NULL);
    return s;
}

static void format_time(LONGLONG t, char *out, size_t size)
{
    LONGLONG s = t / 10000000;
    _snprintf(out, size, "%02d:%02d:%02d", (int)(s / 3600), (int)(s / 60 % 60), (int)(s % 60));
    out[size - 1] = 0;
}

static std::string exe_dir()
{
    char p[MAX_PATH];
    GetModuleFileNameA(NULL, p, sizeof p);
    char *s = strrchr(p, '\\');
    if (s)
        *s = 0;
    return p;
}

// ---- settings (HKCU\Software\Dusk\Player) ----
static DWORD reg_dword(HKEY k, const char *name, DWORD def)
{
    DWORD v = def, size = sizeof v, type = 0;
    if (RegQueryValueExA(k, name, NULL, &type, (BYTE *)&v, &size) != ERROR_SUCCESS || type != REG_DWORD)
        v = def;
    return v;
}

static void load_settings()
{
    HKEY k;
    if (RegOpenKeyExA(HKEY_CURRENT_USER, REGKEY, 0, KEY_READ, &k) != ERROR_SUCCESS)
        return;
    g_volumePct = (int)reg_dword(k, "Volume", 80);
    if (g_volumePct > 100)
        g_volumePct = 100;
    g_showSeek = reg_dword(k, "ShowSeekBar", 1);
    g_showControls = reg_dword(k, "ShowControls", 1);
    g_showStatus = reg_dword(k, "ShowStatus", 1);
    g_onTop = (int)reg_dword(k, "OnTop", 0) % 3;
    g_multiInstance = reg_dword(k, "MultipleInstances", 0);
    g_zoomSel = (int)reg_dword(k, "Zoom", 0);
    if (g_zoomSel != 50 && g_zoomSel != 100 && g_zoomSel != 200)
        g_zoomSel = 0;
    {
        int x = (int)reg_dword(k, "WindowX", 0x80000000), y = (int)reg_dword(k, "WindowY", 0x80000000);
        // only if the saved corner is on the current screen
        if (x != (int)0x80000000 && y != (int)0x80000000 && x > -32 && y > -32 &&
            x < GetSystemMetrics(SM_CXSCREEN) - 64 && y < GetSystemMetrics(SM_CYSCREEN) - 64)
        {
            g_winX = x;
            g_winY = y;
        }
    }
    for (int i = 0; i < 10; i++)
    {
        char name[16], path[MAX_PATH];
        DWORD size = sizeof path, type = 0;
        _snprintf(name, sizeof name, "File%d", i);
        if (RegQueryValueExA(k, name, NULL, &type, (BYTE *)path, &size) == ERROR_SUCCESS && type == REG_SZ && path[0])
            g_recent.push_back(path);
    }
    RegCloseKey(k);
}

static void save_settings()
{
    HKEY k;
    DWORD disp;
    if (RegCreateKeyExA(HKEY_CURRENT_USER, REGKEY, 0, NULL, 0, KEY_WRITE, NULL, &k, &disp) != ERROR_SUCCESS)
        return;
    DWORD v;
    v = g_volumePct; RegSetValueExA(k, "Volume", 0, REG_DWORD, (BYTE *)&v, sizeof v);
    v = g_showSeek; RegSetValueExA(k, "ShowSeekBar", 0, REG_DWORD, (BYTE *)&v, sizeof v);
    v = g_showControls; RegSetValueExA(k, "ShowControls", 0, REG_DWORD, (BYTE *)&v, sizeof v);
    v = g_showStatus; RegSetValueExA(k, "ShowStatus", 0, REG_DWORD, (BYTE *)&v, sizeof v);
    v = g_onTop; RegSetValueExA(k, "OnTop", 0, REG_DWORD, (BYTE *)&v, sizeof v);
    v = g_multiInstance; RegSetValueExA(k, "MultipleInstances", 0, REG_DWORD, (BYTE *)&v, sizeof v);
    v = g_zoomSel; RegSetValueExA(k, "Zoom", 0, REG_DWORD, (BYTE *)&v, sizeof v);
    if (g_main && !g_fullscreen)
    {
        WINDOWPLACEMENT wp;
        wp.length = sizeof wp;
        if (GetWindowPlacement(g_main, &wp))
        {
            v = (DWORD)wp.rcNormalPosition.left; RegSetValueExA(k, "WindowX", 0, REG_DWORD, (BYTE *)&v, sizeof v);
            v = (DWORD)wp.rcNormalPosition.top; RegSetValueExA(k, "WindowY", 0, REG_DWORD, (BYTE *)&v, sizeof v);
        }
    }
    for (int i = 0; i < 10; i++)
    {
        char name[16];
        _snprintf(name, sizeof name, "File%d", i);
        if (i < (int)g_recent.size())
            RegSetValueExA(k, name, 0, REG_SZ, (const BYTE *)g_recent[i].c_str(), (DWORD)g_recent[i].size() + 1);
        else
            RegDeleteValueA(k, name);
    }
    RegCloseKey(k);
}

static void add_recent(const std::string &path)
{
    for (size_t i = 0; i < g_recent.size(); i++)
        if (!lstrcmpiA(g_recent[i].c_str(), path.c_str()))
        {
            g_recent.erase(g_recent.begin() + i);
            break;
        }
    g_recent.insert(g_recent.begin(), path);
    if (g_recent.size() > 10)
        g_recent.resize(10);
}

// ---- menus ----
static HMENU find_submenu(HMENU menu, UINT anyId)
{
    // the popup that contains the item anyId
    int n = GetMenuItemCount(menu);
    for (int i = 0; i < n; i++)
    {
        HMENU sub = GetSubMenu(menu, i);
        if (!sub)
            continue;
        if (GetMenuState(sub, anyId, MF_BYCOMMAND) != (UINT)-1)
        {
            HMENU deeper = find_submenu(sub, anyId);
            return deeper ? deeper : sub;
        }
    }
    return NULL;
}

static void clear_menu(HMENU m)
{
    while (GetMenuItemCount(m) > 0)
        DeleteMenu(m, 0, MF_BYPOSITION);
}

static HMENU g_recentMenu, g_audioMenu, g_filterMenu;
static HMENU g_popup;     // the right-click menu
static HBITMAP g_logo;    // shown when no video is open

static void build_recent_menu()
{
    clear_menu(g_recentMenu);
    if (g_recent.empty())
        AppendMenuA(g_recentMenu, MF_STRING | MF_GRAYED, ID_RECENT_FILES, "(none)");
    for (size_t i = 0; i < g_recent.size(); i++)
    {
        char label[MAX_PATH + 8];
        _snprintf(label, sizeof label, "&%d %s", (int)(i + 1) % 10, g_recent[i].c_str());
        label[sizeof label - 1] = 0;
        AppendMenuA(g_recentMenu, MF_STRING, ID_RECENT_FIRST + (UINT)i, label);
    }
}

// The filter that offers IAMStreamSelect (Dusk Splitter does).
static IAMStreamSelect *stream_select()
{
    if (!g_graph)
        return NULL;
    IEnumFilters *e = NULL;
    IBaseFilter *f = NULL;
    IAMStreamSelect *ss = NULL;
    if (FAILED(g_graph->EnumFilters(&e)))
        return NULL;
    while (!ss && e->Next(1, &f, NULL) == S_OK)
    {
        f->QueryInterface(IID_IAMStreamSelect, (void **)&ss);
        f->Release();
    }
    e->Release();
    return ss;
}

struct AudioItem
{
    long index;
    std::string name;
    BOOL selected;
};

static std::vector<AudioItem> audio_tracks()
{
    std::vector<AudioItem> out;
    IAMStreamSelect *ss = stream_select();
    if (!ss)
        return out;
    DWORD count = 0;
    ss->Count(&count);
    for (long i = 0; i < (long)count; i++)
    {
        AM_MEDIA_TYPE *mt = NULL;
        DWORD flags = 0, group = 0;
        WCHAR *name = NULL;
        if (FAILED(ss->Info(i, &mt, &flags, NULL, &group, &name, NULL, NULL)))
            continue;
        BOOL audio = mt && mt->majortype == MEDIATYPE_Audio;
        if (audio)
        {
            AudioItem a;
            a.index = i;
            a.name = name ? narrow(name) : "Track";
            a.selected = (flags & (AMSTREAMSELECTINFO_ENABLED | AMSTREAMSELECTINFO_EXCLUSIVE)) != 0;
            out.push_back(a);
        }
        if (mt)
            DeleteMediaType(mt);
        if (name)
            CoTaskMemFree(name);
    }
    ss->Release();
    return out;
}

static void build_audio_menu()
{
    clear_menu(g_audioMenu);
    std::vector<AudioItem> t = audio_tracks();
    if (t.empty())
        AppendMenuA(g_audioMenu, MF_STRING | MF_GRAYED, ID_AUDIOS, "(none)");
    for (size_t i = 0; i < t.size() && i < 64; i++)
        AppendMenuA(g_audioMenu, MF_STRING | (t[i].selected ? MF_CHECKED : 0), ID_AUDIO_FIRST + (UINT)i,
                    t[i].name.c_str());
}

static void select_audio(size_t n)
{
    std::vector<AudioItem> t = audio_tracks();
    IAMStreamSelect *ss = stream_select();
    if (ss && n < t.size())
        ss->Enable(t[n].index, AMSTREAMSELECTENABLE_ENABLE);
    if (ss)
        ss->Release();
}

static void next_audio()
{
    std::vector<AudioItem> t = audio_tracks();
    for (size_t i = 0; i < t.size(); i++)
        if (t[i].selected)
        {
            select_audio((i + 1) % t.size());
            return;
        }
}

static std::vector<IBaseFilter *> graph_filters()
{
    std::vector<IBaseFilter *> out;
    IEnumFilters *e = NULL;
    IBaseFilter *f = NULL;
    if (g_graph && SUCCEEDED(g_graph->EnumFilters(&e)))
    {
        while (e->Next(1, &f, NULL) == S_OK)
            out.push_back(f);
        e->Release();
    }
    std::reverse(out.begin(), out.end()); // source first
    return out;
}

static void build_filter_menu()
{
    clear_menu(g_filterMenu);
    std::vector<IBaseFilter *> fs = graph_filters();
    if (fs.empty())
        AppendMenuA(g_filterMenu, MF_STRING | MF_GRAYED, ID_FILTERS, "(none)");
    for (size_t i = 0; i < fs.size(); i++)
    {
        FILTER_INFO fi;
        std::string name = "Filter";
        if (SUCCEEDED(fs[i]->QueryFilterInfo(&fi)))
        {
            name = narrow(fi.achName);
            if (fi.pGraph)
                fi.pGraph->Release();
        }
        ISpecifyPropertyPages *pp = NULL;
        BOOL hasPages = SUCCEEDED(fs[i]->QueryInterface(IID_ISpecifyPropertyPages, (void **)&pp));
        if (pp)
            pp->Release();
        if (i < 64)
            AppendMenuA(g_filterMenu, MF_STRING | (hasPages ? 0 : MF_GRAYED), ID_FILTER_FIRST + (UINT)i, name.c_str());
        fs[i]->Release();
    }
}

static void show_filter_pages(size_t n)
{
    std::vector<IBaseFilter *> fs = graph_filters();
    if (n < fs.size())
    {
        ISpecifyPropertyPages *pp = NULL;
        if (SUCCEEDED(fs[n]->QueryInterface(IID_ISpecifyPropertyPages, (void **)&pp)))
        {
            CAUUID pages = {0, NULL};
            if (SUCCEEDED(pp->GetPages(&pages)) && pages.cElems)
            {
                IUnknown *unk = fs[n];
                FILTER_INFO fi;
                fi.achName[0] = 0;
                fs[n]->QueryFilterInfo(&fi);
                if (fi.pGraph)
                    fi.pGraph->Release();
                OleCreatePropertyFrame(g_main, 0, 0, fi.achName, 1, &unk, pages.cElems, pages.pElems, 0, 0, NULL);
                CoTaskMemFree(pages.pElems);
            }
            pp->Release();
        }
    }
    for (size_t i = 0; i < fs.size(); i++)
        fs[i]->Release();
}

static void update_checks()
{
    CheckMenuItem(g_menu, ID_VIEW_SEEKER, g_showSeek ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(g_menu, ID_VIEW_CONTROLS, g_showControls ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(g_menu, ID_VIEW_STATUS, g_showStatus ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(g_menu, ID_VIEW_FULLSCREEN, g_fullscreen ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(g_menu, ID_ONTOP_DEFAULT, g_onTop == 0 ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(g_menu, ID_ONTOP_ALWAYS, g_onTop == 1 ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(g_menu, ID_ONTOP_WHILEPLAYING, g_onTop == 2 ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(g_menu, ID_VIEW_VF_FROMINSIDE, g_frameMode == 0 ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(g_menu, ID_VIEW_VF_STRETCH, g_frameMode == 1 ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(g_menu, ID_ASPECTRATIO_DAR, g_aspect == 0 ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(g_menu, ID_ASPECTRATIO_4_3, g_aspect == 1 ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(g_menu, ID_ASPECTRATIO_16_9, g_aspect == 2 ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(g_menu, ID_PLAY_REPEAT_ONEFILE, g_repeat ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(g_menu, ID_VOLUME_MUTE, g_muted ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(g_menu, ID_VIEW_ZOOM_50, g_zoomSel == 50 ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(g_menu, ID_VIEW_ZOOM_100, g_zoomSel == 100 ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(g_menu, ID_VIEW_ZOOM_200, g_zoomSel == 200 ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(g_menu, ID_VIEW_ZOOM_AUTOFIT, g_zoomSel == 0 ? MF_CHECKED : MF_UNCHECKED);
}

// ---- layout ----
#define CTRL_H 28
#define SEEK_H 22

// ---- MPC-HC's classic look: seek bar, volume wedge, status bar ----
// Translated from MPC-HC's PlayerSeekBar.cpp and VolumeCtrl.cpp (classic,
// non-themed drawing paths), GPL v3.

static void fill_solid(HDC dc, int x, int y, int cx, int cy, COLORREF c)
{
    RECT r = {x, y, x + cx, y + cy};
    SetBkColor(dc, c);
    ExtTextOutA(dc, 0, 0, ETO_OPAQUE, &r, NULL, 0, NULL); // MFC's FillSolidRect
}

static void fill_rect(HDC dc, const RECT &r, COLORREF c)
{
    fill_solid(dc, r.left, r.top, r.right - r.left, r.bottom - r.top, c);
}

// MFC's CDC::Draw3dRect
static void draw3d(HDC dc, const RECT &r, COLORREF tl, COLORREF br)
{
    int x = r.left, y = r.top, cx = r.right - r.left, cy = r.bottom - r.top;
    fill_solid(dc, x, y, cx - 1, 1, tl);
    fill_solid(dc, x, y, 1, cy - 1, tl);
    fill_solid(dc, x + cx - 1, y, 1, cy, br);
    fill_solid(dc, x, y + cy - 1, cx, 1, br);
}

static void deflate(RECT &r, int l, int t, int rr, int b)
{
    r.left += l;
    r.top += t;
    r.right -= rr;
    r.bottom -= b;
}

// The seek bar: a sunken white channel and MPC-HC's raised thumb with a
// window onto the channel. It answers TBM_SETPOS/TBM_GETPOS/TBM_SETRANGEMAX
// and sends WM_HSCROLL (TB_THUMBTRACK while dragging, TB_ENDTRACK on
// release) like a trackbar, so the rest of the player treats it as one.
#define SEEK_DRAGGER_OVERLAP 5
struct SeekBar
{
    LONG pos, max;
    BOOL drag;
};
static SeekBar g_sb = {0, 1000, FALSE};

static RECT seek_channel(HWND hwnd)
{
    RECT r;
    GetClientRect(hwnd, &r);
    r.top += 1;
    r.bottom += 2; // ADD_TO_BOTTOM_WITHOUT_CONTROLBAR when the controls follow
    deflate(r, 8, 8, 8, 8);
    if (r.bottom <= r.top)
        r.bottom = r.top + 1;
    return r;
}

static RECT seek_thumb(HWND hwnd)
{
    RECT ch = seek_channel(hwnd);
    int w = ch.right - ch.left;
    int x = ch.left + (g_sb.max > 0 ? MulDiv(g_sb.pos, w, g_sb.max) : 0);
    int sy = SEEK_DRAGGER_OVERLAP, sx = (ch.bottom - ch.top) / 2 + sy;
    RECT r = {x + 1 - sx, ch.top - sy, x + sx, ch.bottom + sy};
    return r;
}

static void seek_paint(HWND hwnd, HDC hdc)
{
    COLORREF white = GetSysColor(COLOR_WINDOW), shadow = GetSysColor(COLOR_3DSHADOW),
             light = GetSysColor(COLOR_3DHILIGHT), bkg = GetSysColor(COLOR_BTNFACE);
    BOOL enabled = IsWindowEnabled(hwnd);
    RECT client;
    GetClientRect(hwnd, &client);
    // draw into a bitmap first: no flicker while playing
    HDC dc = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, client.right, client.bottom);
    HGDIOBJ old = SelectObject(dc, bmp);
    fill_rect(dc, client, bkg);
    // channel
    RECT ch = seek_channel(hwnd);
    fill_rect(dc, ch, enabled ? white : bkg);
    RECT f = ch;
    deflate(f, -1, -1, -1, -1);
    draw3d(dc, f, shadow, light);
    // thumb
    RECT r = seek_thumb(hwnd), ri = r;
    deflate(ri, 3, enabled ? 5 : 4, 3, enabled ? 5 : 4); // GetInnerThumbRect
    // enabled: the window is white, one row taller than ri, with black
    // centre marks; disabled: the channel shows through ri
    RECT win = ri;
    if (enabled)
        deflate(win, 0, -1, 0, -1);
    int saved = SaveDC(dc);
    ExcludeClipRect(dc, win.left, win.top, win.right, win.bottom);
    RECT t = r;
    draw3d(dc, t, light, RGB(0, 0, 0));
    deflate(t, 0, 0, 1, 1);
    draw3d(dc, t, light, shadow);
    deflate(t, 1, 1, 1, 1);
    fill_rect(dc, t, bkg);
    RECT fw = win;
    deflate(fw, -1, -1, -1, -1);
    draw3d(dc, fw, shadow, bkg); // sunken frame around the window
    RestoreDC(dc, saved);
    if (enabled)
    {
        fill_rect(dc, win, white);
        int cx = (win.left + win.right) / 2;
        SetPixel(dc, cx, win.top, RGB(0, 0, 0));
        SetPixel(dc, cx, win.bottom - 1, RGB(0, 0, 0));
    }
    BitBlt(hdc, 0, 0, client.right, client.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, old);
    DeleteObject(bmp);
    DeleteDC(dc);
}

static LONG seek_pos_from_x(HWND hwnd, int x)
{
    RECT ch = seek_channel(hwnd);
    int w = ch.right - ch.left;
    if (w <= 0)
        return 0;
    LONG p = MulDiv(x - ch.left, g_sb.max, w);
    return p < 0 ? 0 : p > g_sb.max ? g_sb.max : p;
}

static LRESULT CALLBACK seek_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg)
    {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        seek_paint(hwnd, hdc);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_ENABLE:
    case WM_SIZE:
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    case TBM_SETPOS:
        if (!g_sb.drag && g_sb.pos != (LONG)lp)
        {
            g_sb.pos = (LONG)lp;
            InvalidateRect(hwnd, NULL, FALSE);
        }
        return 0;
    case TBM_GETPOS:
        return g_sb.pos;
    case TBM_SETRANGE:
        g_sb.max = HIWORD(lp) > 0 ? HIWORD(lp) : 1;
        return 0;
    case TBM_SETRANGEMAX:
        g_sb.max = lp > 0 ? (LONG)lp : 1;
        return 0;
    case WM_LBUTTONDOWN:
        if (!IsWindowEnabled(hwnd))
            return 0;
        SetCapture(hwnd);
        g_sb.drag = TRUE;
        // fall through: a click jumps to the point, as in MPC-HC
    case WM_MOUSEMOVE:
        if (g_sb.drag)
        {
            g_sb.pos = seek_pos_from_x(hwnd, (short)LOWORD(lp));
            InvalidateRect(hwnd, NULL, FALSE);
            SendMessageA(GetParent(hwnd), WM_HSCROLL, MAKEWPARAM(TB_THUMBTRACK, g_sb.pos), (LPARAM)hwnd);
        }
        return 0;
    case WM_LBUTTONUP:
    case WM_CAPTURECHANGED:
        if (g_sb.drag)
        {
            g_sb.drag = FALSE;
            if (GetCapture() == hwnd)
                ReleaseCapture();
            SendMessageA(GetParent(hwnd), WM_HSCROLL, MAKEWPARAM(TB_ENDTRACK, 0), (LPARAM)hwnd);
        }
        return 0;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

// Volume: Windows' trackbar, drawn as MPC-HC's wedge with a raised thumb.
static LRESULT volume_customdraw(NMCUSTOMDRAW *cd)
{
    switch (cd->dwDrawStage)
    {
    case CDDS_PREPAINT:
        return CDRF_NOTIFYITEMDRAW;
    case CDDS_ITEMPREPAINT:
        if (cd->dwItemSpec == TBCD_CHANNEL)
        {
            RECT ch, th;
            SendMessageA(g_volume, TBM_GETCHANNELRECT, 0, (LPARAM)&ch);
            SendMessageA(g_volume, TBM_GETTHUMBRECT, 0, (LPARAM)&th);
            RECT r = {ch.left, th.top + 2, ch.right - 2, th.bottom - 2};
            HPEN shadow = CreatePen(PS_SOLID, 1, GetSysColor(COLOR_3DSHADOW));
            HPEN light = CreatePen(PS_SOLID, 1, GetSysColor(COLOR_3DHILIGHT));
            HGDIOBJ old = SelectObject(cd->hdc, light);
            MoveToEx(cd->hdc, r.right, r.top, NULL);
            LineTo(cd->hdc, r.right, r.bottom);
            LineTo(cd->hdc, r.left, r.bottom);
            SelectObject(cd->hdc, shadow);
            LineTo(cd->hdc, r.right, r.top);
            SelectObject(cd->hdc, old);
            DeleteObject(shadow);
            DeleteObject(light);
            return CDRF_SKIPDEFAULT;
        }
        if (cd->dwItemSpec == TBCD_THUMB)
        {
            RECT r = cd->rc;
            r.bottom--;
            r.right--;
            COLORREF bkg = GetSysColor(COLOR_BTNFACE);
            draw3d(cd->hdc, r, GetSysColor(COLOR_3DHILIGHT), RGB(0, 0, 0));
            deflate(r, 0, 0, 1, 1);
            draw3d(cd->hdc, r, GetSysColor(COLOR_3DHILIGHT), GetSysColor(COLOR_3DSHADOW));
            deflate(r, 1, 1, 1, 1);
            fill_rect(cd->hdc, r, bkg);
            SetPixel(cd->hdc, r.left + 7, r.top - 1, bkg);
            return CDRF_SKIPDEFAULT;
        }
        return CDRF_DODEFAULT;
    }
    return CDRF_DODEFAULT;
}

// status bar: state on the left, time on the right (MPC-HC's layout)
static void set_status(const char *text)
{
    SendMessageA(g_status, SB_SETTEXTA, 0, (LPARAM)text);
}

// The time part is drawn by the player (WM_DRAWITEM), right-aligned inside
// its own rectangle, rather than with the status bar's tab alignment.
static char g_timeText[64];

static void set_status_time(const char *text)
{
    if (!strcmp(text, g_timeText))
        return; // unchanged: no repaint (a repaint was caught half done in run 23)
    lstrcpynA(g_timeText, text, sizeof g_timeText);
    SendMessageA(g_status, SB_SETTEXTA, 1 | SBT_OWNERDRAW, (LPARAM)g_timeText);
}

// ---- toolbar (MPC-HC's buttons and default layout) ----
// image index in MPC-HC's buttons16.svg (see its PlayerToolBar.cpp)
enum { IMG_PLAY = 0, IMG_PAUSE = 1, IMG_STOP = 2, IMG_PREV = 3, IMG_NEXT = 4, IMG_DECRATE = 7, IMG_INCRATE = 8,
       IMG_STEP = 9, IMG_SOUND = 24, IMG_MUTED = 25 };

static const struct { int cmd, img; BYTE style; const char *tip; } tb_buttons[] = {
    {ID_PLAY_PLAY, IMG_PLAY, TBSTYLE_CHECKGROUP, "Play"},
    {ID_PLAY_PAUSE, IMG_PAUSE, TBSTYLE_CHECKGROUP, "Pause"},
    {ID_PLAY_STOP, IMG_STOP, TBSTYLE_CHECKGROUP, "Stop"},
    {0, 0, TBSTYLE_SEP, NULL},
    {ID_NAVIGATE_SKIPBACK, IMG_PREV, TBSTYLE_BUTTON, "Previous file"},
    {ID_PLAY_DECRATE, IMG_DECRATE, TBSTYLE_BUTTON, "Decrease speed"},
    {ID_PLAY_INCRATE, IMG_INCRATE, TBSTYLE_BUTTON, "Increase speed"},
    {ID_NAVIGATE_SKIPFORWARD, IMG_NEXT, TBSTYLE_BUTTON, "Next file"},
    {0, 0, TBSTYLE_SEP, NULL},
    {ID_PLAY_FRAMESTEP, IMG_STEP, TBSTYLE_BUTTON, "Frame step"},
};

static HWND make_toolbar(HWND parent, int id)
{
    HWND tb = CreateWindowExA(0, TOOLBARCLASSNAMEA, "",
                              WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | TBSTYLE_FLAT | TBSTYLE_TOOLTIPS | CCS_NORESIZE |
                                  CCS_NODIVIDER | CCS_NOPARENTALIGN,
                              0, 0, 0, 0, parent, (HMENU)(INT_PTR)id, g_inst, NULL);
    SendMessageA(tb, TB_BUTTONSTRUCTSIZE, sizeof(TBBUTTON), 0);
    // 24-bit strips on a magenta mask: works with every 9x comctl32
    HIMAGELIST on = ImageList_LoadImageA(g_inst, MAKEINTRESOURCEA(IDB_TOOLBAR), 16, 0, RGB(255, 0, 255), IMAGE_BITMAP,
                                         LR_CREATEDIBSECTION);
    HIMAGELIST off = ImageList_LoadImageA(g_inst, MAKEINTRESOURCEA(IDB_TOOLBAR_DIS), 16, 0, RGB(255, 0, 255),
                                          IMAGE_BITMAP, LR_CREATEDIBSECTION);
    SendMessageA(tb, TB_SETIMAGELIST, 0, (LPARAM)on);
    SendMessageA(tb, TB_SETDISABLEDIMAGELIST, 0, (LPARAM)off);
    SendMessageA(tb, TB_SETBITMAPSIZE, 0, MAKELONG(16, 16));
    SendMessageA(tb, TB_SETBUTTONSIZE, 0, MAKELONG(23, 22));
    return tb;
}

static void create_toolbars(HWND parent)
{
    g_toolbar = make_toolbar(parent, 2010);
    TBBUTTON b[sizeof tb_buttons / sizeof tb_buttons[0]];
    ZeroMemory(b, sizeof b);
    for (size_t i = 0; i < sizeof tb_buttons / sizeof tb_buttons[0]; i++)
    {
        b[i].iBitmap = tb_buttons[i].style == TBSTYLE_SEP ? 6 : tb_buttons[i].img;
        b[i].idCommand = tb_buttons[i].cmd;
        b[i].fsState = TBSTATE_ENABLED;
        b[i].fsStyle = tb_buttons[i].style;
    }
    SendMessageA(g_toolbar, TB_ADDBUTTONS, sizeof tb_buttons / sizeof tb_buttons[0], (LPARAM)b);
    g_mutebar = make_toolbar(parent, 2011);
    TBBUTTON m;
    ZeroMemory(&m, sizeof m);
    m.iBitmap = IMG_SOUND;
    m.idCommand = ID_VOLUME_MUTE;
    m.fsState = TBSTATE_ENABLED;
    m.fsStyle = TBSTYLE_CHECK;
    SendMessageA(g_mutebar, TB_ADDBUTTONS, 1, (LPARAM)&m);
}

static const char *toolbar_tip(UINT cmd)
{
    if (cmd == ID_VOLUME_MUTE)
        return g_muted ? "Unmute" : "Mute";
    for (size_t i = 0; i < sizeof tb_buttons / sizeof tb_buttons[0]; i++)
        if ((UINT)tb_buttons[i].cmd == cmd)
            return tb_buttons[i].tip;
    return NULL;
}

// 0 stopped, 1 playing, 2 paused: the checked button of Play/Pause/Stop;
// -1 (finished) leaves none of them pressed
static void set_play_state(int st)
{
    SendMessageA(g_toolbar, TB_CHECKBUTTON, ID_PLAY_PLAY, MAKELONG(st == 1, 0));
    SendMessageA(g_toolbar, TB_CHECKBUTTON, ID_PLAY_PAUSE, MAKELONG(st == 2, 0));
    SendMessageA(g_toolbar, TB_CHECKBUTTON, ID_PLAY_STOP, MAKELONG(st == 0, 0));
}

static void update_toolbar_enabled(BOOL media, BOOL video, BOOL seekable)
{
    static const int all[] = {ID_PLAY_PLAY, ID_PLAY_PAUSE, ID_PLAY_STOP, ID_PLAY_DECRATE, ID_PLAY_INCRATE};
    for (size_t i = 0; i < sizeof all / sizeof all[0]; i++)
        SendMessageA(g_toolbar, TB_ENABLEBUTTON, all[i], MAKELONG(media, 0));
    SendMessageA(g_toolbar, TB_ENABLEBUTTON, ID_PLAY_FRAMESTEP, MAKELONG(media && video, 0));
    SendMessageA(g_toolbar, TB_ENABLEBUTTON, ID_NAVIGATE_SKIPBACK, MAKELONG(seekable, 0));
    SendMessageA(g_toolbar, TB_ENABLEBUTTON, ID_NAVIGATE_SKIPFORWARD, MAKELONG(seekable, 0));
    if (g_seek)
        EnableWindow(g_seek, media);
}

static void update_mute_button()
{
    SendMessageA(g_mutebar, TB_CHECKBUTTON, ID_VOLUME_MUTE, MAKELONG(g_muted, 0));
    SendMessageA(g_mutebar, TB_CHANGEBITMAP, ID_VOLUME_MUTE, MAKELPARAM(g_muted ? IMG_MUTED : IMG_SOUND, 0));
}

static void layout()
{
    RECT rc;
    GetClientRect(g_main, &rc);
    int w = rc.right, y = rc.bottom;
    BOOL seek = g_showSeek && !g_fullscreen, ctrl = g_showControls && !g_fullscreen,
         status = g_showStatus && !g_fullscreen;
    if (status)
    {
        SendMessageA(g_status, WM_SIZE, 0, 0);
        // time part: wide enough for "00:00:00 / 00:00:00" plus the size grip
        // (at 150 px the duration was cut to "00:00" in run 21)
        int tw = 160;
        HDC sdc = GetDC(g_status);
        if (sdc)
        {
            HGDIOBJ of = SelectObject(sdc, (HFONT)SendMessageA(g_status, WM_GETFONT, 0, 0));
            SIZE sz;
            if (GetTextExtentPoint32A(sdc, "00:00:00 / 00:00:00  x0.25", 26, &sz))
                tw = sz.cx + 14;
            SelectObject(sdc, of);
            ReleaseDC(g_status, sdc);
        }
        // Three parts: state | time | the size grip. With the time in the
        // last part, its right-aligned text ran under the grip, which cut
        // ":10" off "00:00:04 / 00:00:10" (runs 21 and 22).
        int grip = GetSystemMetrics(SM_CXVSCROLL) + 4;
        int parts[3] = {w - tw - grip > 60 ? w - tw - grip : 60, w - grip > 80 ? w - grip : 80, -1};
        SendMessageA(g_status, SB_SETPARTS, 3, (LPARAM)parts);
        SendMessageA(g_status, SB_SETTEXTA, 2 | SBT_NOBORDERS, (LPARAM) "");
        RECT sr;
        GetWindowRect(g_status, &sr);
        y -= sr.bottom - sr.top;
    }
    ShowWindow(g_status, status ? SW_SHOW : SW_HIDE);
    if (ctrl)
    {
        y -= CTRL_H;
        MoveWindow(g_toolbar, 2, y + 2, w - 142 > 0 ? w - 142 : 0, CTRL_H - 2, TRUE);
        MoveWindow(g_mutebar, w - 136, y + 2, 26, CTRL_H - 2, TRUE);
        MoveWindow(g_volume, w - 110, y + 2, 106, CTRL_H - 4, TRUE);
    }
    ShowWindow(g_toolbar, ctrl ? SW_SHOW : SW_HIDE);
    ShowWindow(g_mutebar, ctrl ? SW_SHOW : SW_HIDE);
    ShowWindow(g_volume, ctrl ? SW_SHOW : SW_HIDE);
    if (seek)
    {
        y -= SEEK_H;
        MoveWindow(g_seek, 0, y, w, SEEK_H, TRUE);
    }
    ShowWindow(g_seek, seek ? SW_SHOW : SW_HIDE);
    MoveWindow(g_video, 0, 0, w, y > 0 ? y : 0, TRUE);
}

// Size the window so the video area shows the picture at pct percent.
static void update_checks();

static void zoom(int pct)
{
    g_zoomSel = pct;
    update_checks();
    if (!g_renderer || g_fullscreen || IsIconic(g_main))
        return;
    int w, h, arx, ary;
    g_renderer->GetVideoSize(&w, &h, &arx, &ary);
    if (w <= 0 || h <= 0)
        return;
    if (arx > 0 && ary > 0)
        w = MulDiv(h, arx, ary); // display width
    RECT video, client, win;
    GetWindowRect(g_video, &video);
    GetClientRect(g_main, &client);
    GetWindowRect(g_main, &win);
    int extraW = (win.right - win.left) - (video.right - video.left);
    int extraH = (win.bottom - win.top) - (video.bottom - video.top);
    RECT work;
    SystemParametersInfoA(SPI_GETWORKAREA, 0, &work, 0);
    if (pct == 0)
    {
        // auto fit: 1:1 when the whole window fits on the work area (640x360
        // on 800x600 does), else as large as fits. 0.1.26 capped the video at
        // 2/3 of the work area and so shrank 640x360 to 83%.
        int mw = (work.right - work.left) - extraW, mh = (work.bottom - work.top) - extraH;
        pct = 100;
        if (mw > 0 && mh > 0 && (w > mw || h > mh))
            pct = std::min(MulDiv(mw, 100, w), MulDiv(mh, 100, h));
    }
    w = MulDiv(w, pct, 100);
    h = MulDiv(h, pct, 100);
    // keep the whole window on the work area (a saved position can put a
    // larger video past the bottom of an 800x600 screen)
    int ww = w + extraW, wh = h + extraH, x = win.left, y = win.top;
    if (x + ww > work.right)
        x = work.right - ww;
    if (y + wh > work.bottom)
        y = work.bottom - wh;
    if (x < work.left)
        x = work.left;
    if (y < work.top)
        y = work.top;
    SetWindowPos(g_main, NULL, x, y, ww, wh, SWP_NOZORDER);
}

static void apply_ontop(BOOL playing)
{
    BOOL top = g_onTop == 1 || (g_onTop == 2 && playing);
    SetWindowPos(g_main, top ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

static void set_fullscreen(BOOL on)
{
    if (on == g_fullscreen)
        return;
    g_fullscreen = on;
    if (on)
    {
        GetWindowRect(g_main, &g_restoreRect);
        g_restoreStyle = GetWindowLongA(g_main, GWL_STYLE);
        SetMenu(g_main, NULL);
        SetWindowLongA(g_main, GWL_STYLE, (g_restoreStyle & ~(WS_CAPTION | WS_THICKFRAME)) | WS_POPUP);
        SetWindowPos(g_main, HWND_TOP, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN),
                     SWP_FRAMECHANGED);
    }
    else
    {
        SetWindowLongA(g_main, GWL_STYLE, g_restoreStyle);
        SetMenu(g_main, g_menu);
        SetWindowPos(g_main, NULL, g_restoreRect.left, g_restoreRect.top, g_restoreRect.right - g_restoreRect.left,
                     g_restoreRect.bottom - g_restoreRect.top, SWP_FRAMECHANGED | SWP_NOZORDER);
    }
    layout();
    update_checks();
}

// ---- playback ----
static void set_title()
{
    std::string t = APPNAME;
    if (!g_file.empty())
    {
        const char *base = strrchr(g_file.c_str(), '\\');
        t = std::string(base ? base + 1 : g_file.c_str()) + " - " + APPNAME;
    }
    SetWindowTextA(g_main, t.c_str());
}

static void apply_volume()
{
    if (!g_audio)
        return;
    // IBasicAudio is in 1/100 dB: map 0..100 % on a log curve, 0 % = silence
    long db = -10000;
    if (!g_muted && g_volumePct > 0)
    {
        db = (long)(2000.0 * log10(g_volumePct / 100.0) * 2.5);
        if (db < -10000)
            db = -10000;
    }
    g_audio->put_Volume(db);
}

// ---- graph worker ----
// Every call that changes the graph's state (run, pause, seek, speed, frame
// step) goes to one worker thread, in order. In the test VM those calls
// took from seconds up to a minute, and made on the window's thread they
// froze the window and lost the keys pressed meanwhile. The window keeps
// its own idea of the state (g_target) and doesn't query the graph while
// the worker is busy.
#define WM_DUSK_RATEDONE (WM_APP + 7)  // wParam = HRESULT, lParam = rate * 1000
#define WM_DUSK_GRAPHIDLE (WM_APP + 8) // the worker has done everything queued
enum GraphOp { G_RUN, G_PAUSE, G_SEEK, G_RATE, G_STEP, G_CLOSE, G_QUIT };
struct GraphCmd
{
    GraphOp op;
    LONGLONG t;
    double rate;
};
static CRITICAL_SECTION g_qlock;
static CRITICAL_SECTION g_pollLock; // held by the worker while it polls
static std::vector<GraphCmd> g_queue;
static HANDLE g_qevent, g_worker;
static volatile LONG g_busy;        // queue not empty or a command running
static std::string g_busyLabel;     // status while busy
static const char *volatile g_stage = ""; // what the worker is waiting on, for the status bar
static volatile DWORD g_stageTick;
static int g_target;                // 0 stopped (paused at 0:00), 1 playing, 2 paused
static double g_rateWanted = 1.0;
static LONGLONG g_lastPos;          // last position read, or the last seek target
static BOOL g_seekPending;          // "Seeking..." until a frame from the new place is drawn
static LONG g_seekFlushBase;
static DWORD g_seekTick;
static LONGLONG g_seekTarget;
// The worker also reads the graph's position and state four times a second
// and leaves them here; the window never calls the graph for them. (In run
// 20 such a call from the window's thread blocked for up to 28 s near the
// end of a file, holding up every key.)
static LONGLONG g_pollPos;
static OAFilterState g_pollState = State_Stopped;
static BOOL g_pollValid;
static GraphOp g_lastOp = G_QUIT;   // worker only: the previous command

// Bring the graph's position to the picture's if they are more than half a
// second apart (the clock ran ahead of a picture that couldn't keep up, or
// behind it with slow sound). Called while paused.
static void graph_poll()
{
    EnterCriticalSection(&g_pollLock);
    if (!g_control || !g_seeking)
    {
        LeaveCriticalSection(&g_pollLock);
        return;
    }
    LONGLONG pos = 0;
    OAFilterState st = State_Stopped;
    g_seeking->GetCurrentPosition(&pos);
    g_control->GetState(0, &st);
    LeaveCriticalSection(&g_pollLock);
    EnterCriticalSection(&g_qlock);
    g_pollPos = pos;
    g_pollState = st;
    g_pollValid = TRUE;
    LeaveCriticalSection(&g_qlock);
}

static void stage(const char *what)
{
    g_stage = what;
    g_stageTick = GetTickCount();
}

static void graph_exec(const GraphCmd &c)
{
    OAFilterState st = State_Stopped;
    if (!g_control || !g_seeking)
        return;
    switch (c.op)
    {
    case G_RUN: {
        // Resume from the frame on screen. On a slow machine the splitter can
        // have delivered everything up to the end while the pause was taking
        // effect, so without a seek there is nothing left to play (run 20).
        g_control->GetState(0, &st);
        LONGLONG pic;
        if (st == State_Paused && g_lastOp != G_SEEK && g_renderer && g_renderer->PicturePos(&pic))
            g_seeking->SetPositions(&pic, AM_SEEKING_AbsolutePositioning, NULL, AM_SEEKING_NoPositioning);
        g_control->Run();
        break;
    }
    case G_PAUSE:
        g_control->Pause();
        break;
    case G_CLOSE:
        g_control->Stop();
        break;
    case G_SEEK: {
        LONGLONG t = c.t;
        g_seeking->SetPositions(&t, AM_SEEKING_AbsolutePositioning, NULL, AM_SEEKING_NoPositioning);
        // paused: wait until the frame at the new place is cued, so that a
        // frame step queued behind the seek starts from it (run 21 ended one
        // frame short when Ctrl+Right came during "Seeking...")
        g_control->GetState(0, &st);
        if (st == State_Paused)
            g_control->GetState(30000, &st);
        break;
    }
    case G_RATE: {
        g_control->GetState(0, &st);
        BOOL running = st == State_Running;
        if (running)
        {
            stage("pause");
            g_control->Pause();
            stage("wait for pause");
            g_control->GetState(30000, &st);
        }
        LONGLONG pic;
        BOOL havePic = g_renderer && g_renderer->PicturePos(&pic);
        stage("set rate");
        HRESULT hr = g_seeking->SetRate(c.rate);
        if (havePic) // continue from the picture, not from where the clock ran to
        {
            stage("seek");
            g_seeking->SetPositions(&pic, AM_SEEKING_AbsolutePositioning, NULL, AM_SEEKING_NoPositioning);
        }
        if (running)
        {
            stage("run");
            g_control->Run();
        }
        PostMessageA(g_main, WM_DUSK_RATEDONE, (WPARAM)hr, (LPARAM)(c.rate * 1000 + 0.5));
        break;
    }
    case G_STEP:
        g_control->GetState(0, &st);
        if (st != State_Paused)
        {
            g_control->Pause(); // shows the current frame
            g_control->GetState(30000, &st);
        }
        if (g_renderer)
        {
            g_renderer->BeginStep();
            g_control->Run(); // the renderer posts WM_DUSK_STEPDONE after one new frame
        }
        break;
    case G_QUIT: break;
    }
}

static DWORD WINAPI graph_worker(LPVOID)
{
    CoInitialize(NULL);
    for (;;)
    {
        if (WaitForSingleObject(g_qevent, 250) == WAIT_TIMEOUT)
        {
            graph_poll();
            continue;
        }
        for (;;)
        {
            EnterCriticalSection(&g_qlock);
            if (g_queue.empty())
            {
                InterlockedExchange(&g_busy, 0);
                LeaveCriticalSection(&g_qlock);
                PostMessageA(g_main, WM_DUSK_GRAPHIDLE, 0, 0);
                break;
            }
            GraphCmd c = g_queue.front();
            g_queue.erase(g_queue.begin());
            LeaveCriticalSection(&g_qlock);
            if (c.op == G_QUIT)
            {
                CoUninitialize();
                return 0;
            }
            stage("");
            graph_exec(c);
            stage("");
            g_lastOp = c.op;
            graph_poll();
        }
    }
}

static void graph_post(GraphOp op, LONGLONG t = 0, double rate = 1.0, const char *label = NULL)
{
    if (!g_control && op != G_QUIT)
        return;
    if (op == G_SEEK || op == G_CLOSE)
    {
        EnterCriticalSection(&g_qlock);
        g_pollValid = FALSE; // old position until the worker reads the new one
        LeaveCriticalSection(&g_qlock);
    }
    GraphCmd c = {op, t, rate};
    EnterCriticalSection(&g_qlock);
    // a newer seek or speed replaces one still waiting at the end
    if (!g_queue.empty() && (op == G_SEEK || op == G_RATE) && g_queue.back().op == op)
        g_queue.back() = c;
    else
        g_queue.push_back(c);
    InterlockedExchange(&g_busy, 1);
    LeaveCriticalSection(&g_qlock);
    if (label)
        g_busyLabel = label;
    SetEvent(g_qevent);
}

static BOOL graph_busy()
{
    return g_busy != 0;
}

// wait (answering messages) until the worker has done everything queued;
// FALSE if it is still busy after ms milliseconds
static BOOL graph_wait_idle(DWORD ms = INFINITE)
{
    DWORD t0 = GetTickCount();
    while (graph_busy())
    {
        if (ms != INFINITE && GetTickCount() - t0 > ms)
            return FALSE;
        MsgWaitForMultipleObjects(0, NULL, FALSE, 50, QS_ALLINPUT);
        MSG m;
        while (PeekMessageA(&m, NULL, 0, 0, PM_REMOVE))
        {
            if (m.message == WM_DUSK_GRAPHIDLE || m.message == WM_DUSK_RATEDONE || m.message == WM_GRAPHNOTIFY)
                continue;
            TranslateMessage(&m);
            DispatchMessageA(&m);
        }
    }
    return TRUE;
}

static void graph_start()
{
    InitializeCriticalSection(&g_qlock);
    InitializeCriticalSection(&g_pollLock);
    g_qevent = CreateEventA(NULL, FALSE, FALSE, NULL);
    DWORD id;
    g_worker = CreateThread(NULL, 0, graph_worker, NULL, 0, &id);
}

static BOOL graph_stop()
{
    graph_post(G_QUIT);
    BOOL ok = TRUE;
    if (g_worker)
    {
        ok = WaitForSingleObject(g_worker, 10000) == WAIT_OBJECT_0;
        CloseHandle(g_worker);
    }
    return ok;
}

// Leave at once. Not ExitProcess: that runs every DLL's detach code in this
// thread, and with the graph stuck in another thread one of them waited
// forever (run 25: a DPLAYER.EXE with one thread left for 9 minutes).
static void quit_now()
{
    TerminateProcess(GetCurrentProcess(), 0);
}

static void wait_open_thread()
{
    // let RenderFile give up, then wait for the worker, still answering messages
    if (g_graph)
        g_graph->Abort();
    DWORD t0 = GetTickCount();
    while (g_openThread && MsgWaitForMultipleObjects(1, &g_openThread, FALSE, 250, QS_ALLINPUT) != WAIT_OBJECT_0)
    {
        if (g_closing && GetTickCount() - t0 > 15000)
            quit_now(); // closing while a slow open is under way (run 26: 35-41 s)
        MSG m;
        while (PeekMessageA(&m, NULL, 0, 0, PM_REMOVE))
        {
            if (m.message == WM_DUSK_OPENDONE)
                continue; // this open is being cancelled
            TranslateMessage(&m);
            DispatchMessageA(&m);
        }
    }
    if (g_openThread)
        CloseHandle(g_openThread);
    g_openThread = NULL;
    MSG m;
    while (PeekMessageA(&m, g_main, WM_DUSK_OPENDONE, WM_DUSK_OPENDONE, PM_REMOVE))
        ;
}

static void close_media()
{
    KillTimer(g_main, TIMER_UI);
    if (g_openThread)
        wait_open_thread();
    if (g_control)
        graph_post(G_CLOSE, 0, 1.0, "Closing...");
    if (!graph_wait_idle(g_closing ? 15000 : INFINITE))
        quit_now(); // exiting, and the graph is stuck in a call: don't hang around invisible
    // the worker polls only while g_control is set: stop that before releasing,
    // waiting (answering messages) for a poll that is under way
    DWORD t0 = GetTickCount();
    while (!TryEnterCriticalSection(&g_pollLock))
    {
        if (g_closing && GetTickCount() - t0 > 15000)
            quit_now();
        MsgWaitForMultipleObjects(0, NULL, FALSE, 50, QS_ALLINPUT);
        MSG m;
        while (PeekMessageA(&m, NULL, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&m);
            DispatchMessageA(&m);
        }
    }
    IMediaControl *mc = g_control;
    g_control = NULL;
    LeaveCriticalSection(&g_pollLock);
    EnterCriticalSection(&g_qlock);
    g_pollValid = FALSE;
    LeaveCriticalSection(&g_qlock);
    g_rateWanted = 1.0;
    g_target = 0;
    g_opening.clear();
    g_videoEOS = g_ended = FALSE;
    if (g_renderer)
        g_renderer->CancelStep();
    g_control = mc;
    if (g_events)
    {
        g_events->SetNotifyWindow(0, 0, 0);
        g_events->Release();
        g_events = NULL;
    }
    if (g_audio) { g_audio->Release(); g_audio = NULL; }
    if (g_seeking) { g_seeking->Release(); g_seeking = NULL; }
    if (g_control) { g_control->Release(); g_control = NULL; }
    if (g_renderer) { g_renderer->Release(); g_renderer = NULL; }
    if (g_graph) { g_graph->Release(); g_graph = NULL; }
    g_duration = 0;
    g_file.clear();
    SendMessageA(g_seek, TBM_SETPOS, TRUE, 0);
    set_play_state(0);
    g_rate = 1.0;
    update_toolbar_enabled(FALSE, FALSE, FALSE);
    set_status("Closed");
    set_status_time("");
    InvalidateRect(g_video, NULL, TRUE);
    set_title();
    build_audio_menu();
    build_filter_menu();
    apply_ontop(FALSE);
}

static BOOL renderer_connected()
{
    if (!g_renderer)
        return FALSE;
    IPin *pin = g_renderer->GetPin(0), *peer = NULL;
    if (pin && SUCCEEDED(pin->ConnectedTo(&peer)) && peer)
    {
        peer->Release();
        return TRUE;
    }
    return FALSE;
}

static void seek_to(LONGLONG t);

static void play()
{
    if (!g_control)
        return;
    if (g_ended)
        seek_to(0); // Play after the end starts again, as in MPC-HC
    if (g_renderer)
        g_renderer->CancelStep();
    g_stoppedUI = FALSE;
    g_videoEOS = FALSE; // the worker seeks to the picture: the stream starts again
    g_eosTicks = g_endTicks = 0;
    g_starting = TRUE;
    g_startPos = -1; // read when the worker is idle again
    g_startTick = GetTickCount();
    g_target = 1;
    set_status("Starting...");
    graph_post(G_RUN, 0, 1.0, "Starting...");
    set_play_state(1);
    apply_ontop(TRUE);
}

static void pause()
{
    if (!g_control)
        return;
    graph_post(G_PAUSE, 0, 1.0, "Pausing...");
    g_stoppedUI = g_starting = FALSE;
    g_target = 2;
    set_play_state(2);
    apply_ontop(FALSE);
}

static BOOL is_playing()
{
    return g_control && g_target == 1 && !g_ended;
}

static DWORD WINAPI open_thread(LPVOID arg)
{
    std::wstring *w = (std::wstring *)arg;
    CoInitialize(NULL);
    HRESULT hr = g_graph->RenderFile(w->c_str(), NULL);
    CoUninitialize();
    delete w;
    PostMessageA(g_main, WM_DUSK_OPENDONE, (WPARAM)hr, 0);
    return 0;
}

static void finish_open(HRESULT hr);

static BOOL open_media(const std::string &path)
{
    close_media();
    set_status("Opening...");
    HRESULT hr = CoCreateInstance(CLSID_FilterGraph, NULL, CLSCTX_INPROC_SERVER, IID_IGraphBuilder, (void **)&g_graph);
    if (SUCCEEDED(hr))
    {
        HRESULT hr2 = S_OK;
        g_renderer = new CDuskRenderer(g_video, g_main, &hr2);
        g_renderer->AddRef();
        // in the graph before rendering, so DirectShow connects video to it
        // instead of adding Windows' Video Renderer
        g_graph->AddFilter(g_renderer, L"Dusk Video Renderer");
        g_opening = path;
        DWORD id;
        g_openThread = CreateThread(NULL, 0, open_thread, new std::wstring(widen(path)), 0, &id);
        if (!g_openThread)
            hr = HRESULT_FROM_WIN32(GetLastError());
    }
    InvalidateRect(g_video, NULL, TRUE);
    if (FAILED(hr))
    {
        g_opening = path;
        finish_open(hr);
        return FALSE;
    }
    return TRUE;
}

static void finish_open(HRESULT hr)
{
    std::string path = g_opening;
    if (g_openThread)
    {
        WaitForSingleObject(g_openThread, INFINITE);
        CloseHandle(g_openThread);
        g_openThread = NULL;
    }
    g_opening.clear();
    // the logo area still says "Opening <file>..."; audio-only files keep
    // showing it (no picture paints over it), so redraw it with the name
    if (g_video)
        InvalidateRect(g_video, NULL, TRUE);
    if (FAILED(hr))
    {
        char m[MAX_PATH + 128];
        _snprintf(m, sizeof m, "Cannot play this file:\n%s\n\n(error 0x%08lX)", path.c_str(), (unsigned long)hr);
        m[sizeof m - 1] = 0;
        close_media();
        msgbox(m);
        return;
    }
    if (!renderer_connected())
    {
        // audio only, or the video went to another renderer
        g_graph->RemoveFilter(g_renderer);
        g_renderer->Release();
        g_renderer = NULL;
    }
    g_graph->QueryInterface(IID_IMediaControl, (void **)&g_control);
    g_graph->QueryInterface(IID_IMediaSeeking, (void **)&g_seeking);
    g_graph->QueryInterface(IID_IMediaEventEx, (void **)&g_events);
    g_graph->QueryInterface(IID_IBasicAudio, (void **)&g_audio);
    if (g_events)
        g_events->SetNotifyWindow((OAHWND)g_main, WM_GRAPHNOTIFY, 0);
    if (g_seeking)
    {
        g_seeking->SetTimeFormat(&TIME_FORMAT_MEDIA_TIME);
        g_seeking->GetDuration(&g_duration);
    }
    SendMessageA(g_seek, TBM_SETRANGEMAX, TRUE, 1000);
    g_file = path;
    add_recent(path);
    build_recent_menu();
    build_audio_menu();
    build_filter_menu();
    apply_volume();
    set_title();
    if (g_renderer && !IsZoomed(g_main) && !g_fullscreen)
        zoom(g_zoomSel); // the video size is known once the renderer is connected
    update_toolbar_enabled(TRUE, g_renderer != NULL, TRUE);
    play();
    SetTimer(g_main, TIMER_UI, 250, NULL);
}

static void seek_to(LONGLONG t)
{
    if (!g_seeking)
        return;
    if (t < 0)
        t = 0;
    if (g_duration && t > g_duration)
        t = g_duration;
    g_ended = g_videoEOS = FALSE;
    g_endTicks = g_eosTicks = 0;
    g_lastPos = t;
    if (g_renderer)
    {
        g_seekPending = TRUE;
        g_seekTarget = t;
        g_seekFlushBase = g_renderer->Flushes();
        g_seekTick = GetTickCount();
    }
    graph_post(G_SEEK, t, 1.0, "Seeking...");
}

static void seek_by(LONGLONG delta)
{
    // from the last known position (or seek target), so quick presses add up
    seek_to(g_lastPos + delta);
}

static void update_ui();

// Speed changes run on a worker thread: in the test VM pausing, setting
// the rate and restarting a running graph took ~22 s, and doing it on the
// window's thread froze the window and dropped every key pressed meanwhile.
// While it runs the window doesn't touch the graph; the newest speed asked
// for and the last playback command are kept and done afterwards.
static void set_rate(double r)
{
    if (!g_seeking || !g_control)
        return;
    // DirectSound can't play faster than about 100 kHz, so with sound x2 is
    // the most (44.1/48 kHz x4 would be 176/192 kHz: in run 18 the change
    // to x4 never came back)
    double maxRate = g_audio ? 2.0 : 4.0;
    if (r < 0.25)
        r = 0.25;
    if (r > maxRate)
        r = maxRate;
    if (r == g_rateWanted)
        return;
    g_rateWanted = r;
    char label[64];
    _snprintf(label, sizeof label, "Changing speed to x%g...", r);
    label[sizeof label - 1] = 0;
    graph_post(G_RATE, 0, r, label);
    set_status(label);
}

static void rate_done(HRESULT hr, double r)
{
    if (SUCCEEDED(hr))
        g_rate = r;
    else if (r == g_rateWanted)
    {
        g_rateWanted = g_rate;
        char m[64];
        _snprintf(m, sizeof m, "Speed x%g is not supported for this file", r);
        m[sizeof m - 1] = 0;
        set_status(m);
    }
    if (g_target == 1)
    {
        g_starting = TRUE; // "Starting..." until the clock moves again
        g_startPos = -1;
        g_startTick = GetTickCount();
    }
}

static void frame_step()
{
    if (!g_control || !g_renderer || g_ended)
        return;
    g_stoppedUI = g_starting = FALSE;
    g_target = 2;
    set_play_state(2);
    apply_ontop(FALSE);
    graph_post(G_STEP, 0, 1.0, "Stepping...");
}

static void step_done()
{
    // a step has shown its frame: pause, unless Play was pressed after the
    // step was asked for (run 25: Space queued behind three steps ended up
    // paused, because the steps' pauses came after it)
    if (g_target == 1)
        return;
    graph_post(G_PAUSE, 0, 1.0, "Stepping...");
    g_target = 2;
    set_play_state(2);
}

static void end_of_file()
{
    if (g_ended)
        return;
    if (g_repeat)
    {
        seek_to(0);
        play();
        return;
    }
    if (g_renderer)
        g_renderer->CancelStep();
    graph_post(G_PAUSE, 0, 1.0, "Finished");
    g_target = 2;
    set_play_state(-1);
    apply_ontop(FALSE);
    g_ended = TRUE;
    g_endPos = g_lastPos;
}

static void update_ui()
{
    LONGLONG cur = 0;
    char a[32], b[32], line[96];
    if (graph_busy())
    {
        // don't wait on the graph while the worker changes it
        char busy[96];
        if (g_rateWanted != 1.0 && g_busyLabel.compare(0, 8, "Changing") != 0)
            _snprintf(busy, sizeof busy, "%s    x%g", g_busyLabel.c_str(), g_rateWanted);
        else
            _snprintf(busy, sizeof busy, "%s", g_busyLabel.c_str());
        // a step that takes long names what Windows is doing (for the tests)
        const char *stg = g_stage;
        if (stg && *stg && GetTickCount() - g_stageTick > 15000)
        {
            size_t n = strlen(busy);
            _snprintf(busy + n, sizeof busy - n, " (%s %lus)", stg, (GetTickCount() - g_stageTick) / 1000);
        }
        busy[sizeof busy - 1] = 0;
        set_status(busy);
        return;
    }
    OAFilterState s = State_Stopped;
    BOOL valid;
    EnterCriticalSection(&g_qlock);
    cur = g_pollPos;
    s = g_pollState;
    valid = g_pollValid;
    LeaveCriticalSection(&g_qlock);
    if (!valid)
        return;
    LONGLONG clock = cur, pic;
    // show where the picture is: on a slow machine the graph's clock follows
    // the sound and can be seconds away from the picture
    if (g_renderer && g_renderer->PicturePos(&pic))
        cur = pic;
    // the container's duration can be a little longer than the last sample
    // finished: keep showing where it ended (in run 23 a late position from the
    // sound renderer pulled the time back to 00:00:10 after 00:00:14)
    if (g_ended)
        cur = g_endPos;
    else if (g_seekPending)
        cur = g_seekTarget; // until the new picture comes (run 26: the clock ran on, then jumped back)
    BOOL clockAtEnd = g_duration > 0 && clock >= g_duration - 5000000;
    BOOL picAtEnd = g_duration > 0 && cur >= g_duration - 5000000;
    g_lastPos = cur;
    if (g_starting && g_startPos < 0)
        g_startPos = cur;
    // The picture has ended: if Windows' end-of-file notice is held up by
    // the sound renderer, end anyway once the clock reaches the end, or
    // after two seconds.
    // The video stream has ended: finish once no frame has been drawn for
    // 2 s (the last late frames may still be on their way), or when the
    // picture is at the end.
    if (g_videoEOS && !g_ended && g_target == 1 && s == State_Running)
    {
        if (picAtEnd || !g_renderer || GetTickCount() - g_renderer->LastFrameTick() > 2000)
            end_of_file();
    }
    // The clock has reached the end but no renderer has finished: on a slow
    // machine the splitter can be held up by the sound renderer, so the
    // last frames come late or never. End two seconds after the clock does.
    if (!g_ended && s == State_Running && clockAtEnd &&
        (!g_renderer || GetTickCount() - g_renderer->LastFrameTick() > 2000))
    {
        if (++g_endTicks >= 8)
            end_of_file();
    }
    else
        g_endTicks = 0;
    // "Starting..." until the clock moves (or the graph reports running
    // and a minute has passed)
    if (g_starting && ((g_startPos >= 0 && cur != g_startPos) || GetTickCount() - g_startTick > 60000))
        g_starting = FALSE;
    LONGLONG dummy;
    if (g_seekPending && (!g_renderer || (g_renderer->Flushes() != g_seekFlushBase && g_renderer->PicturePos(&dummy)) ||
                          GetTickCount() - g_seekTick > 60000))
        g_seekPending = FALSE;
    // at the end the clock stops at the last frame's start (14.96 s of 15 s):
    // show the full length, like the duration next to it
    if (g_ended && g_duration > 0)
        cur = g_duration;
    if (g_duration > 0 && !g_seekDragging)
        SendMessageA(g_seek, TBM_SETPOS, TRUE, (LPARAM)(cur * 1000 / g_duration));
    format_time(cur, a, sizeof a);
    format_time(g_duration, b, sizeof b);
    const char *st = g_ended ? "Finished" : g_seekPending ? "Seeking..." : g_stoppedUI ? "Stopped" : g_starting ? "Starting..."
                     : s == State_Running ? "Playing" : s == State_Paused ? "Paused" : "Stopped";
    if (g_rate != 1.0)
        _snprintf(line, sizeof line, "%s    x%g", st, g_rate);
    else
        _snprintf(line, sizeof line, "%s", st);
    line[sizeof line - 1] = 0;
    set_status(line);
    _snprintf(line, sizeof line, "%s / %s", a, b);
    line[sizeof line - 1] = 0;
    set_status_time(line);
}

// Next/previous media file in the same folder, by name.
static void open_neighbour(int dir)
{
    if (g_file.empty())
        return;
    static const char *exts[] = {".mkv", ".mka", ".webm", ".mp4", ".m4a", ".m4v", ".mov", ".avi", ".mpg", ".mpeg",
                                 ".vob", ".ts",  ".m2ts", ".flv", ".ogg", ".ogv", ".opus", ".flac", ".mp3", ".wav",
                                 ".wma", ".wmv", ".asf",  ".3gp"};
    std::string folder = g_file.substr(0, g_file.rfind('\\') + 1);
    std::vector<std::string> files;
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA((folder + "*.*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE)
    {
        do
        {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                continue;
            const char *e = strrchr(fd.cFileName, '.');
            for (size_t i = 0; e && i < sizeof exts / sizeof exts[0]; i++)
                if (!lstrcmpiA(e, exts[i]))
                {
                    files.push_back(folder + fd.cFileName);
                    break;
                }
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    std::sort(files.begin(), files.end(),
              [](const std::string &x, const std::string &y) { return lstrcmpiA(x.c_str(), y.c_str()) < 0; });
    for (size_t i = 0; i < files.size(); i++)
        if (!lstrcmpiA(files[i].c_str(), g_file.c_str()))
        {
            long j = (long)i + dir;
            if (j >= 0 && j < (long)files.size())
                open_media(files[j]);
            return;
        }
}

static void open_dialog()
{
    char file[MAX_PATH] = "";
    OPENFILENAMEA ofn;
    ZeroMemory(&ofn, sizeof ofn);
    ofn.lStructSize = OPENFILENAME_SIZE_VERSION_400A;
    ofn.hwndOwner = g_main;
    ofn.lpstrFilter = "Media files\0*.mkv;*.mka;*.webm;*.mp4;*.m4a;*.m4v;*.mov;*.avi;*.mpg;*.mpeg;*.vob;*.ts;*.m2ts;"
                      "*.flv;*.ogg;*.ogv;*.opus;*.flac;*.mp3;*.wav;*.wma;*.wmv;*.asf;*.3gp\0All files\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = sizeof file;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY;
    if (GetOpenFileNameA(&ofn))
        open_media(file);
}

static LONGLONG parse_time(const char *s)
{
    int part[3] = {0, 0, 0}, n = 0;
    const char *p = s;
    while (*p && n < 3)
    {
        part[n++] = atoi(p);
        while (*p && *p != ':')
            p++;
        if (*p == ':')
            p++;
    }
    int secs = n == 3 ? part[0] * 3600 + part[1] * 60 + part[2] : n == 2 ? part[0] * 60 + part[1] : part[0];
    return (LONGLONG)secs * 10000000;
}

static INT_PTR CALLBACK goto_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM)
{
    if (msg == WM_INITDIALOG)
    {
        LONGLONG cur = 0;
        char t[32];
        cur = g_lastPos;
        format_time(cur, t, sizeof t);
        SetDlgItemTextA(dlg, IDC_GOTO_TIME, t);
        return TRUE;
    }
    if (msg == WM_COMMAND && (LOWORD(wp) == IDOK || LOWORD(wp) == IDCANCEL))
    {
        if (LOWORD(wp) == IDOK)
        {
            char t[64];
            GetDlgItemTextA(dlg, IDC_GOTO_TIME, t, sizeof t);
            seek_to(parse_time(t));
        }
        EndDialog(dlg, LOWORD(wp));
        return TRUE;
    }
    return FALSE;
}

static void run_tool(const char *exe, const std::string &arg)
{
    std::string path = exe_dir() + "\\" + exe;
    std::string quoted = arg.empty() ? "" : "\"" + arg + "\"";
    if ((INT_PTR)ShellExecuteA(g_main, "open", path.c_str(), quoted.c_str(), NULL, SW_SHOWNORMAL) <= 32)
    {
        std::string m = std::string("Could not start ") + path;
        msgbox(m.c_str());
    }
}

static void on_command(UINT id)
{
    if (id >= ID_RECENT_FIRST && id < ID_RECENT_FIRST + 10)
    {
        size_t n = id - ID_RECENT_FIRST;
        if (n < g_recent.size())
            open_media(std::string(g_recent[n]));
        return;
    }
    if (id >= ID_AUDIO_FIRST && id < ID_AUDIO_FIRST + 64)
    {
        select_audio(id - ID_AUDIO_FIRST);
        build_audio_menu();
        return;
    }
    if (id >= ID_FILTER_FIRST && id < ID_FILTER_FIRST + 64)
    {
        show_filter_pages(id - ID_FILTER_FIRST);
        return;
    }
    switch (id)
    {
    case ID_FILE_OPENQUICK:
    case ID_FILE_OPENMEDIA: open_dialog(); break;
    case ID_FILE_CLOSE_AND_RESTORE: close_media(); break;
    case ID_FILE_PROPERTIES:
        if (!g_file.empty())
            run_tool("DUSKINFO.EXE", g_file);
        break;
    case ID_FILE_EXIT: PostMessageA(g_main, WM_CLOSE, 0, 0); break;
    case ID_VIEW_SEEKER: g_showSeek = !g_showSeek; layout(); break;
    case ID_VIEW_CONTROLS: g_showControls = !g_showControls; layout(); break;
    case ID_VIEW_STATUS: g_showStatus = !g_showStatus; layout(); break;
    case ID_VIEW_FULLSCREEN: set_fullscreen(!g_fullscreen); break;
    case ID_VIEW_ZOOM_50: zoom(50); break;
    case ID_VIEW_ZOOM_100: zoom(100); break;
    case ID_VIEW_ZOOM_200: zoom(200); break;
    case ID_VIEW_ZOOM_AUTOFIT: zoom(0); break;
    case ID_VIEW_VF_FROMINSIDE: g_frameMode = 0; break;
    case ID_VIEW_VF_STRETCH: g_frameMode = 1; break;
    case ID_ASPECTRATIO_DAR: g_aspect = 0; g_frameMode = 0; break;
    case ID_ASPECTRATIO_4_3: g_aspect = 1; g_frameMode = 0; break;
    case ID_ASPECTRATIO_16_9: g_aspect = 2; g_frameMode = 0; break;
    case ID_ONTOP_DEFAULT: g_onTop = 0; apply_ontop(is_playing()); break;
    case ID_ONTOP_ALWAYS: g_onTop = 1; apply_ontop(is_playing()); break;
    case ID_ONTOP_WHILEPLAYING: g_onTop = 2; apply_ontop(is_playing()); break;
    case ID_VIEW_OPTIONS: run_tool("DUSKTWK.EXE", ""); break;
    case ID_PLAY_PLAY: play(); break;
    case ID_PLAY_PAUSE:
        if (g_control)
            pause();
        break;
    // from the speed already asked for, so quick presses add up
    case ID_PLAY_DECRATE: set_rate(g_rateWanted / 2); break;
    case ID_PLAY_INCRATE: set_rate(g_rateWanted * 2); break;
    case ID_PLAY_RESETRATE: set_rate(1.0); break;
    case ID_PLAY_PLAYPAUSE:
        if (is_playing())
            pause();
        else
            play();
        break;
    case ID_PLAY_STOP:
        if (g_control)
        {
            // Like MPC-HC: pause at the start instead of stopping the graph,
            // so Play starts again at once (restarting a stopped graph took
            // 45 s for MPEG2.MPG in the test VM)
            if (g_renderer)
                g_renderer->CancelStep();
            graph_post(G_PAUSE, 0, 1.0, "Stopping...");
            seek_to(0);
            g_busyLabel = "Stopping...";
            g_target = 0;
            g_stoppedUI = TRUE;
            g_starting = FALSE;
            set_play_state(0);
            apply_ontop(FALSE);
            apply_ontop(FALSE);
        }
        break;
    case ID_PLAY_FRAMESTEP: frame_step(); break;
    case ID_PLAY_REPEAT_ONEFILE: g_repeat = !g_repeat; break;
    case ID_PLAY_SEEKFORWARDMED: seek_by(50000000); break;    // 5 s, MPC-HC's default
    case ID_PLAY_SEEKBACKWARDMED: seek_by(-50000000); break;
    case ID_PLAY_SEEKFORWARDLARGE: seek_by(200000000); break; // 20 s
    case ID_PLAY_SEEKBACKWARDLARGE: seek_by(-200000000); break;
    case ID_VOLUME_UP:
        g_volumePct = std::min(100, g_volumePct + 5);
        SendMessageA(g_volume, TBM_SETPOS, TRUE, g_volumePct);
        apply_volume();
        break;
    case ID_VOLUME_DOWN:
        g_volumePct = std::max(0, g_volumePct - 5);
        SendMessageA(g_volume, TBM_SETPOS, TRUE, g_volumePct);
        apply_volume();
        break;
    case ID_VOLUME_MUTE: g_muted = !g_muted; apply_volume(); update_mute_button(); break;
    case ID_STREAM_AUDIO_NEXT: next_audio(); build_audio_menu(); break;
    case ID_NAVIGATE_SKIPBACK: open_neighbour(-1); break;
    case ID_NAVIGATE_SKIPFORWARD: open_neighbour(1); break;
    case ID_NAVIGATE_GOTO:
        if (g_seeking)
            DialogBoxParamA(g_inst, MAKEINTRESOURCEA(IDD_GOTO), g_main, goto_proc, 0);
        break;
    case ID_HELP_ABOUT:
        MessageBoxA(g_main,
                    "Dusk Player 0.3, part of Dusk Codec Pack.\n\n"
                    "Menus, commands, default keys and toolbar buttons come from\n"
                    "Media Player Classic - Home Cinema (GPL v3).\n"
                    "GNU General Public License v3.",
                    APPNAME, MB_OK | MB_ICONINFORMATION);
        break;
    }
    if (g_renderer)
    {
        static const int ax[] = {0, 4, 16}, ay[] = {0, 3, 9};
        g_renderer->SetAspectMode(g_frameMode == 1 ? 2 : g_aspect ? 1 : 0, ax[g_aspect], ay[g_aspect]);
    }
    update_checks();
}

static void on_graph_event()
{
    if (graph_busy())
        return; // handled when the worker is idle (WM_DUSK_GRAPHIDLE)
    long code;
    LONG_PTR p1, p2;
    while (g_events && g_events->GetEvent(&code, &p1, &p2, 0) == S_OK)
    {
        g_events->FreeEventParams(code, p1, p2);
        if (code == EC_COMPLETE)
        {
            end_of_file();
            update_ui();
        }
        else if (code == EC_ERRORABORT || code == EC_USERABORT)
        {
            pause();
        }
    }
}

// ---- windows ----
static LRESULT CALLBACK video_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg)
    {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        if (g_renderer && g_renderer->HasFrame())
            g_renderer->Paint(hdc);
        else
        {
            RECT rc;
            GetClientRect(hwnd, &rc);
            FillRect(hdc, &rc, (HBRUSH)GetStockObject(BLACK_BRUSH));
            // the logo on black, as MPC-HC shows its own when no video is open
            if (g_logo)
            {
                int s = 96, cw = rc.right - rc.left, chh = rc.bottom - rc.top;
                if (cw < s + 8 || chh < s + 40)
                    s = std::max(0, std::min(cw - 8, chh - 40));
                if (s > 0)
                {
                    HDC mdc = CreateCompatibleDC(hdc);
                    HGDIOBJ old = SelectObject(mdc, g_logo);
                    int x = (cw - s) / 2, y = (chh - s) / 2 - 12;
                    SetStretchBltMode(hdc, COLORONCOLOR);
                    StretchBlt(hdc, x, y, s, s, mdc, 0, 0, 96, 96, SRCCOPY);
                    SelectObject(mdc, old);
                    DeleteDC(mdc);
                    rc.top = y + s + 4;
                    rc.bottom = rc.top + 20;
                }
            }
            std::string shown = !g_opening.empty() ? "Opening " + g_opening + "..." : g_file;
            if (!shown.empty())
            {
                const char *full = !g_opening.empty() ? g_opening.c_str() : g_file.c_str();
                const char *base = strrchr(full, '\\');
                std::string label = !g_opening.empty() ? std::string("Opening ") + (base ? base + 1 : full) + "..."
                                                       : std::string(base ? base + 1 : full);
                SetBkMode(hdc, TRANSPARENT);
                SetTextColor(hdc, RGB(160, 160, 160));
                HGDIOBJ of = SelectObject(hdc, GetStockObject(DEFAULT_GUI_FONT));
                DrawTextA(hdc, label.c_str(), -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
                SelectObject(hdc, of);
            }
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_LBUTTONDBLCLK:
        set_fullscreen(!g_fullscreen);
        return 0;
    case WM_RBUTTONUP: {
        // MPC-HC's right-click menu (IDR_POPUP)
        POINT pt = {(short)LOWORD(lp), (short)HIWORD(lp)};
        ClientToScreen(hwnd, &pt);
        CheckMenuItem(g_popup, ID_PLAY_REPEAT_ONEFILE, g_repeat ? MF_CHECKED : MF_UNCHECKED);
        TrackPopupMenu(g_popup, TPM_RIGHTBUTTON, pt.x, pt.y, 0, g_main, NULL);
        return 0;
    }
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

static LRESULT CALLBACK main_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg)
    {
    case WM_CREATE: {
        g_main = hwnd;
        g_video = CreateWindowExA(0, "DuskVideo", "", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 0, 0, 0, 0, hwnd, NULL,
                                  g_inst, NULL);
        g_seek = CreateWindowExA(0, "DuskSeekBar", "", WS_CHILD | WS_VISIBLE, 0, 0, 0, 0,
                                 hwnd, (HMENU)IDC_SEEK, g_inst, NULL);
        create_toolbars(hwnd);
        g_volume = CreateWindowExA(0, TRACKBAR_CLASSA, "", WS_CHILD | WS_VISIBLE | TBS_HORZ | TBS_NOTICKS | TBS_TOOLTIPS, 0, 0, 0, 0,
                                   hwnd, (HMENU)IDC_VOLUME, g_inst, NULL);
        g_status = CreateWindowExA(0, STATUSCLASSNAMEA, "", WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, hwnd,
                                   (HMENU)IDC_STATUSBAR, g_inst, NULL);
        HFONT gui = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
        (void)gui;
        set_play_state(0);
        update_toolbar_enabled(FALSE, FALSE, FALSE);
        SendMessageA(g_volume, TBM_SETRANGE, TRUE, MAKELPARAM(0, 100));
        SendMessageA(g_volume, TBM_SETPOS, TRUE, g_volumePct);
        SendMessageA(g_seek, TBM_SETRANGE, TRUE, MAKELPARAM(0, 1000));
        set_status("Ready");
        DragAcceptFiles(hwnd, TRUE);
        return 0;
    }
    case WM_SIZE:
        if (wp == SIZE_RESTORED || wp == SIZE_MAXIMIZED)
            RedrawWindow(hwnd, NULL, NULL, RDW_FRAME | RDW_INVALIDATE | RDW_ALLCHILDREN); // 9x: title bar after restore
        layout();
        if (g_video)
            InvalidateRect(g_video, NULL, FALSE);
        return 0;
    case WM_DRAWITEM: {
        DRAWITEMSTRUCT *di = (DRAWITEMSTRUCT *)lp;
        if (di->hwndItem == g_status && di->itemID == 1)
        {
            RECT r = di->rcItem;
            r.right -= 4;
            r.left += 2;
            int mode = SetBkMode(di->hDC, TRANSPARENT);
            COLORREF old = SetTextColor(di->hDC, GetSysColor(COLOR_BTNTEXT));
            DrawTextA(di->hDC, g_timeText, -1, &r, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            SetTextColor(di->hDC, old);
            SetBkMode(di->hDC, mode);
            return TRUE;
        }
        break;
    }
    case WM_NOTIFY: {
        NMHDR *nh = (NMHDR *)lp;
        if (nh->code == NM_CUSTOMDRAW && nh->hwndFrom == g_volume)
            return volume_customdraw((NMCUSTOMDRAW *)lp);
        if (nh->code == TTN_NEEDTEXTA)
        {
            TOOLTIPTEXTA *tt = (TOOLTIPTEXTA *)lp;
            const char *t = toolbar_tip((UINT)nh->idFrom);
            if (t)
                lstrcpynA(tt->szText, t, sizeof tt->szText);
            return 0;
        }
        if (nh->code == TTN_NEEDTEXTW)
        {
            TOOLTIPTEXTW *tt = (TOOLTIPTEXTW *)lp;
            const char *t = toolbar_tip((UINT)nh->idFrom);
            if (t)
                MultiByteToWideChar(CP_ACP, 0, t, -1, tt->szText, sizeof tt->szText / sizeof tt->szText[0]);
            return 0;
        }
        break;
    }
    case WM_COMMAND:
        on_command(LOWORD(wp));
        SetFocus(hwnd); // keep the keyboard shortcuts working after a button click
        return 0;
    case WM_HSCROLL:
        if ((HWND)lp == g_seek)
        {
            int code = LOWORD(wp);
            if (code == TB_THUMBTRACK)
            {
                g_seekDragging = TRUE;
                char a[32], b[32], line[80];
                format_time(g_duration * SendMessageA(g_seek, TBM_GETPOS, 0, 0) / 1000, a, sizeof a);
                format_time(g_duration, b, sizeof b);
                _snprintf(line, sizeof line, "%s / %s", a, b);
                line[sizeof line - 1] = 0;
                set_status_time(line);
            }
            if (code == TB_ENDTRACK || code == TB_THUMBPOSITION || code == TB_PAGEUP || code == TB_PAGEDOWN)
            {
                g_seekDragging = FALSE;
                LRESULT pos = SendMessageA(g_seek, TBM_GETPOS, 0, 0);
                seek_to(g_duration * pos / 1000);
            }
        }
        else if ((HWND)lp == g_volume)
        {
            g_volumePct = (int)SendMessageA(g_volume, TBM_GETPOS, 0, 0);
            apply_volume();
        }
        SetFocus(hwnd);
        return 0;
    case WM_MOUSEWHEEL: // MPC-HC: wheel = volume
        on_command((short)HIWORD(wp) > 0 ? ID_VOLUME_UP : ID_VOLUME_DOWN);
        return 0;
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE && g_fullscreen)
        {
            set_fullscreen(FALSE);
            return 0;
        }
        break;
    case WM_TIMER:
        if (wp == TIMER_UI)
            update_ui();
        return 0;
    case WM_GRAPHNOTIFY:
        on_graph_event();
        return 0;
    case WM_DUSK_OPENDONE:
        if (!g_opening.empty())
            finish_open((HRESULT)wp);
        return 0;
    case WM_DUSK_RATEDONE:
        rate_done((HRESULT)wp, (double)lp / 1000.0);
        return 0;
    case WM_DUSK_GRAPHIDLE:
        on_graph_event(); // anything that came in meanwhile
        update_ui();
        return 0;
    case WM_DUSK_STEPDONE:
        step_done();
        return 0;
    case WM_DUSK_VIDEOEOS:
        g_videoEOS = TRUE;
        g_eosTicks = 0;
        if (g_renderer)
            g_renderer->CancelStep();
        return 0;
    case WM_COPYDATA: {
        // a second DPLAYER started with a file hands it to us
        COPYDATASTRUCT *cd = (COPYDATASTRUCT *)lp;
        if (g_closing || !cd || cd->dwData != 0x44555348 /* 'DUSH' */)
            return FALSE;
        std::string f((const char *)cd->lpData, cd->cbData);
        f = f.c_str();
        if (IsIconic(hwnd))
            ShowWindow(hwnd, SW_RESTORE);
        SetForegroundWindow(hwnd);
        if (!f.empty())
            PostMessageA(hwnd, WM_APP + 6, 0, (LPARAM) new std::string(f));
        return TRUE;
    }
    case WM_APP + 6: {
        std::string *f = (std::string *)lp;
        open_media(*f);
        delete f;
        return 0;
    }
    case WM_CLOSE:
        // answer at once: the graph can take a while to stop on a slow machine
        g_closing = TRUE;
        save_settings();
        ShowWindow(hwnd, SW_HIDE);
        DestroyWindow(hwnd);
        return 0;
    case WM_DUSK_VIDEOSIZE:
        InvalidateRect(g_video, NULL, FALSE);
        return 0;
    case WM_DROPFILES: {
        char f[MAX_PATH];
        if (DragQueryFileA((HDROP)wp, 0, f, sizeof f))
            open_media(f);
        DragFinish((HDROP)wp);
        return 0;
    }
    case WM_INITMENUPOPUP:
        if ((HMENU)wp == g_audioMenu)
            build_audio_menu();
        else if ((HMENU)wp == g_filterMenu)
            build_filter_menu();
        return 0;
    case WM_DESTROY:
        g_closing = TRUE;
        if (IsWindowVisible(hwnd))
            save_settings();
        close_media();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

int WINAPI WinMain(HINSTANCE hi, HINSTANCE, LPSTR cmd, int show)
{
    g_inst = hi;
    INITCOMMONCONTROLSEX icc = {sizeof icc, ICC_BAR_CLASSES};
    if (!InitCommonControlsEx(&icc))
        InitCommonControls();
    if (FAILED(CoInitialize(NULL)))
        return 1;
    load_settings();

    // command line: a file name, quoted or not (Explorer passes "%1")
    std::string arg = cmd ? cmd : "";
    while (!arg.empty() && arg[0] == ' ')
        arg.erase(0, 1);
    if (!arg.empty() && arg[0] == '"')
        arg = arg.substr(1, arg.find('"', 1) - 1);
    while (!arg.empty() && arg[arg.size() - 1] == ' ')
        arg.erase(arg.size() - 1);

    if (!g_multiInstance)
    {
        // one player for every file, like MPC-HC's default: hand the file to
        // a running Dusk Player. If it doesn't take it (it is closing), go on.
        HWND other = FindWindowA("DuskPlayer", NULL);
        if (other)
        {
            // We were started by the user (Explorer), so we may bring the
            // running player to the front; it may not do that itself on 98/Me.
            // (a player that is still closing is hidden: leave the focus to us)
            if (IsWindowVisible(other))
            {
                if (IsIconic(other))
                    ShowWindow(other, SW_RESTORE);
                SetForegroundWindow(other);
            }
            COPYDATASTRUCT cd;
            cd.dwData = 0x44555348;
            cd.cbData = (DWORD)arg.size() + 1;
            cd.lpData = (void *)arg.c_str();
            DWORD_PTR res = 0;
            if (SendMessageTimeoutA(other, WM_COPYDATA, 0, (LPARAM)&cd, SMTO_ABORTIFHUNG, 5000, &res) && res)
            {
                CoUninitialize();
                return 0;
            }
        }
    }

    // keep the window and keys responsive while decoding uses the CPU
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    graph_start();

    WNDCLASSA wc;
    ZeroMemory(&wc, sizeof wc);
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = video_proc;
    wc.hInstance = hi;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.lpszClassName = "DuskVideo";
    RegisterClassA(&wc);
    wc.style = 0;
    wc.lpfnWndProc = seek_proc;
    wc.hbrBackground = NULL;
    wc.lpszClassName = "DuskSeekBar";
    RegisterClassA(&wc);
    wc.style = 0;
    wc.lpfnWndProc = main_proc;
    wc.hIcon = LoadIconA(hi, MAKEINTRESOURCEA(IDI_APP));
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = "DuskPlayer";
    RegisterClassA(&wc);

    g_menu = LoadMenuA(hi, MAKEINTRESOURCEA(IDR_MAINFRAME));
    g_recentMenu = find_submenu(g_menu, ID_RECENT_FILES);
    g_audioMenu = find_submenu(g_menu, ID_AUDIOS);
    g_filterMenu = find_submenu(g_menu, ID_FILTERS);
    g_logo = (HBITMAP)LoadImageA(hi, MAKEINTRESOURCEA(IDB_LOGO), IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION);
    // MPC-HC's right-click menu, in its order, with the items Dusk Player has.
    // Its submenus are the main menu's own, so checks and lists stay in step.
    {
        HMENU file = GetSubMenu(g_menu, 0), view = GetSubMenu(g_menu, 1), nav = GetSubMenu(g_menu, 3);
        HMENU zoom = find_submenu(view, ID_VIEW_ZOOM_50), frame = find_submenu(view, ID_VIEW_VF_STRETCH);
        HMENU volume = find_submenu(g_menu, ID_VOLUME_UP);
        HMENU repeat = CreatePopupMenu(), rate = CreatePopupMenu();
        AppendMenuA(repeat, MF_STRING, ID_PLAY_REPEAT_ONEFILE, "Repeat &File");
        AppendMenuA(rate, MF_STRING, ID_PLAY_DECRATE, "&Decrease Rate\tCtrl+Down");
        AppendMenuA(rate, MF_STRING, ID_PLAY_INCRATE, "&Increase Rate\tCtrl+Up");
        AppendMenuA(rate, MF_STRING, ID_PLAY_RESETRATE, "R&eset Rate\tCtrl+R");
        g_popup = CreatePopupMenu();
        AppendMenuA(g_popup, MF_POPUP, (UINT_PTR)file, "&File");
        AppendMenuA(g_popup, MF_SEPARATOR, 0, NULL);
        AppendMenuA(g_popup, MF_STRING, ID_PLAY_PLAYPAUSE, "&Play/Pause\tSpace");
        AppendMenuA(g_popup, MF_STRING, ID_PLAY_STOP, "&Stop\t.");
        AppendMenuA(g_popup, MF_POPUP, (UINT_PTR)repeat, "&Repeat");
        AppendMenuA(g_popup, MF_POPUP, (UINT_PTR)rate, "&Playback Rate");
        AppendMenuA(g_popup, MF_SEPARATOR, 0, NULL);
        AppendMenuA(g_popup, MF_STRING, ID_VIEW_FULLSCREEN, "F&ull Screen\tAlt+Enter");
        AppendMenuA(g_popup, MF_POPUP, (UINT_PTR)zoom, "&Zoom");
        AppendMenuA(g_popup, MF_SEPARATOR, 0, NULL);
        AppendMenuA(g_popup, MF_POPUP, (UINT_PTR)frame, "Video &Frame");
        AppendMenuA(g_popup, MF_SEPARATOR, 0, NULL);
        AppendMenuA(g_popup, MF_POPUP, (UINT_PTR)nav, "&Navigate");
        AppendMenuA(g_popup, MF_SEPARATOR, 0, NULL);
        AppendMenuA(g_popup, MF_POPUP, (UINT_PTR)g_filterMenu, "&Filters");
        AppendMenuA(g_popup, MF_SEPARATOR, 0, NULL);
        AppendMenuA(g_popup, MF_POPUP, (UINT_PTR)g_audioMenu, "&Audio Track");
        AppendMenuA(g_popup, MF_SEPARATOR, 0, NULL);
        AppendMenuA(g_popup, MF_POPUP, (UINT_PTR)volume, "&Volume");
        AppendMenuA(g_popup, MF_SEPARATOR, 0, NULL);
        AppendMenuA(g_popup, MF_POPUP, (UINT_PTR)view, "&View");
        AppendMenuA(g_popup, MF_STRING, ID_FILE_PROPERTIES, "P&roperties\tShift+F10");
        AppendMenuA(g_popup, MF_STRING, ID_VIEW_OPTIONS, "&Options...\tO");
        AppendMenuA(g_popup, MF_SEPARATOR, 0, NULL);
        AppendMenuA(g_popup, MF_STRING, ID_FILE_EXIT, "E&xit\tAlt+X");
    }
    if (g_winX == CW_USEDEFAULT)
    {
        // no saved place: centre on the work area, as MPC-HC does (Windows'
        // default put the first window at 0,0 over the desktop icons)
        RECT work;
        SystemParametersInfoA(SPI_GETWORKAREA, 0, &work, 0);
        g_winX = work.left + (work.right - work.left - 480) / 2;
        g_winY = work.top + (work.bottom - work.top - 400) / 2;
    }
    CreateWindowExA(WS_EX_ACCEPTFILES, "DuskPlayer", APPNAME, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, g_winX,
                    g_winY, 480, 400, NULL, g_menu, hi, NULL);
    build_recent_menu();
    update_checks();
    apply_ontop(FALSE);
    ShowWindow(g_main, show);
    UpdateWindow(g_main);
    SetForegroundWindow(g_main); // started from the Run box it sometimes came up inactive

    if (!arg.empty())
        open_media(arg);

    HACCEL acc = LoadAcceleratorsA(hi, MAKEINTRESOURCEA(IDR_ACCEL));
    MSG m;
    while (GetMessageA(&m, NULL, 0, 0) > 0)
    {
        if (!TranslateAcceleratorA(g_main, acc, &m))
        {
            TranslateMessage(&m);
            DispatchMessageA(&m);
        }
    }
    graph_stop();
    // Settings are saved and the graph is released. End here rather than
    // returning: the DLLs' detach code at exit took up to 53 s in run 26
    // (one thread left in DPLAYER.EXE), and once waited forever (run 25).
    quit_now();
    return 0;
}
