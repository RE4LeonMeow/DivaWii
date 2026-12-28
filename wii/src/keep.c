/* Vertices that stay the same are turned into the Wii's form once.
 *
 * Reading the game's vertices from MEM2 costs more than all else in a draw. Most of a stage never
 * changes: after a few frames the same, it becomes a display list in MEM1 that the GPU reads by
 * itself. What bones move is kept as the bones each vertex really has, floats the right way round.
 *
 * A few words of each are compared every time, all of them now and then. */
#include <gccore.h>
#include <ogc/lwp_heap.h>
#include <stdio.h>
#include <string.h>
#include <psprecomp/mem.h>
#include "wii_gx.h"

#define KEPT    2048u
#define ROOM    (3584u * 1024u)
#define QUICK   20u
#define SETTLED 6
#define RECHECK 15u

typedef struct {
    uint32_t at, vt, shape, white;      /* what it is */
    uint32_t quick, full, used, size, uses;
    uint16_t streak, changed;
    void *data;
} kept;
static kept g_kept[KEPT];
static heap_cntrl g_heap;
static int g_state;                     /* 0 not yet, 1 there is room, -1 there is none */
static uint32_t g_drawn, g_sent, g_made, g_changes, g_missed, g_full;
static uint32_t g_odd;

static struct { void *data; uint32_t frame; } g_old[512];
static uint32_t g_old_n;
static void drop_old(void) {
    uint32_t k = 0;
    for (uint32_t i = 0; i < g_old_n; i++) {
        if (gx_frame() > g_old[i].frame + 1) __lwp_heap_free(&g_heap, g_old[i].data);
        else g_old[k++] = g_old[i];
    }
    g_old_n = k;
}
/* The GPU may still be reading it. */
static int let_go(kept *k) {
    if (!k->data) return 1;
    if (g_old_n == 512) drop_old();
    if (g_old_n == 512) return 0;
    g_old[g_old_n].data = k->data;
    g_old[g_old_n++].frame = k->used;
    k->data = NULL;
    return 1;
}

void keep_start(void) {
    uint8_t *at = (uint8_t *)(((uint32_t)SYS_GetArena1Hi() & ~31u) - ROOM);
    g_state = -1;
    if ((uint8_t *)SYS_GetArena1Lo() + 1024 * 1024 > at) { printf("keep: no room\n"); return; }
    SYS_SetArena1Hi(at);
    if (__lwp_heap_init(&g_heap, at, ROOM, 32)) g_state = 1;
}

static void *room_for(uint32_t size) {
    for (int tries = 0; tries < 64; tries++) {
        drop_old();
        void *p = __lwp_heap_allocate(&g_heap, size);
        if (p) return p;
        kept *oldest = NULL;
        for (uint32_t i = 0; i < KEPT; i++)
            if (g_kept[i].data && g_kept[i].used + 30 < gx_frame() && (!oldest || g_kept[i].used < oldest->used)) oldest = &g_kept[i];
        if (!oldest || !let_go(oldest)) break;
    }
    g_full++;
    return NULL;
}

static uint32_t quick_sum(const uint32_t *p, uint32_t words) {
    const uint32_t step = words / QUICK | 1;
    uint32_t h = words;
    for (uint32_t i = 0; i < words; i += step) h = (h ^ p[i]) * 16777619u, h ^= h >> 13;
    return h;
}
static uint32_t full_sum(const uint32_t *p, uint32_t words) {
    uint32_t h = words;
    for (uint32_t i = 0; i < words; i++) h = ((h << 5 | h >> 27) ^ p[i]) * 16777619u;
    return h;
}

static uint32_t *put(uint32_t *o, uint32_t at, const keep_shape *s, uint32_t white) {
    *o++ = s->col_off >= 0 ? *(const uint32_t *)(at + (uint32_t)s->col_off) : white;
    if (s->textured) {
        *o++ = s->tex_off >= 0 ? psp_read32(at + (uint32_t)s->tex_off) : 0;
        *o++ = s->tex_off >= 0 ? psp_read32(at + (uint32_t)s->tex_off + 4) : 0;
    }
    return o;
}

