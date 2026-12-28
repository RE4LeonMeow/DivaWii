/* What can be chosen before the game starts: its language, and what each button does. Kept as plain
 * lines in options.txt, beside the program. */
#include <gccore.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "wii_host.h"

#define CHOOSE_WAIT 360                 /* refreshes to press a button in */
#define WHITE "\x1b[37;1m"
#define CYAN  "\x1b[36;1m"
#define GREY  "\x1b[37;0m"

int options_english;
int options_flick;
int options_debug;
static char g_path[128];
static void (*g_say)(const char *);

static void sayf(const char *f, ...) {
    char s[256];
    va_list v;
    va_start(v, f);
    vsnprintf(s, sizeof s, f, v);
    va_end(v);
    g_say(s);
}

static const char *name_of(const pad_kind *k, uint32_t button) {
    for (int i = 0; i < k->count; i++) if (k->button[i].bit == button) return k->button[i].name;
    return "nothing";
}

void options_load(const char *path) {
    snprintf(g_path, sizeof g_path, "%s", path);
    pads_usual();
    FILE *f = fopen(path, "rb");
    char line[128];
    int old = 1;                        /* from before R, not L, was the Remote's - */
    while (f && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = '\0';
        char *eq = strstr(line, " = ");
        if (!eq) continue;
        *eq = '\0';
        const char *value = eq + 3;
        if (!strcmp(line, "language")) options_english = !strcmp(value, "english");
        if (!strcmp(line, "debugging")) options_debug = !strcmp(value, "on");
        if (!strcmp(line, "flick")) {
            old = 0;
            options_flick = !strcmp(value, "on") ? PAD_FLICKS - 1 : 0;     /* it was only on or off once */
            for (int i = 0; i < PAD_FLICKS; i++) if (!strcmp(value, pads_flicks[i])) options_flick = i;
        }
        for (int k = 0; k < PAD_KINDS; k++) {
            const size_t n = strlen(pads_kinds[k].key);
            if (strncmp(line, pads_kinds[k].key, n) || line[n] != ' ') continue;
            const int does = atoi(line + n + 1);        /* numbered as in pads_does */
            if (does < 0 || does >= PAD_DOES) continue;
            pads_kinds[k].set[does] = 0;
            for (int i = 0; i < pads_kinds[k].count; i++)
                if (!strcmp(value, pads_kinds[k].button[i].name)) pads_kinds[k].set[does] = pads_kinds[k].button[i].bit;
        }
    }
    uint32_t *remote = pads_kinds[0].set;
    if (old && remote[4] && !remote[5]) { remote[5] = remote[4]; remote[4] = 0; }
    if (f) fclose(f);
    for (int k = 0; k < PAD_KINDS; k++)
        for (int i = 0; i < PAD_DOES; i++)
            if (pads_kinds[k].set[i] != pads_kinds[k].usual[i]) printf("options: %s: %s is %s\n", pads_kinds[k].name, pads_does[i], name_of(&pads_kinds[k], pads_kinds[k].set[i]));
}

static void save(void) {
    FILE *f = fopen(g_path, "wb");
    if (!f) { printf("options: cannot write %s\n", g_path); return; }
    fprintf(f, "language = %s\n", options_english ? "english" : "japanese");
    fprintf(f, "flick = %s\ndebugging = %s\n", pads_flicks[options_flick], options_debug ? "on" : "off");
    for (int k = 0; k < PAD_KINDS; k++)
        for (int i = 0; i < PAD_DOES; i++) fprintf(f, "%s %d = %s\n", pads_kinds[k].key, i, name_of(&pads_kinds[k], pads_kinds[k].set[i]));
    fclose(f);
}

static uint32_t next_press(uint32_t pressed[PAD_KINDS]) {
#ifdef WII_MENU                         /* a test: one letter every half second */
    static const char *p = WII_MENU;
    static int wait;
    VIDEO_WaitVSync();
    memset(pressed, 0, PAD_KINDS * sizeof *pressed);
    if (++wait % 30 || !*p) return 0;
    switch (*p++) {
    case 'a': return MENU_OK;
    case 'b': return MENU_BACK;
    case '+': return MENU_PLUS;
    case 'u': return MENU_UP;
    case 'd': return MENU_DOWN;
    case 'l': return MENU_LEFT;
    case 'z': pressed[PAD_KINDS - 1] = PAD_TRIGGER_Z; return 0;
    }
    return 0;
#else
    VIDEO_WaitVSync();
    return pads_menu(pressed);
#endif
}

static void row(int here, const char *name, const char *value) {
    sayf("  %s %s  %-28s %s\x1b[K\n", here ? CYAN : WHITE, here ? ">" : " ", name, value);
}

