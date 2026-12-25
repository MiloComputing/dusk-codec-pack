/* WMPRUN: start a player and report what happens to it, for the WMP7
   start-up failures.

     WMPRUN <seconds> <program> [arguments...]

   1. Waits (up to 120 s) until no process with the program's file name is
      running, so a closing copy can't swallow the new launch.
   2. Starts the program and polls once a second for <seconds>:
        WINDOW  when a visible top-level window of the new process appears
        EXITED  when the process ends, with its exit code
        ALIVE   at the end if it is still running
   Output goes to stdout (redirect it to a file). ANSI Win32, runs on 95/98/Me. */
#include <windows.h>
#include <tlhelp32.h>
#include <stdio.h>
#include <string.h>

typedef HANDLE(WINAPI *SNAP)(DWORD, DWORD);
typedef BOOL(WINAPI *P32)(HANDLE, PROCESSENTRY32 *);

static const char *base_name(const char *p)
{
    const char *s = strrchr(p, '\\'), *t = strrchr(p, '/');
    if (t > s)
        s = t;
    return s ? s + 1 : p;
}

/* number of running processes whose exe file name matches name */
static int count_running(const char *name)
{
    HMODULE k = GetModuleHandleA("kernel32.dll");
    SNAP snap = (SNAP)GetProcAddress(k, "CreateToolhelp32Snapshot");
    P32 first = (P32)GetProcAddress(k, "Process32First"), next = (P32)GetProcAddress(k, "Process32Next");
    PROCESSENTRY32 pe;
    HANDLE h;
    int n = 0;
    if (!snap || !first || !next)
        return -1;
    h = snap(TH32CS_SNAPPROCESS, 0);
    if (h == INVALID_HANDLE_VALUE)
        return -1;
    pe.dwSize = sizeof pe;
    if (first(h, &pe))
        do {
            if (!lstrcmpiA(base_name(pe.szExeFile), name))
                n++;
            pe.dwSize = sizeof pe;
        } while (next(h, &pe));
    CloseHandle(h);
    return n;
}

static DWORD g_pid;
static HWND g_found;

static BOOL CALLBACK find_window(HWND w, LPARAM lp)
{
    DWORD pid = 0;
    (void)lp;
    GetWindowThreadProcessId(w, &pid);
    if (pid == g_pid && IsWindowVisible(w)) {
        g_found = w;
        return FALSE;
    }
    return TRUE;
}

int main(int argc, char **argv)
{
    char cmd[1024], title[128];
    const char *name;
    int seconds, i, waited = 0, n;
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    DWORD code, t0;
    BOOL shown = FALSE;

    if (argc < 3) {
        printf("usage: WMPRUN <seconds> <program> [arguments...]\n");
        return 2;
    }
    seconds = atoi(argv[1]);
    name = base_name(argv[2]);

    while ((n = count_running(name)) > 0 && waited < 120) {
        Sleep(1000);
        waited++;
    }
    printf("before start: waited %d s for %s to close (%s)\n", waited, name,
           n < 0 ? "process list unavailable" : n == 0 ? "none running" : "STILL RUNNING");

    _snprintf(cmd, sizeof cmd, "\"%s\"", argv[2]);
    for (i = 3; i < argc; i++) {
        strncat(cmd, strchr(argv[i], ' ') ? " \"" : " ", sizeof cmd - strlen(cmd) - 1);
        strncat(cmd, argv[i], sizeof cmd - strlen(cmd) - 1);
        if (strchr(argv[i], ' '))
            strncat(cmd, "\"", sizeof cmd - strlen(cmd) - 1);
    }
    cmd[sizeof cmd - 1] = 0;
    printf("start: %s\n", cmd);
    fflush(stdout);

    ZeroMemory(&si, sizeof si);
    si.cb = sizeof si;
    t0 = GetTickCount();
    if (!CreateProcessA(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
        printf("FAILED to start, error %lu\n", GetLastError());
        return 1;
    }
    g_pid = pi.dwProcessId;
    printf("pid %08lx\n", g_pid);

    for (i = 0; i < seconds; i++) {
        if (WaitForSingleObject(pi.hProcess, 1000) == WAIT_OBJECT_0) {
            GetExitCodeProcess(pi.hProcess, &code);
            printf("EXITED after %lu ms, exit code %lu (0x%08lx), window %s\n", GetTickCount() - t0, code, code,
                   shown ? "was shown" : "never shown");
            printf("other %s processes now: %d\n", name, count_running(name));
            return 0;
        }
        if (!shown) {
            g_found = NULL;
            EnumWindows(find_window, 0);
            if (g_found) {
                shown = TRUE;
                title[0] = 0;
                GetWindowTextA(g_found, title, sizeof title);
                printf("WINDOW after %lu ms: \"%s\"\n", GetTickCount() - t0, title);
                fflush(stdout);
            }
        }
    }
    printf("ALIVE after %d s, window %s\n", seconds, shown ? "shown" : "NEVER SHOWN");
    return 0;
}
