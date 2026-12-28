/* What each frame costs the CPU.
 *
 * A thread of the lowest priority does nothing but read the clock. While it runs, nothing else
 * wants the CPU, so a frame's cost is the time it took less what this thread had. That counts
 * the game, the runtime, interrupts and all, on whichever of the game's threads they ran. */
#include <gccore.h>
#include <malloc.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <psprecomp/hle.h>
#include "wii_gx.h"
#include "wii_threads.h"

#define TICKS_PER_US 60.75f
#define ONE_LOOK     240u      /* 4 us: a longer gap means something else ran */
#define FRAMES       36000u

typedef struct { uint32_t took, busy, lists, vertices, song, sixty, gpu; } frame;
static frame *g_frame;
static uint32_t g_n;
static volatile uint32_t g_flips;
static volatile uint32_t g_idle;
static char g_folder[128];
static int g_song, g_songs_done, g_song_id, g_sixty, g_over;
static uint32_t g_song_tick, g_song_frames;

static inline uint32_t tb(void) { uint32_t t; __asm__ volatile("mftb %0" : "=r"(t)); return t; }

static void *idle(void *arg) {
    (void)arg;
    uint32_t last = tb();
    for (;;) {
        const uint32_t now = tb(), d = now - last;
        if (d < ONE_LOOK) g_idle += d;
        last = now;
    }
    return NULL;
}

/* If the game shows nothing for five seconds, the log says where every thread is, once. */
static void *watchdog(void *arg) {
    (void)arg;
    uint32_t seen = 0, still = 0;
    for (;;) {
        KThreadSleepMs(1000);
        still = g_flips == seen ? still + 1 : 0;
        seen = g_flips;
        if (still == 5 && !g_over) { printf("nothing shown for 5 s\n"); wii_where(); log_flush(); }
    }
    return NULL;
}

void meter_start(const char *folder) {
    snprintf(g_folder, sizeof g_folder, "%s", folder);
    g_frame = malloc(FRAMES * sizeof *g_frame);
    host_thread t;
    wii_thread_create(&t, 8192, KTHR_MIN_PRIO, idle, NULL);
    wii_thread_create(&t, 16384, KTHR_MAX_PRIO + 8, watchdog, NULL);
}

static void song_ended(void) {
    if (g_song_frames >= 600) g_songs_done++;
    printf("meter: song %d over after %u frames\n", g_song_id, (unsigned)g_song_frames);
    g_song = 0;
}

void meter_song(int playing) {
    g_song_tick = tb();
    if (playing && !g_song) {
        g_song = 1; g_song_id++; g_song_frames = 0;
        printf("meter: song %d begins, frame %u\n", g_song_id, (unsigned)g_n);
    } else if (!playing && g_song) song_ended();
}
void meter_sixty(int on) { g_sixty = on; }
int meter_songs_done(void) { return g_songs_done; }
uint32_t meter_song_frames(void) { return g_song ? g_song_frames : 0; }

void meter_flip(void) {
    static uint32_t last_t, last_idle, last_v;
    static uint64_t last_ge;
    const uint32_t t = tb(), i = g_idle, v = (uint32_t)psp_ge_vertex_count();
    const uint64_t ge = psp_ge_busy_us();
    if (g_song && t - g_song_tick > (uint32_t)(500000 * TICKS_PER_US)) song_ended();
    if (last_t && g_frame && g_n < FRAMES) {
        frame *f = &g_frame[g_n++];
        f->took = t - last_t;
        f->busy = f->took - (i - last_idle);
        f->lists = (uint32_t)(ge - last_ge);
        f->vertices = v - last_v;
        f->song = (uint32_t)(g_song ? g_song_id : 0);
        f->gpu = gx_gpu_us();
        f->sixty = (uint32_t)g_sixty;
        if (g_song) g_song_frames++;
    }
    last_t = t; last_idle = i; last_v = v; last_ge = ge;
}
/* The linker sends sceDisplaySetFrameBuf's call here first. */
void __real_psp_ge_flip(uint32_t addr, uint32_t stride, int fmt);
void __wrap_psp_ge_flip(uint32_t addr, uint32_t stride, int fmt) {
    static uint32_t shown;
    if (addr != shown) { g_flips++; shown = addr; gx_flip(); meter_flip(); }
    __real_psp_ge_flip(addr, stride, fmt);
}

static int by_size(const void *a, const void *b) {
    const uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return x < y ? -1 : x > y;
}

