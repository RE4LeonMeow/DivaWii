/* Buttons: the Wii Remote on its side, or with a Nunchuk, a Classic Controller or a GameCube one.
 * Which button does what can be changed (options.c); the D-pad and the sticks stay as they are.
 *
 * While notes are coming, the bare Remote's D-pad is the four note buttons, each where it is on a
 * PSP: up triangle, left square, down cross, right circle. */
#include <gccore.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wiiuse/wpad.h>
#include <psprecomp/hle.h>
#include "wii_host.h"

enum { SELECT = 0x1, START = 0x8, UP = 0x10, RIGHT = 0x20, DOWN = 0x40, LEFT = 0x80, L = 0x100, R = 0x200,
       TRIANGLE = 0x1000, CIRCLE = 0x2000, CROSS = 0x4000, SQUARE = 0x8000 };
#define ARROWS (uint32_t)(UP | DOWN | LEFT | RIGHT)

/* In the order of pads_does. */
static const uint32_t DOES[PAD_DOES] = {CIRCLE, CROSS, TRIANGLE, SQUARE, L, R, START, SELECT};
const char *const pads_does[PAD_DOES] = {"Circle (OK)", "Cross (back)", "Triangle", "Square", "L", "R (photo in Miku's Room)", "START (pause)", "SELECT"};

/* The bare Remote has a button for one of L and R: R takes the photos in Miku's Room. */
pad_kind pads_kinds[PAD_KINDS] = {
    {"Wii Remote on its side", "remote", 6, {{"2", WPAD_BUTTON_2}, {"1", WPAD_BUTTON_1}, {"A", WPAD_BUTTON_A}, {"B", WPAD_BUTTON_B},
        {"+", WPAD_BUTTON_PLUS}, {"-", WPAD_BUTTON_MINUS}},
     {WPAD_BUTTON_2, WPAD_BUTTON_1, WPAD_BUTTON_A, WPAD_BUTTON_B, 0, WPAD_BUTTON_MINUS, WPAD_BUTTON_PLUS, 0}, WPAD_BUTTON_MINUS, {0}},
    {"Wii Remote + Nunchuk", "nunchuk", 8, {{"A", WPAD_BUTTON_A}, {"B", WPAD_BUTTON_B}, {"1", WPAD_BUTTON_1}, {"2", WPAD_BUTTON_2},
        {"C", WPAD_NUNCHUK_BUTTON_C}, {"Z", WPAD_NUNCHUK_BUTTON_Z}, {"+", WPAD_BUTTON_PLUS}, {"-", WPAD_BUTTON_MINUS}},
     {WPAD_BUTTON_A, WPAD_BUTTON_B, WPAD_BUTTON_2, WPAD_BUTTON_1, WPAD_NUNCHUK_BUTTON_C, WPAD_NUNCHUK_BUTTON_Z, WPAD_BUTTON_PLUS, WPAD_BUTTON_MINUS}, WPAD_BUTTON_MINUS, {0}},
    {"Classic Controller", "classic", 10, {{"a", WPAD_CLASSIC_BUTTON_A}, {"b", WPAD_CLASSIC_BUTTON_B}, {"x", WPAD_CLASSIC_BUTTON_X}, {"y", WPAD_CLASSIC_BUTTON_Y},
        {"L", WPAD_CLASSIC_BUTTON_FULL_L}, {"R", WPAD_CLASSIC_BUTTON_FULL_R}, {"ZL", WPAD_CLASSIC_BUTTON_ZL}, {"ZR", WPAD_CLASSIC_BUTTON_ZR},
        {"+", WPAD_CLASSIC_BUTTON_PLUS}, {"-", WPAD_CLASSIC_BUTTON_MINUS}},
     {WPAD_CLASSIC_BUTTON_A, WPAD_CLASSIC_BUTTON_B, WPAD_CLASSIC_BUTTON_X, WPAD_CLASSIC_BUTTON_Y, WPAD_CLASSIC_BUTTON_FULL_L, WPAD_CLASSIC_BUTTON_FULL_R,
      WPAD_CLASSIC_BUTTON_PLUS, WPAD_CLASSIC_BUTTON_MINUS}, WPAD_CLASSIC_BUTTON_MINUS, {0}},
    {"GameCube controller", "gamecube", 8, {{"A", PAD_BUTTON_A}, {"B", PAD_BUTTON_B}, {"X", PAD_BUTTON_X}, {"Y", PAD_BUTTON_Y},
        {"L", PAD_TRIGGER_L}, {"R", PAD_TRIGGER_R}, {"Z", PAD_TRIGGER_Z}, {"START", PAD_BUTTON_START}},
     {PAD_BUTTON_A, PAD_BUTTON_B, PAD_BUTTON_X, PAD_BUTTON_Y, PAD_TRIGGER_L, PAD_TRIGGER_R, PAD_BUTTON_START, PAD_TRIGGER_Z}, PAD_TRIGGER_Z, {0}},
};
enum { REMOTE, NUNCHUK, CLASSIC, CUBE };

