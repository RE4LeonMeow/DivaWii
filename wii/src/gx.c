/* The Wii's side of the picture: the TV, textures and the state of a draw. ge_gx.inc, inside
 * psprecomp's display list reader, sends the vertices.
 *
 * The game's two buffers are one here: it always draws a whole frame and then shows it. */
#include <math.h>
#include <malloc.h>
#include <ogc/lwp_heap.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <psprecomp/mem.h>
#include "wii_gx.h"
#include "wii_threads.h"

#define FIFO_SIZE  (1024u * 1024u)
#define PSP_W 480
#define PSP_H 272

static GXRModeObj *g_mode;
static void *g_xfb[3];
static int g_next, g_drawn, g_stopped;
static uint32_t g_frame = 1;
static f32 g_vx, g_vy, g_vw, g_vh;     /* where the PSP's screen is in the picture */

/* ---- frames ---------------------------------------------------------------- */

static KMutex g_done_m;
static volatile int g_busy;
static void *volatile g_show;
static uint32_t g_began;
static volatile uint32_t g_gpu_us;
static KThrQueue g_wait;

static void on_done(void) {
    VIDEO_SetNextFramebuffer(g_show);
    VIDEO_Flush();
    g_gpu_us = (uint32_t)wii_now_us() - g_began;
    g_busy = 0;
    KThrQueueUnblockAllByValue(&g_wait, 1);
}
static void wait_gpu(void) {
    const uint32_t level = IRQ_Disable();
    while (g_busy) KThrQueueBlock(&g_wait, 1);
    IRQ_Restore(level);
}
uint32_t gx_frame(void) { return g_frame; }
uint32_t gx_gpu_us(void) { return g_gpu_us; }

void gx_start(GXRModeObj *mode) {
    (void)g_done_m;
    g_mode = mode;
    for (int i = 0; i < 3; i++) {
        g_xfb[i] = MEM_K0_TO_K1(SYS_AllocateFramebuffer(mode));
        VIDEO_ClearFrameBuffer(mode, g_xfb[i], COLOR_BLACK);
    }
    void *fifo = MEM_K0_TO_K1(memalign(32, FIFO_SIZE));
    memset(fifo, 0, FIFO_SIZE);
    GX_Init(fifo, FIFO_SIZE);
    GX_SetDrawDoneCallback(on_done);
    GX_SetCopyClear((GXColor){0, 0, 0, 255}, 0);
    GX_SetPixelFmt(mode->aa ? GX_PF_RGB565_Z16 : GX_PF_RGB8_Z24, GX_ZC_LINEAR);
    const u32 lines = GX_SetDispCopyYScale(GX_GetYScaleFactor(mode->efbHeight, mode->xfbHeight));
    GX_SetDispCopySrc(0, 0, mode->fbWidth, mode->efbHeight);
    GX_SetDispCopyDst(mode->fbWidth, lines);
    GX_SetCopyFilter(mode->aa, mode->sample_pattern, GX_TRUE, mode->vfilter);
    GX_SetFieldMode(mode->field_rendering, mode->viHeight == 2 * mode->xfbHeight ? GX_ENABLE : GX_DISABLE);
    GX_SetDispCopyGamma(GX_GM_1_0);

    /* The PSP's screen is all but 16:9. On a 4:3 TV it gets bars. */
    g_vw = mode->fbWidth;
    g_vh = CONF_GetAspectRatio() == CONF_ASPECT_16_9 ? mode->efbHeight : mode->efbHeight * 3.0f / 4.0f;
    g_vx = 0;
    g_vy = (mode->efbHeight - g_vh) / 2;
    GX_SetViewport(g_vx, g_vy, g_vw, g_vh, 0, 1);
    GX_SetScissor(0, 0, mode->fbWidth, mode->efbHeight);
    GX_SetClipMode(GX_CLIP_ENABLE);

    GX_ClearVtxDesc();
    GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
    GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
    GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
    GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    GX_SetNumChans(1);
    GX_SetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHTNULL, GX_DF_NONE, GX_AF_NONE);
    GX_SetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_TEXMTX0);
    GX_SetNumIndStages(0);
    GX_SetZCompLoc(GX_TRUE);
    GX_SetAlphaUpdate(GX_FALSE);
    GX_SetDither(GX_FALSE);
    GX_InvVtxCache();
    GX_InvalidateTexAll();
    g_show = g_xfb[2];
    keep_start();
}

