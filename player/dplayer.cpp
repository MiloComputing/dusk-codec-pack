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
#include <shlobj.h>
#include <olectl.h>
#include <stdio.h>
#include <math.h>
#include <string>
#include <vector>
#include <algorithm>
#include "renderer.h"
#include "resource.h"
#include "dusk_version.h"
#include "assoc.h"
#include "imgsave.h"
#include <dvdevcod.h>
#include <initguid.h> // defines IID_ILAVAudioSettings here
#include "LAVAudioSettings.h"

#define APPNAME "Dusk Player"
#define REGKEY "Software\\Dusk\\Player"
#define WM_GRAPHNOTIFY (WM_APP + 1)
#define WM_DUSK_OPENDONE (WM_APP + 5) // wParam = HRESULT of RenderFile
#define WM_DUSK_PLNEXT (WM_APP + 40)  // wParam = playlist entry to play (end of the previous one)
#define TIMER_UI 1

enum { IDC_SEEK = 2001, IDC_VOLUME = 2004, IDC_STATUSBAR };

// ---- state ----
static HINSTANCE g_inst;
static HWND g_main, g_video, g_seek, g_toolbar, g_mutebar, g_volume, g_status;
static double g_rate = 1.0;
static HMENU g_menu;
static std::string g_file;
static std::vector<std::string> g_recent;
// MPC-HC's "Remember file position": the last 20 files not played to the end
struct PosEntry
{
    std::string path;
    LONGLONG pos;
};
static std::vector<PosEntry> g_positions;
static BOOL g_rememberPos = TRUE;
static BOOL g_keepHistory = TRUE; // Options > Player: keep the recent files list
static BOOL g_autoZoom = TRUE;    // Options > Playback: size the window to the video on open
static std::string g_audioRenderer; // Options > Output: by name, "" = DirectShow's choice
static IBaseFilter *g_audioFilter;  // that renderer while a file opens
static int g_optPage;               // the Options page shown last
static CSubTrack g_extSubs, g_embSubs; // a subtitle file; the splitter's track
static std::string g_extSubPath;
static CSubSink *g_subSink;         // in the graph while a file opens
static int g_subSource;             // 0 none, 1 the file, 2 the splitter's track
static BOOL g_subsOn = TRUE;
static LONGLONG g_subDelay;         // 100 ns, positive: later
static HMENU g_subMenu;
static std::string g_osd;           // a message in the status bar for a moment
static DWORD g_osdUntil;
static void start_subs(const std::string &path);
static BOOL is_subtitle_file(const std::string &path);
static void load_subtitle(const std::string &path);
static IBaseFilter *create_audio_renderer(const std::string &name);
// Favorites menu: name, file, position (0 = from the start)
struct FavEntry
{
    std::string name, path;
    LONGLONG pos;
};
static std::vector<FavEntry> g_favs;
// Playlist bar (MPC-HC: Ctrl+7)
static std::vector<std::string> g_plist;
static int g_plCur = -1;
static BOOL g_showPlaylist;
static HWND g_plbox;
static LONGLONG g_openSeek = -1; // start position for the file being opened (a favorite), -1 none
#define PL_H 110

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

// chapters: the splitter's (IAMExtendedSeeking), or the DVD title's
struct Chapter
{
    LONGLONG t;
    std::string name;
};
static std::vector<Chapter> g_chapters;
static HMENU g_chapMenu;
static LONGLONG g_abA = -1, g_abB = -1; // A-B repeat points, -1 not set
static int g_audioDelay;                // ms, on top of Dusk Audio's own setting
static int g_color[4];                  // brightness, contrast, hue, saturation
static std::string g_snapDir;           // Save Image: last folder
static int g_snapType = IMG_JPG;
// DVD (DirectShow's DVD Navigator)
static BOOL g_dvd;
static IBaseFilter *g_dvdNav;
static IDvdControl2 *g_dvdCtl;
static IDvdInfo2 *g_dvdInfo;
static DVD_DOMAIN g_dvdDomain = DVD_DOMAIN_Stop; // read by the worker, under g_qlock
static ULONG g_dvdTitle, g_dvdChapter;
static LONGLONG g_dvdTitleLen;
static BOOL dvd_in_menu();
static void dvd_cmd(int cmd, long a = 0, long b = 0, LONGLONG t = 0);
static ULONG g_chapTitle;               // the DVD title g_chapters is for
static void osd(const std::string &text);
static void load_chapters();
static void apply_audio_delay(BOOL announce);
static void update_ui_dvd(LONGLONG cur, OAFilterState s);
static BOOL dvd_folder(std::string p, std::string *vts);
static BOOL open_dvd(const std::string &path);
enum { D_MENU, D_SELECT, D_ACTIVATE, D_BACK, D_RESUME, D_SELECT_AT /* unused */, D_ACTIVATE_AT, D_CHAPTER, D_NEXTCH, D_PREVCH,
       D_TIME, D_AUDIO, D_SUB, D_SUBSTATE };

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
    g_rememberPos = reg_dword(k, "RememberPosition", 1);
    g_keepHistory = reg_dword(k, "KeepHistory", 1);
    g_autoZoom = reg_dword(k, "AutoZoom", 1);
    g_optPage = (int)reg_dword(k, "OptionsPage", 0);
    {
        char v[256];
        DWORD size = sizeof v, type = 0;
        if (RegQueryValueExA(k, "AudioRenderer", NULL, &type, (BYTE *)v, &size) == ERROR_SUCCESS && type == REG_SZ)
            g_audioRenderer = v;
    }
    g_showPlaylist = reg_dword(k, "ShowPlaylist", 0);
    {
        static const char *cn[] = {"Brightness", "Contrast", "Hue", "Saturation"};
        for (int i = 0; i < 4; i++)
        {
            int v = (int)reg_dword(k, cn[i], 0), lim = i == 2 ? 180 : 100;
            g_color[i] = v < -lim || v > lim ? 0 : v;
        }
        char v[MAX_PATH];
        DWORD size = sizeof v, type = 0;
        if (RegQueryValueExA(k, "SnapshotFolder", NULL, &type, (BYTE *)v, &size) == ERROR_SUCCESS && type == REG_SZ)
            g_snapDir = v;
        g_snapType = (int)reg_dword(k, "SnapshotType", IMG_JPG) % 3;
    }
    // "Pos<n>" = "<ms>|<path>", "Fav<n>" = "<ms>\t<name>\t<path>"
    for (int i = 0; i < 20; i++)
    {
        char name[16], v[MAX_PATH + 32];
        DWORD size = sizeof v, type = 0;
        _snprintf(name, sizeof name, "Pos%d", i);
        if (RegQueryValueExA(k, name, NULL, &type, (BYTE *)v, &size) == ERROR_SUCCESS && type == REG_SZ)
        {
            char *bar = strchr(v, '|');
            if (bar && bar[1])
                g_positions.push_back({bar + 1, (LONGLONG)strtoul(v, NULL, 10) * 10000});
        }
    }
    for (int i = 0; i < 64; i++)
    {
        char name[16], v[2 * MAX_PATH + 64];
        DWORD size = sizeof v, type = 0;
        _snprintf(name, sizeof name, "Fav%d", i);
        if (RegQueryValueExA(k, name, NULL, &type, (BYTE *)v, &size) != ERROR_SUCCESS || type != REG_SZ)
            break;
        char *t1 = strchr(v, '\t'), *t2 = t1 ? strchr(t1 + 1, '\t') : NULL;
        if (t1 && t2 && t2[1])
        {
            *t1 = *t2 = 0;
            g_favs.push_back({t1 + 1, t2 + 1, (LONGLONG)strtoul(v, NULL, 10) * 10000});
        }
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
    v = g_rememberPos; RegSetValueExA(k, "RememberPosition", 0, REG_DWORD, (BYTE *)&v, sizeof v);
    v = g_keepHistory; RegSetValueExA(k, "KeepHistory", 0, REG_DWORD, (BYTE *)&v, sizeof v);
    v = g_autoZoom; RegSetValueExA(k, "AutoZoom", 0, REG_DWORD, (BYTE *)&v, sizeof v);
    v = (DWORD)g_optPage; RegSetValueExA(k, "OptionsPage", 0, REG_DWORD, (BYTE *)&v, sizeof v);
    RegSetValueExA(k, "AudioRenderer", 0, REG_SZ, (const BYTE *)g_audioRenderer.c_str(), (DWORD)g_audioRenderer.size() + 1);
    v = g_showPlaylist; RegSetValueExA(k, "ShowPlaylist", 0, REG_DWORD, (BYTE *)&v, sizeof v);
    {
        static const char *cn[] = {"Brightness", "Contrast", "Hue", "Saturation"};
        for (int i = 0; i < 4; i++)
        {
            v = (DWORD)g_color[i];
            RegSetValueExA(k, cn[i], 0, REG_DWORD, (BYTE *)&v, sizeof v);
        }
        RegSetValueExA(k, "SnapshotFolder", 0, REG_SZ, (const BYTE *)g_snapDir.c_str(), (DWORD)g_snapDir.size() + 1);
        v = (DWORD)g_snapType; RegSetValueExA(k, "SnapshotType", 0, REG_DWORD, (BYTE *)&v, sizeof v);
    }
    for (int i = 0; i < 20; i++)
    {
        char name[16], val[MAX_PATH + 32];
        _snprintf(name, sizeof name, "Pos%d", i);
        if (i < (int)g_positions.size())
        {
            _snprintf(val, sizeof val, "%lu|%s", (unsigned long)(g_positions[i].pos / 10000), g_positions[i].path.c_str());
            val[sizeof val - 1] = 0;
            RegSetValueExA(k, name, 0, REG_SZ, (const BYTE *)val, (DWORD)strlen(val) + 1);
        }
        else
            RegDeleteValueA(k, name);
    }
    for (int i = 0; i < 64; i++)
    {
        char name[16], val[2 * MAX_PATH + 64];
        _snprintf(name, sizeof name, "Fav%d", i);
        if (i < (int)g_favs.size())
        {
            _snprintf(val, sizeof val, "%lu\t%s\t%s", (unsigned long)(g_favs[i].pos / 10000), g_favs[i].name.c_str(),
                      g_favs[i].path.c_str());
            val[sizeof val - 1] = 0;
            RegSetValueExA(k, name, 0, REG_SZ, (const BYTE *)val, (DWORD)strlen(val) + 1);
        }
        else
            RegDeleteValueA(k, name);
    }
    RegCloseKey(k);
}

