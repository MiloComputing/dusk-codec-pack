// Dusk Info: what is inside a media file, for Windows 98/Me.
// A small window over MediaInfoLib (BSD), in the spirit of MediaInfo Lite.
// Plain Win32; the text goes in a RichEdit 1.0 control, which has no 64 KB
// limit on 9x. File names come in as ANSI and go to MediaInfoLib as Unicode
// (w9xcompat routes its Unicode file calls through unicows.dll on 9x).
//
// Usage: DUSKINFO [file]
// Copyright (C) 2026 Milo Software. GPL v3 or later; MediaInfoLib is BSD.
#include <windows.h>
#include <commdlg.h>
#include <richedit.h>
#include <shellapi.h>
#include <stdio.h>
#include <string>
#include "MediaInfo/MediaInfo.h"
#include "resource.h"

using namespace MediaInfoLib;

static HINSTANCE g_inst;
static HWND g_main, g_edit;
static char g_file[MAX_PATH];
static bool g_full = false;
static std::string g_text; // ANSI, CRLF

static const char APPNAME[] = "Dusk Info";

static std::string to_ansi(const std::wstring &w)
{
    if (w.empty())
        return std::string();
    int n = WideCharToMultiByte(CP_ACP, 0, w.c_str(), (int)w.size(), NULL, 0, NULL, NULL);
    std::string s(n > 0 ? n : 0, '\0');
    if (n > 0)
        WideCharToMultiByte(CP_ACP, 0, w.c_str(), (int)w.size(), &s[0], n, NULL, NULL);
    // CRLF for the edit control and for saved files
    std::string out;
    out.reserve(s.size() + s.size() / 20);
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '\n' && (i == 0 || s[i - 1] != '\r'))
            out += '\r';
        out += s[i];
    }
    return out;
}

static std::wstring to_wide(const char *a)
{
    int n = MultiByteToWideChar(CP_ACP, 0, a, -1, NULL, 0);
    std::wstring w(n > 0 ? n - 1 : 0, L'\0');
    if (n > 1)
        MultiByteToWideChar(CP_ACP, 0, a, -1, &w[0], n);
    return w;
}

static void set_title()
{
    char t[MAX_PATH + 32];
    const char *base = strrchr(g_file, '\\');
    if (g_file[0])
        _snprintf(t, sizeof t, "%s - %s", base ? base + 1 : g_file, APPNAME);
    else
        lstrcpynA(t, APPNAME, sizeof t);
    t[sizeof t - 1] = 0;
    SetWindowTextA(g_main, t);
}

static void analyse()
{
    if (!g_file[0]) {
        g_text = "Open a file (File > Open, or drop it on this window) to see what is inside it.\r\n";
    } else {
        HCURSOR old = SetCursor(LoadCursor(NULL, IDC_WAIT));
        MediaInfo mi;
        mi.Option(__T("Complete"), g_full ? __T("1") : __T(""));
        if (mi.Open(to_wide(g_file)) == 0)
            g_text = std::string("Could not open or read this file:\r\n") + g_file + "\r\n";
        else
            g_text = to_ansi(mi.Inform());
        mi.Close();
        SetCursor(old);
    }
    SetWindowTextA(g_edit, g_text.c_str());
    set_title();
}

static void open_dialog()
{
    char file[MAX_PATH] = "";
    OPENFILENAMEA ofn;
    ZeroMemory(&ofn, sizeof ofn);
    ofn.lStructSize = OPENFILENAME_SIZE_VERSION_400A; // the size 9x understands
    ofn.hwndOwner = g_main;
    ofn.lpstrFilter = "Media files\0*.mkv;*.mka;*.webm;*.mp4;*.m4a;*.m4v;*.mov;*.avi;*.mpg;*.mpeg;*.vob;*.ts;"
                      "*.m2ts;*.flv;*.ogg;*.ogv;*.opus;*.flac;*.mp3;*.wav;*.wma;*.wmv;*.asf;*.3gp\0"
                      "All files\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = sizeof file;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY;
    if (GetOpenFileNameA(&ofn)) {
        lstrcpynA(g_file, file, sizeof g_file);
        analyse();
    }
}

static void save_dialog()
{
    char file[MAX_PATH] = "";
    OPENFILENAMEA ofn;
    ZeroMemory(&ofn, sizeof ofn);
    ofn.lStructSize = OPENFILENAME_SIZE_VERSION_400A;
    ofn.hwndOwner = g_main;
    ofn.lpstrFilter = "Text files\0*.txt\0All files\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = sizeof file;
    ofn.lpstrDefExt = "txt";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_HIDEREADONLY;
    if (!GetSaveFileNameA(&ofn))
        return;
    FILE *f = fopen(file, "wb");
    if (!f || fwrite(g_text.data(), 1, g_text.size(), f) != g_text.size())
        MessageBoxA(g_main, "Could not save the file.", APPNAME, MB_OK | MB_ICONSTOP);
    if (f)
        fclose(f);
}