/* The command, its count, and the vertices from the fourth byte on; zeros after them do nothing. */
static void make_list(kept *k, const keep_shape *s, uint8_t prim, uint32_t white) {
    const uint32_t bytes = s->count * (s->textured ? 24u : 16u), size = (3 + bytes + 31) & ~31u;
    uint8_t *d = room_for(size);
    if (!d) return;
    memset(d + size - 32, 0, 32);
    d[0] = prim | GX_VTXFMT0;
    d[1] = (uint8_t)(s->count >> 8);
    d[2] = (uint8_t)s->count;
    uint8_t *o = d + 3;
    for (uint32_t i = 0; i < s->count; i++) {
        const uint32_t at = s->at + i * (uint32_t)s->stride;
        uint32_t v[6];
        for (uint32_t c = 0; c < 3; c++) v[c] = psp_read32(at + (uint32_t)s->pos_off + c * 4);
        put(v + 3, at, s, white);
        const uint32_t n = s->textured ? 24 : 16;
        memcpy(o, v, n);
        o += n;
    }
    DCFlushRange(d, size);
    k->data = d; k->size = size;
    g_made++;
}

/* Each vertex: how many bones, its place, colour and texture place, then each bone and weight. */
static void make_skin(kept *k, const keep_shape *s, uint32_t white) {
    uint32_t words = 0;
    for (uint32_t i = 0; i < s->count; i++) {
        const uint32_t *w = (const uint32_t *)(s->at + i * (uint32_t)s->stride);
        words += s->textured ? 7 : 5;
        for (int b = 0; b < s->bones; b++) if (w[b]) words += 2;
    }
    const uint32_t size = (words * 4 + 31) & ~31u;
    uint32_t *d = room_for(size), *o = d;
    if (!d) return;
    for (uint32_t i = 0; i < s->count; i++) {
        const uint32_t at = s->at + i * (uint32_t)s->stride;
        const uint32_t *w = (const uint32_t *)at;
        uint32_t *n = o++;
        *n = 0;
        for (uint32_t c = 0; c < 3; c++) *o++ = psp_read32(at + (uint32_t)s->pos_off + c * 4);
        o = put(o, at, s, white);
        for (int b = 0; b < s->bones; b++) if (w[b]) { *o++ = (uint32_t)b * 48; *o++ = psp_read32((uint32_t)&w[b]); ++*n; }
    }
    k->data = d; k->size = size;
    g_made++;
}

__attribute__((optimize("O3", "fp-contract=fast")))
static void send_skin(const uint32_t *d, uint32_t count, int textured, const float *bone) {
    for (uint32_t i = 0; i < count; i++) {
        uint32_t n = d[0];
        const float *f = (const float *)d;
        const float x = f[1], y = f[2], z = f[3];
        const uint32_t *tail = d + 4;
        d += textured ? 7 : 5;
        __asm__ volatile("dcbt 0,%0" : : "r"(d + 16));
        float ox = 0, oy = 0, oz = 0;
        for (; n; n--, d += 2) {
            const float *B = (const float *)((const char *)bone + d[0]), w = ((const float *)d)[1];
            ox += w * (B[0] * x + B[3] * y + B[6] * z + B[9]);
            oy += w * (B[1] * x + B[4] * y + B[7] * z + B[10]);
            oz += w * (B[2] * x + B[5] * y + B[8] * z + B[11]);
        }
        wgPipe->F32 = ox; wgPipe->F32 = oy; wgPipe->F32 = oz;
        wgPipe->U32 = tail[0];
        if (textured) { wgPipe->U32 = tail[1]; wgPipe->U32 = tail[2]; }
    }
}

