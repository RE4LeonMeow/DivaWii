/* Included into the build's copy of psprecomp's ge.c, just before draw_prim, whose state it reads:
 * sends a draw's vertices to the Wii's GPU, which moves them to the screen itself. */
#include <gccore.h>
#include "wii_gx.h"

static uint32_t g_clut_id;     /* tells palettes apart: a sum of the bytes last loaded */
static uint32_t gx_clut_sum(void) {
    const uint32_t *p = (const uint32_t *)g_clut;
    uint32_t h = 2166136261u;
    for (int i = 0; i < 256; i++) h = (h ^ p[i]) * 16777619u, h ^= h >> 15;
    return h;
}

/* The PSP's matrices, viewport and depth range as the two the Wii has. Its clip space is upside
 * down next to the PSP's screen and its depth runs from -w to 0, so that 0 and 65535 of the PSP's
 * depths end up at 0 and 1. */
static int gx_matrices(void) {
    const float *P = g_xf.proj, *V = g_xf.view, *W = g_xf.world;
    const float xs = g_xf.xscale / 240.0f, ys = -g_xf.yscale / 136.0f, zs = g_xf.zscale / 65535.0f, zp = g_xf.zpos / 65535.0f;
    const float tx = (g_xf.xpos - g_xf.offx - 240.0f) / 240.0f, ty = -(g_xf.ypos - g_xf.offy - 136.0f) / 136.0f;
    Mtx44 p;
    Mtx m;
    memset(p, 0, sizeof p);
    const int flat = P[11] == 0;
    p[0][0] = xs * P[0];
    p[1][1] = ys * P[5];
    if (flat) {
        const float w = P[15];
        if (w == 0) return 0;
        p[0][0] /= w; p[1][1] /= w;
        p[0][3] = xs * P[12] / w + tx;
        p[1][3] = ys * P[13] / w + ty;
        p[2][2] = zs * P[10] / w;
        p[2][3] = zs * P[14] / w + zp - 1.0f;
        p[3][3] = 1;
    } else {
        const float k = -1.0f / P[11];             /* so that w is -z */
        p[0][0] *= k; p[1][1] *= k;
        p[0][2] = (xs * P[8]) * k - tx;
        p[1][2] = (ys * P[9]) * k - ty;
        p[2][2] = zs * P[10] * k - zp + 1.0f;
        p[2][3] = zs * P[14] * k;
        p[3][2] = -1;
    }
    if (P[1] != 0 || P[2] != 0 || P[3] != 0 || P[4] != 0 || P[6] != 0 || P[7] != 0) gx_odd++;
    GX_LoadProjectionMtx(p, flat ? GX_ORTHOGRAPHIC : GX_PERSPECTIVE);
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 4; c++)
            m[r][c] = V[r] * W[c * 3] + V[3 + r] * W[c * 3 + 1] + V[6 + r] * W[c * 3 + 2];
        m[r][3] += V[9 + r];
    }
    GX_LoadPosMtxImm(m, GX_PNMTX0);
    return 1;
}

#define PIPE wgPipe
static inline uint32_t gx_index(int isz, uint32_t i) {
    return isz == 1 ? psp_fast_read8(g_ge.iaddr + i) : isz == 2 ? psp_fast_read16(g_ge.iaddr + i * 2) : isz == 4 ? psp_fast_read32(g_ge.iaddr + i * 4) : i;
}