/* What to do about a picture that looks wrong: keep it, and what made it. The TV's format: two
 * pixels in four bytes, Y Cb Y Cr. tools/shot.py turns it into a PNG. */
static const char *g_shot;
int gx_listing;
void gx_shot(const char *folder) { if (!g_shot && !gx_listing) g_shot = folder; }
static const char *volatile g_photo;
void gx_photo(const char *folder) { g_photo = folder; }
int gx_photo_waits(void) { return g_photo != NULL; }
static void save_photo(void) {
    wait_gpu();
    const int first = (int)(g_vy * g_mode->xfbHeight / g_mode->efbHeight), rows = (int)(g_vh * g_mode->xfbHeight / g_mode->efbHeight);
    photo_save(g_photo, g_show, g_mode->fbWidth, first, rows);
    g_photo = NULL;
}
static void save_shot(void) {
    static int n;
    char path[160];
    wait_gpu();
    snprintf(path, sizeof path, "%s/shot%d_%dx%d.yuv", g_shot, ++n, g_mode->fbWidth, g_mode->xfbHeight);
    FILE *f = fopen(path, "wb");
    if (f) {
        /* Uncached memory: a line at a time through a buffer. */
        static uint32_t line[720 / 2];
        for (int y = 0; y < g_mode->xfbHeight; y++) {
            const uint32_t *in = (const uint32_t *)((const uint8_t *)g_show + y * g_mode->fbWidth * 2);
            for (int x = 0; x < g_mode->fbWidth / 2; x++) line[x] = in[x];
            fwrite(line, 2, g_mode->fbWidth, f);
        }
        fclose(f);
    }
    printf("shot %d: frame %u\n", n, (unsigned)g_frame);
    g_shot = NULL;
}

void gx_begin_draws(void) {
    if (g_drawn) return;
    g_drawn = 1;
    if (g_shot) { gx_listing = 1; printf("draws of frame %u:\n", (unsigned)g_frame); }
    wait_gpu();                        /* one frame behind at most */
    GX_SetCurrentGXThread();
    GX_InvVtxCache();
    GX_InvalidateTexAll();
}

void gx_flip(void) {
    if (!g_drawn || g_stopped) return;
    g_drawn = 0;
    GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
    GX_SetColorUpdate(GX_TRUE);
    GX_CopyDisp(g_xfb[g_next], GX_FALSE);
    g_show = g_xfb[g_next];
    g_next = (g_next + 1) % 3;
    g_busy = 1;
    g_began = (uint32_t)wii_now_us();
    GX_SetDrawDone();
    if (gx_listing) { gx_listing = 0; save_shot(); }
    if (g_photo) save_photo();
    g_frame++;
}
void gx_stop(void) { wait_gpu(); g_stopped = 1; }

/* ---- textures ---------------------------------------------------------------
 *
 * All the game's are 8 bits a pixel with a palette of 32-bit colours, which the Wii has too but
 * for the palette's colours, of 16 bits. Anything else is decoded to 32-bit colours. A texture is
 * kept until its pixels change or the room is wanted. */
#define TEXTURES  1024u
#define TLUTS     256u
#define ROOM      (19u * 1024u * 1024u)
#define SAMPLES   64u              /* of one look; four different ones take turns */
#define LOOKS     4u

typedef struct {
    uint32_t addr, key, sum[LOOKS], size, used, seen;
    void *data;
} texture;
typedef struct { uint32_t key, used, clear; uint16_t *data; } palette;
static texture g_tex[TEXTURES];
static palette g_pal[TLUTS];
static heap_cntrl g_heap;
static int g_heap_ready, g_fresh;
static uint32_t g_loaded_pal, g_made, g_made_bytes, g_no_room;
uint32_t gx_odd;

