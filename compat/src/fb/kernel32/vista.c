/* Vista-era kernel32 functions ZenLib (Dusk Info) uses, for Windows 98/Me. */
#include "w9xutil.h"
#include <wchar.h>
#include <wctype.h>

/* Ordinal (code point) comparison; ignoreCase upper-cases each UTF-16 unit. */
int WINAPI w9x_CompareStringOrdinal(LPCWCH a, int na, LPCWCH b, int nb, BOOL ignoreCase)
{
    int i;
    if (!a || !b) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    if (na < 0) na = (int)wcslen(a);
    if (nb < 0) nb = (int)wcslen(b);
    for (i = 0; i < na && i < nb; i++) {
        WCHAR x = a[i], y = b[i];
        if (ignoreCase) {
            x = (WCHAR)towupper(x);
            y = (WCHAR)towupper(y);
        }
        if (x != y)
            return x < y ? CSTR_LESS_THAN : CSTR_GREATER_THAN;
    }
    return na == nb ? CSTR_EQUAL : (na < nb ? CSTR_LESS_THAN : CSTR_GREATER_THAN);
}

/* FindFirstFileExW: a failing stub on 9x. Name matching with the standard
   or basic info level is all callers use here: that is FindFirstFileW,
   which w9xcompat sends to unicows. */
HANDLE WINAPI w9x_FindFirstFileExW(LPCWSTR name, FINDEX_INFO_LEVELS level, LPVOID data, FINDEX_SEARCH_OPS op,
                                   LPVOID filter, DWORD flags)
{
    (void)flags;
    if ((level != FindExInfoStandard && level != 1 /* FindExInfoBasic */) || op != FindExSearchNameMatch || filter) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return INVALID_HANDLE_VALUE;
    }
    return FindFirstFileW(name, (LPWIN32_FIND_DATAW)data);
}