static void copy_all()
{
    if (!OpenClipboard(g_main))
        return;
    EmptyClipboard();
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, g_text.size() + 1);
    if (h) {
        memcpy(GlobalLock(h), g_text.c_str(), g_text.size() + 1);
        GlobalUnlock(h);
        SetClipboardData(CF_TEXT, h);
    }
    CloseClipboard();
}

static LRESULT CALLBACK wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE: {
        g_edit = CreateWindowExA(WS_EX_CLIENTEDGE, "RICHEDIT", "",
                                 WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL | ES_MULTILINE | ES_READONLY |
                                     ES_AUTOVSCROLL | ES_AUTOHSCROLL,
                                 0, 0, 0, 0, hwnd, (HMENU)1, g_inst, NULL);
        if (!g_edit) // no riched32.dll: plain edit control (64 KB limit on 9x)
            g_edit = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "",
                                     WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL | ES_MULTILINE | ES_READONLY |
                                         ES_AUTOVSCROLL | ES_AUTOHSCROLL,
                                     0, 0, 0, 0, hwnd, (HMENU)1, g_inst, NULL);
        SendMessageA(g_edit, EM_EXLIMITTEXT, 0, 16 * 1024 * 1024);
        HFONT font = CreateFontA(-12, 0, 0, 0, FW_NORMAL, 0, 0, 0, ANSI_CHARSET, OUT_DEFAULT_PRECIS,
                                 CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, FIXED_PITCH | FF_MODERN, "Courier New");
        SendMessageA(g_edit, WM_SETFONT, (WPARAM)font, TRUE);
        DragAcceptFiles(hwnd, TRUE);
        return 0;
    }
    case WM_SIZE:
        MoveWindow(g_edit, 0, 0, LOWORD(lp), HIWORD(lp), TRUE);
        return 0;
    case WM_DROPFILES: {
        HDROP d = (HDROP)wp;
        if (DragQueryFileA(d, 0, g_file, sizeof g_file))
            analyse();
        DragFinish(d);
        return 0;
    }
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDM_OPEN:
            open_dialog();
            return 0;
        case IDM_SAVE:
            save_dialog();
            return 0;
        case IDM_COPY:
            copy_all();
            return 0;
        case IDM_EXIT:
            DestroyWindow(hwnd);
            return 0;
        case IDM_FULL:
            g_full = !g_full;
            CheckMenuItem(GetMenu(hwnd), IDM_FULL, g_full ? MF_CHECKED : MF_UNCHECKED);
            analyse();
            return 0;
        case IDM_ABOUT:
            MessageBoxA(hwnd,
                        "Dusk Info, part of Dusk Codec Pack.\n\n"
                        "Uses MediaInfoLib (C) MediaArea.net SARL, BSD-2-Clause licence.",
                        APPNAME, MB_OK | MB_ICONINFORMATION);
            return 0;
        }
        break;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

int WINAPI WinMain(HINSTANCE hi, HINSTANCE, LPSTR cmd, int show)
{
    g_inst = hi;
    LoadLibraryA("riched32.dll");

    // command line: one file name, quoted or not
    if (cmd && *cmd) {
        const char *s = cmd;
        while (*s == ' ')
            s++;
        if (*s == '"') {
            const char *e = strchr(++s, '"');
            size_t n = e ? (size_t)(e - s) : strlen(s);
            if (n >= sizeof g_file)
                n = sizeof g_file - 1;
            memcpy(g_file, s, n);
            g_file[n] = 0;
        } else {
            lstrcpynA(g_file, s, sizeof g_file);
        }
    }

    WNDCLASSA wc;
    ZeroMemory(&wc, sizeof wc);
    wc.lpfnWndProc = wndproc;
    wc.hInstance = hi;
    wc.hIcon = LoadIconA(hi, MAKEINTRESOURCEA(IDI_APP));
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszMenuName = MAKEINTRESOURCEA(IDR_MENU);
    wc.lpszClassName = "DuskInfo";
    RegisterClassA(&wc);
    g_main = CreateWindowA("DuskInfo", APPNAME, WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 620, 480, NULL,
                           NULL, hi, NULL);
    ShowWindow(g_main, show);
    UpdateWindow(g_main);
    analyse();

    HACCEL acc = LoadAcceleratorsA(hi, MAKEINTRESOURCEA(IDR_ACCEL));
    MSG m;
    while (GetMessageA(&m, NULL, 0, 0) > 0) {
        if (!TranslateAcceleratorA(g_main, acc, &m)) {
            TranslateMessage(&m);
            DispatchMessageA(&m);
        }
    }
    return 0;
}