/* Bones gone wild would make a model vanish: the log should say so. */
static void check_skin(const uint32_t *d, int textured, uint32_t at, const float *bone) {
    if (!d[0]) return;
    const float *B = (const float *)((const char *)bone + d[textured ? 7 : 5]);
    float sum = 0;
    for (int i = 0; i < 12; i++) sum += B[i] < 0 ? -B[i] : B[i];
    if (!(sum < 1e6f) || sum == 0) if (g_odd++ < 40) printf("keep: frame %u, odd bone for %08X: sum %g\n", (unsigned)gx_frame(), (unsigned)at, sum);
}

/* Draws it if it is kept. If not, the caller has to. */
int keep_draw(const keep_shape *s, uint8_t prim, uint32_t vt, uint32_t white, const float *bone) {
    if (g_state != 1 || s->count < 16) return 0;
    const uint32_t shape = s->count | (uint32_t)prim << 16 | (uint32_t)s->textured << 31;
    if (s->col_off >= 0) white = 0;
    uint32_t i = (s->at >> 2) * 2654435761u >> 21, n = 0;
    kept *k = NULL, *spare = NULL;
    for (; n < 12; n++, i = (i + 1) % KEPT) {
        kept *q = &g_kept[i];
        if (q->at == s->at && q->vt == vt && q->shape == shape && q->white == white) { k = q; break; }
        if (!spare || q->used < spare->used) spare = q;
    }
    const uint32_t *p = (const uint32_t *)s->at, words = s->count * (uint32_t)s->stride / 4;
    if (!k) {
        if (!let_go(spare)) return 0;
        k = spare;
        memset(k, 0, sizeof *k);
        k->at = s->at; k->vt = vt; k->shape = shape; k->white = white;
    }
    const uint32_t quick = quick_sum(p, words);
    k->uses++;
    const int same = quick == k->quick;
    if (!same || (k->data && ((k->uses + (k->at >> 5)) & RECHECK) == 0 && full_sum(p, words) != k->full)) {
        if (k->data) { 
            g_changes++;
            if (same) {                 /* a few words of it changed, seen late: not again */
                if (g_missed++ < 40) printf("keep: %u vertices of kind %X at %08X changed unseen\n", (unsigned)s->count, (unsigned)vt, (unsigned)s->at);
                k->changed = 1000;
            }
            if (!let_go(k)) return 0;
        }
        k->quick = quick;
        k->streak = 0;
        if (k->changed < 1000) k->changed++;
    }
    k->used = gx_frame();
    if (!k->data) {
        g_sent += s->count;
        if (k->changed == 1000) return 0;
        /* What changed often before has to stay the same for longer. */
        const uint32_t settled = SETTLED + (k->changed > 3 ? 60u : 0u);
        if (k->streak < 1000) k->streak++;
        if (k->streak == settled / 2) k->full = full_sum(p, words);
        if (k->streak != settled) return 0;
        if (full_sum(p, words) != k->full) { k->streak = 0; k->changed++; return 0; }
        if (s->bones) make_skin(k, s, white); else make_list(k, s, prim, white);
        if (!k->data) { k->streak = 0; return 0; }
        g_sent -= s->count;
    }
    g_drawn += s->count;
    if (s->bones) {
        check_skin(k->data, s->textured, s->at, bone);
        GX_Begin(prim, GX_VTXFMT0, (u16)s->count);
        send_skin(k->data, s->count, s->textured, bone);
        GX_End();
    } else GX_CallDispList(k->data, k->size);
    return 1;
}

void keep_report(void) {
    uint32_t n = 0, bytes = 0;
    for (uint32_t i = 0; i < KEPT; i++) if (g_kept[i].data) { n++; bytes += g_kept[i].size; }
    printf("keep: %u in %u KB, made %u, changed after %u times (%u unseen), odd bones %u, no room %u times; vertices kept %u%%\n", (unsigned)n, (unsigned)(bytes / 1024),
           (unsigned)g_made, (unsigned)g_changes, (unsigned)g_missed, (unsigned)g_odd, (unsigned)g_full, (unsigned)(g_drawn + g_sent ? (uint64_t)g_drawn * 100 / ((uint64_t)g_drawn + g_sent) : 0));
}
