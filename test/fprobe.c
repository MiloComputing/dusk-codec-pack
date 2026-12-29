/* FPROBE: open a media file with the installed Dusk FFmpeg DLLs directly,
   bypassing the LAV filters, and print FFmpeg's own log and error codes.
   Usage: FPROBE file [file...]   Output goes to stdout. */
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>

typedef int  (*open_input_t)(void **ps, const char *url, const void *fmt, void **opts);
typedef int  (*find_info_t)(void *s, void **opts);
typedef void (*close_input_t)(void **ps);
typedef int  (*strerror_t)(int err, char *buf, size_t size);
typedef void (*set_level_t)(int level);
typedef void (*set_cb_t)(void (*cb)(void *, int, const char *, va_list));
typedef unsigned (*ver_t)(void);

static void log_cb(void *avcl, int level, const char *fmt, va_list vl)
{
    if (level > 40) /* AV_LOG_VERBOSE */
        return;
    printf("  [ffmpeg %d] ", level);
    vprintf(fmt, vl);
    fflush(stdout);
}

int main(int argc, char **argv)
{
    HMODULE fmt = LoadLibraryA("avformat-lav-63.dll");
    HMODULE utl = LoadLibraryA("avutil-lav-61.dll");
    int i;
    printf("avformat %p (err %lu) avutil %p\n", (void *)fmt, GetLastError(), (void *)utl);
    {
        const char *path = argc > 1 ? argv[1] : "D:\\MEDIA\\AV1.MKV";
        int n;
        SetLastError(0);
        n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, NULL, 0);
        printf("MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS) = %d (err %lu)\n", n, GetLastError());
        SetLastError(0);
        n = MultiByteToWideChar(CP_UTF8, 0, path, -1, NULL, 0);
        printf("MultiByteToWideChar(CP_UTF8, 0) = %d (err %lu)\n", n, GetLastError());
    }
    if (!fmt || !utl)
        return 2;
    open_input_t open_input = (open_input_t)GetProcAddress(fmt, "avformat_open_input");
    find_info_t find_info = (find_info_t)GetProcAddress(fmt, "avformat_find_stream_info");
    close_input_t close_input = (close_input_t)GetProcAddress(fmt, "avformat_close_input");
    ver_t fver = (ver_t)GetProcAddress(fmt, "avformat_version");
    strerror_t av_strerr = (strerror_t)GetProcAddress(utl, "av_strerror");
    set_level_t set_level = (set_level_t)GetProcAddress(utl, "av_log_set_level");
    set_cb_t set_cb = (set_cb_t)GetProcAddress(utl, "av_log_set_callback");
    if (!open_input || !find_info || !close_input || !av_strerr || !set_level || !set_cb) {
        printf("missing export\n");
        return 3;
    }
    printf("avformat_version %08x\n", fver ? fver() : 0);
    set_level(40);
    set_cb(log_cb);
    for (i = 1; i < argc; i++) {
        const char *variants[3];
        char fileurl[MAX_PATH + 8];
        int v;
        FILE *f = fopen(argv[i], "rb");
        printf("== %s: fopen %s\n", argv[i], f ? "ok" : "FAILED");
        if (f)
            fclose(f);
        _snprintf(fileurl, sizeof fileurl, "file:%s", argv[i]);
        variants[0] = argv[i];
        variants[1] = fileurl;
        variants[2] = NULL;
        for (v = 0; variants[v]; v++) {
            void *ctx = NULL;
            char msg[128] = "";
            int r = open_input(&ctx, variants[v], NULL, NULL);
            av_strerr(r, msg, sizeof msg);
            printf("open_input(\"%s\") = %d (%s)\n", variants[v], r, msg);
            if (r >= 0) {
                r = find_info(ctx, NULL);
                av_strerr(r, msg, sizeof msg);
                printf("find_stream_info = %d (%s)\n", r, msg);
                close_input(&ctx);
            }
            fflush(stdout);
        }
    }
    return 0;
}
