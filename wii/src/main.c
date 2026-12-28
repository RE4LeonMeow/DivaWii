/* Runs the game, and measures it all the while. HOME leaves, and with debugging on in the
 * options it shows and writes what was measured first.
 *
 * In a TEST=1 build it measures by itself:
 * It waits for the song the title screen plays by itself and measures it to its end, at the
 * PSP's speed, then the next one aiming for 60 fps. It writes what it found to the SD card,
 * shows it on the TV and stops. */
#include <fat.h>
#include <gccore.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>
#include <wiiuse/wpad.h>
#include <psprecomp/dispatch.h>
#include <psprecomp/hle.h>
#include <psprecomp/module.h>
#include "wii_gx.h"
#include "wii_host.h"

#define HOME       "sd:/apps/divawii"
#define ELF        HOME "/game/PSP_GAME/SYSDIR/ULJM05472_EBOOT.BIN"
#define MODULE_SPAN      0x01800000u
#define USER_MEMORY_END  0x0A000000u
#define START_STACK_SIZE 0x00040000u
#define REFRESH_HZ       59.94
#define GIVE_UP_FRAMES   (60u * 60u * 8u)
#define SONG_ENOUGH      (60u * 150u)       /* refreshes of one song: longer than the demo */

void ge_stats_dump(FILE *out);
void wii_register_all(void);
void wii_dump_calls(FILE *out);

/* Where the game calls out: see build.ps1's --hook. The same places as the PC version's hooks.c. */
#define SONG_UPDATE 0x08864C90u
#define SONG_OVER   0xBB2Au
#define SONG_PAUSED 1u
#define SONG_PAUSED_TOO 2u
#define SONG_LEAVING 3u
#define SONG_ASKING 8u
#define LIFE_CHANGE 0x0886B304u
#define LIFE_FIELD  (0x10000u - 17432u)
#define LIFE_FULL   255u
#define MOVIE_START 0x08AD49B4u
static uint32_t g_empty_player;
static volatile int g_notes;            /* a song is on, and not in its pause menu */

void psp_game_hook(uint32_t addr) {
    const uint32_t a0 = psp_cpu.r[PSP_REG_A0];
    if (addr == SONG_UPDATE) {
        const int on = psp_read8(a0) && !psp_read8(a0 + SONG_OVER) && !psp_read8(a0 + SONG_LEAVING);
        g_notes = on && !psp_read8(a0 + SONG_PAUSED) && !psp_read8(a0 + SONG_PAUSED_TOO) && !psp_read8(a0 + SONG_ASKING);
        meter_song(on);
    }
#if defined WII_TEST || defined WII_KEYS       /* a test must reach the song's end */
    else if (addr == LIFE_CHANGE) psp_write32(a0 + LIFE_FIELD, LIFE_FULL);
#endif
    else if (addr == MOVIE_START && g_empty_player) psp_cpu.r[PSP_REG_A0] = g_empty_player;
    else english_hook(addr);
}

#include "hello.inc"

static GXRModeObj *g_mode;
static void *g_text;
static void screen_start(void) {
    VIDEO_Init();
    g_mode = VIDEO_GetPreferredMode(NULL);
    void *fb = g_text = MEM_K0_TO_K1(SYS_AllocateFramebuffer(g_mode));
    VIDEO_ClearFrameBuffer(g_mode, fb, COLOR_BLACK);
    console_init(fb, 20, 40, g_mode->fbWidth - 40, g_mode->xfbHeight - 60, g_mode->fbWidth * VI_DISPLAY_PIX_SZ);
    VIDEO_Configure(g_mode);
    VIDEO_SetNextFramebuffer(fb);
    VIDEO_SetBlack(false);
    VIDEO_Flush();
    VIDEO_WaitVSync();
}

/* The TV's text, which log_start moves stdout away from. */
#include <sys/iosupport.h>
static const devoptab_t *g_tv;
static void tv(const char *s) { g_tv->write_r(_REENT, NULL, s, strlen(s)); }

static void wait_home(void) {
    pads_start();
    tv("  Press HOME on the Wii Remote, or RESET on the Wii, to leave.\n");
    for (;;) {
        WPAD_ScanPads();
        if ((WPAD_ButtonsDown(0) & (WPAD_BUTTON_HOME | WPAD_CLASSIC_BUTTON_HOME)) || SYS_ResetButtonDown()) exit(0);
        VIDEO_WaitVSync();
    }
}

static void finish(const char *why) {
    gx_stop();
    sound_stop();
    VIDEO_SetNextFramebuffer(g_text);
    VIDEO_Flush();
    printf("\n==== finished: %s ====\n", why);
    meter_report(1);
    wii_dump_calls(stdout);
    psp_threadman_dump(stdout);
    psp_threadman_dump_times(stdout);
    printf("odd returns %llu  dispatch misses %llu  refused addresses %llu\n", (unsigned long long)wii_odd_returns,
           (unsigned long long)psp_dispatch_misses(), (unsigned long long)psp_mem_bad_access);
#ifdef WII_STATS
    ge_stats_dump(stdout);
#endif
    fflush(stdout);
    log_flush();
    printf("the end\n");
    tv("\x1b[2J\n  Done: "); tv(why); tv("\n");
    meter_summary(tv);
    tv("  All of it is in log.txt and frames.csv, in apps/divawii.\n");
    wait_home();
}

