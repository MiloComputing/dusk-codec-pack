/* Dusk Tweak: settings and maintenance for Dusk Codec Pack (Windows 98/Me).
   Plain Win32, ANSI, no MFC: runs on stock Windows 95/98/Me and on NT.

   - shows whether the three Dusk filters are registered, and their versions
   - opens each filter's settings
   - re-registers the filters
   - "leave to Windows" switches for WAV, MP3 and MPEG-1 files
   - file associations for Media Player
   - resets every Dusk setting
   - finds DirectShow filters whose file is missing, and removes them

   Copyright (C) 2026 Milo Software. GPL v3 or later. */
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <stdio.h>
#include <string.h>
#include "resource.h"
#include "dusk_version.h"

#define APPNAME "Dusk Tweak"

typedef struct {
    const char *name;     /* shown */
    const char *clsid;    /* registry form */
    const char *file;     /* expected file name */
    int idStatus, idSettings;
} FILTER;

static FILTER filters[] = {
    {"Dusk Splitter", "{171252A0-8820-4AFE-9DF8-5C92B2D66B04}", "LAVSplitter.ax", IDC_ST_SPLITTER, IDC_SET_SPLITTER},
    {"Dusk Video Decoder", "{EE30215D-164F-4A92-A4EB-9D4C13390F9F}", "LAVVideo.ax", IDC_ST_VIDEO, IDC_SET_VIDEO},
    {"Dusk Audio Decoder", "{E8E73B6B-4CB3-44A4-BE99-4F7BCB96E491}", "LAVAudio.ax", IDC_ST_AUDIO, IDC_SET_AUDIO},
};
#define NFILTERS (sizeof filters / sizeof filters[0])

/* Extensions Dusk can associate with Media Player. */
static const char *exts[] = {".mkv", ".mka", ".webm", ".mp4", ".m4a", ".m4v", ".mov", ".flv", ".ogg",
                             ".ogv", ".opus", ".flac", ".ts", ".m2ts", ".vob", ".3gp"};
#define NEXTS (sizeof exts / sizeof exts[0])
#define PROGID "DuskCodecPack.Media"

static HINSTANCE hInst;

/* ---- registry helpers ---- */

static BOOL reg_get_str(HKEY root, const char *path, const char *value, char *out, DWORD size)
{
    HKEY k;
    DWORD type = 0;
    BOOL ok = FALSE;
    out[0] = 0;
    if (RegOpenKeyExA(root, path, 0, KEY_READ, &k) == ERROR_SUCCESS) {
        ok = RegQueryValueExA(k, value, NULL, &type, (BYTE *)out, &size) == ERROR_SUCCESS &&
             (type == REG_SZ || type == REG_EXPAND_SZ);
        RegCloseKey(k);
    }
    if (!ok)
        out[0] = 0;
    return ok;
}

static DWORD reg_get_dword(HKEY root, const char *path, const char *value, DWORD def)
{
    HKEY k;
    DWORD v = def, size = sizeof v, type = 0;
    if (RegOpenKeyExA(root, path, 0, KEY_READ, &k) == ERROR_SUCCESS) {
        if (RegQueryValueExA(k, value, NULL, &type, (BYTE *)&v, &size) != ERROR_SUCCESS || type != REG_DWORD)
            v = def;
        RegCloseKey(k);
    }
    return v;
}

static BOOL reg_set_dword(HKEY root, const char *path, const char *value, DWORD v)
{
    HKEY k;
    DWORD disp;
    BOOL ok;
    if (RegCreateKeyExA(root, path, 0, NULL, 0, KEY_WRITE, NULL, &k, &disp) != ERROR_SUCCESS)
        return FALSE;
    ok = RegSetValueExA(k, value, 0, REG_DWORD, (const BYTE *)&v, sizeof v) == ERROR_SUCCESS;
    RegCloseKey(k);
    return ok;
}

static BOOL reg_set_str(HKEY root, const char *path, const char *value, const char *s)
{
    HKEY k;
    DWORD disp;
    BOOL ok;
    if (RegCreateKeyExA(root, path, 0, NULL, 0, KEY_WRITE, NULL, &k, &disp) != ERROR_SUCCESS)
        return FALSE;
    ok = RegSetValueExA(k, value, 0, REG_SZ, (const BYTE *)s, (DWORD)strlen(s) + 1) == ERROR_SUCCESS;
    RegCloseKey(k);
    return ok;
}

