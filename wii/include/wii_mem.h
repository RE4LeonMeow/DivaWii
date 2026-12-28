/* Guest memory on the Wii. Force-included before psprecomp's own headers, in place of
 * mem.h and mem_fast.h, so psprecomp itself needs no change.
 *
 * Guest memory keeps the PSP's little-endian layout, so files, display lists and the
 * runtime's byte copies work as they are. The CPU swaps while loading and storing.
 *
 * mmu.c maps the PSP's addresses straight onto MEM2, so a guest address is a host
 * pointer and an access is one instruction, with no range check. See mmu.c. */
#ifndef PSPRECOMP_MEM_H
#define PSPRECOMP_MEM_H
#define PSPRECOMP_MEM_FAST_H

#include <stdint.h>
#include <string.h>

#define PSP_ADDR_MASK       0x3FFFFFFFu
#define PSP_SCRATCH_BASE    0x00010000u
#define PSP_SCRATCH_SIZE    0x00004000u
#define PSP_VRAM_BASE       0x04000000u
#define PSP_VRAM_SIZE       0x00200000u
#define PSP_RAM_BASE        0x08000000u
#define PSP_RAM_SIZE        0x02000000u
/* The first 8 MB belong to the PSP's system. The game never gets them, and the Wii
 * build keeps its own data there. */
#ifndef PSP_USER_BASE
#define PSP_USER_BASE       0x08800000u
#endif

typedef struct { uint8_t *ram, *vram, *scratch; } psp_memory;
extern psp_memory psp_mem;
extern uint64_t psp_mem_bad_access;

int   psp_mem_init(void);
void  psp_mem_free(void);
int   psp_mem_map_module(uint32_t base, uint32_t size);
void *psp_mem_ptr(uint32_t addr, uint32_t size);
void  psp_mem_watch_write(uint32_t addr);
void  psp_mem_watch_read(uint32_t addr);
int   psp_mem_watch_hits(void);
int   psp_mem_write_block(uint32_t addr, const void *src, uint32_t len);
int   psp_mem_read_block(void *dst, uint32_t addr, uint32_t len);

/* Stands for all of guest memory in the statements below. Accesses keep their order among
 * themselves, and the compiler knows they never touch psp_cpu, so it can hold the
 * game's registers in the Wii's between them. Plain C pointers would not tell it that. */
extern char psp_guest_token[1] __attribute__((section(".sdata")));
#define GUEST_IN  "m"(*(const char (*)[1])psp_guest_token)
#define GUEST_OUT "+m"(*(char (*)[1])psp_guest_token)

static inline uint8_t psp_read8(uint32_t a) {
    uint32_t v; __asm__("lbzx %0,0,%1" : "=r"(v) : "r"(a), GUEST_IN); return (uint8_t)v;
}
static inline uint16_t psp_read16(uint32_t a) {
    uint32_t v; __asm__("lhbrx %0,0,%1" : "=r"(v) : "r"(a), GUEST_IN); return (uint16_t)v;
}
static inline uint32_t psp_read32(uint32_t a) {
    uint32_t v; __asm__("lwbrx %0,0,%1" : "=r"(v) : "r"(a), GUEST_IN); return v;
}
static inline float psp_read_f32(uint32_t a) {
    union { uint32_t u; float f; } c; c.u = psp_read32(a); return c.f;
}
static inline void psp_write8(uint32_t a, uint8_t v) {
    __asm__("stbx %1,0,%2" : GUEST_OUT : "r"((uint32_t)v), "r"(a));
}
static inline void psp_write16(uint32_t a, uint16_t v) {
    __asm__("sthbrx %1,0,%2" : GUEST_OUT : "r"((uint32_t)v), "r"(a));
}
static inline void psp_write32(uint32_t a, uint32_t v) {
    __asm__("stwbrx %1,0,%2" : GUEST_OUT : "r"(v), "r"(a));
}
static inline void psp_write_f32(uint32_t a, float v) {
    union { float f; uint32_t u; } c; c.f = v; psp_write32(a, c.u);
}

#define psp_fast_read8     psp_read8
#define psp_fast_read16    psp_read16
#define psp_fast_read32    psp_read32
#define psp_fast_read_f32  psp_read_f32
#define psp_fast_write8    psp_write8
#define psp_fast_write16   psp_write16
#define psp_fast_write32   psp_write32
#define psp_fast_write_f32 psp_write_f32

/* The register file sits in the small data area, one instruction from anywhere. */
#include <psprecomp/cpu.h>
extern psp_cpu_state psp_cpu __attribute__((section(".sdata")));

/* Slow on this CPU as written: 24 divisions, and a loop per bit. */
#define psp_fsqrt psp_fsqrt_steps
#define psp_clz   psp_clz_steps
#include <psprecomp/recomp_rt.h>
#undef psp_fsqrt
#undef psp_clz
static inline uint32_t psp_clz(uint32_t v) {
    uint32_t n; __asm__("cntlzw %0,%1" : "=r"(n) : "r"(v)); return n;
}
static inline float psp_fsqrt(float v) {
    if (!(v > 0.0f)) return 0.0f;
    double x = v, r;
    __asm__("frsqrte %0,%1" : "=f"(r) : "f"(x));
    r = r * (1.5 - 0.5 * x * r * r);
    r = r * (1.5 - 0.5 * x * r * r);
    r = r * (1.5 - 0.5 * x * r * r);
    return (float)(x * r);
}

#endif