static struct { void *data; uint32_t frame; } g_old[256];     /* replaced, but the GPU may still read them */
static uint32_t g_old_n;

static void drop_old(int all) {
    uint32_t k = 0;
    for (uint32_t i = 0; i < g_old_n; i++) {
        if (all || g_frame > g_old[i].frame + 1) __lwp_heap_free(&g_heap, g_old[i].data);
        else g_old[k++] = g_old[i];
    }
    g_old_n = k;
}
static void let_go(texture *t) {
    if (!t->data) return;
    if (g_old_n == 256) { wait_gpu(); drop_old(1); }
    g_old[g_old_n].data = t->data;
    g_old[g_old_n++].frame = t->used;
    t->data = NULL;
}
static void *room_for(uint32_t size) {
    if (!g_heap_ready) {
        /* From the top of MEM2: the C heap grows from the other end. */
        uint8_t *at = (uint8_t *)(((uint32_t)SYS_GetArena2Hi() & ~31u) - ROOM);
        if ((uint8_t *)SYS_GetArena2Lo() > at) { printf("gx: no room for textures\n"); abort(); }
        SYS_SetArena2Hi(at);
        if (!__lwp_heap_init(&g_heap, at, ROOM, 32)) { printf("gx: no room for textures\n"); abort(); }
        g_heap_ready = 1;
    }
    for (int tries = 0; tries < 200; tries++) {
        drop_old(0);
        void *p = __lwp_heap_allocate(&g_heap, size);
        if (p) return p;
        texture *oldest = NULL;
        for (uint32_t i = 0; i < TEXTURES; i++)
            if (g_tex[i].data && g_tex[i].used + 1 < g_frame && (!oldest || g_tex[i].used < oldest->used)) oldest = &g_tex[i];
        if (!oldest) break;
        let_go(oldest);
    }
    g_no_room++;
    return NULL;
}

static uint32_t sum_of(uint32_t addr, uint32_t bytes, uint32_t look) {
    const uint32_t words = bytes / 4, step = words > SAMPLES ? words / SAMPLES | 1 : 1;
    const uint32_t *p = (const uint32_t *)addr;
    uint32_t h = bytes;
    for (uint32_t i = look * step / LOOKS; i < words; i += step) h = (h ^ p[i]) * 16777619u, h ^= h >> 13;
    return h;
}

static void make_ci8(const psp_draw_state *st, uint8_t *out, int w, int h) {
    const uint32_t blocks = (uint32_t)st->tex_bw / 16;
    for (int y = 0; y < h; y += 4)
        for (int x = 0; x < w; x += 8)
            for (int r = 0; r < 4; r++, out += 8) {
                const uint32_t yy = (uint32_t)(y + r), xx = (uint32_t)x;
                const uint8_t *in = (const uint8_t *)st->tex_addr + (st->tex_swizzle
                    ? ((yy >> 3) * blocks + (xx >> 4)) * 128 + (yy & 7) * 16 + (xx & 15) : yy * (uint32_t)st->tex_bw + xx);
                ((uint32_t *)out)[0] = ((const uint32_t *)in)[0];
                ((uint32_t *)out)[1] = ((const uint32_t *)in)[1];
            }
}
static void make_rgba8(const psp_draw_state *st, uint8_t *out, int w, int h) {
    for (int y = 0; y < h; y += 4)
        for (int x = 0; x < w; x += 4, out += 64)
            for (int i = 0; i < 16; i++) {
                const uint32_t c = psp_tex_fetch(st, x + (i & 3), y + (i >> 2));     /* ABGR */
                out[i * 2] = (uint8_t)(c >> 24); out[i * 2 + 1] = (uint8_t)c;
                out[32 + i * 2] = (uint8_t)(c >> 8); out[33 + i * 2] = (uint8_t)(c >> 16);
            }
}

