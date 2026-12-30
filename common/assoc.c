/* Dusk Codec Pack file types. See assoc.h. */
#include <windows.h>
#include <commctrl.h>
#include <shlobj.h>
#include <stdio.h>
#include <string.h>
#include "assoc.h"

const AssocType assoc_types[] = {
    {".mkv", "Matroska video", "Matroska video file", 0},
    {".mka", "Matroska audio", "Matroska audio file", 1},
    {".webm", "WebM video", "WebM video file", 0},
    {".mp4", "MPEG-4 video", "MPEG-4 video file", 0},
    {".m4a", "MPEG-4 audio", "MPEG-4 audio file", 1},
    {".m4v", "MPEG-4 video", "MPEG-4 video file", 0},
    {".mov", "QuickTime movie", "QuickTime movie", 0},
    {".flv", "Flash video", "Flash video file", 0},
    {".ogg", "Ogg audio", "Ogg audio file", 1},
    {".ogv", "Ogg video", "Ogg video file", 0},
    {".opus", "Opus audio", "Opus audio file", 1},
    {".flac", "FLAC audio", "FLAC audio file", 1},
    {".ts", "MPEG transport stream", "MPEG transport stream", 0},
    {".m2ts", "Blu-ray stream", "Blu-ray video file", 0},
    {".vob", "DVD video", "DVD video file", 0},
    {".3gp", "3GP video", "3GP video file", 0}};
const unsigned assoc_ntypes = sizeof assoc_types / sizeof assoc_types[0];

#define BACKUP "Software\\Dusk\\Associations"
/* 0.1.33's one ProgID per player, still recognised and cleaned up */
static const char *progids[ASSOC_NPLAYERS] = {NULL, "DuskCodecPack.Media", "DuskCodecPack.WMP", "DuskCodecPack.MP64"};
static const char *keys[ASSOC_NPLAYERS] = {NULL, "dusk", "wmp", "mp64"};
static const char *names[ASSOC_NPLAYERS] = {NULL, "Dusk Player", "Windows Media Player", "Media Player 6.4"};

/* ---- registry ---- */

static BOOL get_str(HKEY root, const char *path, const char *value, char *out, DWORD size)
{
    HKEY k;
    DWORD type = 0, n = size;
    LONG r;
    out[0] = 0;
    if (RegOpenKeyExA(root, path, 0, KEY_READ, &k) != ERROR_SUCCESS)
        return FALSE;
    r = RegQueryValueExA(k, value, NULL, &type, (BYTE *)out, &n);
    RegCloseKey(k);
    if (r != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ)) {
        out[0] = 0;
        return FALSE;
    }
    out[size - 1] = 0;
    return TRUE;
}

static void set_str(HKEY root, const char *path, const char *value, const char *s)
{
    HKEY k;
    if (RegCreateKeyExA(root, path, 0, NULL, 0, KEY_WRITE, NULL, &k, NULL) == ERROR_SUCCESS) {
        RegSetValueExA(k, value, 0, REG_SZ, (const BYTE *)s, (DWORD)strlen(s) + 1);
        RegCloseKey(k);
    }
}

static void delete_tree(HKEY root, const char *path)
{
    HKEY k;
    char sub[256];
    if (RegOpenKeyExA(root, path, 0, KEY_READ | KEY_WRITE, &k) == ERROR_SUCCESS) {
        while (RegEnumKeyA(k, 0, sub, sizeof sub) == ERROR_SUCCESS) {
            char child[512];
            _snprintf(child, sizeof child, "%s\\%s", path, sub);
            child[sizeof child - 1] = 0;
            delete_tree(root, child);
        }
        RegCloseKey(k);
    }
    RegDeleteKeyA(root, path);
}

