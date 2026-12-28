/* The game in English: its words are swapped as they reach the screen, and its pictures of words as
 * they are read from the SD card. The Japanese stays where it is.
 *
 * The words are lang\en.txt, and where they are swapped is the PC version's translation.c, which
 * says why each place. What is left out is what needs that version's own font: letters here take the
 * room the game gives them. The pictures come from tools/english.py, and archive.c puts them in. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <psprecomp/cpu.h>
#include <psprecomp/hle.h>
#include <psprecomp/mem.h>
#include "wii_host.h"

#define TEXT_DRAW    0x0883D598u
#define TEXT_QUEUE   0x08851CD8u
#define TEXT_SPRINTF 0x08815FF4u
#define TEXT_TICKER  0x08AF1C54u
#define TEXT_CENTRE  0x08ABF1B8u
#define QUEUE_COUNT      0x08C496E0u
#define QUEUE_BUFFER     0x08C492E0u
#define QUEUE_FIRST_TEXT 0x08C45F08u
#define BIGGER_QUEUE_BUFFER 16384u
#define FONT_SIZES 0x08B92314u          /* two 32-bit values a size */
#define SCREEN_MIDDLE 240.0f
#define AD_HOC_MIDDLE 238.0f
#define TIGHTEST (-1)                   /* pixels between letters that would not fit otherwise */

enum { A0 = 4, A1, A2, A3, T3 = 11 };

typedef struct { const char *original; uint32_t guest, center_at; int16_t center, middle; } entry;
#define TABLE 4096u                     /* a power of two, some four times the lines */
#define CENTRED 512u
static entry *g_table;
static uint32_t g_centred[CENTRED], g_queue_buffer;
static int g_on;

static uint32_t hash(const char *s) {
    uint32_t h = 2166136261u;
    for (; *s; s++) h = (h ^ (uint8_t)*s) * 16777619u;
    return h;
}
static const char *text_at(uint32_t addr) {
    const uint32_t off = (addr & PSP_ADDR_MASK) - PSP_RAM_BASE;
    if (off >= PSP_RAM_SIZE) return NULL;
    const char *s = (const char *)psp_mem_ptr(addr, 1);
    return s && memchr(s, 0, PSP_RAM_SIZE - off) ? s : NULL;
}
static entry *entry_of(const char *text) {
    for (uint32_t i = hash(text) % TABLE; g_table[i].original; i = (i + 1) % TABLE)
        if (!strcmp(g_table[i].original, text)) return &g_table[i];
    return NULL;
}
static uint32_t find(const char *text) {
    const entry *e = text ? entry_of(text) : NULL;
    return e ? e->guest : 0;
}

/* The next conversion in a printf format, or NULL. */
static const char *next_conversion(const char *f, char *conv) {
    for (; *f; f++) {
        if (*f != '%') continue;
        if (*++f == '%') continue;
        while (*f && strchr("-+ #0123456789.hlL", *f)) f++;
        if (!*f) return NULL;
        *conv = *f;
        return f + 1;
    }
    return NULL;
}
/* English has to take the same arguments, or the game would crash. */
static int same_conversions(const char *a, const char *b) {
    for (;;) {
        char ca = 0, cb = 0;
        a = next_conversion(a, &ca);
        b = next_conversion(b, &cb);
        if (!a || !b) return !a && !b;
        if (ca != cb) return 0;
    }
}

static int pairs(const char *p) { const uint8_t c = (uint8_t)*p; return ((c >= 0x81 && c <= 0x9F) || (c >= 0xE0 && c <= 0xFC)) && p[1]; }
/* What the game takes a text's width to be. */
static float room_of(const char *text, uint32_t size, int spacing, int *letters) {
    const float half = (float)psp_read32(FONT_SIZES + size * 8) / 2.0f;
    float room = 0;
    int n = 0;
    for (const char *p = text; *p; p++, n++) {
        if (pairs(p)) { room += half; p++; }
        room += half + (float)spacing;
    }
    if (letters) *letters = n;
    return room;
}

static void swap_words(int reg, const char *format, int may_grow) {
    char conv = 0;
    for (const char *f = format; reg <= T3 && (f = next_conversion(f, &conv)) != NULL; reg++) {
        if (strchr("eEfgG", conv)) break;
        if (conv != 's') continue;
        const char *arg = text_at(psp_cpu.r[reg]);
        const uint32_t word = find(arg);
        if (word && (may_grow || strlen(text_at(word)) <= strlen(arg))) psp_cpu.r[reg] = word;
    }
}

static void on_queue(void) {
    if (psp_read32(QUEUE_COUNT) == 0 && psp_read32(QUEUE_FIRST_TEXT) == QUEUE_BUFFER) psp_write32(QUEUE_FIRST_TEXT, g_queue_buffer);
    const char *format = text_at(psp_cpu.r[A2]);
    if (!format || !strchr(format, '%') || !strcmp(format, "%s")) return;     /* finished text waits for on_draw */
    swap_words(A3, format, 1);
    const uint32_t english = find(format);
    if (english) psp_cpu.r[A2] = english;
}

static void on_sprintf(void) {
    const char *format = text_at(psp_cpu.r[A1]);
    if (!format || !strchr(format, '%')) return;
    swap_words(A2, format, 0);
    const uint32_t english = find(format);
    if (english && strlen(text_at(english)) <= strlen(format)) psp_cpu.r[A1] = english;
}

