// Dusk Info: what is inside a media file, for Windows 98/Me.
// A small window over MediaInfoLib (BSD), in the spirit of MediaInfo Lite.
// Plain Win32; the text goes in a RichEdit 1.0 control, which has no 64 KB
// limit on 9x. File names come in as ANSI and go to MediaInfoLib as Unicode
// (w9xcompat routes its Unicode file calls through unicows.dll on 9x).
//
// Usage: DUSKINFO [file or folder]
// Copyright (C) 2026 Milo Software. GPL v3 or later; MediaInfoLib is BSD.
#include <windows.h>
#include <commdlg.h>
#include <richedit.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <stdio.h>
#include <string>
#include <vector>
#include <map>
#include <algorithm>
#include "MediaInfo/MediaInfo.h"
#include "resource.h"
#include "dusk_version.h"

using namespace MediaInfoLib;

static HINSTANCE g_inst;
static HWND g_main, g_edit;
static char g_file[MAX_PATH];             // the file or folder opened
static std::vector<std::string> g_files;  // the media files in it (one for a file)
static bool g_folder = false;
static bool g_full = false;
static int g_view = 0; // 0 Easy, 1 Text, 2 Tree (like MediaInfo's views)
static HWND g_tree;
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
    if (g_file[0] && g_folder)
        _snprintf(t, sizeof t, "%s (%u file%s) - %s", base && base[1] ? base + 1 : g_file, (unsigned)g_files.size(),
                  g_files.size() == 1 ? "" : "s", APPNAME);
    else if (g_file[0])
        _snprintf(t, sizeof t, "%s - %s", base ? base + 1 : g_file, APPNAME);
    else
        lstrcpynA(t, APPNAME, sizeof t);
    t[sizeof t - 1] = 0;
    SetWindowTextA(g_main, t);
}

static std::string get(MediaInfo &mi, stream_t kind, size_t n, const wchar_t *field)
{
    return to_ansi(mi.Get(kind, n, field));
}

// MediaInfo's "Easy" view: the few facts most people look for.
static std::string easy_text(MediaInfo &mi, const char *file)
{
    std::string t;
    const char *base = strrchr(file, '\\');
    t += std::string(base ? base + 1 : file) + "\r\n\r\n";
    std::string fmt = get(mi, Stream_General, 0, L"Format"), dur = get(mi, Stream_General, 0, L"Duration/String3"),
                size = get(mi, Stream_General, 0, L"FileSize/String"),
                rate = get(mi, Stream_General, 0, L"OverallBitRate/String");
    t += "Container: " + fmt + "\r\n";
    if (!dur.empty())
        t += "Duration:  " + dur + "\r\n";
    if (!size.empty())
        t += "Size:      " + size + (rate.empty() ? "" : ", " + rate) + "\r\n";
    struct Kind { stream_t k; const char *label; const wchar_t *f[5]; };
    static const Kind kinds[] = {
        {Stream_Video, "Video", {L"Format", L"Width", L"Height", L"FrameRate/String", L"BitRate/String"}},
        {Stream_Audio, "Audio", {L"Format", L"Channel(s)/String", L"SamplingRate/String", L"BitRate/String", L"Language/String"}},
        {Stream_Text, "Subtitles", {L"Format", L"Language/String", L"Title", NULL, NULL}},
    };
    for (size_t k = 0; k < sizeof kinds / sizeof kinds[0]; k++)
    {
        size_t count = mi.Count_Get(kinds[k].k);
        for (size_t i = 0; i < count; i++)
        {
            char head[32];
            _snprintf(head, sizeof head, count > 1 ? "\r\n%s %u: " : "\r\n%s: ", kinds[k].label, (unsigned)(i + 1));
            head[sizeof head - 1] = 0;
            std::string line = head;
            if (kinds[k].k == Stream_Video)
            {
                std::string w = get(mi, Stream_Video, i, L"Width"), h = get(mi, Stream_Video, i, L"Height");
                line += get(mi, Stream_Video, i, L"Format");
                if (!w.empty())
                    line += ", " + w + "x" + h;
                std::string fr = get(mi, Stream_Video, i, L"FrameRate/String"),
                            br = get(mi, Stream_Video, i, L"BitRate/String"),
                            bd = get(mi, Stream_Video, i, L"BitDepth/String");
                if (!fr.empty()) line += ", " + fr;
                if (!bd.empty()) line += ", " + bd;
                if (!br.empty()) line += ", " + br;
            }
            else
            {
                bool first = true;
                for (int f = 0; f < 5 && kinds[k].f[f]; f++)
                {
                    std::string v = get(mi, kinds[k].k, i, kinds[k].f[f]);
                    if (v.empty())
                        continue;
                    line += (first ? "" : ", ") + v;
                    first = false;
                }
            }
            t += line + "\r\n";
        }
    }
    return t;
}