static BOOL exists(const char *path)
{
    DWORD a = GetFileAttributesA(path);
    return a != 0xFFFFFFFF && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

/* ---- players ---- */

const char *assoc_player_name(int player)
{
    return player > 0 && player < ASSOC_NPLAYERS ? names[player] : "";
}

/* "Program Files\Windows Media Player\<exe>", or the App Paths entry */
static BOOL media_player(const char *exe, char *out, DWORD size)
{
    char key[128];
    char *s;
    _snprintf(key, sizeof key, "Software\\Microsoft\\Windows\\CurrentVersion\\App Paths\\%s", exe);
    key[sizeof key - 1] = 0;
    if (get_str(HKEY_LOCAL_MACHINE, key, NULL, out, size)) {
        /* some App Paths values are quoted */
        if (out[0] == '"') {
            memmove(out, out + 1, strlen(out));
            if ((s = strchr(out, '"')) != NULL)
                *s = 0;
        }
        if (exists(out))
            return TRUE;
    }
    if (!get_str(HKEY_LOCAL_MACHINE, "Software\\Microsoft\\Windows\\CurrentVersion", "ProgramFilesDir", out, size)) {
        GetWindowsDirectoryA(out, size);
        if ((s = strchr(out, '\\')) != NULL)
            s[1] = 0;
        strncat(out, "Program Files", size - strlen(out) - 1);
    }
    strncat(out, "\\Windows Media Player\\", size - strlen(out) - 1);
    strncat(out, exe, size - strlen(out) - 1);
    return exists(out);
}

BOOL assoc_player_path(int player, char *out, DWORD size)
{
    char *s;
    out[0] = 0;
    switch (player) {
    case ASSOC_DUSK:
        /* next to this program (Dusk Tweak and Dusk Player share a folder) */
        GetModuleFileNameA(NULL, out, size);
        if ((s = strrchr(out, '\\')) == NULL)
            return FALSE;
        s[1] = 0;
        strncat(out, "DPLAYER.EXE", size - strlen(out) - 1);
        return exists(out);
    case ASSOC_WMP:
        return media_player("wmplayer.exe", out, size);
    case ASSOC_MP64:
        return media_player("mplayer2.exe", out, size);
    }
    return FALSE;
}

/* DuskCodecPack.<ext> for type i */
static void type_progid(unsigned i, char *out, size_t size)
{
    _snprintf(out, size, "DuskCodecPack.%s", assoc_types[i].ext + 1);
    out[size - 1] = 0;
}

static int player_of(const char *cls)
{
    char v[16];
    int p;
    if (_strnicmp(cls, "DuskCodecPack.", 14) != 0)
        return ASSOC_OTHER;
    for (p = 1; p < ASSOC_NPLAYERS; p++)
        if (!lstrcmpiA(cls, progids[p]))
            return p;
    if (get_str(HKEY_CLASSES_ROOT, cls, "DuskPlayer", v, sizeof v))
        for (p = 1; p < ASSOC_NPLAYERS; p++)
            if (!lstrcmpiA(v, keys[p]))
                return p;
    return ASSOC_OTHER;
}

int assoc_get(unsigned i, char *name, DWORD size)
{
    char cls[128], desc[128];
    int p;
    if (i >= assoc_ntypes)
        return ASSOC_OTHER;
    get_str(HKEY_CLASSES_ROOT, assoc_types[i].ext, NULL, cls, sizeof cls);
    p = player_of(cls);
    if (name && size) {
        if (p)
            lstrcpynA(name, names[p], size);
        else if (!cls[0])
            lstrcpynA(name, "(nothing)", size);
        else if (get_str(HKEY_CLASSES_ROOT, cls, NULL, desc, sizeof desc) && desc[0])
            _snprintf(name, size, "Other: %s", desc), name[size - 1] = 0;
        else
            _snprintf(name, size, "Other: %s", cls), name[size - 1] = 0;
    }
    return p;
}

/* copy a key and everything under it (values of any type) */
static void copy_tree(HKEY root, const char *from, const char *to)
{
    HKEY src, dst;
    DWORD i, n, dn, type;
    char name[256], sub[256];
    BYTE data[1024];
    if (RegOpenKeyExA(root, from, 0, KEY_READ, &src) != ERROR_SUCCESS)
        return;
    if (RegCreateKeyExA(root, to, 0, NULL, 0, KEY_WRITE, NULL, &dst, NULL) == ERROR_SUCCESS) {
        for (i = 0;; i++) {
            n = sizeof name;
            dn = sizeof data;
            if (RegEnumValueA(src, i, name, &n, NULL, &type, data, &dn) != ERROR_SUCCESS)
                break;
            RegSetValueExA(dst, n ? name : NULL, 0, type, data, dn);
        }
        RegCloseKey(dst);
    }
    for (i = 0; RegEnumKeyA(src, i, sub, sizeof sub) == ERROR_SUCCESS; i++) {
        char f[512], t[512];
        _snprintf(f, sizeof f, "%s\\%s", from, sub);
        f[sizeof f - 1] = 0;
        _snprintf(t, sizeof t, "%s\\%s", to, sub);
        t[sizeof t - 1] = 0;
        copy_tree(root, f, t);
    }
    RegCloseKey(src);
}

/* the ProgID the player gave one of its own media types (WMVFile, mp3file...),
   whose icon and verbs a Dusk type copies: the audio list first for sound */
static BOOL native_class(int player, int audio, char *cls, DWORD size)
{
    static const char *video[] = {".wmv", ".asf", ".mpg", ".mpeg", ".avi", NULL};
    static const char *sound[] = {".wma", ".mp3", ".wav", ".mid", NULL};
    const char **lists[2];
    int l, k;
    lists[0] = audio ? sound : video;
    lists[1] = audio ? video : sound;
    for (l = 0; l < 2; l++)
        for (k = 0; lists[l][k]; k++) {
            char verb[64], key[256], cmd[MAX_PATH + 64];
            if (!get_str(HKEY_CLASSES_ROOT, lists[l][k], NULL, cls, size) || !cls[0] || player_of(cls))
                continue;
            /* the default verb, else open */
            _snprintf(key, sizeof key, "%s\\shell", cls);
            key[sizeof key - 1] = 0;
            if (!get_str(HKEY_CLASSES_ROOT, key, NULL, verb, sizeof verb) || !verb[0])
                lstrcpynA(verb, "open", sizeof verb);
            _snprintf(key, sizeof key, "%s\\shell\\%s\\command", cls, verb);
            key[sizeof key - 1] = 0;
            if (get_str(HKEY_CLASSES_ROOT, key, NULL, cmd, sizeof cmd)) {
                CharLowerA(cmd);
                if (strstr(cmd, player == ASSOC_WMP ? "wmplayer.exe" : "mplayer2.exe"))
                    return TRUE;
            }
        }
    cls[0] = 0;
    return FALSE;
}

/* type i's own ProgID, for a player: its name, the player's icon and verbs */
static BOOL write_type(unsigned i, int player)
{
    char exe[MAX_PATH], cmd[MAX_PATH + 32], icon[MAX_PATH + 8], key[128], id[64], cls[128], from[256];
    static const BYTE editflags[4] = {0x00, 0x00, 0x01, 0x00}; /* "safe to open", as WMP's own */
    HKEY k;
    if (!assoc_player_path(player, exe, sizeof exe))
        return FALSE;
    type_progid(i, id, sizeof id);
    delete_tree(HKEY_CLASSES_ROOT, id); /* the last player's verbs go */
    set_str(HKEY_CLASSES_ROOT, id, NULL, assoc_types[i].name);
    set_str(HKEY_CLASSES_ROOT, id, "DuskPlayer", keys[player]);
    if (RegOpenKeyExA(HKEY_CLASSES_ROOT, id, 0, KEY_WRITE, &k) == ERROR_SUCCESS) {
        RegSetValueExA(k, "EditFlags", 0, REG_BINARY, editflags, sizeof editflags);
        RegCloseKey(k);
    }
    if (player != ASSOC_DUSK && native_class(player, assoc_types[i].audio, cls, sizeof cls)) {
        /* the player's own: same icon, same Play/Open (with its switches) */
        _snprintf(from, sizeof from, "%s\\shell", cls);
        from[sizeof from - 1] = 0;
        _snprintf(key, sizeof key, "%s\\shell", id);
        key[sizeof key - 1] = 0;
        copy_tree(HKEY_CLASSES_ROOT, from, key);
        _snprintf(from, sizeof from, "%s\\DefaultIcon", cls);
        from[sizeof from - 1] = 0;
        if (get_str(HKEY_CLASSES_ROOT, from, NULL, icon, sizeof icon) && icon[0]) {
            _snprintf(key, sizeof key, "%s\\DefaultIcon", id);
            key[sizeof key - 1] = 0;
            set_str(HKEY_CLASSES_ROOT, key, NULL, icon);
            return TRUE;
        }
    } else {
        /* Dusk Player, or a player with none of its own types: Play and Open */
        if (player == ASSOC_MP64)
            _snprintf(cmd, sizeof cmd, "\"%s\" /Play \"%%L\"", exe);
        else
            _snprintf(cmd, sizeof cmd, "\"%s\" \"%%L\"", exe);
        cmd[sizeof cmd - 1] = 0;
        _snprintf(key, sizeof key, "%s\\shell", id);
        set_str(HKEY_CLASSES_ROOT, key, NULL, "play");
        _snprintf(key, sizeof key, "%s\\shell\\play", id);
        set_str(HKEY_CLASSES_ROOT, key, NULL, "&Play");
        _snprintf(key, sizeof key, "%s\\shell\\play\\command", id);
        set_str(HKEY_CLASSES_ROOT, key, NULL, cmd);
        _snprintf(key, sizeof key, "%s\\shell\\open", id);
        set_str(HKEY_CLASSES_ROOT, key, NULL, "&Open");
        _snprintf(key, sizeof key, "%s\\shell\\open\\command", id);
        set_str(HKEY_CLASSES_ROOT, key, NULL, cmd);
    }
    _snprintf(icon, sizeof icon, "%s,0", exe);
    icon[sizeof icon - 1] = 0;
    _snprintf(key, sizeof key, "%s\\DefaultIcon", id);
    set_str(HKEY_CLASSES_ROOT, key, NULL, icon);
    return TRUE;
}

BOOL assoc_set(unsigned i, int player)
{
    const char *ext;
    char cls[128], prev[128], id[64];
    int now;
    if (i >= assoc_ntypes || player == ASSOC_KEEP)
        return TRUE;
    ext = assoc_types[i].ext;
    type_progid(i, id, sizeof id);
    get_str(HKEY_CLASSES_ROOT, ext, NULL, cls, sizeof cls);
    now = player_of(cls);
    if (player == ASSOC_RESTORE) {
        if (!now)
            return TRUE; /* not Dusk's: nothing to put back */
        if (get_str(HKEY_LOCAL_MACHINE, BACKUP, ext, prev, sizeof prev) && prev[0])
            set_str(HKEY_CLASSES_ROOT, ext, NULL, prev);
        else {
            HKEY k;
            DWORD subkeys = 1, values = 1;
            if (RegOpenKeyExA(HKEY_CLASSES_ROOT, ext, 0, KEY_READ | KEY_WRITE, &k) == ERROR_SUCCESS) {
                RegDeleteValueA(k, NULL);
                RegQueryInfoKeyA(k, NULL, NULL, NULL, &subkeys, NULL, NULL, &values, NULL, NULL, NULL, NULL);
                RegCloseKey(k);
            }
            /* nothing had it before: the extension goes too, so Explorer
               shows "MKV File" and the extension again, as before Dusk */
            if (subkeys == 0 && values == 0)
                RegDeleteKeyA(HKEY_CLASSES_ROOT, ext);
        }
        delete_tree(HKEY_CLASSES_ROOT, id);
        return TRUE;
    }
    if (player <= 0 || player >= ASSOC_NPLAYERS)
        return FALSE;
    if (!write_type(i, player))
        return FALSE;
    /* what the type pointed at before Dusk, kept the first time only */
    if (!now && cls[0])
        set_str(HKEY_LOCAL_MACHINE, BACKUP, ext, cls);
    set_str(HKEY_CLASSES_ROOT, ext, NULL, id);
    return TRUE;
}

void assoc_done(void)
{
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, NULL, NULL);
}

