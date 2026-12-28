/* The PSP's address map, laid over MEM2 with the CPU's spare data BATs.
 *
 *   PSP 0x08000000..0x09FFFFFF  ->  first 32 MB of MEM2      (also at 0x48000000)
 *   PSP 0x04000000..0x041FFFFF  ->  2 MB inside its first 8  (also at 0x44000000)
 *
 * The first 8 MB of PSP RAM belong to its system, and the game is never given them, so
 * the video memory and libogc's first allocations live in the MEM2 behind them.
 * libogc uses BATs 0, 1, 4 and 5. 2, 3, 6 and 7 are free. */
#include <stdio.h>
#include <string.h>
#include <gccore.h>
#include <ogc/machine/processor.h>

#define MEM2_PA    0x10000000u
#define VRAM_PA    0x10600000u
#define BL_2MB     0x03Cu
#define BL_32MB    0x3FCu
#define VALID      3u        /* supervisor and user */
#define RW_CACHED  2u

/* What libogc and malloc may use of MEM2 starts here: past the guest's memory. */
#define HOST_MEM2_LO 0x92000000u

#define SET(spr, v) __asm__ volatile("mtspr %0,%1" :: "i"(spr), "r"(v))

psp_memory psp_mem;
uint64_t psp_mem_bad_access;
char psp_guest_token[1] __attribute__((section(".sdata")));

/* First thing in main: before anything takes MEM2 for itself. */
void mmu_claim(void) {
    uint32_t lo = (uint32_t)SYS_GetArena2Lo();
    if (lo > 0x90600000u) { printf("MEM2 already used up to %08X\n", (unsigned)lo); for (;;) VIDEO_WaitVSync(); }
    SYS_SetArena2Lo((void *)HOST_MEM2_LO);
}

int psp_mem_init(void) {
    uint32_t level = IRQ_Disable();
    __asm__ volatile("sync; isync");
    SET(540, 0); SET(542, 0); SET(572, 0); SET(574, 0);
    __asm__ volatile("isync");
    SET(541, MEM2_PA | RW_CACHED); SET(540, 0x08000000u | BL_32MB | VALID);
    SET(543, MEM2_PA | RW_CACHED); SET(542, 0x48000000u | BL_32MB | VALID);
    SET(573, VRAM_PA | RW_CACHED); SET(572, 0x04000000u | BL_2MB | VALID);
    SET(575, VRAM_PA | RW_CACHED); SET(574, 0x44000000u | BL_2MB | VALID);
    __asm__ volatile("sync; isync");
    IRQ_Restore(level);

    psp_mem.ram  = (uint8_t *)PSP_RAM_BASE;
    psp_mem.vram = (uint8_t *)PSP_VRAM_BASE;
    memset((void *)0x08800000u, 0, PSP_RAM_BASE + PSP_RAM_SIZE - 0x08800000u);
    memset((void *)PSP_VRAM_BASE, 0, PSP_VRAM_SIZE);
    psp_mem_bad_access = 0;
    return 0;
}

void psp_mem_free(void) {}
int  psp_mem_map_module(uint32_t base, uint32_t size) { (void)base; (void)size; return -1; }
void psp_mem_watch_write(uint32_t a) { (void)a; }
void psp_mem_watch_read(uint32_t a) { (void)a; }
int  psp_mem_watch_hits(void) { return 0; }

void *psp_mem_ptr(uint32_t addr, uint32_t size) {
    const uint32_t a = addr & PSP_ADDR_MASK;
    if (a >= PSP_USER_BASE && a < PSP_RAM_BASE + PSP_RAM_SIZE && size <= PSP_RAM_BASE + PSP_RAM_SIZE - a) return (void *)a;
    if (a >= PSP_VRAM_BASE && a < PSP_VRAM_BASE + PSP_VRAM_SIZE && size <= PSP_VRAM_BASE + PSP_VRAM_SIZE - a) return (void *)a;
    psp_mem_bad_access++;
    return NULL;
}

int psp_mem_write_block(uint32_t addr, const void *src, uint32_t len) {
    void *p = psp_mem_ptr(addr, len);
    if (!p) return -1;
    memcpy(p, src, len);
    return 0;
}
int psp_mem_read_block(void *dst, uint32_t addr, uint32_t len) {
    void *p = psp_mem_ptr(addr, len);
    if (!p) return -1;
    memcpy(dst, p, len);
    return 0;
}