static palette *get_palette(const psp_draw_state *st, uint32_t clut_id) {
    const uint32_t key = (clut_id ^ (uint32_t)(st->clut_fmt | st->clut_shift << 2 | st->clut_mask << 8 | st->clut_start << 16) * 2654435761u) | 1;
    palette *p = NULL, *oldest = &g_pal[0];
    for (uint32_t i = 0; i < TLUTS; i++) {
        if (g_pal[i].key == key) { p = &g_pal[i]; break; }
        if (g_pal[i].used < oldest->used) oldest = &g_pal[i];
    }
    if (!p) {
        p = oldest;
        if (!p->data) p->data = memalign(32, 512);
        else if (p->used + 1 >= g_frame) wait_gpu();
        p->key = key;
        p->clear = 0;
        uint32_t c[256];
        for (uint32_t i = 0; i < 256; i++) {
            const uint32_t e = ((i >> st->clut_shift) & (uint32_t)st->clut_mask) | ((uint32_t)st->clut_start << 4);
            const uint8_t *q = st->clut + (e & 255) * 4, *s = st->clut + (e & 511) * 2;
            c[i] = st->clut_fmt == 3 ? (uint32_t)q[0] | (uint32_t)q[1] << 8 | (uint32_t)q[2] << 16 | (uint32_t)q[3] << 24
                                     : psp_color_expand((uint32_t)s[0] | (uint32_t)s[1] << 8, st->clut_fmt);
            if (c[i] >> 24 < 255) p->clear = 1;
        }
        for (int i = 0; i < 256; i++) {
            const uint32_t r = c[i] & 255, g = c[i] >> 8 & 255, b = c[i] >> 16 & 255, a = c[i] >> 24;
            p->data[i] = (uint16_t)(!p->clear ? r >> 3 << 11 | g >> 2 << 5 | b >> 3
                                    : a >= 240 ? 0x8000 | r >> 3 << 10 | g >> 3 << 5 | b >> 3
                                               : (a + 16) * 7 / 255 << 12 | r >> 4 << 8 | g >> 4 << 4 | b >> 4);
        }
        DCFlushRange(p->data, 512);
        g_loaded_pal = 0;
    }
    p->used = g_frame;
    return p;
}

int gx_texture(const psp_draw_state *st, uint32_t clut_id) {
    if (!st->tex_enable || st->clear || st->tex_bw <= 0) return 0;
    const int w = st->tex_w, h = st->tex_h, ci = st->tex_fmt == PSP_TPSM_T8;
    const uint32_t a = st->tex_addr & 0x3FFFFFFF;
    if (w > 1024 || h > 1024 || !((a >= 0x08800000u && a < 0x0A000000u) || (a >= 0x04000000u && a < 0x04200000u))) { gx_odd++; return 0; }

    static const uint8_t BITS[16] = {16, 16, 16, 32, 4, 8, 16, 32, 4, 8, 8};
    uint32_t key = (uint32_t)(w | h << 11) ^ (uint32_t)st->tex_bw << 20 ^ (uint32_t)(st->tex_fmt | st->tex_swizzle << 4) << 27;
    if (!ci && st->tex_fmt >= PSP_TPSM_T4 && st->tex_fmt <= PSP_TPSM_T32) key ^= clut_id;
    uint32_t i = ((a >> 4) * 2654435761u ^ key * 16777619u) % TEXTURES, n = 0;
    texture *t = NULL, *spare = NULL;
    for (; n < 16; n++, i = (i + 1) % TEXTURES) {
        texture *q = &g_tex[i];
        if (q->addr == a && q->key == key) { t = q; break; }
        if (!spare || q->used < spare->used) spare = q;
    }
    if (!t) { t = spare; let_go(t); t->addr = a; t->key = key; t->seen = 0; }
    if (t->seen != g_frame || !t->data) {
        const uint32_t bytes = (uint32_t)(st->tex_bw < w ? w : st->tex_bw) * (uint32_t)h * BITS[st->tex_fmt] / 8, look = g_frame % LOOKS;
        t->seen = g_frame;
        if (!t->data || sum_of(a, bytes, look) != t->sum[look]) {
            const int tw = (w + 7) & ~7, th = (h + 3) & ~3;
            let_go(t);
            for (uint32_t l = 0; l < LOOKS; l++) t->sum[l] = sum_of(a, bytes, l);
            t->size = GX_GetTexBufferSize((u16)tw, (u16)th, ci ? GX_TF_CI8 : GX_TF_RGBA8, GX_FALSE, 0);
            t->data = room_for(t->size);
            if (!t->data) return 0;
            if (ci) make_ci8(st, t->data, tw, th); else make_rgba8(st, t->data, tw, th);
            DCFlushRange(t->data, t->size);
            g_made++; g_made_bytes += t->size;
            g_fresh = 1;
        }
    }
    t->used = g_frame;
    if (g_fresh) { GX_InvalidateTexAll(); g_fresh = 0; }

    GXTexObj o;
    const u8 wu = st->tex_clamp_u ? GX_CLAMP : GX_REPEAT, wv = st->tex_clamp_v ? GX_CLAMP : GX_REPEAT;
    if (ci) {
        palette *p = get_palette(st, clut_id);
        if (g_loaded_pal != p->key) {
            GXTlutObj l;
            GX_InitTlutObj(&l, p->data, p->clear ? GX_TL_RGB5A3 : GX_TL_RGB565, 256);
            GX_LoadTlut(&l, GX_TLUT0);
            g_loaded_pal = p->key;
        }
        GX_InitTexObjCI(&o, t->data, (u16)w, (u16)h, GX_TF_CI8, wu, wv, GX_FALSE, GX_TLUT0);
    } else {
        GX_InitTexObj(&o, t->data, (u16)w, (u16)h, GX_TF_RGBA8, wu, wv, GX_FALSE);
    }
    GX_InitTexObjFilterMode(&o, st->tex_min_linear ? GX_LINEAR : GX_NEAR, st->tex_mag_linear ? GX_LINEAR : GX_NEAR);
    GX_LoadTexObj(&o, GX_TEXMAP0);
    return 1;
}

