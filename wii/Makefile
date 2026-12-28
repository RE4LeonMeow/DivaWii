# Phase 1: the game's logic on a Wii, with nothing drawn or heard. See README.md.
#   make -C wii -j3 [CHECK=1]
# CHECK=1 counts returns that are not returns, which the faster build takes on trust.
DEVKITPRO ?= /c/devkitPro
PREFIX  := $(DEVKITPRO)/devkitPPC/bin/powerpc-eabi-
CC      := $(PREFIX)gcc
PSP     := ../third_party/psprecomp
B       := ../build/wii
GEN     := $(B)/src
V       := $(if $(CHECK),check,fast)
O       := $(B)/$(V)
OUT     := $(B)/$(V)/diva

MACHDEP := -DGEKKO -mrvl -mcpu=750 -meabi -mhard-float
FLAGS   := $(MACHDEP) -fwrapv -fno-strict-aliasing -ffp-contract=off -fno-asynchronous-unwind-tables -DPSPRECOMP_REAL_THREADS=1 \
	-Iinclude -I$(PSP)/include -I$(PSP)/src/hle -I$(GEN) -I$(DEVKITPRO)/libogc/include \
	-include include/wii_mem.h $(if $(CHECK),-DWII_CHECK_RETURNS) $(if $(STATS),-DWII_STATS)