static void add_recent(const std::string &path)
{
    if (!g_keepHistory)
        return;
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

// a DVD stream's language, as Windows names it
static std::string lang_name(LCID lc)
{
    char n[64] = "";
    if (!lc || !GetLocaleInfoA(lc, LOCALE_SENGLANGUAGE, n, sizeof n) || !n[0])
        return "Unknown";
    return n;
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
    if (g_dvdInfo)
    {
        ULONG n = 0, cur = 0;
        if (SUCCEEDED(g_dvdInfo->GetCurrentAudio(&n, &cur)))
            for (ULONG i = 0; i < n && i < 8; i++)
            {
                BOOL en = FALSE;
                if (FAILED(g_dvdInfo->IsAudioStreamEnabled(i, &en)) || !en)
                    continue;
                LCID lc = 0;
                g_dvdInfo->GetAudioLanguage(i, &lc);
                DVD_AudioAttributes at;
                ZeroMemory(&at, sizeof at);
                std::string fmt;
                if (SUCCEEDED(g_dvdInfo->GetAudioAttributes(i, &at)))
                {
                    static const char *names[] = {"AC3", "MPEG-1", "MPEG-2", "LPCM", "DTS", "SDDS"};
                    char f[48];
                    _snprintf(f, sizeof f, " (%s, %d ch)", (unsigned)at.AudioFormat < 6 ? names[at.AudioFormat] : "audio",
                              (int)at.bNumberOfChannels);
                    f[sizeof f - 1] = 0;
                    fmt = f;
                }
                out.push_back({(long)i, lang_name(lc) + fmt, i == cur});
            }
        return out;
    }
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
    if (g_dvd)
    {
        if (n < t.size())
            dvd_cmd(D_AUDIO, t[n].index);
        return;
    }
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
    CheckMenuItem(g_menu, ID_VIEW_PLAYLIST, g_showPlaylist ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(g_menu, ID_VOLUME_MUTE, g_muted ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(g_menu, ID_VIEW_ZOOM_50, g_zoomSel == 50 ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(g_menu, ID_VIEW_ZOOM_100, g_zoomSel == 100 ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(g_menu, ID_VIEW_ZOOM_200, g_zoomSel == 200 ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(g_menu, ID_VIEW_ZOOM_AUTOFIT, g_zoomSel == 0 ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(g_menu, ID_PLAY_REPEAT_AB, g_abA >= 0 && g_abB > g_abA ? MF_CHECKED : MF_UNCHECKED);
    static const UINT dvdOnly[] = {ID_NAVIGATE_TITLEMENU, ID_NAVIGATE_ROOTMENU, ID_NAVIGATE_SUBPICTUREMENU,
                                   ID_NAVIGATE_AUDIOMENU, ID_NAVIGATE_ANGLEMENU, ID_NAVIGATE_CHAPTERMENU};
    for (size_t i = 0; i < sizeof dvdOnly / sizeof dvdOnly[0]; i++)
        EnableMenuItem(g_menu, dvdOnly[i], g_dvd ? MF_ENABLED : MF_GRAYED);
    UINT pic = g_renderer ? MF_ENABLED : MF_GRAYED, ab = g_control && !g_dvd ? MF_ENABLED : MF_GRAYED;
    EnableMenuItem(g_menu, ID_FILE_SAVE_IMAGE, pic);
    EnableMenuItem(g_menu, ID_FILE_SAVE_IMAGE_AUTO, pic);
    EnableMenuItem(g_menu, ID_PLAY_REPEAT_AB_MARK_A, ab);
    EnableMenuItem(g_menu, ID_PLAY_REPEAT_AB_MARK_B, ab);
    EnableMenuItem(g_menu, ID_PLAY_REPEAT_AB, ab);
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
    if (enabled && g_duration > 0)
    {
        int w = ch.right - ch.left;
        if (g_abA >= 0)
        {
            // the part that repeats, in the selection colour (just A: a line)
            RECT ab = ch;
            ab.left = ch.left + (int)(g_abA * w / g_duration);
            ab.right = g_abB > g_abA ? ch.left + (int)(g_abB * w / g_duration) : ab.left + 2;
            if (ab.right > ch.right)
                ab.right = ch.right;
            fill_rect(dc, ab, GetSysColor(COLOR_HIGHLIGHT));
        }
        // chapters: a mark at each start, as in MPC-HC
        for (size_t i = 0; i < g_chapters.size(); i++)
            if (g_chapters[i].t > 0 && g_chapters[i].t < g_duration)
            {
                int x = ch.left + (int)(g_chapters[i].t * w / g_duration);
                RECT m = {x, ch.top, x + 1, ch.bottom};
                fill_rect(dc, m, shadow);
            }
    }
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
    BOOL pl = g_showPlaylist && !g_fullscreen && g_plbox;
    if (pl)
    {
        y -= PL_H;
        MoveWindow(g_plbox, 0, y, w, PL_H, TRUE);
    }
    if (g_plbox)
        ShowWindow(g_plbox, pl ? SW_SHOW : SW_HIDE);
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
    // a fixed zoom that does not fit is cut down to fit, as MPC-HC does (run
    // 35: 640x360 at 100% with the playlist put the status bar under the
    // taskbar on 800x600)
    {
        int mw = (work.right - work.left) - extraW, mh = (work.bottom - work.top) - extraH;
        if (mw > 0 && mh > 0 && (w > mw || h > mh))
        {
            int f = std::min(MulDiv(mw, 1000, w), MulDiv(mh, 1000, h));
            w = MulDiv(w, f, 1000);
            h = MulDiv(h, f, 1000);
        }
    }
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
    if (g_dvd && !g_file.empty())
    {
        // a DVD: its volume label, as Windows shows the drive ("DUSKDVD (E:)"),
        // or the folder's name
        std::string p = g_file;
        while (p.size() > 3 && p[p.size() - 1] == '\\')
            p.erase(p.size() - 1);
        char label[64] = "";
        std::string name;
        if (p.size() <= 3)
        {
            std::string root = p.substr(0, 2) + "\\";
            UINT oldMode = SetErrorMode(SEM_FAILCRITICALERRORS);
            GetVolumeInformationA(root.c_str(), label, sizeof label, NULL, NULL, NULL, NULL, 0);
            SetErrorMode(oldMode);
            name = std::string(label[0] ? label : "DVD") + " (" + p.substr(0, 2) + ")";
        }
        else
        {
            const char *base = strrchr(p.c_str(), '\\');
            name = base ? base + 1 : p;
            if (!lstrcmpiA(name.c_str(), "VIDEO_TS") && base)
            {
                std::string up = p.substr(0, base - p.c_str());
                const char *b2 = strrchr(up.c_str(), '\\');
                name = up.size() <= 2 ? up : b2 ? b2 + 1 : up;
            }
        }
        t = name + " - " + APPNAME;
    }
    else if (!g_file.empty())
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
#define WM_DUSK_DVDFAIL (WM_APP + 9)   // wParam = D_ command, lParam = its HRESULT
enum GraphOp { G_RUN, G_PAUSE, G_SEEK, G_RATE, G_STEP, G_CLOSE, G_QUIT, G_DVD };
struct GraphCmd
{
    GraphOp op;
    LONGLONG t;
    double rate;
    int cmd;     // G_DVD: D_...
    long a, b;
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
    LONGLONG pos = 0, len = 0;
    OAFilterState st = State_Stopped;
    DVD_DOMAIN dom = DVD_DOMAIN_Stop;
    ULONG title = 0, chapter = 0;
    if (g_dvdInfo)
    {
        // a DVD: the time in the title, from the navigator
        DVD_PLAYBACK_LOCATION2 loc;
        DVD_HMSF_TIMECODE tc;
        ULONG flags = 0;
        g_dvdInfo->GetCurrentDomain(&dom);
        if (SUCCEEDED(g_dvdInfo->GetCurrentLocation(&loc)))
        {
            title = loc.TitleNum;
            chapter = loc.ChapterNum;
            ULONG fps = (loc.TimeCodeFlags & DVD_TC_FLAG_25fps) ? 25 : 30;
            pos = ((LONGLONG)loc.TimeCode.bHours * 3600 + loc.TimeCode.bMinutes * 60 + loc.TimeCode.bSeconds) * 10000000 +
                  (LONGLONG)loc.TimeCode.bFrames * 10000000 / fps;
        }
        if (dom == DVD_DOMAIN_Title && SUCCEEDED(g_dvdInfo->GetTotalTitleTime(&tc, &flags)))
            len = ((LONGLONG)tc.bHours * 3600 + tc.bMinutes * 60 + tc.bSeconds) * 10000000;
    }
    else
        g_seeking->GetCurrentPosition(&pos);
    g_control->GetState(0, &st);
    LeaveCriticalSection(&g_pollLock);
    EnterCriticalSection(&g_qlock);
    g_pollPos = pos;
    g_pollState = st;
    g_pollValid = TRUE;
    if (g_dvd)
    {
        g_dvdDomain = dom;
        g_dvdTitle = title;
        g_dvdChapter = chapter;
        g_dvdTitleLen = len;
    }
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
        if (!g_dvd && st == State_Paused && g_lastOp != G_SEEK && g_renderer && g_renderer->PicturePos(&pic))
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
    case G_DVD: {
        if (!g_dvdCtl)
            break;
        // no flags: the navigator queues the command and returns at once
        // (with DVD_CMD_FLAG_Flush, ShowMenu waited for the buffers to empty)
        const DWORD fl = DVD_CMD_FLAG_None;
        POINT pt = {c.a, c.b};
        HRESULT hr = S_OK;
        switch (c.cmd)
        {
        case D_MENU: hr = g_dvdCtl->ShowMenu((DVD_MENU_ID)c.a, fl, NULL); break;
        case D_SELECT: hr = g_dvdCtl->SelectRelativeButton((DVD_RELATIVE_BUTTON)c.a); break;
        case D_ACTIVATE: hr = g_dvdCtl->ActivateButton(); break;
        case D_BACK: hr = g_dvdCtl->ReturnFromSubmenu(fl, NULL); break;
        case D_RESUME: hr = g_dvdCtl->Resume(fl, NULL); break;
        case D_ACTIVATE_AT: {
            // The navigator maps a window point to a button through the video
            // renderer's IBasicVideo. Dusk's renderer doesn't offer it: with it
            // the navigator also asks the renderer for Macrovision, which a GDI
            // renderer can't do, and stops (run 40, DVD error 6). So menus go
            // by the keyboard; a click that finds no button says so.
            POINT wpt = {(LONG)(c.t & 0xFFFF), (LONG)((c.t >> 16) & 0xFFFF)};
            if (FAILED(g_dvdCtl->ActivateAtPosition(wpt)))
                PostMessageA(g_main, WM_DUSK_DVDFAIL, 99, 0);
            break;
        }
        case D_CHAPTER: hr = g_dvdCtl->PlayChapterInTitle(c.a, c.b, fl, NULL); break;
        case D_NEXTCH: hr = g_dvdCtl->PlayNextChapter(fl, NULL); break;
        case D_PREVCH: hr = g_dvdCtl->PlayPrevChapter(fl, NULL); break;
        case D_TIME: {
            LONGLONG s = c.t / 10000000;
            DVD_HMSF_TIMECODE tc = {(BYTE)(s / 3600), (BYTE)(s / 60 % 60), (BYTE)(s % 60), 0};
            g_dvdCtl->PlayAtTime(&tc, fl, NULL);
            break;
        }
        case D_AUDIO: g_dvdCtl->SelectAudioStream(c.a, fl, NULL); break;
        case D_SUB:
            g_dvdCtl->SelectSubpictureStream(c.a, fl, NULL);
            g_dvdCtl->SetSubpictureState(TRUE, fl, NULL);
            break;
        case D_SUBSTATE: g_dvdCtl->SetSubpictureState(c.a, fl, NULL); break;
        }
        // pointing between buttons is no news; anything else the disc refuses is
        if (FAILED(hr) && c.cmd != D_SELECT_AT)
            PostMessageA(g_main, WM_DUSK_DVDFAIL, (WPARAM)c.cmd, (LPARAM)hr);
        break;
    }
    case G_QUIT: break;
    }
}

static DWORD WINAPI graph_worker(LPVOID)
{
    CoInitialize(NULL);
    DWORD lastPoll = GetTickCount();
    for (;;)
    {
        // Pump this thread's messages while waiting: the DVD Navigator makes
        // a hidden window on the thread that runs its graph and sends it
        // messages from its own thread. Unanswered, they held the navigator,
        // and with it the picture and every later DVD command (run 40).
        DWORD w = MsgWaitForMultipleObjects(1, &g_qevent, FALSE, 250, QS_ALLINPUT);
        if (w == WAIT_OBJECT_0 + 1)
        {
            MSG m;
            while (PeekMessageA(&m, NULL, 0, 0, PM_REMOVE))
                DispatchMessageA(&m);
            if (GetTickCount() - lastPoll >= 250)
            {
                graph_poll();
                lastPoll = GetTickCount();
            }
            continue;
        }
        if (w == WAIT_TIMEOUT)
        {
            graph_poll();
            lastPoll = GetTickCount();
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
    GraphCmd c = {op, t, rate, 0, 0, 0};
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

// a DVD Navigator command, on the worker like everything else
static void dvd_cmd(int cmd, long a, long b, LONGLONG t)
{
    if (!g_control || !g_dvdCtl)
        return;
    const char *label = NULL;
    g_busyLabel.clear(); // nothing to say in the status bar for these
    GraphCmd c = {G_DVD, t, 1.0, cmd, a, b};
    EnterCriticalSection(&g_qlock);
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

// Remember where the current file was left (MPC-HC: "Remember file position").
// Played to the end, or left in the first or last 5 s: forget it.
static void remember_current()
{
    if (g_file.empty() || g_dvd)
        return;
    for (size_t i = 0; i < g_positions.size(); i++)
        if (!lstrcmpiA(g_positions[i].path.c_str(), g_file.c_str()))
        {
            g_positions.erase(g_positions.begin() + i);
            break;
        }
    LONGLONG pos = g_lastPos;
    if (!g_rememberPos || g_ended || pos < 50000000 || (g_duration > 0 && pos > g_duration - 50000000))
        return;
    g_positions.insert(g_positions.begin(), {g_file, pos});
    if (g_positions.size() > 20)
        g_positions.resize(20);
}

static LONGLONG remembered_pos(const std::string &path)
{
    for (size_t i = 0; i < g_positions.size(); i++)
        if (!lstrcmpiA(g_positions[i].path.c_str(), path.c_str()))
            return g_positions[i].pos;
    return 0;
}

static void close_media()
{
    remember_current();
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
    if (g_dvdCtl) { g_dvdCtl->Release(); g_dvdCtl = NULL; }
    if (g_dvdInfo) { g_dvdInfo->Release(); g_dvdInfo = NULL; }
    if (g_dvdNav) { g_dvdNav->Release(); g_dvdNav = NULL; }
    g_dvd = FALSE;
    g_dvdDomain = DVD_DOMAIN_Stop;
    g_dvdTitle = g_dvdChapter = 0;
    g_dvdTitleLen = 0;
    g_chapters.clear();
    g_chapTitle = 0;
    g_abA = g_abB = -1;
    if (g_seeking) { g_seeking->Release(); g_seeking = NULL; }
    if (g_control) { g_control->Release(); g_control = NULL; }
    if (g_renderer) { g_renderer->Release(); g_renderer = NULL; }
    if (g_graph) { g_graph->Release(); g_graph = NULL; }
    g_extSubs.Clear();
    g_embSubs.Clear();
    g_extSubPath.clear();
    g_subSource = 0;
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

// any of the filter's pins connected
static BOOL filter_connected(IBaseFilter *f)
{
    IEnumPins *e = NULL;
    BOOL c = FALSE;
    if (f && SUCCEEDED(f->EnumPins(&e)) && e)
    {
        IPin *p = NULL, *peer = NULL;
        while (!c && e->Next(1, &p, NULL) == S_OK)
        {
            if (SUCCEEDED(p->ConnectedTo(&peer)) && peer)
            {
                peer->Release();
                c = TRUE;
            }
            p->Release();
        }
        e->Release();
    }
    return c;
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
        g_renderer->SetColor(g_color[0], g_color[1], g_color[2], g_color[3]);
        // in the graph before rendering, so DirectShow connects video to it
        // instead of adding Windows' Video Renderer
        g_graph->AddFilter(g_renderer, L"Dusk Video Renderer");
        // the subtitle pin connects to this; it hands the text to g_embSubs
        g_embSubs.SetSrt();
        HRESULT hr3 = S_OK;
        g_subSink = new CSubSink(&g_embSubs, &hr3);
        g_subSink->AddRef();
        g_graph->AddFilter(g_subSink, L"Dusk Subtitles");
        // the audio renderer chosen in Options > Output, in the graph first
        // for the same reason
        if (!g_audioRenderer.empty() && (g_audioFilter = create_audio_renderer(g_audioRenderer)) != NULL)
            g_graph->AddFilter(g_audioFilter, widen(g_audioRenderer).c_str());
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
        if (g_dvd && hr == REGDB_E_CLASSNOTREG)
            _snprintf(m, sizeof m, "Cannot play this DVD: Windows' DVD Navigator (from DirectX) is not installed.\n%s",
                      path.c_str());
        else
            _snprintf(m, sizeof m, "Cannot play this %s:\n%s\n\n(error 0x%08lX)", g_dvd ? "DVD" : "file", path.c_str(),
                      (unsigned long)hr);
        m[sizeof m - 1] = 0;
        g_openSeek = -1;
        if (g_audioFilter)
        {
            g_audioFilter->Release();
            g_audioFilter = NULL;
        }
        if (g_subSink)
        {
            g_subSink->Release();
            g_subSink = NULL;
        }
        close_media();
        msgbox(m);
        return;
    }
    if (g_audioFilter)
    {
        // not used (no audio): out of the graph, so it is not its clock
        if (!filter_connected(g_audioFilter))
            g_graph->RemoveFilter(g_audioFilter);
        g_audioFilter->Release();
        g_audioFilter = NULL;
    }
    if (g_subSink)
    {
        // no subtitle pin: out of the graph
        if (!filter_connected(g_subSink))
            g_graph->RemoveFilter(g_subSink);
        g_subSink->Release();
        g_subSink = NULL;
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
    if (g_dvd)
    {
        // The navigator sends video and sound from one thread, the video some
        // way ahead. With the sound renderer as the clock, a picture waiting
        // for its time held up the sound it was waiting for, and the clock
        // stopped with it (run 40: the title froze after a few frames). The
        // system clock keeps going whatever the sound does.
        IReferenceClock *clk = NULL;
        IMediaFilter *mf = NULL;
        if (SUCCEEDED(CoCreateInstance(CLSID_SystemClock, NULL, CLSCTX_INPROC_SERVER, IID_IReferenceClock, (void **)&clk)) &&
            SUCCEEDED(g_graph->QueryInterface(IID_IMediaFilter, (void **)&mf)))
            mf->SetSyncSource(clk);
        if (mf)
            mf->Release();
        if (clk)
            clk->Release();
    }
    if (g_seeking && !g_dvd)
    {
        g_seeking->SetTimeFormat(&TIME_FORMAT_MEDIA_TIME);
        g_seeking->GetDuration(&g_duration);
    }
    load_chapters();
    apply_audio_delay(FALSE);
    SendMessageA(g_seek, TBM_SETRANGEMAX, TRUE, 1000);
    g_file = path;
    add_recent(path);
    build_recent_menu();
    build_audio_menu();
    build_filter_menu();
    apply_volume();
    set_title();
    if (g_renderer && g_autoZoom && !IsZoomed(g_main) && !g_fullscreen)
        zoom(g_zoomSel); // the video size is known once the renderer is connected
    if (!g_dvd)
        start_subs(path);
    update_toolbar_enabled(TRUE, g_renderer != NULL, TRUE);
    // a favorite's position, else where this file was left last time
    LONGLONG start = g_dvd ? 0 : g_openSeek >= 0 ? g_openSeek : g_rememberPos ? remembered_pos(path) : 0;
    g_openSeek = -1;
    if (start > 0 && (g_duration <= 0 || start < g_duration))
    {
        seek_to(start);
        // the graph is stopped: no flush reaches the renderer, so the
        // "Seeking..." wait for one would last its full minute (run 35)
        g_seekPending = FALSE;
    }
    play();
    SetTimer(g_main, TIMER_UI, 250, NULL);
}

static void seek_to(LONGLONG t)
{
    if (g_dvd)
    {
        // only within a title, and the navigator goes by whole seconds
        if (g_dvdDomain == DVD_DOMAIN_Title && t >= 0 && (g_duration <= 0 || t < g_duration))
        {
            g_lastPos = t;
            dvd_cmd(D_TIME, 0, 0, t);
        }
        return;
    }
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
    if (g_dvd)
    {
        osd("Speed changes are not available for DVDs");
        return;
    }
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
    if (!g_control || !g_renderer || g_ended || g_dvd)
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
    if (g_abA >= 0 && g_abB > g_abA && !g_dvd)
    {
        seek_to(g_abA);
        play();
        return;
    }
    if (g_repeat)
    {
        seek_to(0);
        play();
        return;
    }
    if (g_plCur >= 0 && g_plCur + 1 < (int)g_plist.size())
    {
        // the next playlist entry (posted: not from inside the event handler)
        g_ended = TRUE;
        PostMessageA(g_main, WM_DUSK_PLNEXT, (WPARAM)(g_plCur + 1), 0);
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
        if (g_busyLabel.empty())
            return; // a DVD menu command: keep the status as it is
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
    if (g_dvd)
    {
        update_ui_dvd(cur, s);
        return;
    }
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
    // A-B repeat: back to A once the picture passes B
    if (g_abA >= 0 && g_abB > g_abA && !g_ended && !g_seekPending && g_target == 1 && s == State_Running &&
        cur >= g_abB)
    {
        seek_to(g_abA);
        return;
    }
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
    if (GetTickCount() < g_osdUntil && !g_osd.empty())
        lstrcpynA(line, g_osd.c_str(), sizeof line);
    set_status(line);
    _snprintf(line, sizeof line, "%s / %s", a, b);
    line[sizeof line - 1] = 0;
    set_status_time(line);
}

// ---- playlist (MPC-HC's Playlist bar) ----
static BOOL is_playlist_file(const std::string &path)
{
    const char *e = strrchr(path.c_str(), '.');
    return e && (!lstrcmpiA(e, ".m3u") || !lstrcmpiA(e, ".m3u8") || !lstrcmpiA(e, ".pls"));
}

static std::string base_name(const std::string &path)
{
    size_t s = path.find_last_of("\\/");
    return s == std::string::npos ? path : path.substr(s + 1);
}

// relative entries are relative to the playlist's folder
static std::string resolve_entry(const std::string &dir, std::string e)
{
    while (!e.empty() && (e[e.size() - 1] == '\r' || e[e.size() - 1] == '\n' || e[e.size() - 1] == ' '))
        e.erase(e.size() - 1);
    size_t s = 0;
    while (s < e.size() && (e[s] == ' ' || e[s] == '\t'))
        s++;
    e = e.substr(s);
    for (size_t i = 0; i < e.size(); i++)
        if (e[i] == '/')
            e[i] = '\\';
    if (e.empty() || (e.size() > 1 && e[1] == ':') || (e.size() > 1 && e[0] == '\\' && e[1] == '\\'))
        return e;
    if (e[0] == '\\')
        return dir.substr(0, 2) + e; // same drive
    return dir + e;
}

static std::vector<std::string> read_playlist(const std::string &path)
{
    std::vector<std::string> out;
    FILE *f = fopen(path.c_str(), "rb");
    if (!f)
        return out;
    std::string dir = path.substr(0, path.find_last_of('\\') + 1);
    BOOL pls = !lstrcmpiA(strrchr(path.c_str(), '.'), ".pls");
    char line[2 * MAX_PATH];
    BOOL first = TRUE;
    while (fgets(line, sizeof line, f))
    {
        char *l = line;
        if (first && (BYTE)l[0] == 0xEF && (BYTE)l[1] == 0xBB && (BYTE)l[2] == 0xBF)
            l += 3; // UTF-8 BOM
        first = FALSE;
        if (pls)
        {
            // FileN=path
            if (_strnicmp(l, "File", 4) == 0 && isdigit((BYTE)l[4]))
            {
                char *eq = strchr(l, '=');
                if (eq)
                {
                    std::string e = resolve_entry(dir, eq + 1);
                    if (!e.empty())
                        out.push_back(e);
                }
            }
        }
        else if (l[0] != '#')
        {
            std::string e = resolve_entry(dir, l);
            if (!e.empty())
                out.push_back(e);
        }
    }
    fclose(f);
    return out;
}

static BOOL write_playlist(const std::string &path)
{
    FILE *f = fopen(path.c_str(), "wb");
    if (!f)
        return FALSE;
    const char *e = strrchr(path.c_str(), '.');
    if (e && !lstrcmpiA(e, ".pls"))
    {
        fprintf(f, "[playlist]\r\n");
        for (size_t i = 0; i < g_plist.size(); i++)
            fprintf(f, "File%u=%s\r\nTitle%u=%s\r\n", (unsigned)(i + 1), g_plist[i].c_str(), (unsigned)(i + 1),
                    base_name(g_plist[i]).c_str());
        fprintf(f, "NumberOfEntries=%u\r\nVersion=2\r\n", (unsigned)g_plist.size());
    }
    else
    {
        fprintf(f, "#EXTM3U\r\n");
        for (size_t i = 0; i < g_plist.size(); i++)
            fprintf(f, "%s\r\n", g_plist[i].c_str());
    }
    BOOL ok = !ferror(f);
    fclose(f);
    return ok;
}

static void pl_refresh()
{
    if (!g_plbox)
        return;
    SendMessageA(g_plbox, WM_SETREDRAW, FALSE, 0);
    SendMessageA(g_plbox, LB_RESETCONTENT, 0, 0);
    for (size_t i = 0; i < g_plist.size(); i++)
    {
        char line[MAX_PATH + 16];
        _snprintf(line, sizeof line, "%s%u. %s", (int)i == g_plCur ? "> " : "   ", (unsigned)(i + 1),
                  base_name(g_plist[i]).c_str());
        line[sizeof line - 1] = 0;
        SendMessageA(g_plbox, LB_ADDSTRING, 0, (LPARAM)line);
    }
    if (g_plCur >= 0 && g_plCur < (int)g_plist.size())
        SendMessageA(g_plbox, LB_SETCURSEL, (WPARAM)g_plCur, 0);
    SendMessageA(g_plbox, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(g_plbox, NULL, TRUE);
}

static void play_entry(int n)
{
    if (n < 0 || n >= (int)g_plist.size())
        return;
    g_plCur = n;
    pl_refresh();
    open_media(std::string(g_plist[n]));
}

// The media files in a folder, by name (not the folders under it).
static std::vector<std::string> folder_media(std::string folder)
{
    static const char *exts[] = {".mkv", ".mka", ".webm", ".mp4", ".m4a", ".m4v", ".mov", ".avi", ".mpg", ".mpeg",
                                 ".vob", ".ts",  ".m2ts", ".flv", ".ogg", ".ogv", ".opus", ".flac", ".mp3", ".wav",
                                 ".wma", ".wmv", ".asf",  ".3gp"};
    if (folder.empty() || folder[folder.size() - 1] != '\\')
        folder += '\\';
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
    return files;
}

// A file the user opened (dialog, recent list, drop, command line, a
// favorite): like MPC-HC, it replaces the playlist; a .m3u/.pls file loads
// as the playlist and plays from its first entry.
static void open_user(const std::string &path)
{
    if (is_subtitle_file(path))
    {
        // a subtitle file dropped or opened with a video playing: its subtitles
        if (!g_file.empty())
            load_subtitle(path);
        return;
    }
    std::string vts;
    const char *ext = strrchr(path.c_str(), '.');
    DWORD attr = GetFileAttributesA(path.c_str());
    if (((attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) || (ext && !lstrcmpiA(ext, ".ifo"))) &&
        dvd_folder(path, &vts))
    {
        // a DVD drive, its VIDEO_TS folder or VIDEO_TS.IFO
        g_plist.clear();
        g_plCur = -1;
        pl_refresh();
        open_dvd(path);
        return;
    }
    if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY))
    {
        // a folder: its media files as the playlist, as MPC-HC does (run 34
        // passed "C:\\" and got "Cannot play this file", error 0x80070005)
        std::vector<std::string> items = folder_media(path);
        if (items.empty())
        {
            std::string m = "There are no media files in this folder:\n" + path;
            msgbox(m.c_str());
            return;
        }
        g_plist = items;
        play_entry(0);
        return;
    }
    if (is_playlist_file(path))
    {
        std::vector<std::string> items = read_playlist(path);
        if (items.empty())
        {
            std::string m = (GetFileAttributesA(path.c_str()) == INVALID_FILE_ATTRIBUTES ? "Cannot open this playlist:\n"
                                                                                       : "This playlist has no entries:\n") +
                            path;
            msgbox(m.c_str());
            return;
        }
        g_plist = items;
        play_entry(0);
        return;
    }
    g_plist.assign(1, path);
    g_plCur = 0;
    pl_refresh();
    open_media(path);
}

static void open_user_many(const std::vector<std::string> &files)
{
    if (files.size() == 1 || (files.size() > 0 && is_playlist_file(files[0])))
    {
        open_user(files[0]);
        return;
    }
    if (files.empty())
        return;
    g_plist = files;
    play_entry(0);
}

static const char *MEDIA_FILTER =
    "Media files\0*.mkv;*.mka;*.webm;*.mp4;*.m4a;*.m4v;*.mov;*.avi;*.mpg;*.mpeg;*.vob;*.ts;*.m2ts;"
    "*.flv;*.ogg;*.ogv;*.opus;*.flac;*.mp3;*.wav;*.wma;*.wmv;*.asf;*.3gp;*.m3u;*.m3u8;*.pls\0"
    "Playlists (*.m3u, *.pls)\0*.m3u;*.m3u8;*.pls\0All files\0*.*\0";

// Add files to the playlist (multiple selection)
static void pl_add_dialog()
{
    std::vector<char> buf(16384, 0);
    OPENFILENAMEA ofn;
    ZeroMemory(&ofn, sizeof ofn);
    ofn.lStructSize = OPENFILENAME_SIZE_VERSION_400A;
    ofn.hwndOwner = g_main;
    ofn.lpstrFilter = MEDIA_FILTER;
    ofn.lpstrFile = &buf[0];
    ofn.nMaxFile = (DWORD)buf.size();
    ofn.lpstrTitle = "Add to Playlist";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | OFN_ALLOWMULTISELECT | OFN_EXPLORER;
    if (!GetOpenFileNameA(&ofn))
        return;
    std::vector<std::string> add;
    const char *p = &buf[0];
    std::string first = p;
    p += first.size() + 1;
    if (!*p)
        add.push_back(first); // one file: the whole path
    else
    {
        std::string dir = first;
        if (!dir.empty() && dir[dir.size() - 1] != '\\')
            dir += '\\';
        while (*p)
        {
            add.push_back(dir + p);
            p += strlen(p) + 1;
        }
    }
    size_t firstNew = g_plist.size();
    for (size_t i = 0; i < add.size(); i++)
    {
        if (is_playlist_file(add[i]))
        {
            std::vector<std::string> items = read_playlist(add[i]);
            g_plist.insert(g_plist.end(), items.begin(), items.end());
        }
        else
            g_plist.push_back(add[i]);
    }
    pl_refresh();
    if (g_file.empty() && g_opening.empty() && firstNew < g_plist.size())
        play_entry((int)firstNew);
}

static void pl_remove(int n)
{
    if (n < 0 || n >= (int)g_plist.size())
        return;
    g_plist.erase(g_plist.begin() + n);
    if (n < g_plCur)
        g_plCur--;
    else if (n == g_plCur)
        g_plCur = -1; // keeps playing, but no longer in the list
    pl_refresh();
    if (n < (int)g_plist.size())
        SendMessageA(g_plbox, LB_SETCURSEL, (WPARAM)n, 0);
}

static void pl_save_dialog()
{
    if (g_plist.empty())
        return;
    char file[MAX_PATH] = "Playlist.m3u";
    OPENFILENAMEA ofn;
    ZeroMemory(&ofn, sizeof ofn);
    ofn.lStructSize = OPENFILENAME_SIZE_VERSION_400A;
    ofn.hwndOwner = g_main;
    ofn.lpstrFilter = "M3U playlist (*.m3u)\0*.m3u\0PLS playlist (*.pls)\0*.pls\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = sizeof file;
    // no lpstrDefExt: 98's dialog added ".m3u" to "TEST2.PLS" (run 35), as
    // .pls is not a type Windows knows; the extension is added here instead
    ofn.lpstrTitle = "Save Playlist";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_HIDEREADONLY | OFN_PATHMUSTEXIST;
    if (!GetSaveFileNameA(&ofn))
        return;
    std::string path = file;
    // the type chosen in the dialog decides when the name has no playlist extension
    const char *e = strrchr(file, '.');
    if (!e || (lstrcmpiA(e, ".pls") && lstrcmpiA(e, ".m3u") && lstrcmpiA(e, ".m3u8")))
    {
        path += ofn.nFilterIndex == 2 ? ".pls" : ".m3u";
        if (GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES)
        {
            std::string q = path + " already exists.\nDo you want to replace it?";
            if (MessageBoxA(g_main, q.c_str(), "Save Playlist", MB_YESNO | MB_ICONEXCLAMATION) != IDYES)
                return;
        }
    }
    if (!write_playlist(path))
    {
        std::string m = "Could not save the playlist:\n" + path;
        msgbox(m.c_str());
    }
}

static void pl_open_dialog()
{
    char file[MAX_PATH] = "";
    OPENFILENAMEA ofn;
    ZeroMemory(&ofn, sizeof ofn);
    ofn.lStructSize = OPENFILENAME_SIZE_VERSION_400A;
    ofn.hwndOwner = g_main;
    ofn.lpstrFilter = "Playlists (*.m3u, *.pls)\0*.m3u;*.m3u8;*.pls\0All files\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = sizeof file;
    ofn.lpstrTitle = "Open Playlist";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY;
    if (GetOpenFileNameA(&ofn))
        open_user(file);
}

static WNDPROC g_plboxProc;

static LRESULT CALLBACK plbox_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_KEYDOWN && wp == VK_DELETE)
    {
        pl_remove((int)SendMessageA(hwnd, LB_GETCURSEL, 0, 0));
        return 0;
    }
    if (msg == WM_KEYDOWN && wp == VK_RETURN)
    {
        play_entry((int)SendMessageA(hwnd, LB_GETCURSEL, 0, 0));
        return 0;
    }
    if (msg == WM_RBUTTONDOWN)
    {
        // select the line under the pointer first, as Explorer does
        LRESULT r = SendMessageA(hwnd, LB_ITEMFROMPOINT, 0, lp);
        if (HIWORD(r) == 0)
            SendMessageA(hwnd, LB_SETCURSEL, LOWORD(r), 0);
        return 0;
    }
    if (msg == WM_RBUTTONUP || msg == WM_CONTEXTMENU)
    {
        POINT pt;
        GetCursorPos(&pt);
        BOOL sel = SendMessageA(hwnd, LB_GETCURSEL, 0, 0) != LB_ERR;
        HMENU m = CreatePopupMenu();
        AppendMenuA(m, MF_STRING | (sel ? 0 : MF_GRAYED), ID_PL_PLAY, "&Play");
        AppendMenuA(m, MF_SEPARATOR, 0, NULL);
        AppendMenuA(m, MF_STRING, ID_PL_ADD, "&Add File...");
        AppendMenuA(m, MF_STRING | (sel ? 0 : MF_GRAYED), ID_PL_REMOVE, "&Remove\tDel");
        AppendMenuA(m, MF_STRING | (g_plist.empty() ? MF_GRAYED : 0), ID_PL_CLEAR, "&Clear");
        AppendMenuA(m, MF_SEPARATOR, 0, NULL);
        AppendMenuA(m, MF_STRING, ID_PL_OPEN, "&Open Playlist...");
        AppendMenuA(m, MF_STRING | (g_plist.empty() ? MF_GRAYED : 0), ID_PL_SAVE, "&Save Playlist...");
        TrackPopupMenu(m, TPM_RIGHTBUTTON, pt.x, pt.y, 0, g_main, NULL);
        DestroyMenu(m);
        return 0;
    }
    return CallWindowProcA(g_plboxProc, hwnd, msg, wp, lp);
}

// ---- favorites ----
static HMENU g_favMenu;

static void build_fav_menu()
{
    if (!g_favMenu)
        return;
    // keep "Add", "Organize" and the separator
    while (GetMenuItemCount(g_favMenu) > 3)
        DeleteMenu(g_favMenu, 3, MF_BYPOSITION);
    if (g_favs.empty())
        AppendMenuA(g_favMenu, MF_STRING | MF_GRAYED, ID_FAVORITES, "(none)");
    for (size_t i = 0; i < g_favs.size() && i < 64; i++)
    {
        char label[MAX_PATH + 32], t[32] = "";
        if (g_favs[i].pos > 0)
        {
            format_time(g_favs[i].pos, t, sizeof t);
            _snprintf(label, sizeof label, "%s\t%s", g_favs[i].name.c_str(), t);
        }
        else
            _snprintf(label, sizeof label, "%s", g_favs[i].name.c_str());
        label[sizeof label - 1] = 0;
        AppendMenuA(g_favMenu, MF_STRING, ID_FAV_FIRST + (UINT)i, label);
    }
    EnableMenuItem(g_favMenu, ID_FAVORITES_ADD, MF_BYCOMMAND | (g_file.empty() ? MF_GRAYED : MF_ENABLED));
    EnableMenuItem(g_favMenu, ID_FAVORITES_ORGANIZE, MF_BYCOMMAND | (g_favs.empty() ? MF_GRAYED : MF_ENABLED));
}

static INT_PTR CALLBACK favadd_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM)
{
    if (msg == WM_INITDIALOG)
    {
        SetDlgItemTextA(dlg, IDC_FAV_NAME, base_name(g_file).c_str());
        CheckDlgButton(dlg, IDC_FAV_POS, BST_CHECKED);
        return TRUE;
    }
    if (msg == WM_COMMAND && (LOWORD(wp) == IDOK || LOWORD(wp) == IDCANCEL))
    {
        if (LOWORD(wp) == IDOK && !g_file.empty())
        {
            char name[MAX_PATH];
            GetDlgItemTextA(dlg, IDC_FAV_NAME, name, sizeof name);
            for (char *q = name; *q; q++)
                if (*q == '\t')
                    *q = ' ';
            if (!name[0])
                lstrcpynA(name, base_name(g_file).c_str(), sizeof name);
            // at the end: from the start next time, as a remembered position would
            LONGLONG pos = IsDlgButtonChecked(dlg, IDC_FAV_POS) == BST_CHECKED && !g_ended ? g_lastPos : 0;
            if (g_favs.size() < 64)
                g_favs.push_back({name, g_file, pos});
        }
        EndDialog(dlg, LOWORD(wp));
        return TRUE;
    }
    return FALSE;
}

static void favorg_fill(HWND dlg, int sel)
{
    HWND l = GetDlgItem(dlg, IDC_FAV_LIST);
    SendMessageA(l, LB_RESETCONTENT, 0, 0);
    for (size_t i = 0; i < g_favs.size(); i++)
        SendMessageA(l, LB_ADDSTRING, 0, (LPARAM)g_favs[i].name.c_str());
    if (sel >= 0 && sel < (int)g_favs.size())
        SendMessageA(l, LB_SETCURSEL, (WPARAM)sel, 0);
}

static INT_PTR CALLBACK favorg_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM)
{
    if (msg == WM_INITDIALOG)
    {
        favorg_fill(dlg, 0);
        return TRUE;
    }
    if (msg == WM_COMMAND)
    {
        int sel = (int)SendDlgItemMessageA(dlg, IDC_FAV_LIST, LB_GETCURSEL, 0, 0);
        switch (LOWORD(wp))
        {
        case IDC_FAV_DELETE:
            if (sel >= 0 && sel < (int)g_favs.size())
            {
                g_favs.erase(g_favs.begin() + sel);
                favorg_fill(dlg, sel < (int)g_favs.size() ? sel : sel - 1);
            }
            return TRUE;
        case IDC_FAV_UP:
            if (sel > 0 && sel < (int)g_favs.size())
            {
                std::swap(g_favs[sel], g_favs[sel - 1]);
                favorg_fill(dlg, sel - 1);
            }
            return TRUE;
        case IDC_FAV_DOWN:
            if (sel >= 0 && sel + 1 < (int)g_favs.size())
            {
                std::swap(g_favs[sel], g_favs[sel + 1]);
                favorg_fill(dlg, sel + 1);
            }
            return TRUE;
        case IDOK:
        case IDCANCEL:
            EndDialog(dlg, IDOK);
            return TRUE;
        }
    }
    return FALSE;
}

// Next/previous: in the playlist when it holds more than one file, else
// the next/previous media file in the same folder (MPC-HC does both).
static void open_neighbour(int dir);
static void jump_chapter(size_t n);
static void navigate(int dir)
{
    // MPC-HC: Previous and Next go by chapter while there are chapters
    if (g_dvd)
    {
        dvd_cmd(dir > 0 ? D_NEXTCH : D_PREVCH);
        return;
    }
    if (!g_chapters.empty() && g_control)
    {
        LONGLONG cur = g_lastPos;
        if (dir > 0)
        {
            for (size_t i = 0; i < g_chapters.size(); i++)
                if (g_chapters[i].t > cur + 10000000)
                {
                    jump_chapter(i);
                    return;
                }
        }
        else
        {
            // back to the start of this chapter, or the one before if it has
            // only just begun
            for (size_t i = g_chapters.size(); i-- > 0;)
                if (g_chapters[i].t < cur - 30000000)
                {
                    jump_chapter(i);
                    return;
                }
        }
    }
    if (g_plist.size() > 1)
    {
        int n = (g_plCur >= 0 ? g_plCur : 0) + dir;
        if (n >= 0 && n < (int)g_plist.size())
            play_entry(n);
        return;
    }
    open_neighbour(dir);
}

// Next/previous media file in the same folder, by name.
static void open_neighbour(int dir)
{
    if (g_file.empty())
        return;
    std::vector<std::string> files = folder_media(g_file.substr(0, g_file.rfind('\\')));
    for (size_t i = 0; i < files.size(); i++)
        if (!lstrcmpiA(files[i].c_str(), g_file.c_str()))
        {
            long j = (long)i + dir;
            if (j >= 0 && j < (long)files.size())
                open_user(files[j]);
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
    ofn.lpstrFilter = MEDIA_FILTER;
    ofn.lpstrFile = file;
    ofn.nMaxFile = sizeof file;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY;
    if (GetOpenFileNameA(&ofn))
        open_user(file);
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

// ---- subtitles ----
// A .srt/.ass/.ssa next to the video (same name, or name.<lang>.srt), or a
// track from Dusk Splitter's subtitle pin; drawn by the renderer (subs.cpp).

static void apply_subs()
{
    if (!g_renderer)
        return;
    CSubTrack *t = !g_subsOn ? NULL : g_subSource == 1 ? &g_extSubs : g_subSource == 2 ? &g_embSubs : NULL;
    g_renderer->SetSubtitles(t, g_subDelay);
}

static void osd(const std::string &text)
{
    g_osd = text;
    g_osdUntil = GetTickCount() + 2500;
    set_status(text.c_str());
}

static BOOL is_subtitle_file(const std::string &path)
{
    const char *e = strrchr(path.c_str(), '.');
    return e && (!lstrcmpiA(e, ".srt") || !lstrcmpiA(e, ".ass") || !lstrcmpiA(e, ".ssa"));
}

// the subtitle file for a video: name.srt/.ass/.ssa first, then name.*.srt etc.
static std::string find_external_subs(const std::string &video)
{
    size_t dot = video.find_last_of('.'), slash = video.find_last_of('\\');
    std::string base = (dot != std::string::npos && (slash == std::string::npos || dot > slash)) ? video.substr(0, dot)
                                                                                              : video;
    static const char *exts[] = {".srt", ".ass", ".ssa"};
    for (int i = 0; i < 3; i++)
        if (GetFileAttributesA((base + exts[i]).c_str()) != INVALID_FILE_ATTRIBUTES)
            return base + exts[i];
    std::string dir = slash != std::string::npos ? video.substr(0, slash + 1) : "";
    std::vector<std::string> found;
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA((base + ".*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE)
    {
        do
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && is_subtitle_file(fd.cFileName))
                found.push_back(dir + fd.cFileName);
        while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    std::sort(found.begin(), found.end(),
              [](const std::string &x, const std::string &y) { return lstrcmpiA(x.c_str(), y.c_str()) < 0; });
    return found.empty() ? std::string() : found[0];
}

struct SubItem
{
    int kind;   // 1 the external file, 2 a track of the splitter, 3 a DVD subpicture stream
    long index; // IAMStreamSelect index
    std::string name;
    BOOL selected;
};

static std::vector<SubItem> sub_items()
{
    std::vector<SubItem> out;
    if (g_dvdInfo)
    {
        ULONG n = 0, cur = 0;
        BOOL off = TRUE;
        if (SUCCEEDED(g_dvdInfo->GetCurrentSubpicture(&n, &cur, &off)))
            for (ULONG i = 0; i < n && i < 32; i++)
            {
                BOOL en = FALSE;
                if (FAILED(g_dvdInfo->IsSubpictureStreamEnabled(i, &en)) || !en)
                    continue;
                LCID lc = 0;
                g_dvdInfo->GetSubpictureLanguage(i, &lc);
                out.push_back({3, (long)i, lang_name(lc), !off && i == cur});
            }
        return out;
    }
    if (!g_extSubPath.empty())
        out.push_back({1, -1, base_name(g_extSubPath), g_subSource == 1});
    IAMStreamSelect *ss = stream_select();
    if (!ss)
        return out;
    DWORD count = 0;
    ss->Count(&count);
    for (long i = 0; i < (long)count; i++)
    {
        AM_MEDIA_TYPE *mt = NULL;
        DWORD flags = 0, group = 0;
        LCID lcid = 0;
        WCHAR *name = NULL;
        if (FAILED(ss->Info(i, &mt, &flags, &lcid, &group, &name, NULL, NULL)))
            continue;
        if (IsSubtitleType(mt) && lcid != (LCID)-1) // not LAV's "No subtitles"
        {
            std::string n = name ? narrow(name) : "Track";
            if (n.compare(0, 3, "S: ") == 0)
                n = n.substr(3);
            out.push_back({2, i, n, g_subSource == 2 && (flags & (AMSTREAMSELECTINFO_ENABLED | AMSTREAMSELECTINFO_EXCLUSIVE))});
        }
        if (mt)
            DeleteMediaType(mt);
        if (name)
            CoTaskMemFree(name);
    }
    ss->Release();
    return out;
}

static void build_sub_menu()
{
    if (!g_subMenu)
        return;
    clear_menu(g_subMenu);
    std::vector<SubItem> t = sub_items();
    AppendMenuA(g_subMenu, MF_STRING | (g_subsOn ? MF_CHECKED : 0) | (t.empty() ? MF_GRAYED : 0), ID_STREAM_SUB_ONOFF,
                "&Enabled\tW");
    AppendMenuA(g_subMenu, MF_SEPARATOR, 0, NULL);
    if (t.empty())
        AppendMenuA(g_subMenu, MF_STRING | MF_GRAYED, ID_SUBTITLES, "(none)");
    for (size_t i = 0; i < t.size() && i < 64; i++)
        AppendMenuA(g_subMenu, MF_STRING | (t[i].selected ? MF_CHECKED : 0), ID_SUB_FIRST + (UINT)i, t[i].name.c_str());
    AppendMenuA(g_subMenu, MF_SEPARATOR, 0, NULL);
    AppendMenuA(g_subMenu, MF_STRING | (t.empty() ? MF_GRAYED : 0), ID_SUB_DELAY_DOWN, "Delay -500 ms\tF1");
    AppendMenuA(g_subMenu, MF_STRING | (t.empty() ? MF_GRAYED : 0), ID_SUB_DELAY_UP, "Delay +500 ms\tF2");
}

static void select_sub(size_t n)
{
    std::vector<SubItem> t = sub_items();
    if (n >= t.size())
        return;
    if (t[n].kind == 3)
    {
        dvd_cmd(D_SUB, t[n].index);
        g_subsOn = TRUE;
        osd("Subtitles: " + t[n].name);
        return;
    }
    if (t[n].kind == 2)
    {
        IAMStreamSelect *ss = stream_select();
        if (ss)
        {
            ss->Enable(t[n].index, AMSTREAMSELECTENABLE_ENABLE);
            ss->Release();
        }
        g_subSource = 2;
        // from where the picture is, so the line on screen now comes too
        if (g_seeking && g_renderer && g_target != 0 && !g_ended) // (at the end: Play starts again from 0)
            seek_to(g_lastPos);
    }
    else
        g_subSource = 1;
    g_subsOn = TRUE;
    apply_subs();
    osd("Subtitles: " + t[n].name);
}

static void step_sub(int dir)
{
    std::vector<SubItem> t = sub_items();
    if (t.empty())
        return;
    int cur = -1;
    for (size_t i = 0; i < t.size(); i++)
        if (t[i].selected)
            cur = (int)i;
    int n = cur < 0 ? (dir > 0 ? 0 : (int)t.size() - 1) : (cur + dir + (int)t.size()) % (int)t.size();
    select_sub(n);
}

static void load_subtitle(const std::string &path)
{
    if (!g_extSubs.LoadFile(path.c_str()))
    {
        std::string m = "No subtitles could be read from this file:\n" + path;
        msgbox(m.c_str());
        return;
    }
    g_extSubPath = path;
    g_subSource = 1;
    g_subsOn = TRUE;
    apply_subs();
    osd("Subtitles: " + base_name(path));
}

static void load_subtitle_dialog()
{
    if (g_file.empty())
        return;
    char file[MAX_PATH] = "";
    std::string dir = g_file.substr(0, g_file.find_last_of('\\'));
    OPENFILENAMEA ofn;
    ZeroMemory(&ofn, sizeof ofn);
    ofn.lStructSize = OPENFILENAME_SIZE_VERSION_400A;
    ofn.hwndOwner = g_main;
    ofn.lpstrFilter = "Subtitles (*.srt, *.ass, *.ssa)\0*.srt;*.ass;*.ssa\0All files\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = sizeof file;
    ofn.lpstrInitialDir = dir.c_str();
    ofn.lpstrTitle = "Load Subtitle";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY;
    if (GetOpenFileNameA(&ofn))
        load_subtitle(file);
}

static void sub_delay(LONGLONG d)
{
    g_subDelay += d;
    apply_subs();
    char t[64];
    _snprintf(t, sizeof t, "Subtitle delay: %+d ms", (int)(g_subDelay / 10000));
    t[sizeof t - 1] = 0;
    osd(t);
}

// after a file opened: the external file if there is one, else the
// splitter's track if it chose one (a default or forced track)
static void start_subs(const std::string &path)
{
    g_subSource = 0;
    g_subDelay = 0;
    g_extSubPath = find_external_subs(path);
    if (!g_extSubPath.empty() && !g_extSubs.LoadFile(g_extSubPath.c_str()))
        g_extSubPath.clear();
    if (!g_extSubPath.empty())
        g_subSource = 1;
    else
    {
        // the splitter's own choice (sub_items marks a track only once it is the source)
        IAMStreamSelect *ss = stream_select();
        if (ss)
        {
            DWORD count = 0;
            ss->Count(&count);
            for (long i = 0; i < (long)count && !g_subSource; i++)
            {
                AM_MEDIA_TYPE *mt = NULL;
                DWORD flags = 0;
                LCID lcid = 0;
                if (SUCCEEDED(ss->Info(i, &mt, &flags, &lcid, NULL, NULL, NULL, NULL)))
                {
                    if (IsSubtitleType(mt) && lcid != (LCID)-1 &&
                        (flags & (AMSTREAMSELECTINFO_ENABLED | AMSTREAMSELECTINFO_EXCLUSIVE)))
                        g_subSource = 2;
                    if (mt)
                        DeleteMediaType(mt);
                }
            }
            ss->Release();
        }
    }
    apply_subs();
}

// ---- chapters (MPC-HC: Navigate > Jump To, Previous/Next by chapter) ----
static void build_chapter_menu()
{
    if (!g_chapMenu)
        return;
    clear_menu(g_chapMenu);
    if (g_chapters.empty())
    {
        AppendMenuA(g_chapMenu, MF_STRING | MF_GRAYED, ID_CHAPTERS, "(none)");
        return;
    }
    int cur = -1;
    if (g_dvd)
        cur = (int)g_dvdChapter - 1;
    else
        for (size_t i = 0; i < g_chapters.size(); i++)
            if (g_chapters[i].t <= g_lastPos + 5000000)
                cur = (int)i;
    UINT maxItems = ID_NAVIGATE_JUMPTO_SUBITEM_END - ID_NAVIGATE_JUMPTO_SUBITEM_START + 1;
    for (size_t i = 0; i < g_chapters.size() && i < maxItems; i++)
    {
        std::string name;
        for (const char *c = g_chapters[i].name.c_str(); *c; c++)
        {
            if (*c == '&')
                name += '&'; // shown as one "&"
            name += *c;
        }
        char label[300], tm[32] = "";
        if (g_chapters[i].t >= 0)
            format_time(g_chapters[i].t, tm, sizeof tm);
        _snprintf(label, sizeof label, "%s%s%s", name.c_str(), tm[0] ? "\t" : "", tm);
        label[sizeof label - 1] = 0;
        AppendMenuA(g_chapMenu, MF_STRING | ((int)i == cur ? MF_CHECKED : 0), ID_NAVIGATE_JUMPTO_SUBITEM_START + (UINT)i,
                    label);
    }
}

// the splitter's chapters (IAMExtendedSeeking markers, numbered from 1), or
// the chapters of the DVD title playing
static void load_chapters()
{
    g_chapters.clear();
    if (g_dvd)
    {
        ULONG title, n = 0;
        EnterCriticalSection(&g_qlock);
        title = g_dvdTitle;
        LeaveCriticalSection(&g_qlock);
        g_chapTitle = title;
        if (g_dvdInfo && title && SUCCEEDED(g_dvdInfo->GetNumberOfChapters(title, &n)))
            for (ULONG i = 1; i <= n && i <= 999; i++)
            {
                char nm[32];
                _snprintf(nm, sizeof nm, "Chapter %lu", (unsigned long)i);
                g_chapters.push_back({-1, nm});
            }
    }
    else
    {
        std::vector<IBaseFilter *> fs = graph_filters();
        for (size_t i = 0; i < fs.size(); i++)
        {
            IAMExtendedSeeking *es = NULL;
            long caps = 0, n = 0;
            if (g_chapters.empty() && SUCCEEDED(fs[i]->QueryInterface(IID_IAMExtendedSeeking, (void **)&es)) && es)
            {
                if (SUCCEEDED(es->get_ExSeekCapabilities(&caps)) && (caps & AM_EXSEEK_MARKERSEEK) &&
                    SUCCEEDED(es->get_MarkerCount(&n)))
                    for (long k = 1; k <= n; k++)
                    {
                        double t = 0;
                        if (FAILED(es->GetMarkerTime(k, &t)))
                            continue;
                        BSTR b = NULL;
                        std::string name;
                        if (SUCCEEDED(es->GetMarkerName(k, &b)) && b)
                        {
                            name = narrow(b);
                            SysFreeString(b);
                        }
                        if (name.empty())
                        {
                            char nm[32];
                            _snprintf(nm, sizeof nm, "Chapter %ld", k);
                            name = nm;
                        }
                        g_chapters.push_back({(LONGLONG)(t * 10000000.0 + 0.5), name});
                    }
                es->Release();
            }
            fs[i]->Release();
        }
        std::stable_sort(g_chapters.begin(), g_chapters.end(),
                         [](const Chapter &x, const Chapter &y) { return x.t < y.t; });
    }
    build_chapter_menu();
    InvalidateRect(g_seek, NULL, FALSE);
}

static void jump_chapter(size_t n)
{
    if (n >= g_chapters.size())
        return;
    if (g_dvd)
        dvd_cmd(D_CHAPTER, (long)g_chapTitle, (long)n + 1);
    else
    {
        seek_to(g_chapters[n].t);
        if (g_ended || g_target == 0)
            play();
    }
    osd(g_chapters[n].name);
}

// ---- A-B repeat (MPC-HC: [ and ]) ----
static void ab_status()
{
    char a[32], b[32], t[96];
    if (g_abA < 0 && g_abB < 0)
        lstrcpyA(t, "A-B repeat off");
    else
    {
        format_time(g_abA < 0 ? 0 : g_abA, a, sizeof a);
        if (g_abB >= 0)
        {
            format_time(g_abB, b, sizeof b);
            _snprintf(t, sizeof t, "A-B repeat: %s - %s", a, b);
        }
        else
            _snprintf(t, sizeof t, "A-B repeat: A at %s", a);
    }
    t[sizeof t - 1] = 0;
    osd(t);
    InvalidateRect(g_seek, NULL, FALSE);
}

static void ab_mark(int which)
{
    if (!g_control || g_dvd)
        return;
    LONGLONG pos = g_lastPos;
    if (which == 0)
    {
        g_abA = pos;
        if (g_abB >= 0 && g_abB <= g_abA)
            g_abB = -1;
    }
    else
    {
        if (g_abA < 0)
            g_abA = 0;
        if (pos <= g_abA)
        {
            osd("Repeat point B must come after A");
            return;
        }
        g_abB = pos;
    }
    ab_status();
}

// ---- audio delay (MPC-HC: Num + / Num -, 10 ms) ----
// Dusk Audio Decoder does the delaying. Its SetAudioDelay also saves every
// setting to the registry, where it would stay for Windows Media Player too:
// the user's own saved delay is put back right after, so the player's change
// lasts only while Dusk Player runs.
static void apply_audio_delay(BOOL announce)
{
    if (!announce && g_audioDelay == 0)
        return; // nothing to change on a new file
    ILAVAudioSettings *as = NULL;
    std::vector<IBaseFilter *> fs = graph_filters();
    for (size_t i = 0; i < fs.size(); i++)
    {
        if (!as)
            fs[i]->QueryInterface(IID_ILAVAudioSettings, (void **)&as);
        fs[i]->Release();
    }
    if (!as)
    {
        if (announce)
            osd(g_control ? "Audio delay needs Dusk Audio Decoder (not in use for this file)" : "Audio delay: no file open");
        return;
    }
    static const char *key = "Software\\LAV\\Audio";
    DWORD en = 0, d = 0, type, size;
    BOOL haveEn = FALSE, haveD = FALSE;
    HKEY k;
    if (RegOpenKeyExA(HKEY_CURRENT_USER, key, 0, KEY_READ, &k) == ERROR_SUCCESS)
    {
        size = sizeof en;
        haveEn = RegQueryValueExA(k, "AudioDelayEnabled", NULL, &type, (BYTE *)&en, &size) == ERROR_SUCCESS && type == REG_DWORD;
        size = sizeof d;
        haveD = RegQueryValueExA(k, "AudioDelay", NULL, &type, (BYTE *)&d, &size) == ERROR_SUCCESS && type == REG_DWORD;
        RegCloseKey(k);
    }
    int total = (haveEn && en && haveD ? (int)d : 0) + g_audioDelay;
    as->SetAudioDelay(total != 0, total);
    as->Release();
    if (RegOpenKeyExA(HKEY_CURRENT_USER, key, 0, KEY_WRITE, &k) == ERROR_SUCCESS)
    {
        if (haveEn)
            RegSetValueExA(k, "AudioDelayEnabled", 0, REG_DWORD, (BYTE *)&en, sizeof en);
        else
            RegDeleteValueA(k, "AudioDelayEnabled");
        if (haveD)
            RegSetValueExA(k, "AudioDelay", 0, REG_DWORD, (BYTE *)&d, sizeof d);
        else
            RegDeleteValueA(k, "AudioDelay");
        RegCloseKey(k);
    }
    if (announce)
    {
        char t[48];
        _snprintf(t, sizeof t, "Audio delay: %+d ms", g_audioDelay);
        t[sizeof t - 1] = 0;
        osd(t);
    }
}

// ---- colour controls ----
static void color_step(int which, int delta)
{
    static const char *names[] = {"Brightness", "Contrast", "Hue", "Saturation"};
    int lim = which == 2 ? 180 : 100;
    if (which < 0)
        g_color[0] = g_color[1] = g_color[2] = g_color[3] = 0;
    else
        g_color[which] = std::max(-lim, std::min(lim, g_color[which] + delta));
    if (g_renderer)
        g_renderer->SetColor(g_color[0], g_color[1], g_color[2], g_color[3]);
    char t[48];
    if (which < 0)
        lstrcpyA(t, "Color controls reset");
    else
        _snprintf(t, sizeof t, "%s: %+d", names[which], g_color[which]);
    t[sizeof t - 1] = 0;
    osd(t);
}

// ---- Save Image (MPC-HC: Alt+I with a dialog, F5 straight to the folder) ----
static std::string snapshot_folder()
{
    if (!g_snapDir.empty())
    {
        DWORD a = GetFileAttributesA(g_snapDir.c_str());
        if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY))
            return g_snapDir;
    }
    char p[MAX_PATH] = "";
    if (SHGetSpecialFolderPathA(g_main, p, 0x27 /* CSIDL_MYPICTURES */, FALSE) && p[0])
        return p;
    if (SHGetSpecialFolderPathA(g_main, p, CSIDL_PERSONAL, FALSE) && p[0])
        return p;
    return exe_dir();
}

// MPC-HC's name: <file>_snapshot_<hh.mm.ss>
static std::string snapshot_name()
{
    std::string base = g_dvd ? "DVD" : base_name(g_file);
    size_t dot = base.find_last_of('.');
    if (dot != std::string::npos && dot > 0 && !g_dvd)
        base = base.substr(0, dot);
    LONGLONG s = g_lastPos / 10000000;
    char t[32];
    _snprintf(t, sizeof t, "_snapshot_%02d.%02d.%02d", (int)(s / 3600), (int)(s / 60 % 60), (int)(s % 60));
    t[sizeof t - 1] = 0;
    return base + t;
}

static void save_image_cmd(BOOL ask)
{
    static const char *exts[] = {".bmp", ".png", ".jpg"};
    BYTE *rgb = NULL;
    int w = 0, h = 0;
    if (!g_renderer || !g_renderer->GrabFrame(&rgb, &w, &h))
    {
        osd("There is no picture to save");
        return;
    }
    std::string dir = snapshot_folder(), name = snapshot_name(), path;
    int type = g_snapType;
    if (ask)
    {
        char file[MAX_PATH];
        lstrcpynA(file, (name + exts[type]).c_str(), sizeof file);
        // the list's order: JPEG, PNG, BMP
        static const int byIndex[] = {IMG_JPG, IMG_JPG, IMG_PNG, IMG_BMP};
        OPENFILENAMEA ofn;
        ZeroMemory(&ofn, sizeof ofn);
        ofn.lStructSize = OPENFILENAME_SIZE_VERSION_400A;
        ofn.hwndOwner = g_main;
        ofn.lpstrFilter = "JPEG (*.jpg)\0*.jpg\0PNG (*.png)\0*.png\0BMP (*.bmp)\0*.bmp\0";
        ofn.nFilterIndex = type == IMG_JPG ? 1 : type == IMG_PNG ? 2 : 3;
        ofn.lpstrFile = file;
        ofn.nMaxFile = sizeof file;
        ofn.lpstrInitialDir = dir.c_str();
        ofn.lpstrTitle = "Save Image";
        ofn.lpstrDefExt = exts[type] + 1;
        ofn.Flags = OFN_OVERWRITEPROMPT | OFN_HIDEREADONLY | OFN_PATHMUSTEXIST;
        if (!GetSaveFileNameA(&ofn))
        {
            HeapFree(GetProcessHeap(), 0, rgb);
            return;
        }
        path = file;
        type = ofn.nFilterIndex <= 3 ? byIndex[ofn.nFilterIndex] : IMG_JPG;
        // a name typed with its own extension wins over the list
        const char *e = strrchr(file, '.');
        if (e && !lstrcmpiA(e, ".png"))
            type = IMG_PNG;
        else if (e && !lstrcmpiA(e, ".bmp"))
            type = IMG_BMP;
        else if (e && (!lstrcmpiA(e, ".jpg") || !lstrcmpiA(e, ".jpeg")))
            type = IMG_JPG;
        size_t slash = path.find_last_of('\\');
        if (slash != std::string::npos)
            g_snapDir = path.substr(0, slash);
        g_snapType = type;
    }
    else
    {
        path = dir + (dir.empty() || dir[dir.size() - 1] == '\\' ? "" : "\\") + name + exts[type];
        for (int i = 2; i < 100 && GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES; i++)
        {
            char n[16];
            _snprintf(n, sizeof n, " (%d)", i);
            path = dir + "\\" + name + n + exts[type];
        }
    }
    BOOL ok = save_image(path.c_str(), rgb, w, h, type, 90);
    HeapFree(GetProcessHeap(), 0, rgb);
    if (ok)
        osd("Saved " + base_name(path));
    else
    {
        std::string m = "Could not save the image:\n" + path;
        msgbox(m.c_str());
    }
}

// ---- DVD ----
// path: a drive, a folder holding VIDEO_TS, VIDEO_TS itself or its
// VIDEO_TS.IFO. *vts gets the VIDEO_TS folder.
static BOOL dvd_folder(std::string p, std::string *vts)
{
    UINT oldMode = SetErrorMode(SEM_FAILCRITICALERRORS); // no "insert a disc" box for an empty drive
    const char *e = strrchr(p.c_str(), '.');
    if (e && !lstrcmpiA(e, ".ifo"))
        p = p.substr(0, p.find_last_of('\\'));
    while (p.size() > 3 && p[p.size() - 1] == '\\')
        p.erase(p.size() - 1);
    std::string sep = p.size() && p[p.size() - 1] == '\\' ? "" : "\\";
    BOOL found = FALSE;
    if (GetFileAttributesA((p + sep + "VIDEO_TS\\VIDEO_TS.IFO").c_str()) != INVALID_FILE_ATTRIBUTES)
    {
        *vts = p + sep + "VIDEO_TS";
        found = TRUE;
    }
    else if (GetFileAttributesA((p + sep + "VIDEO_TS.IFO").c_str()) != INVALID_FILE_ATTRIBUTES)
    {
        *vts = p;
        found = TRUE;
    }
    SetErrorMode(oldMode);
    return found;
}

static BOOL dvd_in_menu()
{
    EnterCriticalSection(&g_qlock);
    BOOL m = g_dvd && (g_dvdDomain == DVD_DOMAIN_VideoManagerMenu || g_dvdDomain == DVD_DOMAIN_VideoTitleSetMenu);
    LeaveCriticalSection(&g_qlock);
    return m;
}

// The navigator's pins, video first: Dusk Video takes the video and, once
// that is connected, the subpicture stream (menus' buttons, subtitles).
static DWORD WINAPI dvd_open_thread(LPVOID)
{
    CoInitialize(NULL);
    BOOL video = FALSE, any = FALSE;
    for (int pass = 0; pass < 2; pass++)
    {
        IEnumPins *e = NULL;
        IPin *pin = NULL;
        if (!g_dvdNav || FAILED(g_dvdNav->EnumPins(&e)))
            break;
        while (e->Next(1, &pin, NULL) == S_OK)
        {
            PIN_DIRECTION dir;
            IPin *peer = NULL;
            BOOL isVideo = FALSE;
            pin->QueryDirection(&dir);
            IEnumMediaTypes *em = NULL;
            AM_MEDIA_TYPE *mt = NULL;
            if (SUCCEEDED(pin->EnumMediaTypes(&em)))
            {
                if (em->Next(1, &mt, NULL) == S_OK && mt)
                {
                    isVideo = mt->subtype == MEDIASUBTYPE_MPEG2_VIDEO;
                    DeleteMediaType(mt);
                }
                em->Release();
            }
            if (dir == PINDIR_OUTPUT && (pass == 0) == isVideo && FAILED(pin->ConnectedTo(&peer)))
            {
                if (SUCCEEDED(g_graph->Render(pin)))
                {
                    any = TRUE;
                    if (isVideo)
                        video = TRUE;
                }
            }
            if (peer)
                peer->Release();
            pin->Release();
        }
        e->Release();
    }
    CoUninitialize();
    PostMessageA(g_main, WM_DUSK_OPENDONE, (WPARAM)(video || any ? S_OK : VFW_E_CANNOT_RENDER), 0);
    return 0;
}

static BOOL open_dvd(const std::string &path)
{
    std::string vts;
    if (!dvd_folder(path, &vts))
    {
        std::string m = "No DVD video (a VIDEO_TS folder) was found in:\n" + path;
        msgbox(m.c_str());
        return FALSE;
    }
    close_media();
    set_status("Opening DVD...");
    HRESULT hr = CoCreateInstance(CLSID_FilterGraph, NULL, CLSCTX_INPROC_SERVER, IID_IGraphBuilder, (void **)&g_graph);
    if (SUCCEEDED(hr))
    {
        HRESULT hr2 = S_OK;
        g_renderer = new CDuskRenderer(g_video, g_main, &hr2);
        g_renderer->AddRef();
        g_renderer->SetColor(g_color[0], g_color[1], g_color[2], g_color[3]);
        g_graph->AddFilter(g_renderer, L"Dusk Video Renderer");
        if (!g_audioRenderer.empty() && (g_audioFilter = create_audio_renderer(g_audioRenderer)) != NULL)
            g_graph->AddFilter(g_audioFilter, widen(g_audioRenderer).c_str());
        hr = CoCreateInstance(CLSID_DVDNavigator, NULL, CLSCTX_INPROC_SERVER, IID_IBaseFilter, (void **)&g_dvdNav);
    }
    if (SUCCEEDED(hr))
        hr = g_graph->AddFilter(g_dvdNav, L"DVD Navigator");
    if (SUCCEEDED(hr))
        hr = g_dvdNav->QueryInterface(IID_IDvdControl2, (void **)&g_dvdCtl);
    if (SUCCEEDED(hr))
        hr = g_dvdNav->QueryInterface(IID_IDvdInfo2, (void **)&g_dvdInfo);
    if (SUCCEEDED(hr))
        hr = g_dvdCtl->SetDVDDirectory(widen(vts).c_str());
    if (SUCCEEDED(hr))
    {
        g_dvdCtl->SetOption(DVD_ResetOnStop, FALSE);
        g_dvdCtl->SetOption(DVD_NotifyParentalLevelChange, FALSE);
        g_dvdCtl->SetOption(DVD_HMSF_TimeCodeEvents, TRUE);
        g_dvd = TRUE;
        g_opening = path;
        DWORD id;
        g_openThread = CreateThread(NULL, 0, dvd_open_thread, NULL, 0, &id);
        if (!g_openThread)
            hr = HRESULT_FROM_WIN32(GetLastError());
    }
    InvalidateRect(g_video, NULL, TRUE);
    if (FAILED(hr))
    {
        g_dvd = TRUE; // so finish_open words its message for a DVD
        g_opening = path;
        finish_open(hr);
        return FALSE;
    }
    return TRUE;
}

static int CALLBACK dvd_browse_proc(HWND h, UINT msg, LPARAM, LPARAM data)
{
    if (msg == BFFM_INITIALIZED && data)
        SendMessageA(h, BFFM_SETSELECTIONA, TRUE, data);
    return 0;
}

static void open_dvd_dialog()
{
    // start at a drive with a DVD in it
    char sel[8] = "";
    for (char d = 'C'; d <= 'Z' && !sel[0]; d++)
    {
        char root[4] = {d, ':', '\\', 0};
        std::string vts;
        if (GetDriveTypeA(root) == DRIVE_CDROM && dvd_folder(root, &vts))
            lstrcpyA(sel, root);
    }
    BROWSEINFOA bi;
    ZeroMemory(&bi, sizeof bi);
    char name[MAX_PATH];
    bi.hwndOwner = g_main;
    bi.pszDisplayName = name;
    bi.lpszTitle = "Choose the DVD drive, or a folder that holds a VIDEO_TS folder:";
    bi.ulFlags = BIF_RETURNONLYFSDIRS;
    bi.lpfn = dvd_browse_proc;
    bi.lParam = sel[0] ? (LPARAM)sel : 0;
    LPITEMIDLIST id = SHBrowseForFolderA(&bi);
    if (!id)
        return;
    char path[MAX_PATH] = "";
    BOOL ok = SHGetPathFromIDListA(id, path);
    CoTaskMemFree(id);
    if (ok && path[0])
    {
        g_plist.clear();
        g_plCur = -1;
        pl_refresh();
        open_dvd(path);
    }
}

// the status bar and seek bar while a DVD plays: the navigator's title time
static void update_ui_dvd(LONGLONG cur, OAFilterState s)
{
    DVD_DOMAIN dom;
    ULONG title, chap;
    LONGLONG len;
    EnterCriticalSection(&g_qlock);
    dom = g_dvdDomain;
    title = g_dvdTitle;
    chap = g_dvdChapter;
    len = g_dvdTitleLen;
    LeaveCriticalSection(&g_qlock);
    BOOL inTitle = dom == DVD_DOMAIN_Title;
    if (inTitle && title != g_chapTitle)
        load_chapters();
    if (!inTitle)
        cur = len = 0;
    g_duration = len;
    g_lastPos = cur;
    if (!g_seekDragging)
        SendMessageA(g_seek, TBM_SETPOS, TRUE, len > 0 ? (LPARAM)(cur * 1000 / len) : 0);
    char line[96], a[32], b[32];
    const char *st = g_ended ? "Finished" : dvd_in_menu() ? "DVD Menu" : s == State_Running ? "Playing"
                     : s == State_Paused ? "Paused" : "Stopped";
    if (inTitle && !g_ended)
        _snprintf(line, sizeof line, "%s    Title %lu, Chapter %lu", st, (unsigned long)title, (unsigned long)chap);
    else
        _snprintf(line, sizeof line, "%s", st);
    line[sizeof line - 1] = 0;
    if (GetTickCount() < g_osdUntil && !g_osd.empty())
        lstrcpynA(line, g_osd.c_str(), sizeof line);
    set_status(line);
    if (len > 0)
    {
        format_time(cur, a, sizeof a);
        format_time(len, b, sizeof b);
        _snprintf(line, sizeof line, "%s / %s", a, b);
        line[sizeof line - 1] = 0;
        set_status_time(line);
    }
    else
        set_status_time("");
}

static void dvd_event(long code, LONG_PTR p1)
{
    switch (code)
    {
    case EC_DVD_DOMAIN_CHANGE:
        EnterCriticalSection(&g_qlock);
        g_dvdDomain = (DVD_DOMAIN)p1;
        LeaveCriticalSection(&g_qlock);
        break;
    case EC_DVD_TITLE_CHANGE:
        EnterCriticalSection(&g_qlock);
        g_dvdTitle = (ULONG)p1;
        LeaveCriticalSection(&g_qlock);
        load_chapters();
        break;
    case EC_DVD_CHAPTER_START:
        EnterCriticalSection(&g_qlock);
        g_dvdChapter = (ULONG)p1;
        LeaveCriticalSection(&g_qlock);
        break;
    case EC_DVD_PLAYBACK_STOPPED:
        end_of_file();
        break;
    case EC_DVD_ERROR: {
        const char *m;
        switch (p1)
        {
        case DVD_ERROR_CopyProtectFail:
            m = "This DVD is copy-protected, and the decoder could not unlock it.";
            break;
        case DVD_ERROR_InvalidDiscRegion:
        case DVD_ERROR_IncompatibleSystemAndDecoderRegions:
        case DVD_ERROR_IncompatibleDiscAndDecoderRegions:
            m = "This DVD is for a different region.";
            break;
        case DVD_ERROR_LowParentalLevel:
            m = "This DVD's parental level is above the one set.";
            break;
        case DVD_ERROR_InvalidDVD1_0Disc:
            m = "This DVD is not a valid DVD-Video disc.";
            break;
        default:
            m = "The DVD Navigator stopped with an error.";
        }
        pause();
        char full[160];
        _snprintf(full, sizeof full, "%s\n\n(DVD error %ld)", m, (long)p1);
        full[sizeof full - 1] = 0;
        msgbox(full);
        break;
    }
    }
}

// ---- Options dialog (MPC-HC's Options tree, with the pages that apply) ----

// the audio renderers DirectShow knows, by name
static std::vector<std::string> audio_renderers()
{
    std::vector<std::string> out;
    ICreateDevEnum *de = NULL;
    IEnumMoniker *em = NULL;
    if (FAILED(CoCreateInstance(CLSID_SystemDeviceEnum, NULL, CLSCTX_INPROC_SERVER, IID_ICreateDevEnum, (void **)&de)))
        return out;
    if (de->CreateClassEnumerator(CLSID_AudioRendererCategory, &em, 0) == S_OK && em)
    {
        IMoniker *m = NULL;
        while (em->Next(1, &m, NULL) == S_OK)
        {
            IPropertyBag *bag = NULL;
            if (SUCCEEDED(m->BindToStorage(NULL, NULL, IID_IPropertyBag, (void **)&bag)))
            {
                VARIANT v;
                VariantInit(&v);
                if (SUCCEEDED(bag->Read(L"FriendlyName", &v, NULL)) && v.vt == VT_BSTR)
                    out.push_back(narrow(v.bstrVal));
                VariantClear(&v);
                bag->Release();
            }
            m->Release();
        }
        em->Release();
    }
    de->Release();
    return out;
}

static IBaseFilter *create_audio_renderer(const std::string &name)
{
    IBaseFilter *f = NULL;
    ICreateDevEnum *de = NULL;
    IEnumMoniker *em = NULL;
    if (FAILED(CoCreateInstance(CLSID_SystemDeviceEnum, NULL, CLSCTX_INPROC_SERVER, IID_ICreateDevEnum, (void **)&de)))
        return NULL;
    if (de->CreateClassEnumerator(CLSID_AudioRendererCategory, &em, 0) == S_OK && em)
    {
        IMoniker *m = NULL;
        while (!f && em->Next(1, &m, NULL) == S_OK)
        {
            IPropertyBag *bag = NULL;
            if (SUCCEEDED(m->BindToStorage(NULL, NULL, IID_IPropertyBag, (void **)&bag)))
            {
                VARIANT v;
                VariantInit(&v);
                if (SUCCEEDED(bag->Read(L"FriendlyName", &v, NULL)) && v.vt == VT_BSTR &&
                    !lstrcmpiA(narrow(v.bstrVal).c_str(), name.c_str()))
                    m->BindToObject(NULL, NULL, IID_IBaseFilter, (void **)&f);
                VariantClear(&v);
                bag->Release();
            }
            m->Release();
        }
        em->Release();
    }
    de->Release();
    return f;
}

static const char *key_name(BYTE virt, WORD key, char *out, size_t size)
{
    char k[32] = "";
    if (!(virt & FVIRTKEY))
        _snprintf(k, sizeof k, "%c", (char)key);
    else if (key >= VK_F1 && key <= VK_F12)
        _snprintf(k, sizeof k, "F%d", key - VK_F1 + 1);
    else if ((key >= '0' && key <= '9') || (key >= 'A' && key <= 'Z'))
        _snprintf(k, sizeof k, "%c", (char)key);
    else
    {
        static const struct
        {
            WORD vk;
            const char *name;
        } names[] = {{VK_SPACE, "Space"},  {VK_LEFT, "Left"},     {VK_RIGHT, "Right"},   {VK_UP, "Up"},
                     {VK_DOWN, "Down"},    {VK_PRIOR, "PgUp"},    {VK_NEXT, "PgDn"},     {VK_HOME, "Home"},
                     {VK_END, "End"},      {VK_RETURN, "Enter"},  {VK_ESCAPE, "Esc"},    {VK_DELETE, "Del"},
                     {VK_INSERT, "Ins"},   {VK_TAB, "Tab"},       {VK_BACK, "Backspace"}, {VK_OEM_PERIOD, "."},
                     {VK_OEM_COMMA, ","},  {VK_OEM_PLUS, "="},    {VK_OEM_MINUS, "-"},   {VK_ADD, "Num +"},
                     {VK_SUBTRACT, "Num -"}, {VK_MULTIPLY, "Num *"}, {VK_DIVIDE, "Num /"}, {VK_DECIMAL, "Num ."},
                     {VK_OEM_2, "/"},      {VK_OEM_4, "["},       {VK_OEM_6, "]"},       {VK_OEM_5, "\\"}};
        for (size_t i = 0; i < sizeof names / sizeof names[0] && !k[0]; i++)
            if (names[i].vk == key)
                lstrcpynA(k, names[i].name, sizeof k);
        if (key >= VK_NUMPAD0 && key <= VK_NUMPAD9)
            _snprintf(k, sizeof k, "Num %d", key - VK_NUMPAD0);
        if (!k[0])
            _snprintf(k, sizeof k, "0x%02X", key);
    }
    k[sizeof k - 1] = 0;
    _snprintf(out, size, "%s%s%s%s", (virt & FCONTROL) ? "Ctrl+" : "", (virt & FALT) ? "Alt+" : "",
              (virt & FSHIFT) ? "Shift+" : "", k);
    out[size - 1] = 0;
    return out;
}

// a command's name from the menus, without "&" and the key after the tab
static std::string command_name(UINT id)
{
    // MPC-HC's names where the menu text alone says too little ("Up", "50%")
    static const struct
    {
        UINT id;
        const char *name;
    } names[] = {{ID_VOLUME_UP, "Volume Up"},          {ID_VOLUME_DOWN, "Volume Down"},
                 {ID_VOLUME_MUTE, "Volume Mute"},      {ID_VIEW_ZOOM_50, "Zoom 50%"},
                 {ID_VIEW_ZOOM_100, "Zoom 100%"},      {ID_VIEW_ZOOM_200, "Zoom 200%"},
                 {ID_VIEW_ZOOM_AUTOFIT, "Zoom Auto Fit"}, {ID_NAVIGATE_SKIPBACK, "Previous"},
                 {ID_NAVIGATE_SKIPFORWARD, "Next"},    {ID_VIEW_PLAYLIST, "Toggle Playlist Bar"},
                 {ID_VIEW_OPTIONS, "Options"}};
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++)
        if (names[i].id == id)
            return names[i].name;
    char s[128] = "";
    if (!GetMenuStringA(g_menu, id, s, sizeof s, MF_BYCOMMAND) && g_popup)
        GetMenuStringA(g_popup, id, s, sizeof s, MF_BYCOMMAND);
    std::string out;
    for (const char *p = s; *p && *p != '\t'; p++)
        if (*p != '&')
            out += *p;
    while (out.size() > 3 && out.compare(out.size() - 3, 3, "...") == 0)
        out.erase(out.size() - 3);
    if (!out.empty())
        return out;
    // commands with a key and no menu item
    static const struct
    {
        UINT id;
        const char *name;
    } extra[] = {{ID_PLAY_SEEKFORWARDMED, "Jump Forward (medium)"},
                 {ID_PLAY_SEEKBACKWARDMED, "Jump Backward (medium)"},
                 {ID_PLAY_SEEKFORWARDLARGE, "Jump Forward (large)"},
                 {ID_PLAY_SEEKBACKWARDLARGE, "Jump Backward (large)"},
                 {ID_STREAM_AUDIO_NEXT, "Next Audio Track"},
                 {ID_NAVIGATE_MENU_LEFT, "DVD Menu Left"},
                 {ID_NAVIGATE_MENU_RIGHT, "DVD Menu Right"},
                 {ID_NAVIGATE_MENU_UP, "DVD Menu Up"},
                 {ID_NAVIGATE_MENU_DOWN, "DVD Menu Down"}};
    for (size_t i = 0; i < sizeof extra / sizeof extra[0]; i++)
        if (extra[i].id == id)
            return extra[i].name;
    char n[16];
    _snprintf(n, sizeof n, "Command %u", id);
    return n;
}

enum
{
    PG_PLAYER,
    PG_FORMATS,
    PG_KEYS,
    PG_PLAYBACK,
    PG_OUTPUT,
    PG_FILTERS,
    PG_COUNT
};
static HWND g_pages[PG_COUNT];
static std::vector<std::string> g_audioList;
static const int ZOOMS[] = {50, 100, 200, 0};

static void lv_column(HWND lv, int i, const char *text, int width)
{
    LVCOLUMNA c;
    memset(&c, 0, sizeof c);
    c.mask = LVCF_TEXT | LVCF_WIDTH;
    c.pszText = (char *)text;
    c.cx = width;
    SendMessageA(lv, LVM_INSERTCOLUMNA, i, (LPARAM)&c);
}

static void lv_item(HWND lv, int row, int col, const char *text)
{
    LVITEMA it;
    memset(&it, 0, sizeof it);
    it.mask = LVIF_TEXT;
    it.iItem = row;
    it.iSubItem = col;
    it.pszText = (char *)text;
    SendMessageA(lv, col ? LVM_SETITEMTEXTA : LVM_INSERTITEMA, row, (LPARAM)&it);
}

static void opt_volume_text(HWND page)
{
    char t[16];
    _snprintf(t, sizeof t, "%d%%", (int)SendDlgItemMessageA(page, IDC_OPT_VOLUME, TBM_GETPOS, 0, 0));
    SetDlgItemTextA(page, IDC_OPT_VOLTXT, t);
}

static void opt_fill(int pg, HWND page)
{
    switch (pg)
    {
    case PG_PLAYER:
    {
        CheckDlgButton(page, IDC_OPT_SAMEPLAYER, g_multiInstance ? BST_UNCHECKED : BST_CHECKED);
        CheckDlgButton(page, IDC_OPT_HISTORY, g_keepHistory ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(page, IDC_OPT_REMEMBERPOS, g_rememberPos ? BST_CHECKED : BST_UNCHECKED);
        HWND cb = GetDlgItem(page, IDC_OPT_ONTOP);
        SendMessageA(cb, CB_ADDSTRING, 0, (LPARAM) "Never");
        SendMessageA(cb, CB_ADDSTRING, 0, (LPARAM) "Always");
        SendMessageA(cb, CB_ADDSTRING, 0, (LPARAM) "While Playing");
        SendMessageA(cb, CB_SETCURSEL, g_onTop, 0);
        break;
    }
    case PG_FORMATS:
        assoc_ui_init(page); // common/assoc.c, the same panel as Dusk Tweak's
        break;
    case PG_KEYS:
    {
        HWND lv = GetDlgItem(page, IDC_OPT_KEYLIST);
        SendMessageA(lv, LVM_SETEXTENDEDLISTVIEWSTYLE, LVS_EX_FULLROWSELECT, LVS_EX_FULLROWSELECT);
        RECT r;
        GetClientRect(lv, &r);
        lv_column(lv, 0, "Command", r.right - 90 - GetSystemMetrics(SM_CXVSCROLL));
        lv_column(lv, 1, "Key", 90);
        HACCEL acc = LoadAcceleratorsA(g_inst, MAKEINTRESOURCEA(IDR_ACCEL));
        int n = CopyAcceleratorTableA(acc, NULL, 0);
        std::vector<ACCEL> a(n > 0 ? n : 1);
        n = CopyAcceleratorTableA(acc, &a[0], n);
        // in menu order would need a walk of the menus; by command name reads well
        std::vector<std::pair<std::string, std::string>> rows;
        for (int i = 0; i < n; i++)
        {
            char k[48];
            rows.push_back(std::make_pair(command_name(a[i].cmd), std::string(key_name(a[i].fVirt, a[i].key, k, sizeof k))));
        }
        std::sort(rows.begin(), rows.end());
        for (size_t i = 0; i < rows.size(); i++)
        {
            lv_item(lv, (int)i, 0, rows[i].first.c_str());
            lv_item(lv, (int)i, 1, rows[i].second.c_str());
        }
        break;
    }
    case PG_PLAYBACK:
    {
        SendDlgItemMessageA(page, IDC_OPT_VOLUME, TBM_SETRANGE, TRUE, MAKELPARAM(0, 100));
        SendDlgItemMessageA(page, IDC_OPT_VOLUME, TBM_SETPAGESIZE, 0, 10);
        SendDlgItemMessageA(page, IDC_OPT_VOLUME, TBM_SETPOS, TRUE, g_volumePct);
        opt_volume_text(page);
        CheckDlgButton(page, IDC_OPT_AUTOZOOM, g_autoZoom ? BST_CHECKED : BST_UNCHECKED);
        HWND cb = GetDlgItem(page, IDC_OPT_ZOOM);
        const char *names[] = {"50%", "100%", "200%", "Auto Fit"};
        for (int i = 0; i < 4; i++)
        {
            SendMessageA(cb, CB_ADDSTRING, 0, (LPARAM)names[i]);
            if (ZOOMS[i] == g_zoomSel)
                SendMessageA(cb, CB_SETCURSEL, i, 0);
        }
        EnableWindow(cb, g_autoZoom);
        break;
    }
    case PG_OUTPUT:
    {
        HWND cb = GetDlgItem(page, IDC_OPT_AUDIOREN);
        g_audioList = audio_renderers();
        SendMessageA(cb, CB_ADDSTRING, 0, (LPARAM) "System Default");
        SendMessageA(cb, CB_SETCURSEL, 0, 0);
        for (size_t i = 0; i < g_audioList.size(); i++)
        {
            SendMessageA(cb, CB_ADDSTRING, 0, (LPARAM)g_audioList[i].c_str());
            if (!lstrcmpiA(g_audioList[i].c_str(), g_audioRenderer.c_str()))
                SendMessageA(cb, CB_SETCURSEL, i + 1, 0);
        }
        break;
    }
    }
}

static void opt_apply()
{
    HWND p = g_pages[PG_PLAYER];
    g_multiInstance = IsDlgButtonChecked(p, IDC_OPT_SAMEPLAYER) != BST_CHECKED;
    g_keepHistory = IsDlgButtonChecked(p, IDC_OPT_HISTORY) == BST_CHECKED;
    if (!g_keepHistory && !g_recent.empty())
    {
        g_recent.clear();
        build_recent_menu();
    }
    g_rememberPos = IsDlgButtonChecked(p, IDC_OPT_REMEMBERPOS) == BST_CHECKED;
    if (!g_rememberPos)
        g_positions.clear();
    int top = (int)SendDlgItemMessageA(p, IDC_OPT_ONTOP, CB_GETCURSEL, 0, 0);
    if (top >= 0 && top <= 2 && top != g_onTop)
    {
        g_onTop = top;
        apply_ontop(is_playing());
    }

    assoc_ui_apply(g_pages[PG_FORMATS]);

    p = g_pages[PG_PLAYBACK];
    int vol = (int)SendDlgItemMessageA(p, IDC_OPT_VOLUME, TBM_GETPOS, 0, 0);
    if (vol != g_volumePct)
    {
        g_volumePct = vol;
        SendMessageA(g_volume, TBM_SETPOS, TRUE, g_volumePct);
        apply_volume();
    }
    g_autoZoom = IsDlgButtonChecked(p, IDC_OPT_AUTOZOOM) == BST_CHECKED;
    int z = (int)SendDlgItemMessageA(p, IDC_OPT_ZOOM, CB_GETCURSEL, 0, 0);
    if (z >= 0 && z < 4)
        g_zoomSel = ZOOMS[z];

    int a = (int)SendDlgItemMessageA(g_pages[PG_OUTPUT], IDC_OPT_AUDIOREN, CB_GETCURSEL, 0, 0);
    g_audioRenderer = a > 0 && a <= (int)g_audioList.size() ? g_audioList[a - 1] : "";

    update_checks();
    save_settings();
}

static INT_PTR CALLBACK optpage_proc(HWND page, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg)
    {
    case WM_INITDIALOG:
        opt_fill((int)lp, page);
        return FALSE;
    case WM_HSCROLL:
        if ((HWND)lp == GetDlgItem(page, IDC_OPT_VOLUME))
            opt_volume_text(page);
        return TRUE;
    case WM_COMMAND:
        if (assoc_ui_command(page, LOWORD(wp)))
            return TRUE;
        switch (LOWORD(wp))
        {
        case IDC_OPT_AUTOZOOM:
            EnableWindow(GetDlgItem(page, IDC_OPT_ZOOM), IsDlgButtonChecked(page, IDC_OPT_AUTOZOOM) == BST_CHECKED);
            return TRUE;
        case IDC_OPT_TWEAK:
            run_tool("DUSKTWK.EXE", "");
            return TRUE;
        }
        break;
    }
    return FALSE;
}

static void opt_show(HWND dlg, int pg)
{
    if (pg < 0 || pg >= PG_COUNT)
        pg = 0;
    g_optPage = pg;
    for (int i = 0; i < PG_COUNT; i++)
        ShowWindow(g_pages[i], i == pg ? SW_SHOW : SW_HIDE);
}

static INT_PTR CALLBACK options_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg)
    {
    case WM_INITDIALOG:
    {
        static const int ids[PG_COUNT] = {IDD_OPT_PLAYER,   IDD_OPT_FORMATS, IDD_OPT_KEYS,
                                          IDD_OPT_PLAYBACK, IDD_OPT_OUTPUT,  IDD_OPT_FILTERS};
        static const char *names[PG_COUNT] = {"Player", "Formats", "Keys", "Playback", "Output", "Internal Filters"};
        static const int parent[PG_COUNT] = {-1, PG_PLAYER, PG_PLAYER, -1, PG_PLAYBACK, -1};
        RECT r;
        GetWindowRect(GetDlgItem(dlg, IDC_OPT_PAGE), &r);
        MapWindowPoints(NULL, dlg, (POINT *)&r, 2);
        for (int i = 0; i < PG_COUNT; i++)
        {
            g_pages[i] = CreateDialogParamA(g_inst, MAKEINTRESOURCEA(ids[i]), dlg, optpage_proc, i);
            SetWindowPos(g_pages[i], GetDlgItem(dlg, IDC_OPT_PAGE), r.left, r.top, r.right - r.left,
                         r.bottom - r.top, SWP_NOACTIVATE);
        }
        HWND tree = GetDlgItem(dlg, IDC_OPT_TREE);
        HTREEITEM items[PG_COUNT], sel = NULL;
        for (int i = 0; i < PG_COUNT; i++)
        {
            TVINSERTSTRUCTA ins;
            memset(&ins, 0, sizeof ins);
            ins.hParent = parent[i] >= 0 ? items[parent[i]] : TVI_ROOT;
            ins.hInsertAfter = TVI_LAST;
            ins.item.mask = TVIF_TEXT | TVIF_PARAM;
            ins.item.pszText = (char *)names[i];
            ins.item.lParam = i;
            items[i] = (HTREEITEM)SendMessageA(tree, TVM_INSERTITEMA, 0, (LPARAM)&ins);
            if (i == g_optPage)
                sel = items[i];
        }
        for (int i = 0; i < PG_COUNT; i++)
            if (parent[i] < 0)
                SendMessageA(tree, TVM_EXPAND, TVE_EXPAND, (LPARAM)items[i]);
        opt_show(dlg, g_optPage);
        SendMessageA(tree, TVM_SELECTITEM, TVGN_CARET, (LPARAM)(sel ? sel : items[0]));
        SetFocus(tree);
        return FALSE;
    }
    case WM_NOTIFY:
    {
        NMHDR *h = (NMHDR *)lp;
        if (h->idFrom == IDC_OPT_TREE && (h->code == TVN_SELCHANGEDA || h->code == TVN_SELCHANGEDW))
        {
            // the item's lParam is at the same place in both structures
            NMTREEVIEWA *t = (NMTREEVIEWA *)lp;
            opt_show(dlg, (int)t->itemNew.lParam);
        }
        return TRUE;
    }
    case WM_COMMAND:
        switch (LOWORD(wp))
        {
        case IDOK:
            opt_apply();
            EndDialog(dlg, IDOK);
            return TRUE;
        case IDC_OPT_APPLY:
            opt_apply();
            return TRUE;
        case IDCANCEL:
            EndDialog(dlg, IDCANCEL);
            return TRUE;
        }
        break;
    }
    return FALSE;
}

static void show_options()
{
    DialogBoxParamA(g_inst, MAKEINTRESOURCEA(IDD_OPTIONS), g_main, options_proc, 0);
    memset(g_pages, 0, sizeof g_pages);
}

// ---- About ----
static const char ABOUT_CREDITS[] =
    "Dusk Player's menus, command IDs, default keys and toolbar buttons come from "
    "Media Player Classic - Home Cinema (GPL v3). The code is Dusk's own.\r\n\r\n"
    "It plays through Dusk Codec Pack's filters:\r\n"
    "- Dusk Splitter, Dusk Video and Dusk Audio, built from LAV Filters 0.83 by "
    "Hendrik Leppkes (GPL v2 or later)\r\n"
    "- FFmpeg 9.1 (built as GPL v3)\r\n"
    "- dav1d, the AV1 decoder from VideoLAN (BSD 2-clause)\r\n"
    "- libbluray (LGPL 2.1 or later) and zlib\r\n\r\n"
    "On Windows 98 and Me it runs on w9xcompat, the compatibility layer from "
    "Milo Software's Darkside browser, and on Microsoft's Layer for Unicode "
    "(unicows.dll), which the installer brings.\r\n\r\n"
    "Subtitles are drawn with Windows' own fonts.";

static INT_PTR CALLBACK about_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM)
{
    if (msg == WM_INITDIALOG)
    {
        SetDlgItemTextA(dlg, IDC_ABOUT_VER, "Dusk Player " DUSK_VER_STR);
        SetDlgItemTextA(dlg, IDC_ABOUT_CREDITS, ABOUT_CREDITS);
        SetFocus(GetDlgItem(dlg, IDOK)); // not the credits, which would come up all selected (run 37)
        return FALSE;
    }
    if (msg == WM_COMMAND && (LOWORD(wp) == IDOK || LOWORD(wp) == IDCANCEL))
    {
        EndDialog(dlg, IDOK);
        return TRUE;
    }
    return FALSE;
}

static void on_command(UINT id)
{
    if (id >= ID_RECENT_FIRST && id < ID_RECENT_FIRST + 10)
    {
        size_t n = id - ID_RECENT_FIRST;
        if (n < g_recent.size())
            open_user(std::string(g_recent[n]));
        return;
    }
    if (id >= ID_NAVIGATE_JUMPTO_SUBITEM_START && id <= ID_NAVIGATE_JUMPTO_SUBITEM_END)
    {
        jump_chapter(id - ID_NAVIGATE_JUMPTO_SUBITEM_START);
        return;
    }
    if (id >= ID_SUB_FIRST && id < ID_SUB_FIRST + 64)
    {
        select_sub(id - ID_SUB_FIRST);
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
    if (id >= ID_FAV_FIRST && id < ID_FAV_FIRST + 64)
    {
        size_t n = id - ID_FAV_FIRST;
        if (n < g_favs.size())
        {
            FavEntry f = g_favs[n];
            g_openSeek = f.pos > 0 ? f.pos : -1;
            open_user(f.path);
        }
        return;
    }
    switch (id)
    {
    case ID_FILE_OPENQUICK:
    case ID_FILE_OPENMEDIA: open_dialog(); break;
    case ID_FILE_CLOSE_AND_RESTORE: close_media(); break;
    case ID_FILE_OPENDVDBD: open_dvd_dialog(); break;
    case ID_FILE_SAVE_IMAGE: save_image_cmd(TRUE); break;
    case ID_FILE_SAVE_IMAGE_AUTO: save_image_cmd(FALSE); break;
    case ID_PLAY_REPEAT_AB_MARK_A: ab_mark(0); break;
    case ID_PLAY_REPEAT_AB_MARK_B: ab_mark(1); break;
    case ID_PLAY_REPEAT_AB:
        if (g_abA >= 0 || g_abB >= 0)
        {
            g_abA = g_abB = -1;
            ab_status();
        }
        else
            osd("Set the repeat points with [ and ]");
        break;
    case ID_PLAY_INCAUDDELAY: g_audioDelay += 10; apply_audio_delay(TRUE); break;
    case ID_PLAY_DECAUDDELAY: g_audioDelay -= 10; apply_audio_delay(TRUE); break;
    case ID_COLOR_BRIGHTNESS_INC: color_step(0, 5); break;
    case ID_COLOR_BRIGHTNESS_DEC: color_step(0, -5); break;
    case ID_COLOR_CONTRAST_INC: color_step(1, 5); break;
    case ID_COLOR_CONTRAST_DEC: color_step(1, -5); break;
    case ID_COLOR_HUE_INC: color_step(2, 5); break;
    case ID_COLOR_HUE_DEC: color_step(2, -5); break;
    case ID_COLOR_SATURATION_INC: color_step(3, 5); break;
    case ID_COLOR_SATURATION_DEC: color_step(3, -5); break;
    case ID_COLOR_RESET: color_step(-1, 0); break;
    case ID_NAVIGATE_TITLEMENU: dvd_cmd(D_MENU, DVD_MENU_Title); break;
    case ID_NAVIGATE_ROOTMENU: dvd_cmd(D_MENU, DVD_MENU_Root); break;
    case ID_NAVIGATE_SUBPICTUREMENU: dvd_cmd(D_MENU, DVD_MENU_Subpicture); break;
    case ID_NAVIGATE_AUDIOMENU: dvd_cmd(D_MENU, DVD_MENU_Audio); break;
    case ID_NAVIGATE_ANGLEMENU: dvd_cmd(D_MENU, DVD_MENU_Angle); break;
    case ID_NAVIGATE_CHAPTERMENU: dvd_cmd(D_MENU, DVD_MENU_Chapter); break;
    case ID_NAVIGATE_MENU_LEFT: dvd_cmd(D_SELECT, DVD_Relative_Left); break;
    case ID_NAVIGATE_MENU_RIGHT: dvd_cmd(D_SELECT, DVD_Relative_Right); break;
    case ID_NAVIGATE_MENU_UP: dvd_cmd(D_SELECT, DVD_Relative_Upper); break;
    case ID_NAVIGATE_MENU_DOWN: dvd_cmd(D_SELECT, DVD_Relative_Lower); break;
    case ID_NAVIGATE_MENU_ACTIVATE: dvd_cmd(D_ACTIVATE); break;
    case ID_NAVIGATE_MENU_BACK: dvd_cmd(D_BACK); break;
    case ID_NAVIGATE_MENU_LEAVE: dvd_cmd(D_RESUME); break;
    case ID_FILE_PROPERTIES:
        if (!g_file.empty())
            run_tool("DUSKINFO.EXE", g_file);
        break;
    case ID_FILE_EXIT: PostMessageA(g_main, WM_CLOSE, 0, 0); break;
    case ID_VIEW_SEEKER: g_showSeek = !g_showSeek; layout(); break;
    case ID_VIEW_CONTROLS: g_showControls = !g_showControls; layout(); break;
    case ID_VIEW_STATUS: g_showStatus = !g_showStatus; layout(); break;
    case ID_VIEW_PLAYLIST:
        if (!g_fullscreen)
        {
            // grow or shrink the window by the playlist, so the video keeps its size
            g_showPlaylist = !g_showPlaylist;
            RECT wr;
            if (!IsZoomed(g_main) && GetWindowRect(g_main, &wr))
            {
                int hgt = wr.bottom - wr.top + (g_showPlaylist ? PL_H : -PL_H);
                RECT work;
                SystemParametersInfoA(SPI_GETWORKAREA, 0, &work, 0);
                // taller than the work area: the video gives way (run 35: 640x360
                // at 1:1 plus the playlist went under the taskbar)
                if (hgt > work.bottom - work.top)
                    hgt = work.bottom - work.top;
                int y = wr.top;
                if (y + hgt > work.bottom)
                    y = std::max((int)work.top, (int)work.bottom - hgt);
                SetWindowPos(g_main, NULL, wr.left, y, wr.right - wr.left, hgt, SWP_NOZORDER);
            }
            layout();
            pl_refresh();
        }
        break;
    case ID_PL_PLAY: play_entry((int)SendMessageA(g_plbox, LB_GETCURSEL, 0, 0)); break;
    case ID_PL_ADD: pl_add_dialog(); break;
    case ID_PL_REMOVE: pl_remove((int)SendMessageA(g_plbox, LB_GETCURSEL, 0, 0)); break;
    case ID_PL_CLEAR: g_plist.clear(); g_plCur = -1; pl_refresh(); break;
    case ID_PL_OPEN: pl_open_dialog(); break;
    case ID_PL_SAVE: pl_save_dialog(); break;
    case ID_FAVORITES_ADD:
        if (!g_file.empty())
        {
            DialogBoxParamA(g_inst, MAKEINTRESOURCEA(IDD_FAVADD), g_main, favadd_proc, 0);
            build_fav_menu();
            save_settings(); // kept even if Dusk Player does not close normally
        }
        break;
    case ID_FAVORITES_ORGANIZE:
        DialogBoxParamA(g_inst, MAKEINTRESOURCEA(IDD_FAVORG), g_main, favorg_proc, 0);
        build_fav_menu();
        save_settings();
        break;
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
    case ID_VIEW_OPTIONS: show_options(); break;
    case ID_FILE_LOAD_SUBTITLE: load_subtitle_dialog(); break;
    case ID_STREAM_SUB_NEXT: step_sub(1); break;
    case ID_STREAM_SUB_PREV: step_sub(-1); break;
    case ID_STREAM_SUB_ONOFF:
        g_subsOn = !g_subsOn;
        if (g_dvd)
            dvd_cmd(D_SUBSTATE, g_subsOn);
        apply_subs();
        osd(g_subsOn ? "Subtitles on" : "Subtitles off");
        break;
    case ID_SUB_DELAY_DOWN: sub_delay(-5000000); break;
    case ID_SUB_DELAY_UP: sub_delay(5000000); break;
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
        if (g_control && g_dvd)
        {
            pause(); // a DVD keeps its place: Play goes on from here
            g_stoppedUI = TRUE;
        }
        else if (g_control)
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
    case ID_NAVIGATE_SKIPBACK: navigate(-1); break;
    case ID_NAVIGATE_SKIPFORWARD: navigate(1); break;
    case ID_NAVIGATE_GOTO:
        if (g_seeking)
            DialogBoxParamA(g_inst, MAKEINTRESOURCEA(IDD_GOTO), g_main, goto_proc, 0);
        break;
    case ID_HELP_ABOUT: DialogBoxParamA(g_inst, MAKEINTRESOURCEA(IDD_ABOUT), g_main, about_proc, 0); break;
    case ID_HELP_DUSK:
    {
        // a plain text file, so it opens in Notepad on every 9x system
        std::string help = exe_dir() + "\\DPLAYER.TXT";
        if ((INT_PTR)ShellExecuteA(g_main, "open", help.c_str(), NULL, NULL, SW_SHOWNORMAL) <= 32)
        {
            std::string m = "Could not open " + help;
            msgbox(m.c_str());
        }
        break;
    }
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
        if (g_dvd && code >= EC_DVD_DOMAIN_CHANGE && code <= EC_DVD_DOMAIN_CHANGE + 0x20)
            dvd_event(code, p1);
        else if (code == EC_COMPLETE)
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
    case WM_LBUTTONDOWN:
        // DVD menus: the navigator may still find a button under the pointer
        if (g_dvd && dvd_in_menu())
        {
            LONGLONG wpos = (LONGLONG)((short)LOWORD(lp) & 0xFFFF) | ((LONGLONG)((short)HIWORD(lp) & 0xFFFF) << 16);
            dvd_cmd(D_ACTIVATE_AT, 0, 0, wpos);
            return 0;
        }
        break;
    case WM_LBUTTONDBLCLK:
        if (dvd_in_menu())
            return 0; // the first click pressed a button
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
        g_plbox = CreateWindowExA(WS_EX_CLIENTEDGE, "LISTBOX", "",
                                  WS_CHILD | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT, 0, 0, 0, 0, hwnd,
                                  (HMENU)IDC_PLAYLIST, g_inst, NULL);
        SendMessageA(g_plbox, WM_SETFONT, (WPARAM)GetStockObject(DEFAULT_GUI_FONT), FALSE);
        g_plboxProc = (WNDPROC)SetWindowLongA(g_plbox, GWL_WNDPROC, (LONG)plbox_proc);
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
        if (g_plbox && (HWND)lp == g_plbox)
        {
            if (HIWORD(wp) == LBN_DBLCLK)
                play_entry((int)SendMessageA(g_plbox, LB_GETCURSEL, 0, 0));
            return 0; // the list keeps the focus (Del, Enter)
        }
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
    case WM_DUSK_DVDFAIL: {
        if (wp == 99)
        {
            osd("Use the arrow keys and Enter to choose in DVD menus");
            return 0;
        }
        static const char *what[] = {"That menu", "Button", "Button", "Back", "Resume", "Button", "Button",
                                     "Chapter", "Next chapter", "Previous chapter", "Seeking", "Audio track",
                                     "Subtitles", "Subtitles"};
        char t[96];
        _snprintf(t, sizeof t, "%s: not available on this DVD here (0x%08lX)", wp < 14 ? what[wp] : "DVD",
                  (unsigned long)lp);
        t[sizeof t - 1] = 0;
        osd(t);
        return 0;
    }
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
        open_user(*f);
        delete f;
        return 0;
    }
    case WM_DUSK_PLNEXT: // next playlist entry at the end of a file
        play_entry((int)wp);
        return 0;
    case WM_CLOSE:
        // answer at once: the graph can take a while to stop on a slow machine
        g_closing = TRUE;
        remember_current();
        save_settings();
        ShowWindow(hwnd, SW_HIDE);
        DestroyWindow(hwnd);
        return 0;
    case WM_DUSK_VIDEOSIZE:
        InvalidateRect(g_video, NULL, FALSE);
        return 0;
    case WM_DROPFILES: {
        // several files: they become the playlist
        std::vector<std::string> files;
        UINT n = DragQueryFileA((HDROP)wp, 0xFFFFFFFF, NULL, 0);
        for (UINT i = 0; i < n; i++)
        {
            char f[MAX_PATH];
            if (DragQueryFileA((HDROP)wp, i, f, sizeof f))
                files.push_back(f);
        }
        DragFinish((HDROP)wp);
        std::sort(files.begin(), files.end(),
                  [](const std::string &x, const std::string &y) { return lstrcmpiA(x.c_str(), y.c_str()) < 0; });
        open_user_many(files);
        return 0;
    }
    case WM_INITMENUPOPUP:
        if ((HMENU)wp == g_audioMenu)
            build_audio_menu();
        else if ((HMENU)wp == g_filterMenu)
            build_filter_menu();
        else if ((HMENU)wp == g_favMenu)
            build_fav_menu();
        else if ((HMENU)wp == g_subMenu)
            build_sub_menu();
        else if ((HMENU)wp == g_chapMenu)
            build_chapter_menu();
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
    INITCOMMONCONTROLSEX icc = {sizeof icc, ICC_BAR_CLASSES | ICC_TREEVIEW_CLASSES | ICC_LISTVIEW_CLASSES};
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
    g_favMenu = find_submenu(g_menu, ID_FAVORITES_ADD);
    g_subMenu = find_submenu(g_menu, ID_SUBTITLES);
    g_filterMenu = find_submenu(g_menu, ID_FILTERS);
    g_chapMenu = find_submenu(g_menu, ID_CHAPTERS);
    g_logo = (HBITMAP)LoadImageA(hi, MAKEINTRESOURCEA(IDB_LOGO), IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION);
    // MPC-HC's right-click menu, in its order, with the items Dusk Player has.
    // Its submenus are the main menu's own, so checks and lists stay in step.
    {
        HMENU file = GetSubMenu(g_menu, 0), view = GetSubMenu(g_menu, 1), nav = GetSubMenu(g_menu, 3);
        HMENU zoom = find_submenu(view, ID_VIEW_ZOOM_50), frame = find_submenu(view, ID_VIEW_VF_STRETCH);
        HMENU volume = find_submenu(g_menu, ID_VOLUME_UP);
        HMENU repeat = CreatePopupMenu(), rate = CreatePopupMenu();
        AppendMenuA(repeat, MF_STRING, ID_PLAY_REPEAT_ONEFILE, "Repeat &File");
        AppendMenuA(repeat, MF_STRING, ID_PLAY_REPEAT_AB_MARK_A, "Set Repeat Point &A\t[");
        AppendMenuA(repeat, MF_STRING, ID_PLAY_REPEAT_AB_MARK_B, "Set Repeat Point &B\t]");
        AppendMenuA(repeat, MF_STRING, ID_PLAY_REPEAT_AB, "A-B Re&peat");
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
    build_fav_menu();
    update_checks();
    apply_ontop(FALSE);
    ShowWindow(g_main, show);
    UpdateWindow(g_main);
    SetForegroundWindow(g_main); // started from the Run box it sometimes came up inactive

    if (!arg.empty())
        open_user(arg);

    HACCEL acc = LoadAcceleratorsA(hi, MAKEINTRESOURCEA(IDR_ACCEL));
    MSG m;
    while (GetMessageA(&m, NULL, 0, 0) > 0)
    {
        if (m.message == WM_KEYDOWN && m.hwnd != g_plbox && (m.hwnd == g_main || IsChild(g_main, m.hwnd)) &&
            !(GetKeyState(VK_CONTROL) & 0x8000) && !(GetKeyState(VK_SHIFT) & 0x8000) && dvd_in_menu())
        {
            int cmd = m.wParam == VK_LEFT ? DVD_Relative_Left : m.wParam == VK_RIGHT ? DVD_Relative_Right
                    : m.wParam == VK_UP ? DVD_Relative_Upper : m.wParam == VK_DOWN ? DVD_Relative_Lower : -1;
            if (cmd >= 0)
            {
                dvd_cmd(D_SELECT, cmd);
                continue;
            }
            if (m.wParam == VK_RETURN)
            {
                dvd_cmd(D_ACTIVATE);
                continue;
            }
        }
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