/* RegDeleteKey on 9x deletes a whole tree; on NT it does not, so recurse. */
static void reg_delete_tree(HKEY root, const char *path)
{
    HKEY k;
    char sub[256];
    if (RegOpenKeyExA(root, path, 0, KEY_READ | KEY_WRITE, &k) == ERROR_SUCCESS) {
        while (RegEnumKeyA(k, 0, sub, sizeof sub) == ERROR_SUCCESS) {
            char child[512];
            _snprintf(child, sizeof child, "%s\\%s", path, sub);
            child[sizeof child - 1] = 0;
            reg_delete_tree(root, child);
        }
        RegCloseKey(k);
    }
    RegDeleteKeyA(root, path);
}

static void reg_delete_if_empty(HKEY root, const char *path)
{
    HKEY k;
    DWORD subkeys = 1, values = 1;
    if (RegOpenKeyExA(root, path, 0, KEY_READ, &k) != ERROR_SUCCESS)
        return;
    RegQueryInfoKeyA(k, NULL, NULL, NULL, &subkeys, NULL, NULL, &values, NULL, NULL, NULL, NULL);
    RegCloseKey(k);
    if (subkeys == 0 && values == 0)
        RegDeleteKeyA(root, path);
}

static BOOL file_exists(const char *path)
{
    DWORD a = GetFileAttributesA(path);
    return a != 0xFFFFFFFF && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

/* ---- filters ---- */

static BOOL filter_path(const FILTER *f, char *out, DWORD size)
{
    char key[128];
    _snprintf(key, sizeof key, "CLSID\\%s\\InprocServer32", f->clsid);
    key[sizeof key - 1] = 0;
    return reg_get_str(HKEY_CLASSES_ROOT, key, NULL, out, size) && out[0];
}

/* The filters' own folder: from a registered filter, else next to us. */
static void filters_dir(char *out, DWORD size)
{
    char p[MAX_PATH], *s;
    unsigned i;
    for (i = 0; i < NFILTERS; i++) {
        if (filter_path(&filters[i], p, sizeof p) && (s = strrchr(p, '\\')) != NULL) {
            *s = 0;
            lstrcpynA(out, p, size);
            return;
        }
    }
    GetModuleFileNameA(NULL, p, sizeof p);
    if ((s = strrchr(p, '\\')) != NULL)
        *s = 0;
    _snprintf(out, size, "%s\\Filters", p);
    out[size - 1] = 0;
}

static void file_version(const char *path, char *out, size_t size)
{
    DWORD h = 0, n = GetFileVersionInfoSizeA((char *)path, &h);
    out[0] = 0;
    if (n) {
        void *buf = HeapAlloc(GetProcessHeap(), 0, n);
        VS_FIXEDFILEINFO *fi;
        UINT len;
        if (buf && GetFileVersionInfoA((char *)path, 0, n, buf) &&
            VerQueryValueA(buf, "\\", (void **)&fi, &len) && len >= sizeof *fi)
            _snprintf(out, size, "%u.%u.%u.%u", HIWORD(fi->dwFileVersionMS), LOWORD(fi->dwFileVersionMS),
                      HIWORD(fi->dwFileVersionLS), LOWORD(fi->dwFileVersionLS));
        if (buf)
            HeapFree(GetProcessHeap(), 0, buf);
    }
    out[size - 1] = 0;
}

static void refresh_filters(HWND dlg)
{
    unsigned i;
    for (i = 0; i < NFILTERS; i++) {
        char path[MAX_PATH], ver[64], line[MAX_PATH + 96];
        if (!filter_path(&filters[i], path, sizeof path))
            _snprintf(line, sizeof line, "%s: not registered", filters[i].name);
        else if (!file_exists(path))
            _snprintf(line, sizeof line, "%s: registered, but the file is missing (%s)", filters[i].name, path);
        else {
            file_version(path, ver, sizeof ver);
            _snprintf(line, sizeof line, "%s: version %s", filters[i].name, ver[0] ? ver : "unknown");
        }
        line[sizeof line - 1] = 0;
        SetDlgItemTextA(dlg, filters[i].idStatus, line);
    }
}

static void open_settings(HWND dlg, const FILTER *f)
{
    typedef void (CALLBACK *OPENCFG)(HWND, HINSTANCE, LPSTR, int);
    char path[MAX_PATH];
    HMODULE m;
    OPENCFG fn;
    if (!filter_path(f, path, sizeof path) || !file_exists(path)) {
        MessageBoxA(dlg, "This filter is not registered. Use \"Re-register filters\" first.", APPNAME,
                    MB_OK | MB_ICONEXCLAMATION);
        return;
    }
    m = LoadLibraryA(path);
    fn = m ? (OPENCFG)GetProcAddress(m, "OpenConfiguration") : NULL;
    if (!fn) {
        char msg[MAX_PATH + 64];
        _snprintf(msg, sizeof msg, "Could not load %s (error %lu).", path, GetLastError());
        msg[sizeof msg - 1] = 0;
        MessageBoxA(dlg, msg, APPNAME, MB_OK | MB_ICONSTOP);
    } else {
        fn(dlg, m, "", SW_SHOWNORMAL);
    }
    if (m)
        FreeLibrary(m);
}

static void reregister(HWND dlg)
{
    typedef HRESULT (STDAPICALLTYPE *REGFN)(void);
    char dir[MAX_PATH], report[1024] = "";
    unsigned i;
    filters_dir(dir, sizeof dir);
    for (i = 0; i < NFILTERS; i++) {
        char path[MAX_PATH], line[MAX_PATH + 64];
        HMODULE m;
        REGFN fn;
        HRESULT hr = E_FAIL;
        _snprintf(path, sizeof path, "%s\\%s", dir, filters[i].file);
        path[sizeof path - 1] = 0;
        m = LoadLibraryA(path);
        fn = m ? (REGFN)GetProcAddress(m, "DllRegisterServer") : NULL;
        if (fn)
            hr = fn();
        if (m)
            FreeLibrary(m);
        if (!m)
            _snprintf(line, sizeof line, "%s: could not load %s (error %lu)\n", filters[i].name, path, GetLastError());
        else
            _snprintf(line, sizeof line, "%s: %s\n", filters[i].name, SUCCEEDED(hr) ? "registered" : "failed");
        line[sizeof line - 1] = 0;
        strncat(report, line, sizeof report - strlen(report) - 1);
    }
    refresh_filters(dlg);
    MessageBoxA(dlg, report, APPNAME, MB_OK | MB_ICONINFORMATION);
    refresh_filters(dlg);
}

/* ---- leave to Windows ---- */

#define DUSK_FORMATS "Software\\Dusk\\Formats"
#define LAV_FORMATS "Software\\LAV\\Splitter\\Formats"

static void load_formats(HWND dlg)
{
    CheckDlgButton(dlg, IDC_LEAVE_WAV, reg_get_dword(HKEY_CURRENT_USER, DUSK_FORMATS, "WAV", 1) ? BST_CHECKED : 0);
    CheckDlgButton(dlg, IDC_LEAVE_MP3, reg_get_dword(HKEY_CURRENT_USER, DUSK_FORMATS, "MP3", 1) ? BST_CHECKED : 0);
    CheckDlgButton(dlg, IDC_LEAVE_MPEG1, reg_get_dword(HKEY_CURRENT_USER, DUSK_FORMATS, "MPEG1", 1) ? BST_CHECKED : 0);
}

static BOOL save_formats(HWND dlg)
{
    DWORD wav = IsDlgButtonChecked(dlg, IDC_LEAVE_WAV) == BST_CHECKED;
    DWORD mp3 = IsDlgButtonChecked(dlg, IDC_LEAVE_MP3) == BST_CHECKED;
    DWORD mpeg1 = IsDlgButtonChecked(dlg, IDC_LEAVE_MPEG1) == BST_CHECKED;
    BOOL ok = reg_set_dword(HKEY_CURRENT_USER, DUSK_FORMATS, "WAV", wav) &&
              reg_set_dword(HKEY_CURRENT_USER, DUSK_FORMATS, "MP3", mp3) &&
              reg_set_dword(HKEY_CURRENT_USER, DUSK_FORMATS, "MPEG1", mpeg1) &&
              /* Dusk Splitter's own per-format switches: 1 = Dusk opens it */
              reg_set_dword(HKEY_CURRENT_USER, LAV_FORMATS, "wav", !wav) &&
              reg_set_dword(HKEY_CURRENT_USER, LAV_FORMATS, "mp3", !mp3);
    return ok;
}

/* ---- file associations ---- */

/* Dusk Player next to Dusk Tweak if it is there, else Media Player 6.4,
   which every 9x system with DirectX has. *dusk tells which one. */
static BOOL player_path(char *out, DWORD size, BOOL *dusk)
{
    char *s;
    GetModuleFileNameA(NULL, out, size);
    if ((s = strrchr(out, '\\')) != NULL) {
        s[1] = 0;
        strncat(out, "DPLAYER.EXE", size - strlen(out) - 1);
        if (file_exists(out)) {
            *dusk = TRUE;
            return TRUE;
        }
    }
    *dusk = FALSE;
    if (reg_get_str(HKEY_LOCAL_MACHINE, "Software\\Microsoft\\Windows\\CurrentVersion\\App Paths\\mplayer2.exe",
                    NULL, out, size) && file_exists(out))
        return TRUE;
    if (GetEnvironmentVariableA("ProgramFiles", out, size) == 0) {
        GetWindowsDirectoryA(out, size);
        if ((s = strchr(out, '\\')) != NULL)
            s[1] = 0;
        strncat(out, "Program Files", size - strlen(out) - 1);
    }
    strncat(out, "\\Windows Media Player\\mplayer2.exe", size - strlen(out) - 1);
    return file_exists(out);
}

static int count_associated(void)
{
    unsigned i;
    int n = 0;
    for (i = 0; i < NEXTS; i++) {
        char cls[128];
        if (reg_get_str(HKEY_CLASSES_ROOT, exts[i], NULL, cls, sizeof cls) && !lstrcmpiA(cls, PROGID))
            n++;
    }
    return n;
}

static void refresh_assoc(HWND dlg)
{
    char line[96];
    _snprintf(line, sizeof line, "%d of %u file types are associated with Dusk.", count_associated(),
              (unsigned)NEXTS);
    line[sizeof line - 1] = 0;
    SetDlgItemTextA(dlg, IDC_ST_ASSOC, line);
}

static void associate(HWND dlg)
{
    char player[MAX_PATH], cmd[MAX_PATH + 32], icon[MAX_PATH + 8];
    unsigned i;
    BOOL dusk = FALSE;
    if (!player_path(player, sizeof player, &dusk)) {
        MessageBoxA(dlg, "Neither Dusk Player nor Media Player (mplayer2.exe) was found.", APPNAME,
                    MB_OK | MB_ICONSTOP);
        return;
    }
    if (dusk)
        _snprintf(cmd, sizeof cmd, "\"%s\" \"%%1\"", player);
    else
        _snprintf(cmd, sizeof cmd, "\"%s\" /Play \"%%1\"", player);
    cmd[sizeof cmd - 1] = 0;
    _snprintf(icon, sizeof icon, "%s,0", player);
    icon[sizeof icon - 1] = 0;
    reg_set_str(HKEY_CLASSES_ROOT, PROGID, NULL, "Dusk Codec Pack media file");
    reg_set_str(HKEY_CLASSES_ROOT, PROGID "\\DefaultIcon", NULL, icon);
    reg_set_str(HKEY_CLASSES_ROOT, PROGID "\\shell\\open\\command", NULL, cmd);
    for (i = 0; i < NEXTS; i++) {
        char prev[128], key[64];
        /* remember what the extension pointed to, to restore it later */
        if (reg_get_str(HKEY_CLASSES_ROOT, exts[i], NULL, prev, sizeof prev) && prev[0] &&
            lstrcmpiA(prev, PROGID) != 0) {
            _snprintf(key, sizeof key, "Software\\Dusk\\Associations");
            reg_set_str(HKEY_LOCAL_MACHINE, key, exts[i], prev);
        }
        reg_set_str(HKEY_CLASSES_ROOT, exts[i], NULL, PROGID);
    }
    /* tell Explorer */
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, NULL, NULL);
    refresh_assoc(dlg);
}

