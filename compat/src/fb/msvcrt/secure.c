/* Secure-CRT (*_s) and 64-bit stat functions missing from the msvcrt.dll of
   Windows 98/Me (LAV Filters and FFmpeg use them). All cdecl. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <wchar.h>
#include <errno.h>
#include <sys/stat.h>
#include "w9xutil.h"

#ifndef _TRUNCATE
#define _TRUNCATE ((size_t)-1)
#endif

int w9x_strncpy_s(char *dst, size_t size, const char *src, size_t count)
{
    size_t n;
    if (!dst || !size) return EINVAL;
    if (!src) { dst[0] = 0; return EINVAL; }
    for (n = 0; n < count && src[n]; n++)
        ;
    if (n >= size) {
        if (count != _TRUNCATE) { dst[0] = 0; return ERANGE; }
        n = size - 1;
        memcpy(dst, src, n);
        dst[n] = 0;
        return STRUNCATE;
    }
    memcpy(dst, src, n);
    dst[n] = 0;
    return 0;
}

int w9x__strlwr_s(char *s, size_t size)
{
    if (!s || !size) return EINVAL;
    if (!memchr(s, 0, size)) { s[0] = 0; return EINVAL; }
    _strlwr(s);
    return 0;
}

int w9x__itoa_s(int value, char *buf, size_t size, int radix)
{
    char tmp[40];
    size_t n;
    if (!buf || !size || radix < 2 || radix > 36) return EINVAL;
    _itoa(value, tmp, radix);
    n = strlen(tmp);
    if (n >= size) { buf[0] = 0; return ERANGE; }
    memcpy(buf, tmp, n + 1);
    return 0;
}

char *w9x_strtok_s(char *s, const char *delim, char **ctx)
{
    char *end;
    if (!delim || !ctx) return NULL;
    if (!s) s = *ctx;
    if (!s) return NULL;
    s += strspn(s, delim);
    if (!*s) { *ctx = s; return NULL; }
    end = s + strcspn(s, delim);
    if (*end) *end++ = 0;
    *ctx = end;
    return s;
}

int w9x_wcscat_s(wchar_t *dst, size_t size, const wchar_t *src)
{
    size_t d, n;
    if (!dst || !size) return EINVAL;
    if (!src) { dst[0] = 0; return EINVAL; }
    for (d = 0; d < size && dst[d]; d++)
        ;
    if (d == size) { dst[0] = 0; return EINVAL; }
    n = wcslen(src);
    if (d + n >= size) { dst[0] = 0; return ERANGE; }
    memcpy(dst + d, src, (n + 1) * sizeof(wchar_t));
    return 0;
}

int w9x_vswprintf_s(wchar_t *buf, size_t size, const wchar_t *fmt, va_list ap)
{
    int n;
    if (!buf || !size || !fmt) return -1;
    n = _vsnwprintf(buf, size, fmt, ap);
    if (n < 0 || (size_t)n >= size) { buf[0] = 0; return -1; }
    return n;
}

/* sscanf_s/swscanf_s: same as sscanf, except that each non-suppressed %s, %c
   and %[ is followed by a buffer size argument. msvcrt 6 has no vsscanf, so
   collect the pointers (dropping the sizes) and call sscanf with them. */
#define SCAN_MAX 32