void assoc_restore_all(void)
{
    unsigned i;
    int p;
    char id[64];
    for (i = 0; i < assoc_ntypes; i++) {
        assoc_set(i, ASSOC_RESTORE);
        type_progid(i, id, sizeof id);
        delete_tree(HKEY_CLASSES_ROOT, id);
    }
    for (p = 1; p < ASSOC_NPLAYERS; p++)
        delete_tree(HKEY_CLASSES_ROOT, progids[p]);
    delete_tree(HKEY_LOCAL_MACHINE, BACKUP);
    assoc_done();
}

int assoc_parse_choice(const char *s)
{
    if (!lstrcmpiA(s, "dusk"))
        return ASSOC_DUSK;
    if (!lstrcmpiA(s, "wmp"))
        return ASSOC_WMP;
    if (!lstrcmpiA(s, "mp64"))
        return ASSOC_MP64;
    if (!lstrcmpiA(s, "restore"))
        return ASSOC_RESTORE;
    if (!lstrcmpiA(s, "keep"))
        return ASSOC_KEEP;
    return -1;
}

int assoc_apply_args(const char *args)
{
    char word[64];
    int changed = 0;
    while (*args) {
        const char *e;
        char *eq;
        size_t n;
        unsigned i;
        int c;
        while (*args == ' ')
            args++;
        e = args;
        while (*e && *e != ' ')
            e++;
        n = (size_t)(e - args);
        if (n && n < sizeof word) {
            memcpy(word, args, n);
            word[n] = 0;
            if ((eq = strchr(word, '=')) != NULL) {
                *eq = 0;
                c = assoc_parse_choice(eq + 1);
                if (c >= 0 && c != ASSOC_KEEP)
                    for (i = 0; i < assoc_ntypes; i++)
                        if (!lstrcmpiA(word, "all") || !lstrcmpiA(word, assoc_types[i].ext)) {
                            assoc_set(i, c);
                            changed++;
                        }
            }
        }
        args = e;
    }
    if (changed)
        assoc_done();
    return changed;
}

