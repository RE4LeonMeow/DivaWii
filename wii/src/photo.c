/* A picture of the TV's as a PNG, for the photos the game lets a player take. Not compressed, which
 * keeps the wait short. */
#include <malloc.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <gccore.h>
#include "wii_host.h"

#define WIDEST 1100
static uint32_t g_crc_of[256], g_crc, g_a, g_b;

static void put(FILE *f, const uint8_t *p, size_t n) {
    for (size_t i = 0; i < n; i++) g_crc = g_crc_of[(g_crc ^ p[i]) & 0xFF] ^ g_crc >> 8;
    fwrite(p, 1, n, f);
}
static void number(FILE *f, uint32_t v) { fwrite(&v, 1, 4, f); }     /* the Wii's order is a PNG's */
static void begin(FILE *f, const char *kind, uint32_t size) { number(f, size); g_crc = ~0u; put(f, (const uint8_t *)kind, 4); }
static void end(FILE *f) { number(f, ~g_crc); }
static uint8_t clamp(int v) { return v < 0 ? 0 : v > 255 ? 255 : (uint8_t)v; }

/* `fb` holds two pixels in four bytes, Y Cb Y Cr; `rows` of them are the PSP's screen, whose dots are
 * not square on the TV: the picture is made as wide as it looks. */
static int write_png(const char *path, const uint8_t *fb, int across, int rows) {
    static uint8_t row[1 + WIDEST * 3];
    static uint32_t line[720 / 2 + 1];
    const int w = rows * 480 / 272 < WIDEST ? rows * 480 / 272 : WIDEST;
    const uint32_t size = 1 + (uint32_t)w * 3;
    FILE *f = fopen(path, "wb");
    if (!f) return 0;
    char *room = memalign(32, 64 * 1024);
    if (room) setvbuf(f, room, _IOFBF, 64 * 1024);
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t c = i;
        for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ c >> 1 : c >> 1;
        g_crc_of[i] = c;
    }
    fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
    const uint32_t shape[2] = {(uint32_t)w, (uint32_t)rows};
    begin(f, "IHDR", 13);
    put(f, (const uint8_t *)shape, 8);
    put(f, (const uint8_t *)"\x08\x02\0\0\0", 5);
    end(f);
    begin(f, "IDAT", 2 + (uint32_t)rows * (5 + size) + 4);
    put(f, (const uint8_t *)"\x78\x01", 2);
    g_a = 1; g_b = 0;
    row[0] = 0;
    for (int y = 0; y < rows; y++) {
        const uint32_t *in = (const uint32_t *)(fb + y * across * 2);   /* uncached: read once */
        for (int x = 0; x < across / 2; x++) line[x] = in[x];
        const uint8_t *dots = (const uint8_t *)line;
        for (int x = 0; x < w; x++) {
            const int at = (x * 2 + 1) * across * 128 / w - 128, left = at < 0 ? 0 : at >> 8, part = at < 0 ? 0 : at & 255;
            const int right = left + 1 < across ? left + 1 : left;
            const int l = 298 * ((dots[left * 2] * (256 - part) + dots[right * 2] * part) / 256 - 16);
            const int cb = dots[(left & ~1) * 2 + 1] - 128, cr = dots[(left & ~1) * 2 + 3] - 128;
            row[1 + x * 3] = clamp((l + 409 * cr + 128) >> 8);
            row[2 + x * 3] = clamp((l - 100 * cb - 208 * cr + 128) >> 8);
            row[3 + x * 3] = clamp((l + 516 * cb + 128) >> 8);
        }
        const uint8_t block[5] = {y == rows - 1, (uint8_t)size, (uint8_t)(size >> 8), (uint8_t)~size, (uint8_t)(~size >> 8)};
        put(f, block, 5);
        put(f, row, size);
        for (uint32_t i = 0; i < size; i++) { g_a += row[i]; g_b += g_a; }
        g_a %= 65521u; g_b %= 65521u;
    }
    const uint32_t check = g_b << 16 | g_a;
    put(f, (const uint8_t *)&check, 4);
    end(f);
    begin(f, "IEND", 0);
    end(f);
    const int bad = ferror(f);
    const int closed = fclose(f) == 0;
    free(room);
    if (bad || !closed) { remove(path); return 0; }
    return 1;
}

void photo_save(const char *folder, const void *fb, int across, int first, int rows) {
    static int n;
    char path[160];
    struct stat st;
    mkdir(folder, 0777);
    do snprintf(path, sizeof path, "%s/miku%03d.png", folder, ++n); while (n < 9999 && stat(path, &st) == 0);
    const uint64_t began = wii_now_us();
    const int ok = write_png(path, (const uint8_t *)fb + first * across * 2, across, rows);
    printf("photo: %s %s in %u ms\n", path, ok ? "saved" : "COULD NOT BE SAVED", (unsigned)((wii_now_us() - began) / 1000));
}
