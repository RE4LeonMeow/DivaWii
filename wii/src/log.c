/* Everything printed is kept in memory and written to the SD card when that disturbs nothing. In
 * Dolphin it also goes to the emulator's log at once. */
#include <gccore.h>
#include <stdio.h>
#include <string.h>
#include <sys/iosupport.h>
#include "wii_host.h"

#define ROOM (256u * 1024u)
static char g_text[ROOM];
static uint32_t g_len, g_written, g_lost;
static char g_path[128];
static int g_dolphin;
static mutex_t g_lock;

static ssize_t put(struct _reent *r, void *fd, const char *s, size_t n) {
    (void)r; (void)fd;
    LWP_MutexLock(g_lock);
    if (g_len + n <= ROOM) { memcpy(g_text + g_len, s, n); g_len += n; } else g_lost += n;
    LWP_MutexUnlock(g_lock);
    if (g_dolphin) SYS_Report("%.*s", (int)n, s);
    return (ssize_t)n;
}
static const devoptab_t g_dev = { .name = "log", .write_r = put };

void log_start(const char *path) {
    snprintf(g_path, sizeof g_path, "%s", path);
    LWP_MutexInit(&g_lock, true);
    const s32 fd = IOS_Open("/dev/dolphin", 0);
    if (fd >= 0) { IOS_Close(fd); g_dolphin = 1; }
    devoptab_list[STD_OUT] = &g_dev;
    devoptab_list[STD_ERR] = &g_dev;
    setvbuf(stdout, NULL, _IOLBF, 512);
    setvbuf(stderr, NULL, _IOLBF, 512);
    /* The one before is kept: starting again after something went wrong must not lose it. */
    char before[140];
    snprintf(before, sizeof before, "%.*s_before.txt", (int)strlen(g_path) - 4, g_path);
    remove(before);
    rename(g_path, before);
    FILE *f = fopen(g_path, "wb");
    if (f) fclose(f);
    printf("running %s\n", g_dolphin ? "in Dolphin: its CPU timing is only an estimate" : "on a real Wii");
}

void log_flush(void) {
    const uint32_t to = g_len;
    if (to == g_written) return;
    FILE *f = fopen(g_path, "ab");
    if (!f) return;
    fwrite(g_text + g_written, 1, to - g_written, f);
    if (g_lost) fprintf(f, "(%u bytes of log did not fit)\n", (unsigned)g_lost);
    fclose(f);
    g_written = to;
}
