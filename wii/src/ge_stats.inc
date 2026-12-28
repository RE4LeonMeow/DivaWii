/* In STATS=1 builds: every kind of draw the game makes, counted. Included into ge.c's copy. */
typedef struct {
    uint32_t v[14];
    uint32_t draws, verts, song_draws, song_verts, example;
} ge_kind;
static ge_kind g_kind[2048];
static uint32_t g_kinds, g_skin_one, g_skin_all;
extern uint32_t meter_song_frames(void);

static void ge_stats(uint32_t type, uint32_t count, int stride) {
    const int tex = g_ds.tex_enable && !g_ds.clear, lit = g_lt.enable && !g_ds.through;
    uint32_t k[14] = {
        type | (uint32_t)stride << 8, g_ge.vtype,
        tex ? (uint32_t)(1 | g_ds.tex_fmt << 4 | g_ds.tex_swizzle << 8 | g_ds.tex_func << 12 | g_ds.tex_alpha << 16 | g_ds.tex_double << 17 | g_ds.tex_clamp_u << 18 | g_ds.tex_clamp_v << 19 | g_ds.tex_min_linear << 20 | g_ds.tex_mag_linear << 21) : 0,
        tex && g_ds.tex_fmt >= 4 && g_ds.tex_fmt < 8 ? (uint32_t)(g_ds.clut_fmt | g_ds.clut_shift << 4 | g_ds.clut_start << 12 | g_ds.clut_mask << 20) : 0,
        g_ds.blend && !g_ds.clear ? (uint32_t)(1 | g_ds.blend_src << 4 | g_ds.blend_dst << 8 | g_ds.blend_op << 12) : 0,
        g_ds.blend && g_ds.blend_src == 10 ? g_ds.blend_sfix : 0, g_ds.blend && g_ds.blend_dst == 10 ? g_ds.blend_dfix : 0,
        g_ds.atest && !g_ds.clear ? (uint32_t)(1 | g_ds.atest_func << 4 | g_ds.atest_ref << 8 | g_ds.atest_mask << 16) : 0,
        (uint32_t)(g_ds.ztest | g_ds.zfunc << 4 | g_ds.zwrite << 8),
        g_ds.clear ? (uint32_t)(1 | g_ds.clear_color << 4 | g_ds.clear_alpha << 8 | g_ds.clear_depth << 12) : 0,
        (uint32_t)(g_ds.cull | g_ds.gouraud << 4),
        lit ? (uint32_t)(1 | g_lt.on[0] << 4 | g_lt.on[1] << 5 | g_lt.on[2] << 6 | g_lt.on[3] << 7 | g_lt.cmat << 8 | (g_lt.type[0] | g_lt.comp[0] << 2) << 12 | (g_lt.type[1] | g_lt.comp[1] << 2) << 16 | g_lt.rnorm << 28) : 0,
        g_ge.fbp | (uint32_t)g_psm << 28, tex && (g_ds.tex_addr >> 24) == 4 ? g_ds.tex_addr : 0};
    uint32_t h = 0;
    for (int i = 0; i < 14; i++) h = (h ^ k[i]) * 16777619u;
    h ^= h >> 15;
    ge_kind *q;
    for (uint32_t i = h & 2047;; i = (i + 1) & 2047) {
        q = &g_kind[i];
        if (!q->draws) { if (g_kinds > 1900) return; g_kinds++; memcpy(q->v, k, sizeof k); q->example = g_ds.tex_addr; break; }
        if (!memcmp(q->v, k, sizeof k)) break;
    }
    q->draws++; q->verts += count;
    if (meter_song_frames()) { q->song_draws++; q->song_verts += count; }
    if (VT_WEIGHT(g_ge.vtype)) {
        const int fmt = (int)VT_WEIGHT(g_ge.vtype), n = VT_WEIGHTS(g_ge.vtype);
        for (uint32_t i = 0; i < count; i++) {
            const uint32_t a = g_ge.vaddr + i * (uint32_t)stride;
            int used = 0;
            for (int b = 0; b < n; b++)
                used += fmt == 1 ? psp_fast_read8(a + (uint32_t)b) != 0 : fmt == 2 ? psp_fast_read16(a + (uint32_t)b * 2) != 0 : psp_fast_read32(a + (uint32_t)b * 4) != 0;
            g_skin_one += used == 1; g_skin_all++;
        }
    }
}
void ge_stats_dump(FILE *out) {
    fprintf(out, "kinds of draw: %u; skinned vertices %u, of one bone %u\n", (unsigned)g_kinds, (unsigned)g_skin_all, (unsigned)g_skin_one);
    fprintf(out, "K prim|stride vtype tex clut blend sfix dfix atest z clear cull light fb vramtex : draws verts song_draws song_verts example\n");
    for (int i = 0; i < 2048; i++) if (g_kind[i].draws) {
        fprintf(out, "K");
        for (int j = 0; j < 14; j++) fprintf(out, " %X", (unsigned)g_kind[i].v[j]);
        fprintf(out, " : %u %u %u %u %X\n", (unsigned)g_kind[i].draws, (unsigned)g_kind[i].verts, (unsigned)g_kind[i].song_draws, (unsigned)g_kind[i].song_verts, (unsigned)g_kind[i].example);
    }
}