static void unassociate(HWND dlg)
{
    unsigned i;
    for (i = 0; i < NEXTS; i++) {
        char cls[128], prev[128];
        if (!reg_get_str(HKEY_CLASSES_ROOT, exts[i], NULL, cls, sizeof cls) || lstrcmpiA(cls, PROGID) != 0)
            continue; /* not ours: leave it */
        if (reg_get_str(HKEY_LOCAL_MACHINE, "Software\\Dusk\\Associations", exts[i], prev, sizeof prev) && prev[0])
            reg_set_str(HKEY_CLASSES_ROOT, exts[i], NULL, prev);
        else
            reg_delete_tree(HKEY_CLASSES_ROOT, exts[i]);
    }
    reg_delete_tree(HKEY_CLASSES_ROOT, PROGID);
    reg_delete_tree(HKEY_LOCAL_MACHINE, "Software\\Dusk\\Associations");
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, NULL, NULL);
    if (dlg)
        refresh_assoc(dlg);
}

/* ---- maintenance ---- */

static void reset_settings(HWND dlg)
{
    if (MessageBoxA(dlg,
                    "Reset every Dusk setting (splitter, video, audio and the \"leave to Windows\" switches) to the "
                    "defaults?",
                    APPNAME, MB_YESNO | MB_ICONQUESTION) != IDYES)
        return;
    reg_delete_tree(HKEY_CURRENT_USER, "Software\\LAV\\Splitter");
    reg_delete_tree(HKEY_CURRENT_USER, "Software\\LAV\\Video");
    reg_delete_tree(HKEY_CURRENT_USER, "Software\\LAV\\Audio");
    reg_delete_tree(HKEY_CURRENT_USER, "Software\\Dusk\\Formats");
    reg_delete_if_empty(HKEY_CURRENT_USER, "Software\\LAV");
    reg_delete_if_empty(HKEY_CURRENT_USER, "Software\\Dusk");
    load_formats(dlg);
    MessageBoxA(dlg, "Settings reset. Players that are open keep the old settings until they are closed.", APPNAME,
                MB_OK | MB_ICONINFORMATION);
}

