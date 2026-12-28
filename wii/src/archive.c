/* The game's three archives, read for it so that it seldom waits for the SD card.
 *
 * It streams music from them, a piece every few seconds, and nothing else of the game runs while a
 * read goes on: a frame came late each time. So when one read carries on from the one before, the
 * next piece is fetched by a thread of its own, and is in memory when the game asks for it.
 *
 * Some places can also be read from another file, in the way of the English pictures. */
#include <gccore.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <psprecomp/hle.h>
#include "wii_host.h"

#define AHEAD_MOST (256u * 1024u)

typedef struct { uint32_t at, size, from; } patch;
static patch *g_patch;
static uint32_t g_patches;
static char g_patch_path[128];

typedef struct { FILE *game, *mine; uint64_t pos; } files;
typedef struct archive {
    files own, thread;                  /* the game's side, and the reading thread's */
    uint64_t size, end;                 /* where the last read ended */
    uint8_t *ahead;
    uint64_t ahead_at;
    uint32_t ahead_want, ahead_got;     /* want: it is to be read; got: it is there */
    mutex_t lock;                       /* the thread holds it while it reads */
} archive;

static sem_t g_work;
static archive *volatile g_next;
static uint32_t g_reads, g_hits, g_longest_us, g_song_longest_us;

static size_t read_at(files *f, uint64_t offset, void *dst, size_t n) {
    if (f->pos != offset && fseek(f->game, (long)offset, SEEK_SET) != 0) { f->pos = ~0ull; return 0; }
    const size_t got = fread(dst, 1, n, f->game);
    f->pos = offset + got;
    for (uint32_t i = 0; f->mine && i < g_patches; i++) {
        const uint64_t patch_end = (uint64_t)g_patch[i].at + g_patch[i].size, read_end = offset + got;
        const uint64_t from = g_patch[i].at > offset ? g_patch[i].at : offset, to = patch_end < read_end ? patch_end : read_end;
        if (from >= to) continue;
        if (fseek(f->mine, (long)(g_patch[i].from + (from - g_patch[i].at)), SEEK_SET) != 0 ||
            fread((uint8_t *)dst + (from - offset), 1, (size_t)(to - from), f->mine) != to - from) printf("archive: a picture could not be read\n");
    }
    return got;
}

static void *reader(void *arg) {
    (void)arg;
    for (;;) {
        LWP_SemWait(g_work);
        archive *a = g_next;
        if (!a) continue;
        LWP_MutexLock(a->lock);
        if (a->ahead_want) {
            a->ahead_got = (uint32_t)read_at(&a->thread, a->ahead_at, a->ahead, a->ahead_want);
            a->ahead_want = 0;
        }
        LWP_MutexUnlock(a->lock);
    }
    return NULL;
}

static size_t archive_read(void *ctx, uint64_t offset, void *dst, size_t n) {
    archive *a = ctx;
    const uint64_t began = wii_now_us();
    size_t got;
#ifdef WII_KEYS
    const uint32_t hits = g_hits;
#endif
    LWP_MutexLock(a->lock);
    if (a->ahead_got >= n && a->ahead_at == offset) {
        memcpy(dst, a->ahead, n);
        got = n;
        g_hits++;
    } else {
        got = read_at(&a->own, offset, dst, n);
    }
    const int carries_on = offset == a->end;
    a->end = offset + got;
    a->ahead_want = a->ahead_got = 0;
    if (carries_on && got == n && n <= AHEAD_MOST && a->end < a->size) {
        a->ahead_at = a->end;
        const uint64_t left = a->size - a->end;             /* the pieces differ a little in size */
        const uint32_t want = n + 8192 < AHEAD_MOST ? n + 8192 : AHEAD_MOST;
        a->ahead_want = left < want ? (uint32_t)left : want;
    }
    const int more = a->ahead_want != 0;
    LWP_MutexUnlock(a->lock);
    if (more) { g_next = a; LWP_SemPost(g_work); }
    const uint32_t us = (uint32_t)(wii_now_us() - began);
    g_reads++;
#ifdef WII_KEYS
    if (sound_song) printf("read %u at %u, %s, %u us\n", (unsigned)n, (unsigned)offset, !carries_on ? "elsewhere" : g_hits != hits ? "there" : "waited", (unsigned)us);
#endif
    if (us > g_longest_us) g_longest_us = us;
    if (sound_song && us > g_song_longest_us) g_song_longest_us = us;
    return got;
}

static int open_files(files *f, const char *host, int patched) {
    f->game = fopen(host, "rb");
    f->mine = patched ? fopen(g_patch_path, "rb") : NULL;
    f->pos = 0;
    return f->game && (f->mine || !patched);
}
static void close_files(files *f) { if (f->game) fclose(f->game); if (f->mine) fclose(f->mine); }

static void archive_close(void *ctx) {
    archive *a = ctx;
    LWP_MutexLock(a->lock);             /* a read ahead may be under way, or about to begin */
    a->ahead_want = 0;
    close_files(&a->own);
    close_files(&a->thread);
    free(a->ahead);
    a->ahead = NULL;
    LWP_MutexUnlock(a->lock);           /* the rest stays, for the thread may still look at it */
}

static int on_open(const char *guest, const char *host, psp_io_virtual *out) {
    const char *name = strrchr(guest, '/');
    const size_t n = name ? strlen(name) : 0;
    if (n < 5 || strcasecmp(name + n - 4, ".afs")) return 0;
    archive *a = calloc(1, sizeof *a);
    if (!a) return 0;
    const int patched = g_patches && !strcasecmp(name + 1, "DivaDataList.afs");
    a->ahead = memalign(32, AHEAD_MOST);
    if (!a->ahead || !open_files(&a->own, host, patched) || !open_files(&a->thread, host, patched) || LWP_MutexInit(&a->lock, false)) {
        close_files(&a->own);
        close_files(&a->thread);
        free(a->ahead);
        free(a);
        return 0;                       /* the game reads it by itself */
    }
    fseek(a->own.game, 0, SEEK_END);
    a->size = (uint64_t)ftell(a->own.game);
    a->own.pos = a->size;
    a->end = ~0ull;
    *out = (psp_io_virtual){a->size, a, archive_read, archive_close};
    return 1;
}

void archive_patches(const char *path) {
    uint32_t head[2];
    snprintf(g_patch_path, sizeof g_patch_path, "%s", path);
    FILE *f = fopen(path, "rb");
    if (f && fread(head, 1, 8, f) == 8 && head[0] == 0x4457454Eu && head[1] < 4096) {
        g_patch = malloc(head[1] * sizeof *g_patch);
        if (g_patch && fread(g_patch, sizeof *g_patch, head[1], f) == head[1]) g_patches = head[1];
    }
    if (f) fclose(f);
    printf("english: %u places in pictures\n", (unsigned)g_patches);
}

void archive_start(void) {
    lwp_t thread;
    if (LWP_SemInit(&g_work, 0, 1000) || LWP_CreateThread(&thread, reader, NULL, NULL, 32 * 1024, 50)) { printf("archive: no reading thread\n"); return; }
    psp_io_set_open_hook(on_open);
}

void archive_report(void) {
    printf("archive: %u reads, %u were there already; longest wait %u us, in songs %u us\n", (unsigned)g_reads, (unsigned)g_hits,
           (unsigned)g_longest_us, (unsigned)g_song_longest_us);
}