static int buttons_page(int kind) {
    pad_kind *k = &pads_kinds[kind];
    uint32_t pressed[PAD_KINDS];
    int at = 0;
    const char *note = "";
    for (int show = 1;;) {
        if (show) {
            sayf("\x1b[2J\n\n%s     Buttons: %s\n\n", CYAN, k->name);
            for (int i = 0; i < PAD_DOES; i++) row(i == at, pads_does[i], name_of(k, k->set[i]));
            sayf("\n%s     %s\n\n     A: change    B: back\n", GREY, note);
            sayf("     Two buttons swap when you pick one that is already used.\n");
            if (kind == 0) sayf("     While notes are coming, the D-pad is Triangle, Square,\n     Cross and Circle too, whatever is chosen here.\n");
            show = 0;
        }
        const uint32_t m = next_press(pressed);
        if (m & MENU_LEAVE) return 0;
        if (m & MENU_BACK) return 1;
        if (m & (MENU_UP | MENU_DOWN)) { at = (at + (m & MENU_UP ? PAD_DOES - 1 : 1)) % PAD_DOES; note = ""; show = 1; }
        if (!(m & MENU_OK)) continue;
        sayf("%s\n     Press the new button for %s now...\n", CYAN, pads_does[at]);
        note = "Nothing pressed on that controller, so nothing changed.";
        for (int i = 0; i < CHOOSE_WAIT; i++) {
            if (next_press(pressed) & MENU_LEAVE) return 0;
            int found = 0;
            for (int b = 0; b < k->count; b++)
                if (!found && (pressed[kind] & k->button[b].bit)) { pads_give(kind, at, k->button[b].bit); found = 1; }
            if (found) { note = "Changed!"; break; }
        }
        show = 1;
    }
}

static int options_page(void) {
    enum { LANGUAGE, FLICK, BUTTONS, USUAL = BUTTONS + PAD_KINDS, DEBUGGING, DONE, ROWS };
    uint32_t pressed[PAD_KINDS];
    int at = 0;
    const char *note = "";
    for (int show = 1;;) {
        if (show) {
            sayf("\x1b[2J\n\n%s     Options\n\n", CYAN);
            row(at == LANGUAGE, "Language", options_english ? "< English >" : "< Japanese >");
            row(at == FLICK, "Flick the Remote at notes", (const char *const[]){"< Off >     (not recommended)", "< Low >     (not recommended)", "< Medium >  (not recommended)", "< High >    (not recommended)"}[options_flick]);
            for (int k = 0; k < PAD_KINDS; k++) {
                char name[64];
                snprintf(name, sizeof name, "Buttons: %s", pads_kinds[k].name);
                row(at == BUTTONS + k, name, "");
            }
            row(at == USUAL, "Put all buttons back", "");
            row(at == DEBUGGING, "Debugging", options_debug ? "< On >" : "< Off >");
            row(at == DONE, "Done", "");
            sayf("\n%s     %s\n\n     D-pad: move    A: choose    B: done\n     (Hold a bare Wii Remote on its side.)\n", GREY, note);
            if (at == FLICK) sayf("\n     For fun: buttons still work and are more exact.\n     Point the Remote at the TV and flick it: up Triangle,\n     left Square, down Cross, right Circle.\n     High needs the smallest flick.\n");
            if (at == DEBUGGING) sayf("\n     On: leaving shows how fast the game ran,\n     and writes it to log.txt and frames.csv.\n");
            show = 0;
        }
        const uint32_t m = next_press(pressed);
        if (m & MENU_LEAVE) return 0;
        if (m & (MENU_BACK | MENU_PLUS)) return 1;
        if (m) { show = 1; note = ""; }
        if (m & (MENU_UP | MENU_DOWN)) at = (at + (m & MENU_UP ? ROWS - 1 : 1)) % ROWS;
        else if (at == LANGUAGE && (m & (MENU_OK | MENU_LEFT | MENU_RIGHT))) options_english = !options_english;
        else if (at == FLICK && (m & (MENU_OK | MENU_LEFT | MENU_RIGHT))) options_flick = (options_flick + (m & MENU_LEFT ? PAD_FLICKS - 1 : 1)) % PAD_FLICKS;
        else if (at == DEBUGGING && (m & (MENU_OK | MENU_LEFT | MENU_RIGHT))) options_debug = !options_debug;
        else if (m & MENU_OK) {
            if (at == DONE) return 1;
            if (at == USUAL) { pads_usual(); note = "All buttons are back to normal."; }
            else if (!buttons_page(at - BUTTONS)) return 0;
        }
    }
}

/* Under the middle of the big letters. */
#define MIDDLE 73                       /* twice the column */
static void middle(const char *colour, const char *text) {
    sayf("%s%*s%s\n", colour, (MIDDLE - (int)strlen(text)) / 2, "", text);
}

/* "A to start": returns 0 if the player would rather leave. */
int options_ask(void (*say)(const char *), const char *hello) {
    uint32_t pressed[PAD_KINDS];
    g_say = say;
    for (int show = 1;;) {
        if (show) {
            sayf("%s", "\x1b[2J");
            for (const char *p = hello; *p;) {          /* longer than one line of sayf */
                char part[200];
                snprintf(part, sizeof part, "%s", p);
                p += strlen(part);
                g_say(part);
            }
            middle(WHITE, "Miku is awake!");
            g_say("\n");
            middle(CYAN, "A  start        +  options");
            g_say("\n");
            middle(GREY, options_english ? "Language: English" : "Language: Japanese");
            middle(GREY, "(+ is START on a GameCube controller)");
            g_say("\n\n");
            middle(WHITE, "made by 4wu4");
            g_say("\n");
            show = 0;
        }
        const uint32_t m = next_press(pressed);
        if (m & MENU_LEAVE) return 0;
        if (m & MENU_OK) return 1;
        if (m & MENU_PLUS) {
            const int go_on = options_page();
            save();
            if (!go_on) return 0;
            show = 1;
        }
    }
}
