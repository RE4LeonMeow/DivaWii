#ifndef WII_HOST_H
#define WII_HOST_H
#include <stdint.h>

void mmu_claim(void);

uint64_t wii_now_us(void);
uint64_t wii_epoch_us(void);
void wii_watch_crashes(void);
void wii_where(void);                  /* what every thread is doing */
void wii_stack_report(void);

void log_start(const char *path);      /* takes over stdout and stderr */
void log_flush(void);                  /* to the SD card: slow, so never during a song */

struct _gx_rmodeobj;                   /* GXRModeObj */
void refresh_start(const struct _gx_rmodeobj *mode);
void refresh_register(void);
void refresh_at_least(int n);          /* refreshes a frame */
void refresh_wait_interrupt(void);

void sound_start(void);
void sound_stop(void);
void sound_report(void);
extern int sound_song;     /* a song is on: counted apart */

void pads_start(void);
int  pads_mark(void);                 /* the player saw something wrong, and says so */
int  pads_read(uint32_t n, int in_song, int notes);

/* What can be set of a controller: which button is which of the PSP's, in the order of pads_does. */
#define PAD_KINDS 4
#define PAD_DOES  8
typedef struct {
    const char *name, *key;
    int count;
    struct { const char *name; uint32_t bit; } button[10];
    uint32_t usual[PAD_DOES];
    uint32_t mark;                     /* saves a picture during a song */
    uint32_t set[PAD_DOES];
} pad_kind;
extern pad_kind pads_kinds[PAD_KINDS];
extern const char *const pads_does[PAD_DOES];
void pads_usual(void);
void pads_give(int kind, int does, uint32_t button);
enum { MENU_UP = 1, MENU_DOWN = 2, MENU_LEFT = 4, MENU_RIGHT = 8, MENU_OK = 16, MENU_BACK = 32, MENU_PLUS = 64, MENU_LEAVE = 128 };
uint32_t pads_menu(uint32_t pressed[PAD_KINDS]);

extern int options_english;
extern int options_debug;               /* leaving shows what was measured */
#define PAD_FLICKS 4
extern const char *const pads_flicks[PAD_FLICKS];
extern int options_flick;               /* notes can be hit by flicking the Remote: how easily, 0 not at all */
void options_load(const char *path);
int  options_ask(void (*say)(const char *), const char *hello);

void english_start(const char *folder);
void english_hook(uint32_t addr);

void photo_save(const char *folder, const void *fb, int across, int first, int rows);

void archive_start(void);
void archive_patches(const char *path);
void archive_report(void);

void meter_start(const char *folder);
void meter_song(int playing);          /* from the game's own update of a song */
void meter_flip(void);                 /* the game has shown a frame */
void meter_sixty(int on);              /* which way the next frames are run */
void meter_summary(void (*say)(const char *));
void meter_report(int final);
int  meter_songs_done(void);
uint32_t meter_song_frames(void);

extern uint64_t wii_odd_returns;       /* CHECK=1 builds */
#endif