/* DirectShow filters ("Legacy" category) whose InprocServer32 file is gone. */
#define DS_INSTANCE "CLSID\\{083863F1-70DE-11D0-BD40-00A0C911CE86}\\Instance"

typedef struct {
    char clsid[64];
    char name[128];
    char file[MAX_PATH];
} BROKEN;

static int find_broken(BROKEN *out, int max)
{
    HKEY k;
    DWORD i;
    int n = 0;
    char sub[64];
    if (RegOpenKeyExA(HKEY_CLASSES_ROOT, DS_INSTANCE, 0, KEY_READ, &k) != ERROR_SUCCESS)
        return 0;
    for (i = 0; n < max && RegEnumKeyA(k, i, sub, sizeof sub) == ERROR_SUCCESS; i++) {
        char key[256], file[MAX_PATH], name[128], expanded[MAX_PATH];
        _snprintf(key, sizeof key, "CLSID\\%s\\InprocServer32", sub);
        key[sizeof key - 1] = 0;
        if (!reg_get_str(HKEY_CLASSES_ROOT, key, NULL, file, sizeof file) || !file[0])
            continue; /* no server registered here: not ours to judge */
        ExpandEnvironmentStringsA(file, expanded, sizeof expanded);
        if (file_exists(expanded))
            continue;
        if (!strchr(expanded, '\\')) {
            /* bare file name: let the loader search the usual places */
            char found[MAX_PATH], *fp;
            if (SearchPathA(NULL, expanded, NULL, sizeof found, found, &fp))
                continue;
        }
        _snprintf(key, sizeof key, "%s\\%s", DS_INSTANCE, sub);
        key[sizeof key - 1] = 0;
        if (!reg_get_str(HKEY_CLASSES_ROOT, key, "FriendlyName", name, sizeof name))
            lstrcpynA(name, sub, sizeof name);
        lstrcpynA(out[n].clsid, sub, sizeof out[n].clsid);
        lstrcpynA(out[n].name, name, sizeof out[n].name);
        lstrcpynA(out[n].file, expanded, sizeof out[n].file);
        n++;
    }
    RegCloseKey(k);
    return n;
}