// Stream icons come from Windows itself: the icons it shows for file types
// that stand for each kind of stream, so they match the system's own look
// (Windows Me's on Me, 98's on 98) instead of a newer Windows' artwork.
enum { ICON_BLANK, ICON_VIDEO, ICON_AUDIO, ICON_TEXT, ICON_IMAGE, ICON_OTHER, ICON_FILE };
static HIMAGELIST g_icons;

static int add_shell_icon(const char *path, BOOL byType, int replace)
{
    SHFILEINFOA sfi;
    ZeroMemory(&sfi, sizeof sfi);
    UINT flags = SHGFI_ICON | SHGFI_SMALLICON | (byType ? SHGFI_USEFILEATTRIBUTES : 0);
    if (!SHGetFileInfoA(path, FILE_ATTRIBUTE_NORMAL, &sfi, sizeof sfi, flags) || !sfi.hIcon)
        return -1;
    int n = ImageList_ReplaceIcon(g_icons, replace, sfi.hIcon);
    DestroyIcon(sfi.hIcon);
    return n;
}

static int add_exe_icon(const char *exe)
{
    char path[MAX_PATH], *fp;
    HICON small = NULL;
    if (!SearchPathA(NULL, exe, NULL, sizeof path, path, &fp))
        return -1;
    if (ExtractIconExA(path, 0, NULL, &small, 1) < 1 || !small)
        return -1;
    int n = ImageList_ReplaceIcon(g_icons, -1, small);
    DestroyIcon(small);
    return n;
}

static void make_icons()
{
    g_icons = ImageList_Create(GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), ILC_COLORDDB | ILC_MASK, 8,
                               2);
    // 0: blank, for the field lines under each stream
    int cx = GetSystemMetrics(SM_CXSMICON), cy = GetSystemMetrics(SM_CYSMICON);
    HDC dc = GetDC(NULL);
    HBITMAP color = CreateCompatibleBitmap(dc, cx, cy);
    ReleaseDC(NULL, dc);
    std::string ones((size_t)((cx + 15) / 16 * 2 * cy), (char)0xFF);
    HBITMAP mask = CreateBitmap(cx, cy, 1, 1, ones.data());
    ImageList_Add(g_icons, color, mask);
    DeleteObject(color);
    DeleteObject(mask);
    // the types Windows has icons for out of the box, and Dusk never takes over
    static const char *types[] = {"x.avi", "x.wav", "x.txt", "x.bmp", "x"};
    for (int i = 0; i < 5; i++)
    {
        // Audio: Volume Control's speaker. On Me, .avi and .wav both belong
        // to Media Player and share one icon, so the type icon can't tell
        // video from audio.
        if (i == 1 && add_exe_icon("sndvol32.exe") >= 0)
            continue;
        if (add_shell_icon(types[i], TRUE, -1) < 0)
            add_shell_icon("x", TRUE, -1); // keep the indices in step
    }
    add_shell_icon("x", TRUE, -1);         // ICON_FILE, replaced by the file's own icon
    TreeView_SetImageList(g_tree, g_icons, TVSIL_NORMAL);
}