#define DEFINE_COLLECT(name, CH)                                                   \
static int name(const CH *f, va_list ap, void **out)                               \
{                                                                                  \
    int n = 0;                                                                     \
    while (*f) {                                                                   \
        int skip = 0;                                                              \
        if (*f++ != '%') continue;                                                 \
        if (*f == '%') { f++; continue; }                                          \
        if (*f == '*') { skip = 1; f++; }                                          \
        while (*f >= '0' && *f <= '9') f++;                                        \
        while (*f == 'h' || *f == 'l' || *f == 'L' || *f == 'I' || *f == 'w' ||    \
               *f == 'j' || *f == 'z' || *f == 't' || *f == '6' || *f == '4' ||    \
               *f == '3' || *f == '2')                                             \
            f++;                                                                   \
        if (!*f) break;                                                            \
        if (*f == '[') {                                                           \
            f++;                                                                   \
            if (*f == '^') f++;                                                    \
            if (*f == ']') f++;                                                    \
            while (*f && *f != ']') f++;                                           \
            if (*f) f++;                                                           \
            if (!skip) {                                                           \
                if (n == SCAN_MAX) return -1;                                      \
                out[n++] = va_arg(ap, void *);                                     \
                (void)va_arg(ap, unsigned);                                        \
            }                                                                      \
            continue;                                                              \
        }                                                                          \
        if (!skip) {                                                               \
            CH c = *f;                                                             \
            if (n == SCAN_MAX) return -1;                                          \
            out[n++] = va_arg(ap, void *);                                         \
            if (c == 's' || c == 'c' || c == 'S' || c == 'C')                      \
                (void)va_arg(ap, unsigned);                                        \
        }                                                                          \
        f++;                                                                       \
    }                                                                              \
    return n;                                                                      \
}
DEFINE_COLLECT(collect_a, char)
DEFINE_COLLECT(collect_w, wchar_t)

#define P8(p, i) p[i], p[i + 1], p[i + 2], p[i + 3], p[i + 4], p[i + 5], p[i + 6], p[i + 7]

int w9x_sscanf_s(const char *s, const char *fmt, ...)
{
    void *p[SCAN_MAX] = {0};
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = collect_a(fmt, ap, p);
    va_end(ap);
    if (n < 0) return EOF;
    /* msvcrt's own sscanf: MinGW's header version would pull in its C99
       scanf and libgcc helpers. */
    {
        typedef int (__cdecl *F)(const char *, const char *, ...);
        F f = (F)w9xu_real("msvcrt.dll", "sscanf");
        if (!f) return EOF;
        return f(s, fmt, P8(p, 0), P8(p, 8), P8(p, 16), P8(p, 24));
    }
}

int w9x_swscanf_s(const wchar_t *s, const wchar_t *fmt, ...)
{
    void *p[SCAN_MAX] = {0};
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = collect_w(fmt, ap, p);
    va_end(ap);
    if (n < 0) return EOF;
    {
        typedef int (__cdecl *F)(const wchar_t *, const wchar_t *, ...);
        F f = (F)w9xu_real("msvcrt.dll", "swscanf");
        if (!f) return EOF;
        return f(s, fmt, P8(p, 0), P8(p, 8), P8(p, 16), P8(p, 24));
    }
}

/* _stat64 family (missing on Windows 98 SE): the _stati64 variants with
   64-bit time fields. */
static void st_widen(struct _stat64 *o, const struct _stati64 *i)
{
    o->st_dev = i->st_dev;
    o->st_ino = i->st_ino;
    o->st_mode = i->st_mode;
    o->st_nlink = i->st_nlink;
    o->st_uid = i->st_uid;
    o->st_gid = i->st_gid;
    o->st_rdev = i->st_rdev;
    o->st_size = i->st_size;
    o->st_atime = (unsigned long)i->st_atime;
    o->st_mtime = (unsigned long)i->st_mtime;
    o->st_ctime = (unsigned long)i->st_ctime;
}

int w9x__stat64(const char *path, struct _stat64 *st)
{
    struct _stati64 t;
    int r = _stati64(path, &t);
    if (!r) st_widen(st, &t);
    return r;
}

int w9x__fstat64(int fd, struct _stat64 *st)
{
    struct _stati64 t;
    int r = _fstati64(fd, &t);
    if (!r) st_widen(st, &t);
    return r;
}

int w9x__wstat64(const wchar_t *path, struct _stat64 *st)
{
    /* _wstati64 is a failing stub on 9x: go through the ANSI path. */
    char a[MAX_PATH];
    if (!WideCharToMultiByte(CP_ACP, 0, path, -1, a, MAX_PATH, NULL, NULL)) {
        errno = ENOENT;
        return -1;
    }
    return w9x__stat64(a, st);
}