void pads_usual(void) { for (int k = 0; k < PAD_KINDS; k++) memcpy(pads_kinds[k].set, pads_kinds[k].usual, sizeof pads_kinds[k].set); }

/* The one that did `button` until now gets what `does` had. */
void pads_give(int kind, int does, uint32_t button) {
    uint32_t *set = pads_kinds[kind].set;
    for (int i = 0; i < PAD_DOES; i++) if (set[i] == button) set[i] = set[does];
    set[does] = button;
}

/* A stick pushed past halfway counts as the D-pad too. */
static uint32_t stick(int x, int y) { return (x > 50 ? RIGHT : x < -50 ? LEFT : 0) | (y > 50 ? UP : y < -50 ? DOWN : 0); }

/* What is held on one kind of controller, 0 if it is not there. */
static uint32_t held_on(int kind) {
    if (kind == CUBE) return PAD_ButtonsHeld(0);
    const WPADData *w = WPAD_Data(0);
    if (w->err != WPAD_ERR_NONE) return 0;
    return kind == (w->exp.type == WPAD_EXP_CLASSIC ? CLASSIC : w->exp.type == WPAD_EXP_NUNCHUK ? NUNCHUK : REMOTE) ? w->btns_h : 0;
}
static uint32_t arrows_on(int kind, uint32_t held) {
    const WPADData *w = WPAD_Data(0);
#define IF(button, arrow) (held & (button) ? (uint32_t)(arrow) : 0)
    switch (kind) {
    case REMOTE:        /* on its side its own up is left */
        return IF(WPAD_BUTTON_RIGHT, UP) | IF(WPAD_BUTTON_LEFT, DOWN) | IF(WPAD_BUTTON_UP, LEFT) | IF(WPAD_BUTTON_DOWN, RIGHT);
    case NUNCHUK:
        return IF(WPAD_BUTTON_UP, UP) | IF(WPAD_BUTTON_DOWN, DOWN) | IF(WPAD_BUTTON_LEFT, LEFT) | IF(WPAD_BUTTON_RIGHT, RIGHT) |
               (w->err == WPAD_ERR_NONE && w->exp.type == WPAD_EXP_NUNCHUK ?
                stick((int)w->exp.nunchuk.js.pos.x - w->exp.nunchuk.js.center.x, (int)w->exp.nunchuk.js.pos.y - w->exp.nunchuk.js.center.y) : 0);
    case CLASSIC:
        return IF(WPAD_CLASSIC_BUTTON_UP, UP) | IF(WPAD_CLASSIC_BUTTON_DOWN, DOWN) | IF(WPAD_CLASSIC_BUTTON_LEFT, LEFT) | IF(WPAD_CLASSIC_BUTTON_RIGHT, RIGHT);
    default:
        return IF(PAD_BUTTON_UP, UP) | IF(PAD_BUTTON_DOWN, DOWN) | IF(PAD_BUTTON_LEFT, LEFT) | IF(PAD_BUTTON_RIGHT, RIGHT) | stick(PAD_StickX(0), PAD_StickY(0));
    }
}
static uint32_t notes_for(uint32_t b) {
    return (b & ~ARROWS) | (b & UP ? TRIANGLE : 0) | (b & LEFT ? SQUARE : 0) | (b & DOWN ? CROSS : 0) | (b & RIGHT ? CIRCLE : 0);
}

