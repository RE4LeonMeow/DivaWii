/* Files read into, or written from, the game's own memory.
 *
 * It is at the PSP's addresses, which only the CPU knows: the SD card's hardware is given real ones.
 * Whole sectors go to it straight from where the caller has them, so a save written from there was
 * refused by a real Wii, and full of zeros in Dolphin, which says nothing. Every fread and fwrite
 * comes here first (the Makefile's --wrap), and those go by way of ordinary memory. */
#include <malloc.h>
#include <stdio.h>
#include <string.h>
#include <gccore.h>
#include "wii_host.h"

#define PIECE (32u * 1024u)

size_t __real_fread(void *p, size_t size, size_t n, FILE *f);
size_t __real_fwrite(const void *p, size_t size, size_t n, FILE *f);

#ifdef WII_SDTEST      /* 1: as it is, 2: without the way round. Both make the cache pass sectors on as a real
                        * card's layout does (Dolphin's never lines up with it), and tell what the card is given. */
unsigned g_dvmDefaultSectorsPerPage = 1;
unsigned g_dvmDefaultCachePages = 256;
static int is_games(const void *p) { return WII_SDTEST == 1 && (uint32_t)p < 0x80000000u; }
s32 __real_IOS_Ioctlv(s32 fd, s32 what, s32 in, s32 out, ioctlv *v);
s32 __wrap_IOS_Ioctlv(s32 fd, s32 what, s32 in, s32 out, ioctlv *v) {
    static int shown;
    uint32_t odd = 0, n = 0;
    for (int i = 0; i < in + out; i++) if (v[i].data && (uint32_t)v[i].data < 0x80000000u) { odd = (uint32_t)v[i].data; n = v[i].len; }
    const s32 r = __real_IOS_Ioctlv(fd, what, in, out, v);
    if (odd && shown++ < 12) printf("sd: GIVEN THE GAME'S %u bytes at %08X, answered %d\n", (unsigned)n, (unsigned)odd, (int)r);
    return r;
}
#else
static int is_games(const void *p) { return (uint32_t)p < 0x80000000u; }
#endif

#ifdef WII_KEYS                         /* a test compares them with what the card holds */
static void sum(const char *what, const uint8_t *p, size_t n) {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 16777619u;
    printf("files: %s %u bytes at %08X, sum %08X\n", what, (unsigned)n, (unsigned)p, (unsigned)h);
}
#else
#define sum(what, p, n) ((void)0)
#endif

size_t __wrap_fread(void *p, size_t size, size_t n, FILE *f) {
    if (!is_games(p) || !size || !n) return __real_fread(p, size, n, f);
    uint8_t *piece = memalign(32, PIECE);
    if (!piece) return 0;
    const size_t want = size * n;
    size_t done = 0;
    while (done < want) {
        const size_t ask = want - done < PIECE ? want - done : PIECE, got = __real_fread(piece, 1, ask, f);
        memcpy((uint8_t *)p + done, piece, got);
        done += got;
        if (got < ask) break;
    }
    free(piece);
    sum("read", p, done);
    return done / size;
}

size_t __wrap_fwrite(const void *p, size_t size, size_t n, FILE *f) {
    if (!is_games(p) || !size || !n) return __real_fwrite(p, size, n, f);
    uint8_t *piece = memalign(32, PIECE);
    if (!piece) return 0;
    const size_t want = size * n;
    size_t done = 0;
    while (done < want) {
        const size_t ask = want - done < PIECE ? want - done : PIECE;
        memcpy(piece, (const uint8_t *)p + done, ask);
        const size_t put = __real_fwrite(piece, 1, ask, f);
        done += put;
        if (put < ask) break;
    }
    free(piece);
    sum("wrote", p, done);
    return done / size;
}