/* ---- the File types panel ---- */

static int pending[64];        /* per type: ASSOC_KEEP or the choice made */
static int choice_of_item[8]; /* combo item -> choice */

static void lv_text(HWND lv, int row, int col, const char *text)
{
    LVITEMA it;
    memset(&it, 0, sizeof it);
    it.mask = LVIF_TEXT;
    it.iItem = row;
    it.iSubItem = col;
    it.pszText = (char *)text;
    SendMessageA(lv, col ? LVM_SETITEMTEXTA : LVM_INSERTITEMA, row, (LPARAM)&it);
}

static void column(HWND lv, int i, const char *text, int width)
{
    LVCOLUMNA c;
    memset(&c, 0, sizeof c);
    c.mask = LVCF_TEXT | LVCF_WIDTH;
    c.pszText = (char *)text;
    c.cx = width;
    SendMessageA(lv, LVM_INSERTCOLUMNA, i, (LPARAM)&c);
}

/* what the third column says for row i */
static void row_text(unsigned i, char *out, DWORD size)
{
    char now[128];
    assoc_get(i, now, sizeof now);
    if (pending[i] == ASSOC_KEEP)
        lstrcpynA(out, now, size);
    else if (pending[i] == ASSOC_RESTORE)
        lstrcpynA(out, "-> the program it had before", size);
    else
        _snprintf(out, size, "-> %s", names[pending[i]]), out[size - 1] = 0;
}