void pads_start(void) {
    PAD_Init();
    WPAD_Init();
    WPAD_SetDataFormat(WPAD_CHAN_0, WPAD_FMT_BTNS_ACC);
}

/* For tests: "second:buttons in hex,..." each held for a twelfth of a second. */
static uint32_t scripted(uint32_t n) {
#ifdef WII_KEYS
    static const char *const keys = WII_KEYS;
    for (const char *p = keys; *p;) {
        char *end;
        const uint32_t at = (uint32_t)(strtod(p, &end) * 60), b = strtoul(end + 1, &end, 16);
        if (n >= at && n < at + 5) return b;
        p = *end ? end + 1 : end;
    }
#else
    (void)n;
#endif
    return 0;
}

static int leaving(void) {
    return (WPAD_ButtonsDown(0) & (WPAD_BUTTON_HOME | WPAD_CLASSIC_BUTTON_HOME)) != 0 || SYS_ResetButtonDown();
}

static int g_mark;
int pads_mark(void) { const int m = g_mark; g_mark = 0; return m; }

/* The Remote flicked: up triangle, left square, down cross, right circle.
 *
 * Up is away from the ground, however the Remote is held, and the way it first jumps is the way it
 * was flicked. The hand then stops and comes back, which feels like flicks too: for a moment after
 * one, the opposite way does not count, and then only what is nearly as strong does. */
#define FLICK_SHORT   8                 /* refreshes */
#define FLICK_BACK   14
#define FLICK_AFTER  26
const char *const pads_flicks[PAD_FLICKS] = {"off", "low", "medium", "high"};
static uint32_t flicked(void) {
    static const float ENOUGH[PAD_FLICKS] = {0, 1.2f, 0.75f, 0.5f};      /* g, past what it feels at rest */
    static float rest[3] = {0, 0, 1}, last_l, last_u, peak, sum_l, sum_u;
    static int held, since = 1000, seen;
    static uint32_t note;
    if (held > 0) held--;
    const WPADData *w = WPAD_Data(0);
    if (w->err != WPAD_ERR_NONE || w->exp.type == WPAD_EXP_CLASSIC) return 0;
    const float enough = ENOUGH[options_flick];
    const float d[3] = {w->gforce.x - rest[0], w->gforce.y - rest[1], w->gforce.z - rest[2]};
    const float across = sqrtf(rest[0] * rest[0] + rest[2] * rest[2]), all = sqrtf(across * across + rest[1] * rest[1]);
    const float up = all > 0.1f ? (d[0] * rest[0] + d[1] * rest[1] + d[2] * rest[2]) / all : d[2];
    const float left = across > 0.3f ? (d[0] * rest[2] - d[2] * rest[0]) / across : d[0];     /* its +x is to its left */
    const float size = sqrtf(left * left + up * up), same = left * last_l + up * last_u;
    /* It follows how the hand holds it, slowly while it moves. */
    const float follow = size < 0.25f ? 0.08f : size < 0.5f ? 0.02f : 0.01f / size;
    for (int i = 0; i < 3; i++) rest[i] += d[i] * follow;
    if (since < 1000) since++;
    int counts = 1;
    if (since <= FLICK_SHORT) {
        if (same > peak) peak = same;
        counts = 0;
    } else if (!seen) {
        counts = size >= enough;
        if (since < FLICK_AFTER && (size < 0.8f * peak || (since < FLICK_BACK && same < 0.3f * size))) counts = 0;
    }
    if (counts) {                       /* two refreshes tell the way better than one, if it starts gently */
        sum_l += left; sum_u += up;
        if (!seen && size < 1.5f) seen = 1;
        else {
            const float m = sqrtf(sum_l * sum_l + sum_u * sum_u) + 0.001f;
            note = fabsf(sum_l) > fabsf(sum_u) ? (sum_l < 0 ? CIRCLE : SQUARE) : (sum_u > 0 ? TRIANGLE : CROSS);
            last_l = sum_l / m; last_u = sum_u / m;
            peak = size;
            sum_l = sum_u = 0;
            seen = since = 0;
            held = 5;
            static int told;
            if (told++ < 200) printf("flick: %s, %d hundredths\n", note == CIRCLE ? "right" : note == SQUARE ? "left" : note == TRIANGLE ? "up" : "down", (int)(size * 100));
        }
    }
    return held > 0 ? note : 0;
}

