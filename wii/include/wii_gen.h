/* What the trimmed generated code includes. See tools/trim.py. */
#ifndef WII_GEN_H
#define WII_GEN_H
#include <psprecomp/recomp_rt.h>
#include <psprecomp/dispatch.h>
#include <psprecomp/vfpu.h>
#include <psprecomp/hle.h>
#include "diva_regs.h"

typedef struct { uint32_t addr; psp_fn_t fn; } wii_entry;
extern const wii_entry wii_table[];
extern const uint32_t wii_table_count;

void psp_game_hook(uint32_t addr);

#define PSP_ENTER(a) ((void)0)
#define PSP_LOOP(a)  ((void)0)
#define PSP_MARK(a)  ((void)0)
#define PSP_SP_ENTER() ((void)0)
#define PSP_SP_CHECK(a) ((void)0)
#define PSP_SP_LEAVE(a) ((void)0)
#define PSP_SP_CALL(t, a, b) ((void)0)

#ifdef WII_CHECK_RETURNS
/* As upstream does it: every call says where it returns to, every return checks it. */
#define PSP_CALL_BEGIN(r) { psp_frame _f; _f.ret = (r); _f.prev = psp_cpu.frame; psp_cpu.frame = &_f;
#define PSP_CALL_END(r) psp_cpu.frame = _f.prev; if (psp_cpu.unwind) { \
    if (psp_cpu.unwind == (r)) psp_cpu.unwind = 0; else return; } }
#else
/* Without it. Right only for a game whose every `jr $ra` is a return, which a run built with
 * WII_CHECK_RETURNS counts (wii_odd_returns). */
#define PSP_CALL_BEGIN(r) {
#define PSP_CALL_END(r) }
#define psp_ra_is_jump(t) 0
#endif
#endif
