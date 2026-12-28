/* The game's vblanks, in step with the TV's.
 *
 * The game's loop: wait for the vblank interrupt's signal, work, wait for the next refresh, show.
 * If the interrupt comes at the very moment that wait ends, either may be first, and when it is
 * the interrupt its signal is lost and the frame takes a refresh more. So it comes a little later.
 *
 * A frame lasts two refreshes at least, as on a PSP: one that took 17 ms now and 33 then would
 * look worse than a steady 30 a second. The refreshes come a little before the TV's own, which
 * leaves time to finish the picture for it. */
#include <gccore.h>
#include <psprecomp/hle.h>
#include "wii_host.h"
#include "wii_threads.h"

#define EARLY     3500u
#define INTERRUPT 2000u

static volatile uint32_t g_retraces;
static volatile uint64_t g_retrace;
static uint32_t g_period = 16683;
static int g_locked, g_refreshes = 2;

static void on_retrace(u32 n) { (void)n; g_retrace = wii_now_us(); g_retraces++; }

void refresh_start(const GXRModeObj *mode) {
    g_locked = (mode->viTVMode >> 2) != VI_PAL;       /* 50 a second is no help */
    g_retrace = wii_now_us();
    VIDEO_SetPostRetraceCallback(on_retrace);
}
void refresh_at_least(int n) { g_refreshes = n; }

/* The first refresh after `after`. */
static uint64_t next(uint64_t after) {
    static uint64_t origin;
    uint64_t base;
    if (g_locked) {
        const uint32_t level = IRQ_Disable();
        base = g_retrace;
        IRQ_Restore(level);
        base -= EARLY;
    } else {
        if (!origin) origin = wii_now_us();
        base = origin;
    }
    if (after < base) return base - (base - after - 1) / g_period * g_period;
    return base + ((after - base) / g_period + 1) * g_period;
}
static void sleep_until(uint64_t t) {
    for (uint64_t now = wii_now_us(); now < t; now = wii_now_us()) psp_threadman_sleep_us(t - now);
}

/* The interrupt's own wait. The retrace seen meanwhile may move the refreshes a little: half a
 * one is added so that none comes twice. */
void refresh_wait_interrupt(void) {
    static uint64_t last;
    const uint64_t now = wii_now_us(), least = last + g_period / 2;
    last = next(now > least ? now : least);
    sleep_until(last + INTERRUPT);
}

/* sceDisplayWaitVblankStartCB, which only the main loop calls, once a frame. */
static void hle_wait(void) {
    static uint64_t last;
    const uint64_t now = wii_now_us(), least = last + g_period * (uint32_t)g_refreshes - g_period / 2;
    last = next(now > least ? now : least);
    sleep_until(last);
    psp_threadman_frame_wait();
    psp_ret(0);
}
void refresh_register(void) { psp_hle_register(0x46F186C3, "sceDisplay", "sceDisplayWaitVblankStartCB", hle_wait); }