static void summary(void (*say)(const char *), const char *what, int song, int sixty) {
    uint32_t *busy = malloc((g_n + 1) * sizeof *busy), n = 0, over16 = 0, over33 = 0, bins[5] = {0}, verts = 0, late = 0, most = 0;
    char line[200];
    if (!busy) return;
    double gpu = 0, sum = 0, took = 0, lists = 0, vsum = 0;
    for (uint32_t k = 0; k < g_n; k++) {
        const frame *f = &g_frame[k];
        if ((song != 0) != (f->song != 0) || (int)f->sixty != sixty) continue;
        busy[n++] = f->busy;
        sum += f->busy; took += f->took; lists += f->lists; vsum += f->vertices;
        if (f->vertices > verts) verts = f->vertices;
        gpu += f->gpu; if (f->gpu > most) most = f->gpu;
        if (f->took > late) late = f->took;
        const uint32_t ref = (uint32_t)(f->took / (16683 * TICKS_PER_US) + 0.5f);
        bins[ref < 1 ? 0 : ref > 4 ? 4 : ref]++;
        if (f->busy > 16683 * TICKS_PER_US) over16++;
        if (f->busy > 33367 * TICKS_PER_US) over33++;
    }
    if (n) {
        qsort(busy, n, sizeof *busy, by_size);
#define MS(t) ((t) / TICKS_PER_US / 1000.0)
        snprintf(line, sizeof line, "%s: %u frames, %.1f a second\n", what, (unsigned)n, 1000.0 / MS(took / n)); say(line);
        snprintf(line, sizeof line, "  CPU ms: average %.2f typical %.2f worst %.2f\n", MS(sum / n), MS(busy[n / 2]), MS(busy[n - 1])); say(line);
        snprintf(line, sizeof line, "  95%% under %.2f, 99%% under %.2f\n", MS(busy[n * 95ull / 100]), MS(busy[n * 99ull / 100])); say(line);
        snprintf(line, sizeof line, "  over 16.7 ms: %.1f%%, over 33.4 ms: %.1f%%\n", 100.0 * over16 / n, 100.0 * over33 / n); say(line);
        snprintf(line, sizeof line, "  refreshes a frame: one %.1f%%, two %.1f%%, three %.1f%%, more %.1f%%\n", 100.0 * (bins[0] + bins[1]) / n, 100.0 * bins[2] / n,
                 100.0 * bins[3] / n, 100.0 * bins[4] / n); say(line);
        snprintf(line, sizeof line, "  longest between two frames, disc waits too: %.0f ms\n", MS(late)); say(line);
        snprintf(line, sizeof line, "  GPU done after the CPU, ms: average %.2f worst %.2f\n", gpu / n / 1000.0, most / 1000.0); say(line);
        snprintf(line, sizeof line, "  display lists %.2f ms, vertices %.0f (most %u)\n", lists / n / 1000.0, vsum / n, (unsigned)verts); say(line);
    }
    free(busy);
}

static void to_log(const char *s) { fputs(s, stdout); }
void meter_summary(void (*say)(const char *)) {
    char line[160];
    const struct mallinfo m = mallinfo();
    summary(say, "Song, PSP speed", 1, 0);
    summary(say, "Song, aiming for 60", 1, 1);
    summary(say, "Menus, PSP speed", 0, 0);
    summary(say, "Menus, aiming for 60", 0, 1);
    snprintf(line, sizeof line, "Memory: heap %d KB, free MEM1 %u KB, MEM2 %u KB\n", m.uordblks / 1024,
             (unsigned)(SYS_GetArena1Size() / 1024), (unsigned)(SYS_GetArena2Size() / 1024));
    say(line);
}

void meter_report(int final) {
    printf("\n==== so far ====\n");
    meter_summary(to_log);
    gx_report();
    keep_report();
    sound_report();
    archive_report();
    if (!final) return;
    g_over = 1;
    wii_stack_report();
    char path[160];
    snprintf(path, sizeof path, "%s/frames.csv", g_folder);
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "frame,song,aiming_60,took_ms,cpu_ms,lists_ms,vertices,gpu_ms\n");
    for (uint32_t k = 0; k < g_n; k++)
        fprintf(f, "%u,%u,%u,%.3f,%.3f,%.3f,%u,%.3f\n", (unsigned)k, (unsigned)g_frame[k].song, (unsigned)g_frame[k].sixty, MS(g_frame[k].took),
                MS(g_frame[k].busy), g_frame[k].lists / 1000.0, (unsigned)g_frame[k].vertices, g_frame[k].gpu / 1000.0);
    fclose(f);
}