static void refresh_rows(HWND lv)
{
    unsigned i;
    char t[160];
    for (i = 0; i < assoc_ntypes; i++) {
        row_text(i, t, sizeof t);
        lv_text(lv, (int)i, 2, t);
    }
}

void assoc_ui_init(HWND dlg)
{
    HWND lv = GetDlgItem(dlg, IDC_FT_LIST), cb = GetDlgItem(dlg, IDC_FT_PLAYER);
    RECT r;
    unsigned i;
    int p, n = 0, w;
    char path[MAX_PATH], t[160];
    for (i = 0; i < assoc_ntypes; i++)
        pending[i] = ASSOC_KEEP;
    /* LVS_EX_FULLROWSELECT (0x20) */
    SendMessageA(lv, LVM_FIRST + 54, 0x20, 0x20);
    GetClientRect(lv, &r);
    w = r.right - GetSystemMetrics(SM_CXVSCROLL);
    column(lv, 0, "Type", w * 15 / 100);
    column(lv, 1, "Description", w * 38 / 100);
    column(lv, 2, "Opens with", w - w * 15 / 100 - w * 38 / 100);
    for (i = 0; i < assoc_ntypes; i++) {
        lv_text(lv, (int)i, 0, assoc_types[i].ext);
        lv_text(lv, (int)i, 1, assoc_types[i].desc);
        row_text(i, t, sizeof t);
        lv_text(lv, (int)i, 2, t);
    }
    /* only the players this computer has */
    for (p = 1; p < ASSOC_NPLAYERS; p++)
        if (assoc_player_path(p, path, sizeof path)) {
            SendMessageA(cb, CB_ADDSTRING, 0, (LPARAM)names[p]);
            choice_of_item[n++] = p;
        }
    SendMessageA(cb, CB_ADDSTRING, 0, (LPARAM) "The program it had before Dusk");
    choice_of_item[n++] = ASSOC_RESTORE;
    SendMessageA(cb, CB_SETCURSEL, 0, 0);
}

