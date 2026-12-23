/* Win7 processor-group and Unicode console APIs for Windows 98/Me. */
#include "w9xutil.h"

/* Only one processor group exists; report the process affinity mask. */
BOOL WINAPI w9x_GetThreadGroupAffinity(HANDLE thread, PGROUP_AFFINITY ga)
{
    DWORD_PTR proc = 1, sys = 1;
    (void)thread;
    if (!ga) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!GetProcessAffinityMask(GetCurrentProcess(), &proc, &sys) || !proc)
        proc = 1;
    ZeroMemory(ga, sizeof *ga);
    ga->Mask = proc;
    ga->Group = 0;
    return TRUE;
}

/* WriteConsoleW is a failing stub on 9x: convert to the OEM code page. */
BOOL WINAPI w9x_WriteConsoleW(HANDLE h, const VOID *buf, DWORD n, LPDWORD written, LPVOID res)
{
    char stackbuf[512], *a = stackbuf;
    int len;
    BOOL ok;
    DWORD w = 0;
    (void)res;
    if (written)
        *written = 0;
    if (!n)
        return TRUE;
    len = WideCharToMultiByte(CP_OEMCP, 0, buf, n, NULL, 0, NULL, NULL);
    if (len <= 0)
        return FALSE;
    if (len > (int)sizeof stackbuf && !(a = HeapAlloc(GetProcessHeap(), 0, len)))
        return FALSE;
    WideCharToMultiByte(CP_OEMCP, 0, buf, n, a, len, NULL, NULL);
    ok = WriteConsoleA(h, a, len, &w, NULL);
    if (a != stackbuf)
        HeapFree(GetProcessHeap(), 0, a);
    if (ok && written)
        *written = n;             /* callers count in characters */
    return ok;
}
