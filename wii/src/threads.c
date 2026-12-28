/* Time, threads, and what they were doing when something went wrong. */
#include <gccore.h>
#include <ogc/lwp_watchdog.h>
#include <malloc.h>
#include <string.h>
#include <time.h>
#include <tuxedo/ppc/exception.h>
#include <psprecomp/cpu.h>
#include "wii_threads.h"

uint64_t wii_now_us(void) { return gettime() * 4u / 243u; }        /* 60.75 ticks a microsecond */

/* Real time of day at the start, and then the same clock as everything else. */
uint64_t wii_epoch_us(void) {
    static uint64_t base;
    if (!base) base = (uint64_t)time(NULL) * 1000000u - wii_now_us();
    return base + wii_now_us();
}
/* C11's clock call, which the Wii's C library lacks. */
int timespec_get(struct timespec *ts, int kind) {
    const uint64_t us = wii_epoch_us();
    ts->tv_sec = (time_t)(us / 1000000u);
    ts->tv_nsec = (long)(us % 1000000u) * 1000;
    return kind;
}

struct wii_thread {
    KThread k;
    wii_tls tls;
    void *(*entry)(void *);
    void *arg;
    uint8_t *stack;
    uint32_t size;
};
#define MOST 64
static struct wii_thread *g_all[MOST];

/* For threads made elsewhere: the first one, above all. */
wii_tls *wii_new_tls(KThread *t) { t->user = calloc(1, sizeof(wii_tls)); return t->user; }

static sptr start(void *p) { struct wii_thread *t = p; t->entry(t->arg); return 0; }

int wii_thread_create(host_thread *out, uint32_t size, int prio, void *(*entry)(void *), void *arg) {
    struct wii_thread *t = memalign(32, sizeof *t);
    uint8_t *stack = memalign(32, size);
    if (!t || !stack) {
        fprintf(stderr, "no memory for a thread's %u KB stack\n", (unsigned)(size / 1024));
        free(t); free(stack);
        return -1;
    }
    memset(t, 0, sizeof *t);
    memset(stack, 0xA5, size);          /* to see how much of it was used */
    t->entry = entry; t->arg = arg; t->stack = stack; t->size = size;
    KThreadPrepare(&t->k, start, t, stack + size - 32, (u16)prio);
    t->k.user = &t->tls;
    for (int i = 0; i < MOST; i++) if (!g_all[i]) { g_all[i] = t; break; }
    *out = t;
    KThreadResume(&t->k);
    return 0;
}
void wii_thread_join(host_thread t) {
    KThreadJoin(&t->k);
    for (int i = 0; i < MOST; i++) if (g_all[i] == t) g_all[i] = NULL;
    free(t->stack);
    free(t);
}
void wii_stack_report(void) {
    for (int i = 0; i < MOST; i++) {
        const struct wii_thread *t = g_all[i];
        uint32_t n = 0;
        if (!t) continue;
        while (n < t->size && t->stack[n] == 0xA5) n++;
        printf("  host stack %d: used %u of %u KB\n", i, (unsigned)((t->size - n) / 1024), (unsigned)(t->size / 1024));
    }
}

/* Addresses to look up with addr2line in diva.elf. */
static void where(const char *what, const PPCContext *c) {
    printf("%s: pc %08X lr %08X sp %08X\n  called from", what, (unsigned)c->pc, (unsigned)c->lr, (unsigned)c->gpr[1]);
    const uint32_t *sp = (const uint32_t *)c->gpr[1];
    for (int i = 0; i < 14 && (((uint32_t)sp >> 24) == 0x80 || ((uint32_t)sp >> 24) == 0x81 || ((uint32_t)sp >> 26) == 0x24); i++) {
        printf(" %08X", (unsigned)sp[1]);
        sp = (const uint32_t *)sp[0];
    }
    printf("\n");
}
void wii_where_all(KThread *first) {
    static const char *const state[] = {"none", "finished", "runs", "waits", "waits for a lock"};
    char what[48];
    snprintf(what, sizeof what, "main thread %s", state[first->state % 5]);
    where(what, &first->ctx);
    for (int i = 0; i < MOST; i++) if (g_all[i]) {
        snprintf(what, sizeof what, "host thread %d %s", i, state[g_all[i]->k.state % 5]);
        where(what, &g_all[i]->k.ctx);
    }
    printf("guest: ra %08X sp %08X a0 %08X v0 %08X\n", (unsigned)psp_cpu.r[31], (unsigned)psp_cpu.r[29], (unsigned)psp_cpu.r[4], (unsigned)psp_cpu.r[2]);
}

/* A crash: said in the log, written to the card if that still works, then libogc's own screen. */
static PPCExcptPanicFn g_panic;
static KThread *g_main;
static void crash(unsigned id, PPCContext *c) {
    static int again;
    if (!again++) {
        char what[48];
        snprintf(what, sizeof what, "CRASH, exception %u at address %08X", id, (unsigned)PPCMfspr(DAR));
        where(what, c);
        for (int i = 0; i < 32; i += 8)
            printf("  r%-2d %08X %08X %08X %08X %08X %08X %08X %08X\n", i, (unsigned)c->gpr[i], (unsigned)c->gpr[i + 1], (unsigned)c->gpr[i + 2],
                   (unsigned)c->gpr[i + 3], (unsigned)c->gpr[i + 4], (unsigned)c->gpr[i + 5], (unsigned)c->gpr[i + 6], (unsigned)c->gpr[i + 7]);
        printf("guest: ra %08X sp %08X\n", (unsigned)psp_cpu.r[31], (unsigned)psp_cpu.r[29]);
        fflush(stdout);
    }
    g_panic(id, c);
}
void wii_watch_crashes(void) {
    g_main = KThreadGetSelf();
    g_panic = PPCExcptCurPanicFn;
    PPCExcptCurPanicFn = crash;
}
void wii_where(void) { wii_where_all(g_main); }