static void gx_send(uint32_t type, uint32_t count, int stride, int isz, int tex_off, int col_off, int nrm_off, int pos_off, int textured) {
    static const u8 KIND[7] = {GX_POINTS, GX_LINES, GX_LINESTRIP, GX_TRIANGLES, GX_TRIANGLESTRIP, GX_TRIANGLEFAN, GX_QUADS};
    const uint32_t vt = g_ge.vtype, base = g_ge.vaddr;
    const int through = (int)VT_THROUGH(vt), bones = VT_WEIGHT(vt) ? VT_WEIGHTS(vt) : 0;
    const uint32_t white = __builtin_bswap32(g_material);

    if (type == PSP_PRIM_SPRITES) {
        count &= ~1u;
        if (!count) return;
        GX_Begin(GX_QUADS, GX_VTXFMT0, (u16)(count * 2));
        for (uint32_t i = 0; i < count; i += 2) {
            psp_vertex a, b;
            read_vertex(base + gx_index(isz, i) * (uint32_t)stride, vt, tex_off, col_off, nrm_off, pos_off, &a);
            read_vertex(base + gx_index(isz, i + 1) * (uint32_t)stride, vt, tex_off, col_off, nrm_off, pos_off, &b);
            if (!through) { a.px /= a.pw; a.py /= a.pw; b.px /= b.pw; b.py /= b.pw; }
            for (int k = 0; k < 4; k++) {
                const int right = k == 1 || k == 2, low = k >= 2;
                PIPE->F32 = right ? b.px : a.px;
                PIPE->F32 = low ? b.py : a.py;
                PIPE->F32 = b.z;
                PIPE->U32 = __builtin_bswap32(b.rgba);
                if (textured) { PIPE->F32 = right ? b.u : a.u; PIPE->F32 = low ? b.v : a.v; }
            }
        }
        GX_End();
        return;
    }
    if (type == PSP_PRIM_TRIANGLES) count -= count % 3;
    if (!count) return;
    /* As the game stores nearly everything: floats, and a color that needs no swap at all. */
    if (VT_POS(vt) == 3 && (tex_off < 0 || VT_TEX(vt) == 3) && (col_off < 0 || VT_COLOR(vt) == 7) && !(g_lt.enable && !through) &&
        (!bones || VT_WEIGHT(vt) == 3)) {
        const keep_shape kept = {base, count, stride, tex_off, col_off, pos_off, bones, textured};
        if (!through && !isz && keep_draw(&kept, KIND[type], vt, white, g_xf.bone)) return;
        GX_Begin(KIND[type], GX_VTXFMT0, (u16)count);
        for (uint32_t i = 0; i < count; i++) {
            const uint32_t at = base + (isz ? gx_index(isz, i) : i) * (uint32_t)stride;
            __asm__ volatile("dcbt 0,%0" : : "r"(at + 64));
            if (!bones) {
                PIPE->U32 = psp_fast_read32(at + (uint32_t)pos_off);
                PIPE->U32 = psp_fast_read32(at + (uint32_t)pos_off + 4);
                PIPE->U32 = psp_fast_read32(at + (uint32_t)pos_off + 8);
            } else {
                const float x = psp_fast_read_f32(at + (uint32_t)pos_off), y = psp_fast_read_f32(at + (uint32_t)pos_off + 4), z = psp_fast_read_f32(at + (uint32_t)pos_off + 8);
                float ox = 0, oy = 0, oz = 0;
                for (int b = 0; b < bones; b++) {
                    if (!*(const uint32_t *)(at + (uint32_t)b * 4)) continue;
                    const float w = psp_fast_read_f32(at + (uint32_t)b * 4), *B = &g_xf.bone[b * 12];
                    ox += w * (B[0] * x + B[3] * y + B[6] * z + B[9]);
                    oy += w * (B[1] * x + B[4] * y + B[7] * z + B[10]);
                    oz += w * (B[2] * x + B[5] * y + B[8] * z + B[11]);
                }
                PIPE->F32 = ox; PIPE->F32 = oy; PIPE->F32 = oz;
            }
            PIPE->U32 = col_off >= 0 ? *(const uint32_t *)(at + (uint32_t)col_off) : white;
            if (textured) {
                PIPE->U32 = tex_off >= 0 ? psp_fast_read32(at + (uint32_t)tex_off) : 0;
                PIPE->U32 = tex_off >= 0 ? psp_fast_read32(at + (uint32_t)tex_off + 4) : 0;
            }
        }
        GX_End();
        return;
    }
    /* Any other way, slowly. */
    GX_Begin(KIND[type], GX_VTXFMT0, (u16)count);
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t at = base + gx_index(isz, i) * (uint32_t)stride;
        float pos[3], n[3] = {0, 0, 1}, u = 0, v = 0;
        uint32_t c = g_material;
        read3(at + (uint32_t)pos_off, (int)VT_POS(vt), through, pos);
        if (through && VT_POS(vt) == 2) pos[2] = psp_fast_read16(at + (uint32_t)pos_off + 4);
        if (col_off >= 0) c = VT_COLOR(vt) == 7 ? psp_fast_read32(at + (uint32_t)col_off) : psp_color_expand(psp_fast_read16(at + (uint32_t)col_off), (int)VT_COLOR(vt) - 4);
        if (nrm_off >= 0) read3(at + (uint32_t)nrm_off, (int)VT_NORMAL(vt), 0, n);
        if (bones) skin_vertex(at, vt, pos, n);
        if (g_lt.enable && !through) c = light_vertex(pos, n, c);
        if (tex_off >= 0) {
            const uint32_t t = at + (uint32_t)tex_off;
            const float one = through ? 1.0f : VT_TEX(vt) == 1 ? 1 / 128.0f : 1 / 32768.0f;
            if (VT_TEX(vt) == 1) { u = psp_fast_read8(t) * one; v = psp_fast_read8(t + 1) * one; }
            else if (VT_TEX(vt) == 2) { u = psp_fast_read16(t) * one; v = psp_fast_read16(t + 2) * one; }
            else { u = psp_fast_read_f32(t); v = psp_fast_read_f32(t + 4); }
        }
        PIPE->F32 = pos[0]; PIPE->F32 = pos[1]; PIPE->F32 = pos[2];
        PIPE->U32 = __builtin_bswap32(c);
        if (textured) { PIPE->F32 = u; PIPE->F32 = v; }
    }
    GX_End();
}

