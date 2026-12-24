/* MEMPRESS: is "missing" free memory reclaimable cache or really gone?
   Prints GlobalMemoryStatus, then commits and touches MB megabytes, frees
   them, and prints the status again. If physical memory that looked lost
   comes back afterwards, it was disk cache (VCACHE) giving way.
   Usage: MEMPRESS [MB]   (default: free physical memory + 32 MB) */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

static void show(const char *what)
{
    MEMORYSTATUS ms;
    ms.dwLength = sizeof ms;
    GlobalMemoryStatus(&ms);
    printf("%-7s load=%lu%% physfree=%luK pagefree=%luK\n", what, ms.dwMemoryLoad,
           (unsigned long)(ms.dwAvailPhys / 1024), (unsigned long)(ms.dwAvailPageFile / 1024));
}

int main(int argc, char **argv)
{
    MEMORYSTATUS ms;
    SIZE_T mb, i;
    unsigned char *p;
    ms.dwLength = sizeof ms;
    GlobalMemoryStatus(&ms);
    mb = argc > 1 ? (SIZE_T)atoi(argv[1]) : ms.dwAvailPhys / (1024 * 1024) + 32;
    show("before");
    p = VirtualAlloc(NULL, mb << 20, MEM_COMMIT, PAGE_READWRITE);
    if (!p) {
        printf("VirtualAlloc(%lu MB) failed, err %lu\n", (unsigned long)mb, GetLastError());
        return 1;
    }
    for (i = 0; i < (mb << 20); i += 4096)
        p[i] = (unsigned char)i;
    show("touched");
    VirtualFree(p, 0, MEM_RELEASE);
    Sleep(2000);
    show("after");
    printf("pressure %lu MB\n", (unsigned long)mb);
    return 0;
}