static void broken_filters(HWND dlg)
{
    BROKEN b[32];
    BOOL ours;
    char msg[4096];
    int n = find_broken(b, 32), i;
    if (n == 0) {
        MessageBoxA(dlg, "No broken DirectShow filters found.", APPNAME, MB_OK | MB_ICONINFORMATION);
        return;
    }
    _snprintf(msg, sizeof msg, "These DirectShow filters are registered, but their files are missing:\n\n");
    for (i = 0; i < n; i++) {
        char line[MAX_PATH + 160];
        _snprintf(line, sizeof line, "%s\n    %s\n", b[i].name, b[i].file);
        line[sizeof line - 1] = 0;
        strncat(msg, line, sizeof msg - strlen(msg) - 1);
    }
    strncat(msg, "\nRemove their registrations? (Only the DirectShow filter entries are removed.)",
            sizeof msg - strlen(msg) - 1);
    msg[sizeof msg - 1] = 0;
    if (MessageBoxA(dlg, msg, APPNAME, MB_YESNO | MB_ICONQUESTION) != IDYES)
        return;
    ours = FALSE;
    for (i = 0; i < n; i++) {
        char key[256];
        unsigned f;
        _snprintf(key, sizeof key, "%s\\%s", DS_INSTANCE, b[i].clsid);
        key[sizeof key - 1] = 0;
        reg_delete_tree(HKEY_CLASSES_ROOT, key);
        for (f = 0; f < NFILTERS; f++)
            if (!lstrcmpiA(b[i].clsid, filters[f].clsid))
                ours = TRUE;
    }
    refresh_filters(dlg);
    if (ours) {
        /* a Dusk filter's entry pointed at a missing file: put the real one back */
        MessageBoxA(dlg, "Removed. One of them was a Dusk filter, so Dusk's filters will now be registered again.",
                    APPNAME, MB_OK | MB_ICONINFORMATION);
        reregister(dlg);
    } else {
        MessageBoxA(dlg, "Removed.", APPNAME, MB_OK | MB_ICONINFORMATION);
    }
}