/* Once a refresh. `notes`: they are coming, so not in the pause menu. Nonzero when the player wants
 * to leave. */
int pads_read(uint32_t n, int in_song, int notes) {
    static uint32_t marked;
    uint32_t b = scripted(n), marking = 0;
    if (notes) b = notes_for(b);        /* a test's arrows are the bare Remote's */
    PAD_ScanPads();
    WPAD_ScanPads();
    for (int k = 0; k < PAD_KINDS; k++) {
        const pad_kind *kind = &pads_kinds[k];
        const uint32_t held = held_on(k);
        uint32_t p = held || k == CUBE || k == NUNCHUK ? arrows_on(k, held) : 0;
        if (k == REMOTE && notes) p = notes_for(p);
        for (int i = 0; i < PAD_DOES; i++) {
            if (!kind->set[i] || !(held & kind->set[i])) continue;
            /* L, R and SELECT do nothing in a song: the marking button is free to mark there. */
            if (in_song && kind->set[i] == kind->mark && (DOES[i] & (L | R | SELECT))) marking = 1;
            else p |= DOES[i];
        }
        b |= p;
    }
    if (options_flick) {
        const uint32_t f = flicked();   /* always followed, so that it knows how the Remote is held */
#ifdef WII_FLICKLOG
        notes = 1;
#endif
        if (notes) b |= f;
    }
    if (marking && !marked) g_mark = 1;
    marked = marking;
    psp_ctrl_set(b, 128, 128);
    return leaving();
}

/* For the start screen, where every controller works the same: a press counts once. */
uint32_t pads_menu(uint32_t pressed[PAD_KINDS]) {
    static uint32_t before[PAD_KINDS], arrows_before;
    uint32_t menu = 0, arrows = 0;
    PAD_ScanPads();
    WPAD_ScanPads();
    for (int k = 0; k < PAD_KINDS; k++) {
        const uint32_t held = held_on(k);
        pressed[k] = held & ~before[k];
        before[k] = held;
        if (held || k == CUBE || k == NUNCHUK) arrows |= arrows_on(k, held);
    }
    const uint32_t a = arrows & ~arrows_before;
    arrows_before = arrows;
    menu |= (a & UP ? MENU_UP : 0) | (a & DOWN ? MENU_DOWN : 0) | (a & LEFT ? MENU_LEFT : 0) | (a & RIGHT ? MENU_RIGHT : 0);
    if ((pressed[REMOTE] & (WPAD_BUTTON_A | WPAD_BUTTON_2)) || (pressed[NUNCHUK] & WPAD_BUTTON_A) || (pressed[CLASSIC] & (WPAD_CLASSIC_BUTTON_A | WPAD_BUTTON_A)) || (pressed[CUBE] & PAD_BUTTON_A)) menu |= MENU_OK;
    if ((pressed[REMOTE] & (WPAD_BUTTON_B | WPAD_BUTTON_1)) || (pressed[NUNCHUK] & WPAD_BUTTON_B) || (pressed[CLASSIC] & (WPAD_CLASSIC_BUTTON_B | WPAD_BUTTON_B)) || (pressed[CUBE] & PAD_BUTTON_B)) menu |= MENU_BACK;
    if ((pressed[REMOTE] | pressed[NUNCHUK] | pressed[CLASSIC]) & WPAD_BUTTON_PLUS || (pressed[CLASSIC] & WPAD_CLASSIC_BUTTON_PLUS) || (pressed[CUBE] & PAD_BUTTON_START)) menu |= MENU_PLUS;
    if (leaving()) menu |= MENU_LEAVE;
    return menu;
}
