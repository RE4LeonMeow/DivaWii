/* psprecomp's own tests, on the Wii: does the runtime still give the same answers with the
 * bytes the other way round? make -C wii tests, then run build/wii/tests/tests.dol. */
#include <fat.h>
#include <gccore.h>
#include <setjmp.h>
#include <stdio.h>
#include <unistd.h>
#include <sys/stat.h>
#include <stdlib.h>
#include <psprecomp/mem.h>
#include <psprecomp/dispatch.h>
#include "wii_gen.h"
#include "wii_host.h"

const wii_entry wii_table[] = {{0, 0}};
const uint32_t wii_table_count = 0;
void psp_game_hook(uint32_t a) { (void)a; }

int main_runtime(void);
int main_vfpu(void);
int main_ctors(void);
int main_hle(void);
int main_scheduler(void);
int main_lifecycle(int argc, char **argv);

static jmp_buf g_out;
static uint32_t g_lo;
void test_exit(int code) { longjmp(g_out, code ? code : 256); }

FILE *test_tmpfile(void) { return fopen("report.tmp", "w+b"); }

static void run(const char *name, int (*fn)(void)) {
    printf("---- %s\n", name);
    int r = setjmp(g_out);
    if (!r) r = fn();
    printf("RESULT %s: %s\n", name, r == 0 || r == 256 ? "passed" : "FAILED");
}
static char *g_case;
static int one_case(void) { char *a[] = {"t", g_case, NULL}; return main_lifecycle(2, a); }

int main(void) {
    g_lo = (uint32_t)SYS_GetArena2Lo();
    mmu_claim();
    SYS_STDIO_Report(true);
    printf("MEM2 was used up to %08X\n", (unsigned)g_lo);
    printf("SD card: %d\n", fatInitDefault());
    mkdir("sd:/divatest", 0777);
    chdir("sd:/divatest");
    psp_mem_init();
    run("runtime", main_runtime);
    run("vfpu", main_vfpu);
    run("ctors", main_ctors);
    run("hle", main_hle);
    run("scheduler", main_scheduler);
    static char *cases[] = {"delete", "pinned", "pending", "checkpoint0", "checkpoint1", "checkpoint2", "checkpoint3", "mask", "reset"};
    for (unsigned i = 0; i < sizeof cases / sizeof *cases; i++) { g_case = cases[i]; run(cases[i], one_case); }
    printf("ALL DONE\n");
    for (;;) VIDEO_WaitVSync();
}