/* ---- dialog ---- */

static INT_PTR CALLBACK dlgproc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    unsigned i;
    (void)lp;
    switch (msg) {
    case WM_INITDIALOG:
        SendMessageA(dlg, WM_SETICON, ICON_BIG, (LPARAM)LoadIconA(hInst, MAKEINTRESOURCEA(IDI_APP)));
        refresh_filters(dlg);
        load_formats(dlg);
        refresh_assoc(dlg);
        return TRUE;
    case WM_ACTIVATE:
        if (LOWORD(wp) != WA_INACTIVE) {
            refresh_filters(dlg);
            refresh_assoc(dlg);
        }
        return FALSE;
    case WM_COMMAND:
        for (i = 0; i < NFILTERS; i++)
            if (LOWORD(wp) == filters[i].idSettings) {
                open_settings(dlg, &filters[i]);
                return TRUE;
            }
        switch (LOWORD(wp)) {
        case IDC_REREGISTER:
            reregister(dlg);
            return TRUE;
        case IDC_ASSOC:
            associate(dlg);
            return TRUE;
        case IDC_UNASSOC:
            unassociate(dlg);
            return TRUE;
        case IDC_RESET:
            reset_settings(dlg);
            return TRUE;
        case IDC_BROKEN:
            broken_filters(dlg);
            return TRUE;
        case IDC_ABOUT:
            MessageBoxA(dlg,
                        "Dusk Tweak " DUSK_VER_STR "\n"
                        "Part of Dusk Codec Pack. (C) 2026 Milo Software.\n"
                        "GNU General Public License, version 3 or later.\n\n"
                        "Dusk Splitter, Dusk Video and Dusk Audio are built from LAV Filters\n"
                        "0.83 by Hendrik Leppkes (GPL v2 or later) and FFmpeg 9.1 (built as\n"
                        "GPL v3), with dav1d (BSD 2-clause), libbluray (LGPL 2.1 or later)\n"
                        "and zlib. On Windows 98 and Me they run on w9xcompat, from Milo\n"
                        "Software's Darkside, and Microsoft's Layer for Unicode (unicows.dll).",
                        "About Dusk Tweak", MB_OK | MB_ICONINFORMATION);
            return TRUE;
        case IDOK:
            if (!save_formats(dlg)) {
                MessageBoxA(dlg, "Could not save the settings.", APPNAME, MB_OK | MB_ICONSTOP);
                return TRUE;
            }
            EndDialog(dlg, IDOK);
            return TRUE;
        case IDC_APPLY:
            if (!save_formats(dlg))
                MessageBoxA(dlg, "Could not save the settings.", APPNAME, MB_OK | MB_ICONSTOP);
            return TRUE;
        case IDCANCEL:
            EndDialog(dlg, IDCANCEL);
            return TRUE;
        }
        break;
    }
    return FALSE;
}

int WINAPI WinMain(HINSTANCE hi, HINSTANCE prev, LPSTR cmd, int show)
{
    (void)prev;
    (void)show;
    hInst = hi;
    InitCommonControls();
    /* "dusktwk /reregister": for the installer and for scripts */
    if (cmd && !lstrcmpiA(cmd, "/reregister")) {
        reregister(NULL);
        return 0;
    }
    /* "dusktwk /unassociate": used by the uninstaller */
    if (cmd && !lstrcmpiA(cmd, "/unassociate")) {
        unassociate(NULL);
        return 0;
    }
    DialogBoxParamA(hi, MAKEINTRESOURCEA(IDD_MAIN), NULL, dlgproc, 0);
    return 0;
}