BOOL assoc_ui_command(HWND dlg, WORD id)
{
    HWND lv = GetDlgItem(dlg, IDC_FT_LIST);
    unsigned i;
    if (id == IDC_FT_ALL) {
        LVITEMA it;
        memset(&it, 0, sizeof it);
        it.stateMask = LVIS_SELECTED;
        it.state = LVIS_SELECTED;
        SendMessageA(lv, LVM_SETITEMSTATE, (WPARAM)-1, (LPARAM)&it);
        SetFocus(lv);
        return TRUE;
    }
    if (id == IDC_FT_SET) {
        int item = (int)SendDlgItemMessageA(dlg, IDC_FT_PLAYER, CB_GETCURSEL, 0, 0);
        int choice, any = 0;
        if (item < 0)
            return TRUE;
        choice = choice_of_item[item];
        for (i = 0; i < assoc_ntypes; i++)
            if (SendMessageA(lv, LVM_GETITEMSTATE, i, LVIS_SELECTED) & LVIS_SELECTED) {
                char now[128];
                int cur = assoc_get(i, now, sizeof now);
                /* choosing what it already has clears the change */
                pending[i] = (choice == cur || (choice == ASSOC_RESTORE && !cur)) ? ASSOC_KEEP : choice;
                any = 1;
            }
        if (!any)
            MessageBoxA(dlg, "Select the file types first (Select All, or click them with Ctrl or Shift).",
                        "File types", MB_OK | MB_ICONINFORMATION);
        refresh_rows(lv);
        return TRUE;
    }
    return FALSE;
}

BOOL assoc_ui_pending(void)
{
    unsigned i;
    for (i = 0; i < assoc_ntypes; i++)
        if (pending[i] != ASSOC_KEEP)
            return TRUE;
    return FALSE;
}

BOOL assoc_ui_apply(HWND dlg)
{
    unsigned i;
    BOOL changed = FALSE, failed = FALSE;
    for (i = 0; i < assoc_ntypes; i++)
        if (pending[i] != ASSOC_KEEP) {
            if (!assoc_set(i, pending[i]))
                failed = TRUE;
            pending[i] = ASSOC_KEEP;
            changed = TRUE;
        }
    if (changed)
        assoc_done();
    if (failed)
        MessageBoxA(dlg, "Some file types were not changed: the player was not found.", "File types",
                    MB_OK | MB_ICONEXCLAMATION);
    if (GetDlgItem(dlg, IDC_FT_LIST))
        refresh_rows(GetDlgItem(dlg, IDC_FT_LIST));
    return changed;
}