static void gx_draw(uint32_t type, uint32_t count, int stride, int isz, int tex_off, int col_off, int nrm_off, int pos_off) {
    if (type > 6 || !count) return;
    gx_begin_draws();
    const int textured = gx_texture(&g_ds, g_clut_id);
    const int on_screen = g_ds.through || type == PSP_PRIM_SPRITES;      /* already in the PSP's pixels */
    if (on_screen) gx_ortho();
    else if (!gx_matrices()) { gx_odd++; return; }
    if (textured) {
        Mtx m;
        memset(m, 0, sizeof m);
        m[0][0] = on_screen ? 1.0f / (float)g_ds.tex_w : g_xf.uscale;
        m[1][1] = on_screen ? 1.0f / (float)g_ds.tex_h : g_xf.vscale;
        if (!on_screen) { m[0][3] = g_xf.uoff; m[1][3] = g_xf.voff; }
        GX_LoadTexMtxImm(m, GX_TEXMTX0, GX_MTX2x4);
    }
    gx_state(&g_ds, textured);
    if (gx_listing) {
        const float *B = g_xf.bone, *W = g_xf.world, *V = g_xf.view;
        printf("%u x%u vt %X tex %d %08X clut %08X blend %d %d/%d z %d %d cull %d world %.3g %.3g %.3g view %.3g %.3g %.3g bone %.3g %.3g %.3g\n", (unsigned)type, (unsigned)count,
               (unsigned)g_ge.vtype, textured, (unsigned)g_ds.tex_addr, (unsigned)g_clut_id, g_ds.blend, g_ds.blend_src, g_ds.blend_dst, g_ds.ztest, g_ds.zwrite, g_ds.cull,
               W[9], W[10], W[11], V[9], V[10], V[11], B[9], B[10], B[11]);
    }
    gx_send(type, count, stride, isz, tex_off, col_off, nrm_off, pos_off, textured);
}
