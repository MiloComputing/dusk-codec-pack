/* MultiByteToWideChar / WideCharToMultiByte for Windows 98/Me.

   9x converts CP_UTF8 and CP_UTF7 only with dwFlags = 0 (and, for
   WideCharToMultiByte, no default-character arguments); anything else fails
   with ERROR_INVALID_FLAGS. FFmpeg opens every file through
   MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, ...), and LAV uses the
   same flag to tell UTF-8 from ANSI strings, so emulate the flags: validate
   the input ourselves, then convert with flags 0. Other code pages pass
   straight through. */
#include "w9xutil.h"

typedef int (WINAPI *MB2WC)(UINT, DWORD, LPCSTR, int, LPWSTR, int);
typedef int (WINAPI *WC2MB)(UINT, DWORD, LPCWSTR, int, LPSTR, int, LPCSTR, LPBOOL);

static MB2WC real_mb2wc(void)
{
    static MB2WC p;
    if (!p) p = (MB2WC)w9xu_real("kernel32.dll", "MultiByteToWideChar");
    return p;
}

static WC2MB real_wc2mb(void)
{
    static WC2MB p;
    if (!p) p = (WC2MB)w9xu_real("kernel32.dll", "WideCharToMultiByte");
    return p;
}

/* Strict UTF-8 check: no overlong forms, surrogates or values past U+10FFFF. */
static BOOL utf8_valid(const unsigned char *s, int n)
{
    int i = 0;
    while (n < 0 ? s[i] != 0 : i < n) {
        unsigned c = s[i], cp, need, k;
        if (c < 0x80) { i++; continue; }
        if (c >= 0xC2 && c <= 0xDF) { need = 1; cp = c & 0x1F; }
        else if (c >= 0xE0 && c <= 0xEF) { need = 2; cp = c & 0x0F; }
        else if (c >= 0xF0 && c <= 0xF4) { need = 3; cp = c & 0x07; }
        else return FALSE;
        for (k = 1; k <= need; k++) {
            unsigned d;
            if (n >= 0 && i + (int)k >= n) return FALSE;
            d = s[i + k];
            if ((d & 0xC0) != 0x80) return FALSE;
            cp = (cp << 6) | (d & 0x3F);
        }
        if ((need == 2 && cp < 0x800) || (need == 3 && (cp < 0x10000 || cp > 0x10FFFF)) ||
            (cp >= 0xD800 && cp <= 0xDFFF))
            return FALSE;
        i += need + 1;
    }
    return TRUE;
}

static BOOL utf16_valid(const WCHAR *s, int n)
{
    int i;
    for (i = 0; n < 0 ? s[i] != 0 : i < n; i++) {
        WCHAR c = s[i];
        if (c >= 0xD800 && c <= 0xDBFF) {
            if ((n >= 0 && i + 1 >= n) || s[i + 1] < 0xDC00 || s[i + 1] > 0xDFFF)
                return FALSE;
            i++;
        } else if (c >= 0xDC00 && c <= 0xDFFF) {
            return FALSE;
        }
    }
    return TRUE;
}

int WINAPI w9x_MultiByteToWideChar(UINT cp, DWORD flags, LPCSTR src, int n, LPWSTR dst, int size)
{
    MB2WC real = real_mb2wc();
    if (!real) { SetLastError(ERROR_CALL_NOT_IMPLEMENTED); return 0; }
    if ((cp == CP_UTF8 || cp == CP_UTF7) && flags) {
        if (cp == CP_UTF8 && (flags & MB_ERR_INVALID_CHARS) && src &&
            !utf8_valid((const unsigned char *)src, n)) {
            SetLastError(ERROR_NO_UNICODE_TRANSLATION);
            return 0;
        }
        flags = 0;
    }
    return real(cp, flags, src, n, dst, size);
}

int WINAPI w9x_WideCharToMultiByte(UINT cp, DWORD flags, LPCWSTR src, int n, LPSTR dst, int size,
                                   LPCSTR defchar, LPBOOL useddef)
{
    WC2MB real = real_wc2mb();
    if (!real) { SetLastError(ERROR_CALL_NOT_IMPLEMENTED); return 0; }
    if (cp == CP_UTF8 || cp == CP_UTF7) {
        if (cp == CP_UTF8 && (flags & WC_ERR_INVALID_CHARS) && src && !utf16_valid(src, n)) {
            SetLastError(ERROR_NO_UNICODE_TRANSLATION);
            return 0;
        }
        if (useddef) *useddef = FALSE;
        return real(cp, 0, src, n, dst, size, NULL, NULL);
    }
    return real(cp, flags, src, n, dst, size, defchar, useddef);
}