static int stream_icon(stream_t kind)
{
    switch (kind)
    {
    case Stream_General: return ICON_FILE;
    case Stream_Video: return ICON_VIDEO;
    case Stream_Audio: return ICON_AUDIO;
    case Stream_Text: return ICON_TEXT;
    case Stream_Image: return ICON_IMAGE;
    default: return ICON_OTHER;
    }
}

// the file's own icon, as Explorer shows it: one per file type in a folder
static std::map<std::string, int> g_typeIcons;
static int file_icon(const char *file)
{
    if (!g_icons)
        return ICON_FILE;
    if (!g_folder)
    {
        add_shell_icon(file, FALSE, ICON_FILE);
        return ICON_FILE;
    }
    const char *dot = strrchr(file, '.');
    std::string ext = dot ? dot : "";
    std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
    std::map<std::string, int>::iterator it = g_typeIcons.find(ext);
    if (it != g_typeIcons.end())
        return it->second;
    int n = add_shell_icon(file, FALSE, -1);
    if (n < 0)
        n = ICON_FILE;
    g_typeIcons[ext] = n;
    return n;
}

// MediaInfo's "Tree" view: one node per stream, its fields beneath; in a
// folder, a node per file above those (MediaInfo's tree for several files).
static void fill_tree(MediaInfo &mi, const char *file)
{
    static const stream_t kinds[] = {Stream_General, Stream_Video, Stream_Audio, Stream_Text,
                                     Stream_Other,   Stream_Image, Stream_Menu};
    int icon = file_icon(file);
    HTREEITEM top = TVI_ROOT;
    if (g_folder)
    {
        TVINSERTSTRUCTA ins;
        ZeroMemory(&ins, sizeof ins);
        ins.hParent = TVI_ROOT;
        ins.hInsertAfter = TVI_LAST;
        ins.item.mask = TVIF_TEXT | TVIF_IMAGE | TVIF_SELECTEDIMAGE;
        ins.item.iImage = ins.item.iSelectedImage = icon;
        // the path below the folder
        size_t n = strlen(g_file);
        const char *rel = !_strnicmp(file, g_file, n) ? file + n : file;
        while (*rel == '\\')
            rel++;
        ins.item.pszText = (char *)rel;
        top = (HTREEITEM)SendMessageA(g_tree, TVM_INSERTITEMA, 0, (LPARAM)&ins);
    }
    for (size_t k = 0; k < sizeof kinds / sizeof kinds[0]; k++)
    {
        size_t count = mi.Count_Get(kinds[k]);
        for (size_t i = 0; i < count; i++)
        {
            std::string name = to_ansi(mi.Get(kinds[k], i, L"StreamKind/String"));
            if (count > 1)
            {
                char n[16];
                _snprintf(n, sizeof n, " #%u", (unsigned)(i + 1));
                name += n;
            }
            TVINSERTSTRUCTA ins;
            ZeroMemory(&ins, sizeof ins);
            ins.hParent = top;
            ins.hInsertAfter = TVI_LAST;
            ins.item.mask = TVIF_TEXT | TVIF_IMAGE | TVIF_SELECTEDIMAGE;
            ins.item.iImage = ins.item.iSelectedImage = kinds[k] == Stream_General ? icon : stream_icon(kinds[k]);
            ins.item.pszText = (char *)name.c_str();
            HTREEITEM node = (HTREEITEM)SendMessageA(g_tree, TVM_INSERTITEMA, 0, (LPARAM)&ins);
            size_t params = mi.Count_Get(kinds[k], i);
            for (size_t p = 0; p < params; p++)
            {
                std::wstring opts = mi.Get(kinds[k], i, p, Info_Options);
                if (!g_full && (opts.empty() || opts[0] != L'Y'))
                    continue; // not shown in MediaInfo's normal view
                std::string value = to_ansi(mi.Get(kinds[k], i, p, Info_Text));
                if (value.empty())
                    continue;
                std::string label = to_ansi(mi.Get(kinds[k], i, p, Info_Name_Text));
                if (label.empty())
                    label = to_ansi(mi.Get(kinds[k], i, p, Info_Name));
                std::string line = label + ": " + value;
                ins.hParent = node;
                ins.item.iImage = ins.item.iSelectedImage = ICON_BLANK;
                ins.item.pszText = (char *)line.c_str();
                SendMessageA(g_tree, TVM_INSERTITEMA, 0, (LPARAM)&ins);
            }
            if (!g_folder)
                TreeView_Expand(g_tree, node, TVE_EXPAND);
        }
    }
    // in a folder the file nodes open to their streams, which stay closed
    if (g_folder && top)
        TreeView_Expand(g_tree, top, TVE_EXPAND);
}

