/* psprecomp's host_thread.h, for the Wii: force-included before it, in its place. It is the
 * same few operations on libogc's own kernel ("tuxedo"): upstream's pthread version costs more,
 * and lacks what this kernel gives each thread, a pointer of its own. */
#ifndef PSPRECOMP_HOST_THREAD_H
#define PSPRECOMP_HOST_THREAD_H
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <tuxedo/sync.h>
#include <tuxedo/thread.h>
#include "wii_host.h"

/* Upstream asks for 16 MB a thread, which a PC never really uses. */
#define WII_GUEST_STACK (192u * 1024u)

/* libogc has no thread-local storage: the compiler's would be one variable for every thread. So
 * the Makefile turns threadman.c's four such variables into these. */
typedef struct { uint64_t real_us; void *me; int depth, intr_depth; } wii_tls;
#define HOST_TLS HOST_TLS_is_not_there_on_the_Wii
wii_tls *wii_new_tls(KThread *t);
static inline wii_tls *wii_my(void) {
    KThread *t = KThreadGetSelf();
    return t->user ? (wii_tls *)t->user : wii_new_tls(t);
}

typedef struct wii_thread *host_thread;
typedef KMutex host_mutex;
typedef KCondVar host_cond;
#define HOST_MUTEX_INIT {0}
#define HOST_COND_INIT  {0}
static inline void host_mutex_init(host_mutex *m) { m->owner = NULL; }
static inline void host_mutex_destroy(host_mutex *m) { (void)m; }
static inline void host_mutex_lock(host_mutex *m) { KMutexLock(m); }
static inline void host_mutex_unlock(host_mutex *m) { KMutexUnlock(m); }
static inline void host_cond_init(host_cond *c) { (void)c; }
static inline void host_cond_destroy(host_cond *c) { (void)c; }
static inline void host_cond_broadcast(host_cond *c) { KCondVarBroadcast(c); }
static inline void host_cond_signal(host_cond *c) { KCondVarSignal(c); }
static inline void host_cond_wait(host_cond *c, host_mutex *m) { KCondVarWait(c, m); }

static inline void host_timer_init(void) {}
static inline uint64_t host_deadline_us(void) { return wii_now_us(); }
static inline uint64_t host_epoch_us(void) { return wii_epoch_us(); }
/* Nonzero once the time is up. */
static inline int host_cond_until(host_cond *c, host_mutex *m, uint64_t deadline) {
    const uint64_t now = wii_now_us();
    if (now >= deadline) return 1;
    KCondVarWaitUs(c, m, deadline - now);
    return wii_now_us() >= deadline;
}

int  wii_thread_create(host_thread *t, uint32_t stack, int prio, void *(*entry)(void *), void *arg);
void wii_thread_join(host_thread t);
static inline int host_thread_create(host_thread *t, size_t stack, void *(*entry)(void *), void *arg) {
    (void)stack;
    return wii_thread_create(t, WII_GUEST_STACK, KTHR_MAIN_PRIO, entry, arg);
}
/* The end of a precise wait polls the clock and yields between looks. The Wii's timer is exact,
 * so it can sleep instead, and leave the CPU free. */
static inline void host_thread_yield(void) { KThreadSleepUs(50); }
static inline void host_thread_join(host_thread t) { wii_thread_join(t); }
#endif