static int centred(const char *text, int add) {
    const uint32_t h = hash(text) | 1;
    for (uint32_t i = h % CENTRED, tries = 0; tries < CENTRED; i = (i + 1) % CENTRED, tries++) {
        if (g_centred[i] == h) return 1;
        if (!g_centred[i]) { if (add) g_centred[i] = h; return 0; }
    }
    return 0;
}
static void on_centre(void) {
    const uint32_t english = find(text_at(psp_cpu.r[A0]));
    if (english) psp_cpu.r[A0] = english;
    const char *text = text_at(psp_cpu.r[A0]);
    if (text) centred(text, 1);
}

static void on_ticker(void) {
    const uint32_t line = psp_read32(psp_cpu.r[A0]), english = line ? find(text_at(line)) : 0;
    if (english) psp_write32(psp_cpu.r[A0], english);
}

static void on_draw(void) {
    const uint32_t from = psp_cpu.r[A1] & PSP_ADDR_MASK, size = psp_cpu.r[A2];
    const int spacing = (int32_t)psp_cpu.r[A3];
    const char *text = text_at(from);
    const entry *e = text ? entry_of(text) : NULL;
    if (!e) return;
    const char *english = text_at(e->guest);
    int letters;
    const float was = room_of(text, size, spacing, NULL), now = room_of(english, size, spacing, &letters);
    const float middle_off = psp_cpu.f[12] + was / 2.0f - SCREEN_MIDDLE;
    psp_cpu.r[A1] = e->guest;
    if (from == 0x08B717D8u || from == 0x08B717E8u || from == 0x08B717FCu) psp_cpu.f[12] = AD_HOC_MIDDLE - now / 2.0f;
    else if (e->middle) psp_cpu.f[12] = (float)e->middle - now / 2.0f;
    else if (e->center || e->center_at == from) psp_cpu.f[12] += (was - now) / 2.0f;
    else if (middle_off > -1.5f && middle_off < 1.5f) psp_cpu.f[12] = SCREEN_MIDDLE - now / 2.0f;
    else if (now > was && letters && !centred(english, 0)) {
        int closer = (int)((now - was) / (float)letters + 0.99f);
        if (spacing - closer < TIGHTEST) closer = spacing - TIGHTEST;
        if (closer > 0) psp_cpu.r[A3] = (uint32_t)(spacing - closer);
    }
}

void english_hook(uint32_t addr) {
    if (!g_on) return;
    if (addr == TEXT_DRAW) on_draw();
    else if (addr == TEXT_QUEUE) on_queue();
    else if (addr == TEXT_SPRINTF) on_sprintf();
    else if (addr == TEXT_TICKER) on_ticker();
    else if (addr == TEXT_CENTRE) on_centre();
}

/* Lines of "address = text", as translation.c's load_table reads them. */
static int load_words(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) { printf("english: no %s\n", path); return 0; }
    fseek(f, 0, SEEK_END);
    const uint32_t bytes = (uint32_t)ftell(f);
    rewind(f);
    g_table = calloc(TABLE, sizeof *g_table);
    g_queue_buffer = psp_sysmem_alloc(BIGGER_QUEUE_BUFFER, 1);
    uint32_t next = psp_sysmem_alloc(bytes, 1);     /* more than the words alone need */
    const uint32_t end = next + bytes;
    int loaded = 0, skipped = 0;
    char line[1024], joined[1024];
    while (g_table && g_queue_buffer && next && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = '\0';
        if (line[0] == '#' || !line[0]) continue;
        char *rest;
        const uint32_t addr = (uint32_t)strtoul(line, &rest, 16);
        const char *eq = strchr(rest, '='), *original = text_at(addr);
        if (*rest == '+' && original) {             /* two pieces that the game joins */
            const char *second = text_at((uint32_t)strtoul(rest + 1, NULL, 16));
            snprintf(joined, sizeof joined, "%s%s", original, second ? second : "");
            original = second ? strdup(joined) : NULL;
        }
        if (!eq || !original) { skipped++; continue; }
        const char *text = eq[1] == ' ' ? eq + 2 : eq + 1;
        const int center = text[0] == '^';          /* centred by hand; "^350|": around there */
        int middle = 0;
        if (center) {
            char *after;
            const long value = strtol(++text, &after, 10);
            if (after != text && *after == '|') { middle = (int)value; text = after + 1; }
        }
        const uint32_t size = (uint32_t)strlen(text) + 1;
        if (!same_conversions(original, text) || next + size > end || loaded >= (int)TABLE / 2) { skipped++; continue; }
        entry *known = entry_of(original);
        if (known) { if (center && !known->center) known->center_at = addr; continue; }
        memcpy(psp_mem_ptr(next, size), text, size);
        uint32_t i = hash(original) % TABLE;
        while (g_table[i].original) i = (i + 1) % TABLE;
        g_table[i] = (entry){original, next, 0, (int16_t)center, (int16_t)middle};
        next += size;
        loaded++;
    }
    fclose(f);
    printf("english: %d texts, %d lines skipped\n", loaded, skipped);
    return loaded > 0;
}

/* Once the game's program is in memory, and before it runs. */
void english_start(const char *folder) {
    char path[128];
    snprintf(path, sizeof path, "%s/words.txt", folder);
    g_on = load_words(path);
    snprintf(path, sizeof path, "%s/pictures.bin", folder);
    archive_patches(path);
}