/* ---- the state of a draw ----------------------------------------------------- */

void gx_ortho(void) {
    Mtx44 p;
    Mtx m;
    memset(p, 0, sizeof p);
    p[0][0] = 2.0f / PSP_W; p[0][3] = -1;
    p[1][1] = -2.0f / PSP_H; p[1][3] = 1;
    p[2][2] = 1.0f / 65535.0f; p[2][3] = -1; p[3][3] = 1;
    GX_LoadProjectionMtx(p, GX_ORTHOGRAPHIC);
    guMtxIdentity(m);
    GX_LoadPosMtxImm(m, GX_PNMTX0);
}

static u8 blend_factor(int code, int source, uint32_t fix) {
    switch (code) {
    case 0: return source ? GX_BL_DSTCLR : GX_BL_SRCCLR;
    case 1: return source ? GX_BL_INVDSTCLR : GX_BL_INVSRCCLR;
    case 2: case 6: return GX_BL_SRCALPHA;
    case 3: case 7: return GX_BL_INVSRCALPHA;
    case 4: case 8: return GX_BL_DSTALPHA;
    case 5: case 9: return GX_BL_INVDSTALPHA;
    default:
        fix &= 0xFFFFFF;
        if (fix != 0 && fix != 0xFFFFFF) gx_odd++;
        return (fix & 255) + (fix >> 8 & 255) + (fix >> 16) > 382 ? GX_BL_ONE : GX_BL_ZERO;
    }
}

