/* Address to function, from the table tools/trim.py wrote. */
#include <psprecomp/dispatch.h>
#include <stdio.h>
#include <stdlib.h>
#include "wii_gen.h"
#undef psp_ra_is_jump

#define SLOTS 65536u     /* a power of two, over twice the entries */
static wii_entry g_slot[SLOTS];
static uint32_t g_count;
static uint64_t g_misses, g_calls;
static psp_miss_fn_t g_miss;
static psp_miss_ctx_fn_t g_context;
uint64_t wii_odd_returns;

static uint32_t hash(uint32_t a) { return (a >> 2) * 2654435761u >> 16; }

void psp_register(uint32_t addr, psp_fn_t fn) {
    uint32_t i = hash(addr);
    while (g_slot[i].fn && g_slot[i].addr != addr) i = (i + 1) & (SLOTS - 1);
    if (!g_slot[i].fn) g_count++;
    g_slot[i].addr = addr;
    g_slot[i].fn = fn;
}
void psp_register_label(uint32_t addr, psp_fn_t fn) { if (!psp_lookup(addr)) psp_register(addr, fn); }
void wii_register_all(void) {
    for (uint32_t i = 0; i < wii_table_count; i++) psp_register(wii_table[i].addr, wii_table[i].fn);
}

psp_fn_t psp_lookup(uint32_t addr) {
    for (uint32_t i = hash(addr); g_slot[i].fn; i = (i + 1) & (SLOTS - 1))
        if (g_slot[i].addr == addr) return g_slot[i].fn;
    return NULL;
}

void psp_dispatch(uint32_t addr) {
    psp_fn_t fn = psp_lookup(addr);
    if (fn) { fn(); return; }
    g_misses++;
    fprintf(stderr, "dispatch: no function at %08X, from ra %08X. If it is a label, add it to keep.txt\n",
            (unsigned)addr, (unsigned)psp_cpu.r[PSP_REG_RA]);
    if (g_context) g_context();
    if (g_miss) g_miss(addr); else abort();
}

void psp_call_from_host(uint32_t addr) {
    psp_frame f = { 0, psp_cpu.frame };
    psp_cpu.frame = &f;
    psp_dispatch(addr);
    psp_cpu.frame = f.prev;
    psp_cpu.unwind = 0;
}

int psp_ra_is_jump(uint32_t ra) {
    const psp_frame *f = psp_cpu.frame;
    if (!f || !f->ret || ra == f->ret) return 0;
    if (wii_odd_returns++ < 20) fprintf(stderr, "return: to %08X, called from %08X\n", (unsigned)ra, (unsigned)f->ret);
    for (const psp_frame *g = f->prev; g && g->ret; g = g->prev)
        if (g->ret == ra) { psp_cpu.unwind = ra; return 0; }
    return 1;
}

void psp_set_miss_handler(psp_miss_fn_t fn) { g_miss = fn; }
void psp_set_miss_context(psp_miss_ctx_fn_t fn) { g_context = fn; }
void psp_miss_context(void) { if (g_context) g_context(); }
uint32_t psp_dispatch_count(void) { return g_count; }
uint64_t psp_dispatch_misses(void) { return g_misses; }
uint64_t psp_dispatch_calls(void) { return g_calls; }
void psp_dispatch_set_budget(uint64_t calls, void (*fn)(void)) { (void)calls; (void)fn; }
void psp_dispatch_reset(void) {}
void psp_trace_dump(void) {}
uint32_t psp_trace_last(void) { return 0; }
int psp_log_indirect;

/* Firmware calls, found by a hash where upstream looks through its whole list each time. */
#define NIDS 2048u
static struct { uint32_t nid; psp_hle_fn fn; uint32_t calls; const char *name; } g_nid[NIDS];
void psp_hle_register_slow(uint32_t nid, const char *lib, const char *name, psp_hle_fn fn);
void psp_hle_call_slow(uint32_t nid);
static uint32_t nid_hash(uint32_t n) { return (n ^ n >> 15) & (NIDS - 1); }

void psp_hle_register(uint32_t nid, const char *lib, const char *name, psp_hle_fn fn) {
    psp_hle_register_slow(nid, lib, name, fn);
    uint32_t i = nid_hash(nid);
    while (g_nid[i].fn && g_nid[i].nid != nid) i = (i + 1) & (NIDS - 1);
    g_nid[i].nid = nid; g_nid[i].fn = fn; g_nid[i].name = name;
}
void psp_hle_call(uint32_t nid) {
    for (uint32_t i = nid_hash(nid); g_nid[i].fn; i = (i + 1) & (NIDS - 1))
        if (g_nid[i].nid == nid) { g_nid[i].calls++; g_nid[i].fn(); return; }
    psp_hle_call_slow(nid);     /* not there: it says so */
}
void wii_dump_calls(FILE *out) {
    fprintf(out, "firmware calls:\n");
    for (uint32_t i = 0; i < NIDS; i++)
        if (g_nid[i].calls) fprintf(out, "  %9u %s\n", (unsigned)g_nid[i].calls, g_nid[i].name ? g_nid[i].name : "?");
}