/* The usual way out: back to where it was started from, at once. */
static void leave(const char *why) {
    if (options_debug) finish(why);
    gx_stop();
    sound_stop();
    VIDEO_SetBlack(true);
    VIDEO_Flush();
    VIDEO_WaitVSync();
    printf("left: %s\n", why);
    log_flush();
    exit(0);
}

/* Leaving in the middle of a save would cut it short. */
#define LEAVE_WAIT 600                  /* refreshes, should one never end */
static volatile int g_saving;
uint32_t __real_psp_savedata_run(uint32_t param);
uint32_t __wrap_psp_savedata_run(uint32_t param) {
    g_saving = 1;
    const uint32_t result = __real_psp_savedata_run(param);
    g_saving = 0;
    return result;
}

static void take_photo(void) { gx_photo(HOME "/screenshots"); }
static volatile int g_log_now;
static void on_save(int event) { if (event == PSP_SAVEDATA_FAILED) printf("SAVING FAILED\n"); g_log_now = 1; }

static void on_miss(uint32_t addr) {
    char why[64];
    snprintf(why, sizeof why, "jump to an unknown address %08X", (unsigned)addr);
    finish(why);
}

int main(void) {
    mmu_claim();
    screen_start();
    g_tv = devoptab_list[STD_OUT];
    tv(HELLO);
    tv("                           Miku is waking up...\n\n");
    if (!fatInitDefault()) { printf("  No SD card.\n"); wait_home(); }
    log_start(HOME "/log.txt");
    options_load(HOME "/options.txt");
    wii_watch_crashes();
    mkdir(HOME "/data", 0777);
    mkdir(HOME "/data/ms", 0777);

    psp_mem_init();
    psp_module m;
    if (psp_module_load(ELF, MODULE_SPAN, &m) != 0) finish("the game's files are not on the SD card");
    psp_cpu_reset();
    psp_hle_init();
    psp_threadman_set_realtime(1);
    psp_set_miss_handler(on_miss);
    psp_display_set_refresh_rate(REFRESH_HZ);
    psp_sysmem_set_range((m.mem_end + 0xFFFu) & ~0xFFFu, USER_MEMORY_END);
    const uint32_t stack = psp_sysmem_alloc(START_STACK_SIZE, 1);
    m.stack_top = stack + START_STACK_SIZE - 16;
    psp_io_set_root(HOME "/data");
    psp_io_set_disc_root(HOME "/game");
    wii_register_all();
    refresh_register();
    psp_utility_set_screenshot_handler(take_photo);
    psp_savedata_set_event_handler(on_save);
    g_empty_player = psp_sysmem_alloc(16, 1);
    printf("module %08X..%08X entry %08X gp %08X, %d constructors, %u functions, %u KB free for the game\n", (unsigned)m.base,
           (unsigned)m.mem_end, (unsigned)m.entry, (unsigned)m.gp, m.nctors, (unsigned)psp_dispatch_count(), (unsigned)(psp_sysmem_free() / 1024));
    log_flush();
    gx_start(g_mode);
    refresh_start(g_mode);
    sound_start();
    pads_start();

#if !defined WII_TEST && !defined WII_KEYS || defined WII_MENU
    if (!options_ask(tv, HELLO)) { gx_stop(); sound_stop(); exit(0); }
#endif
    meter_start(HOME);
    printf("language: %s\n", options_english ? "English" : "Japanese");
    archive_start();
    if (options_english) english_start(HOME "/english");
    tv("\x1b[36;1m                              have fun meow\x1b[37;1m\n");
    for (int i = 0; i < 75; i++) VIDEO_WaitVSync();

    psp_module_start(&m);
    printf("module_start returned\n");

    /* From here this thread is the vblank interrupt, as in the PC version. */
    uint32_t song_refreshes = 0;
    for (uint32_t n = 1;; n++) {
        refresh_wait_interrupt();
        psp_intr_tick();
        song_refreshes = meter_song_frames() ? song_refreshes + 1 : 0;
        sound_song = song_refreshes != 0;
        static uint32_t leaving;
        if (pads_read(n, song_refreshes != 0, song_refreshes != 0 && g_notes) && !leaving) leaving = n;
        if (leaving && ((!g_saving && !gx_photo_waits()) || n - leaving > LEAVE_WAIT)) leave("HOME");
        if (pads_mark()) gx_shot(HOME);
        if (g_log_now) { g_log_now = 0; log_flush(); }
#ifdef WII_KEYS
        if (n == 60 * WII_LEAVE - 300) gx_shot(HOME);
        if (n == 60 * WII_LEAVE) finish("the test is over");
#endif
#ifdef WII_TEST
        if (meter_songs_done() == 1) { refresh_at_least(1); meter_sixty(1); }
        if (meter_songs_done() == 2) finish("measured two songs");
        if (song_refreshes > SONG_ENOUGH) finish("measured enough of a song");
        if (n > GIVE_UP_FRAMES) finish("no song in eight minutes");
#endif
        if (psp_exit_requested()) leave("the game asked to");
        static int songs;
#ifdef WII_KEYS
        const int quiet = 0;    /* a test: report in songs too */
#else
        const int quiet = song_refreshes != 0;
#endif
        if (!quiet && (n % 1200 == 0 || songs != meter_songs_done())) {
            songs = meter_songs_done();
            meter_report(0);
            log_flush();
        }
    }
}