# netadhoc: no network play here, and its headers are not on the Wii.
# mem, dispatch: mmu.c and dispatch_wii.c stand in for them.
RT  := $(filter-out %/mem.c %/dispatch.c %/render_gl.c,$(wildcard $(PSP)/src/*.c)) \
	$(filter-out %/netadhoc.c %/ge.c,$(wildcard $(PSP)/src/hle/*.c))
WII := $(wildcard src/*.c)
G   := $(wildcard $(GEN)/*.c)

RTO  := $(RT:$(PSP)/src/%.c=$(O)/rt/%.o) $(O)/rt/hle/ge.o
WIIO := $(WII:src/%.c=$(O)/wii/%.o)
GO   := $(G:$(GEN)/%.c=$(O)/gen/%.o)

$(OUT).dol: $(OUT).elf
	@$(DEVKITPRO)/tools/bin/elf2dol $< $@ && echo "made $@"
$(OUT).elf: $(RTO) $(WIIO) $(GO)
	@echo $(GO) > $(O)/gen.rsp
	@$(CC) $(MACHDEP) -Wl,--wrap=psp_ge_flip -Wl,--wrap=fread -Wl,--wrap=fwrite -Wl,--wrap=psp_savedata_run -Wl,-Map,$(OUT).map $(RTO) $(WIIO) @$(O)/gen.rsp \
		-L$(DEVKITPRO)/libogc/lib/wii -lfat -lwiiuse -lbte -logc -lm -o $@ && $(PREFIX)size $@
gen: $(GO)

$(O)/gen/%.o: $(GEN)/%.c include/wii_mem.h include/wii_gen.h
	@mkdir -p $(@D); $(CC) $(FLAGS) -O2 -w -c $< -o $@ && echo "ok $*"
# Its per-thread variables: see wii_threads.h.
$(O)/threadman_tls.c: $(PSP)/src/hle/threadman.c Makefile
	@mkdir -p $(@D); test $$(grep -c '^static HOST_TLS' $<) = 4
	@sed -E 's/^static HOST_TLS .*g_tls_([a-z_]+);.*/#define g_tls_\1 (wii_my()->\1)/; s/^#define g_tls_me .*/#define g_tls_me (*(psp_thread **)\&wii_my()->me)/' $< > $@
$(O)/rt/hle/threadman.o: $(O)/threadman_tls.c include/wii_mem.h include/wii_threads.h
	@mkdir -p $(@D); $(CC) $(FLAGS) -O2 -w -c $< -o $@ && echo "ok threadman"
$(O)/rt/hle/threadman.o: FLAGS += -include include/wii_threads.h
$(O)/rt/hle/ge_thread.o: FLAGS += -include include/wii_threads.h
$(O)/rt/hle/hle.o: FLAGS += -Dpsp_hle_call=psp_hle_call_slow -Dpsp_hle_register=psp_hle_register_slow
$(O)/rt/%.o: $(PSP)/src/%.c include/wii_mem.h include/wii_threads.h Makefile
	@mkdir -p $(@D); $(CC) $(FLAGS) -O2 -w -c $< -o $@ && echo "ok $*"

# Upstream's ge.c, with the drawing sent to the Wii's GPU (ge_gx.inc) just before it would read the
# vertices for its own renderers. NODRAW=1 draws nothing, STATS=1 counts the kinds of draw.
$(O)/ge_wii.c: $(PSP)/src/hle/ge.c Makefile
	@mkdir -p $(@D); grep -q 'static psp_vertex v\[65536\];' $< && grep -q 'g_clut\[i\] = psp_fast_read8' $<
	@sed -e 's/^    static psp_vertex v\[65536\];/#ifdef WII_STATS\n    ge_stats(type, count, stride);\n#endif\n#ifndef WII_NODRAW\n    gx_draw(type, count, stride, isz, tex_off, col_off, nrm_off, pos_off);\n#endif\n    if (isz) g_ge.iaddr += count * (uint32_t)isz; else g_ge.vaddr += count * (uint32_t)stride;\n    return;\n&/' \
		-e 's/g_clut\[i\] = psp_fast_read8.*/&\n            g_clut_id = gx_clut_sum();/' \
		-e 's/^static void draw_prim(/#include "ge_gx.inc"\n#ifdef WII_STATS\n#include "ge_stats.inc"\n#endif\n&/' $< > $@
$(O)/rt/hle/ge.o: $(O)/ge_wii.c src/ge_gx.inc src/ge_stats.inc include/wii_gx.h include/wii_mem.h
	@mkdir -p $(@D); $(CC) $(FLAGS) $(if $(NODRAW),-DWII_NODRAW) -Isrc -O2 -w -c $< -o $@ && echo "ok ge"
# MENU="+laa" does the same on the start screen: see options.c.
# KEYS="35:8,40:2000" presses buttons by itself, at those seconds. LEAVE=60 then leaves.
$(O)/wii/%.o: src/%.c include/wii_mem.h include/wii_gen.h Makefile
	@mkdir -p $(@D); $(CC) $(FLAGS) $(if $(TEST),-DWII_TEST) $(if $(KEYS),'-DWII_KEYS="$(KEYS)"' -DWII_LEAVE=$(or $(LEAVE),600)) $(if $(MENU),'-DWII_MENU="$(MENU)"') -O2 -Wall -c $< -o $@ && echo "ok $*"
.PHONY: gen
.SECONDARY:

# psprecomp's tests on the Wii. ge.c is upstream's own here, as they draw.
T  := $(B)/tests
TN := runtime vfpu ctors hle scheduler lifecycle
TFLAGS := $(FLAGS) -DWII_CHECK_RETURNS -DPSP_USER_BASE=0x08000000u -I$(PSP)/tools/allegrexrecomp -O2 -w
tests: $(T)/tests.dol
$(T)/tests.elf: $(TN:%=$(T)/test_%.o) $(T)/main.o $(T)/upstream_dispatch.o $(T)/ge.o $(T)/sha1.o $(T)/mmu.o $(T)/dispatch_wii.o $(T)/stubs.o $(T)/threads.o $(filter-out %/ge.o,$(RTO))
	@$(CC) $(MACHDEP) $^ -L$(DEVKITPRO)/libogc/lib/wii -lfat -logc -lm -o $@
$(T)/%.dol: $(T)/%.elf
	@$(DEVKITPRO)/tools/bin/elf2dol $< $@ && echo "made $@"
$(T)/test_lifecycle.o: tests/lifecycle.c
	@mkdir -p $(@D); $(CC) $(TFLAGS) -Dexit=test_exit -c $< -o $@
$(T)/test_%.o: $(PSP)/tests/test_%.c
	@mkdir -p $(@D); $(CC) $(TFLAGS) -Dmain=main_$* -Dexit=test_exit -Dtmpfile=test_tmpfile -c $< -o $@
$(T)/main.o: tests/main.c
	@mkdir -p $(@D); $(CC) $(TFLAGS) -c $< -o $@
# Its stack checks are tested too, and dispatch_wii.c has none: upstream's fill in.
$(T)/upstream_dispatch.o: $(PSP)/src/dispatch.c
	@$(CC) $(TFLAGS) -c $< -o $@ && $(PREFIX)objcopy --weaken $@
$(T)/ge.o: $(PSP)/src/hle/ge.c
	@$(CC) $(TFLAGS) -c $< -o $@
$(T)/sha1.o: $(PSP)/tools/allegrexrecomp/crypto/sha1.c
	@$(CC) $(TFLAGS) -c $< -o $@
$(T)/%.o: src/%.c
	@$(CC) $(TFLAGS) -c $< -o $@
.PHONY: tests