void gx_state(const psp_draw_state *st, int textured) {
    static const u8 FUNC[8] = {GX_NEVER, GX_ALWAYS, GX_EQUAL, GX_NEQUAL, GX_LESS, GX_LEQUAL, GX_GREATER, GX_GEQUAL};

    int x0 = st->sc_x0, y0 = st->sc_y0, x1 = st->sc_x1 + 1, y1 = st->sc_y1 + 1;
    if (x1 > PSP_W) x1 = PSP_W;
    if (y1 > PSP_H) y1 = PSP_H;
    if (x0 >= x1 || y0 >= y1) x1 = x0, y1 = y0;
    const int l = (int)(g_vx + x0 * g_vw / PSP_W), t = (int)(g_vy + y0 * g_vh / PSP_H);
    GX_SetScissor((u32)l, (u32)t, (u32)((int)(g_vx + x1 * g_vw / PSP_W) - l), (u32)((int)(g_vy + y1 * g_vh / PSP_H) - t));

    /* Clear mode names what it writes. Alpha is the game's stencil, which nothing here has. */
    GX_SetColorUpdate(!st->clear || st->clear_color);
    if (st->clear) GX_SetZMode(GX_TRUE, GX_ALWAYS, st->clear_depth ? GX_TRUE : GX_FALSE);
    else GX_SetZMode(st->ztest ? GX_TRUE : GX_FALSE, FUNC[st->zfunc & 7], st->zwrite ? GX_TRUE : GX_FALSE);

    /* What is clockwise on the screen is the front, to the Wii. */
    GX_SetCullMode(st->cull == PSP_CULL_NONE ? GX_CULL_NONE : st->cull == PSP_CULL_CW ? GX_CULL_FRONT : GX_CULL_BACK);

    if (!st->blend || st->clear) GX_SetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR);
    else if (st->blend_op == 2) GX_SetBlendMode(GX_BM_SUBTRACT, GX_BL_ONE, GX_BL_ONE, GX_LO_CLEAR);
    else {
        if (st->blend_op) gx_odd++;
        GX_SetBlendMode(GX_BM_BLEND, blend_factor(st->blend_src, 1, st->blend_sfix), blend_factor(st->blend_dst, 0, st->blend_dfix), GX_LO_CLEAR);
    }

    if (st->atest && !st->clear) {
        GX_SetZCompLoc(GX_FALSE);
        GX_SetAlphaCompare(FUNC[st->atest_func & 7], (u8)st->atest_ref, GX_AOP_AND, GX_ALWAYS, 0);
    } else {
        GX_SetZCompLoc(GX_TRUE);
        GX_SetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
    }

    GX_SetNumTevStages(1);
    if (!textured) {
        GX_SetNumTexGens(0);
        GX_SetVtxDesc(GX_VA_TEX0, GX_NONE);
        GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
        GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
        return;
    }
    GX_SetNumTexGens(1);
    GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
    const u8 scale = st->tex_double ? GX_CS_SCALE_2 : GX_CS_SCALE_1;
    switch (st->tex_func) {
    case 0: GX_SetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_TEXC, GX_CC_RASC, GX_CC_ZERO); break;
    case 1: GX_SetTevColorIn(GX_TEVSTAGE0, GX_CC_RASC, GX_CC_TEXC, st->tex_alpha ? GX_CC_TEXA : GX_CC_ONE, GX_CC_ZERO); break;
    case 2:
        GX_SetTevColor(GX_TEVREG0, (GXColor){(u8)st->tex_env, (u8)(st->tex_env >> 8), (u8)(st->tex_env >> 16), 255});
        GX_SetTevColorIn(GX_TEVSTAGE0, GX_CC_RASC, GX_CC_C0, GX_CC_TEXC, GX_CC_ZERO); break;
    case 3: GX_SetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_TEXC); break;
    default: GX_SetTevColorIn(GX_TEVSTAGE0, GX_CC_TEXC, GX_CC_ZERO, GX_CC_ZERO, GX_CC_RASC); break;
    }
    GX_SetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, scale, GX_TRUE, GX_TEVPREV);
    if (!st->tex_alpha || st->tex_func == 1) GX_SetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_RASA);
    else if (st->tex_func == 3) GX_SetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_TEXA);
    else GX_SetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_TEXA, GX_CA_RASA, GX_CA_ZERO);
    GX_SetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
}

void gx_report(void) {
    uint32_t n = 0, bytes = 0;
    for (uint32_t i = 0; i < TEXTURES; i++) if (g_tex[i].data) { n++; bytes += g_tex[i].size; }
    printf("gx: %u frames, %u textures in %u KB, made %u (%u KB), no room %u times, odd draws %u, last frame's GPU %u us\n", (unsigned)g_frame,
           (unsigned)n, (unsigned)(bytes / 1024), (unsigned)g_made, (unsigned)(g_made_bytes / 1024), (unsigned)g_no_room, (unsigned)gx_odd, (unsigned)g_gpu_us);
}