static void show_view()
{
    ShowWindow(g_edit, g_view == 2 ? SW_HIDE : SW_SHOW);
    ShowWindow(g_tree, g_view == 2 ? SW_SHOW : SW_HIDE);
    HMENU m = GetMenu(g_main);
    CheckMenuItem(m, IDM_VIEW_EASY, g_view == 0 ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(m, IDM_VIEW_TEXT, g_view == 1 ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(m, IDM_VIEW_TREE, g_view == 2 ? MF_CHECKED : MF_UNCHECKED);
}

static void analyse()
{
    TreeView_DeleteAllItems(g_tree);
    g_text.clear();
    if (!g_file[0]) {
        g_text = "Open a file or a folder (File menu, or drop it on this window) to see what is inside it.\r\n";
    } else if (g_files.empty()) {
        g_text = std::string("No media files in this folder:\r\n") + g_file + "\r\n";
    } else {
        HCURSOR old = SetCursor(LoadCursor(NULL, IDC_WAIT));
        SendMessageA(g_tree, WM_SETREDRAW, FALSE, 0);
        for (size_t f = 0; f < g_files.size(); f++)
        {
            const char *file = g_files[f].c_str();
            if (g_folder)
            {
                char t[64];
                _snprintf(t, sizeof t, "Reading %u of %u - %s", (unsigned)(f + 1), (unsigned)g_files.size(), APPNAME);
                t[sizeof t - 1] = 0;
                SetWindowTextA(g_main, t);
                if (f)
                    g_text += g_view == 0 ? "\r\n----------------------------------------\r\n\r\n" : "\r\n";
            }
            MediaInfo mi;
            mi.Option(__T("Complete"), g_full ? __T("1") : __T(""));
            if (mi.Open(to_wide(file)) == 0)
                g_text += std::string("Could not open or read this file:\r\n") + file + "\r\n";
            else if (g_view == 0)
                g_text += easy_text(mi, file);
            else
            {
                if (g_folder) // MediaInfo's text for several files starts each with its name
                    g_text += std::string("File: ") + file + "\r\n";
                g_text += to_ansi(mi.Inform()); // also what Copy and Save use in Tree view
                if (g_view == 2)
                    fill_tree(mi, file);
            }
            mi.Close();
        }
        SendMessageA(g_tree, WM_SETREDRAW, TRUE, 0);
        HTREEITEM first = TreeView_GetRoot(g_tree);
        if (first)
            TreeView_EnsureVisible(g_tree, first); // start at the top, not the last stream
        SetCursor(old);
    }
    SetWindowTextA(g_edit, g_text.c_str());
    show_view();
    set_title();
}

static const char *MEDIA_EXTS[] = {".mkv", ".mka", ".webm", ".mp4", ".m4a", ".m4v", ".mov", ".avi", ".mpg", ".mpeg",
                                   ".vob", ".ts",  ".m2ts", ".flv", ".ogg", ".ogv", ".opus", ".flac", ".mp3", ".wav",
                                   ".wma", ".wmv", ".asf", ".3gp", ".ac3", ".dts", ".aac", ".mp2", ".m2v", ".mks",
                                   ".srt", ".ass", ".ssa"};
#define MAX_FOLDER_FILES 1000

static bool is_media(const char *name)
{
    const char *dot = strrchr(name, '.');
    if (!dot)
        return false;
    for (size_t i = 0; i < sizeof MEDIA_EXTS / sizeof MEDIA_EXTS[0]; i++)
        if (!lstrcmpiA(dot, MEDIA_EXTS[i]))
            return true;
    return false;
}

static bool path_less(const std::string &a, const std::string &b)
{
    return lstrcmpiA(a.c_str(), b.c_str()) < 0;
}

// the media files in a folder and the folders under it, as MediaInfo does
static void scan_folder(const std::string &dir, std::vector<std::string> &out)
{
    std::vector<std::string> files, dirs;
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA((dir + "\\*.*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE)
        return;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (strcmp(fd.cFileName, ".") && strcmp(fd.cFileName, ".."))
                dirs.push_back(dir + "\\" + fd.cFileName);
        } else if (is_media(fd.cFileName)) {
            files.push_back(dir + "\\" + fd.cFileName);
        }
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    std::sort(files.begin(), files.end(), path_less);
    std::sort(dirs.begin(), dirs.end(), path_less);
    for (size_t i = 0; i < files.size() && out.size() < MAX_FOLDER_FILES; i++)
        out.push_back(files[i]);
    for (size_t i = 0; i < dirs.size() && out.size() < MAX_FOLDER_FILES; i++)
        scan_folder(dirs[i], out);
}

// a file, or a folder (every media file in it)
static void open_path(const char *path)
{
    lstrcpynA(g_file, path, sizeof g_file);
    size_t n = strlen(g_file);
    while (n > 3 && g_file[n - 1] == '\\') // "C:\" stays as it is
        g_file[--n] = 0;
    DWORD a = GetFileAttributesA(g_file);
    g_files.clear();
    g_folder = a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
    if (g_folder)
        scan_folder(n == 3 ? std::string(g_file, 2) : std::string(g_file), g_files);
    else if (g_file[0])
        g_files.push_back(g_file);
    analyse();
}

static void open_folder_dialog()
{
    char dir[MAX_PATH] = "";
    BROWSEINFOA bi;
    ZeroMemory(&bi, sizeof bi);
    bi.hwndOwner = g_main;
    bi.pszDisplayName = dir;
    bi.lpszTitle = "Choose a folder. Dusk Info reads every media file in it and in the folders under it.";
    bi.ulFlags = BIF_RETURNONLYFSDIRS;
    LPITEMIDLIST pidl = SHBrowseForFolderA(&bi);
    if (!pidl)
        return;
    bool ok = SHGetPathFromIDListA(pidl, dir) != 0;
    IMalloc *m = NULL;
    if (SUCCEEDED(SHGetMalloc(&m)) && m) {
        m->Free(pidl);
        m->Release();
    }
    if (ok && dir[0])
        open_path(dir);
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
    if (GetOpenFileNameA(&ofn))
        open_path(file);
}

static void save_dialog()
{
    char file[MAX_PATH] = "";
    if (g_file[0]) {
        /* default name: the media file's name with .txt */
        const char *base = strrchr(g_file, '\\');
        lstrcpynA(file, base ? base + 1 : g_file, sizeof file - 8);
        char *dot = g_folder ? NULL : strrchr(file, '.');
        if (dot)
            *dot = 0;
        if (!file[0]) // a drive's root
            lstrcpynA(file, "Folder", sizeof file);
        strcat(file, ".txt");
    }
    char dir[MAX_PATH] = "";
    if (g_file[0]) {
        /* start in the media file's folder */
        lstrcpynA(dir, g_file, sizeof dir);
        char *slash = strrchr(dir, '\\');
        if (slash && !g_folder)
            *slash = 0;
    }
    OPENFILENAMEA ofn;
    ZeroMemory(&ofn, sizeof ofn);
    ofn.lStructSize = OPENFILENAME_SIZE_VERSION_400A;
    ofn.hwndOwner = g_main;
    ofn.lpstrFilter = "Text files\0*.txt\0All files\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = sizeof file;
    ofn.lpstrDefExt = "txt";
    ofn.lpstrInitialDir = dir[0] ? dir : NULL;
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
        g_tree = CreateWindowExA(WS_EX_CLIENTEDGE, WC_TREEVIEWA, "",
                                 WS_CHILD | TVS_HASLINES | TVS_HASBUTTONS | TVS_LINESATROOT | TVS_SHOWSELALWAYS, 0, 0,
                                 0, 0, hwnd, (HMENU)2, g_inst, NULL);
        make_icons();
        HFONT font = CreateFontA(-12, 0, 0, 0, FW_NORMAL, 0, 0, 0, ANSI_CHARSET, OUT_DEFAULT_PRECIS,
                                 CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, FIXED_PITCH | FF_MODERN, "Courier New");
        SendMessageA(g_edit, WM_SETFONT, (WPARAM)font, TRUE);
        DragAcceptFiles(hwnd, TRUE);
        return 0;
    }
    case WM_SIZE:
        MoveWindow(g_edit, 0, 0, LOWORD(lp), HIWORD(lp), TRUE);
        MoveWindow(g_tree, 0, 0, LOWORD(lp), HIWORD(lp), TRUE);
        return 0;
    case WM_DROPFILES: {
        HDROP d = (HDROP)wp;
        char path[MAX_PATH];
        if (DragQueryFileA(d, 0, path, sizeof path))
            open_path(path);
        DragFinish(d);
        return 0;
    }
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDM_OPEN:
            open_dialog();
            return 0;
        case IDM_OPENFOLDER:
            open_folder_dialog();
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
        case IDM_VIEW_EASY:
        case IDM_VIEW_TEXT:
        case IDM_VIEW_TREE:
            g_view = LOWORD(wp) - IDM_VIEW_EASY;
            analyse();
            return 0;
        case IDM_FULL:
            g_full = !g_full;
            CheckMenuItem(GetMenu(hwnd), IDM_FULL, g_full ? MF_CHECKED : MF_UNCHECKED);
            analyse();
            return 0;
        case IDM_ABOUT:
            MessageBoxA(hwnd,
                        "Dusk Info " DUSK_VER_STR "\n"
                        "Part of Dusk Codec Pack. (C) 2026 Milo Software.\n"
                        "GNU General Public License, version 3 or later.\n\n"
                        "What it shows comes from MediaInfoLib, (C) MediaArea.net SARL\n"
                        "(BSD 2-clause licence), with ZenLib (zlib licence) and zlib.\n"
                        "Its Easy, Text and Tree views follow MediaInfo's.",
                        "About Dusk Info", MB_OK | MB_ICONINFORMATION);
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
    InitCommonControls();

    // command line: one file or folder name, quoted or not
    char arg[MAX_PATH] = "";
    if (cmd && *cmd) {
        const char *s = cmd;
        while (*s == ' ')
            s++;
        if (*s == '"') {
            const char *e = strchr(++s, '"');
            size_t n = e ? (size_t)(e - s) : strlen(s);
            if (n >= sizeof arg)
                n = sizeof arg - 1;
            memcpy(arg, s, n);
            arg[n] = 0;
        } else {
            lstrcpynA(arg, s, sizeof arg);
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
    RECT work;
    SystemParametersInfoA(SPI_GETWORKAREA, 0, &work, 0); // centred, not at 0,0 over the desktop icons
    int wx = work.left + (work.right - work.left - 620) / 2, wy = work.top + (work.bottom - work.top - 480) / 2;
    g_main = CreateWindowA("DuskInfo", APPNAME, WS_OVERLAPPEDWINDOW, wx < 0 ? 0 : wx, wy < 0 ? 0 : wy, 620, 480, NULL,
                           NULL, hi, NULL);
    ShowWindow(g_main, show);
    UpdateWindow(g_main);
    open_path(arg);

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
