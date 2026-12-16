#
# ============================================================
# CTIDH on 32-bit RISC-V — quick start
# ============================================================
#   make help                              — this message
#   make nike                              — build test + bench for all four sets
#   make SCHEME=ctidh-511 test             — build the test (known-answer) ELF
#   make SCHEME=ctidh-511 bench            — build the benchmark ELF
#   make SCHEME=ctidh-511 run-test         — build + run the test under QEMU
#   make SCHEME=ctidh-511 run-bench        — build + run the benchmark under QEMU
#   make run-all-nike                      — run all four tests under QEMU
#   make CTIDH_FP_SCHEME=ctidh-1024 run-test-ctidh-fp
#                                          — field-arithmetic test and timing
#   make clean                             — remove all build artefacts
#
# Platforms: PLATFORM=qemu (default), esp32c3, dabao; see mk/*.mk.
# Back ends and kernels: see crypto_nike/ctidh/README.md
#   (CTIDH_ASM, CTIDH_HWMUL, CTIDH_FP_KERNEL, CTIDH_STEPS).
#
# Override toolchain/verbosity:
#   make V=1 SCHEME=ctidh-511 test         — verbose build
include mk/config.mk
PLATFORM ?= qemu
include mk/$(PLATFORM).mk

# When SCHEME= is set on the CLI with no explicit target, build just that scheme.
ifdef SCHEME
.DEFAULT_GOAL := nike-$(SCHEME)
endif

# ============================================================
# Global compiler flags
# ============================================================
CFLAGS_COMMON := \
    -Os                  \
    -Wall -Wextra        \
    -ffunction-sections  \
    -fdata-sections      \
    -g3                  \
    -fstack-usage        \
    $(PLATFORM_CFLAGS)

.PHONY: all
all: nike


# ============================================================
# Helper macros
# ============================================================

# Object path: build/<scheme>/obj/<basename>.o
obj_of = $(BUILD)/$(1)/obj/$(notdir $(2)).o

# Compile a .c file
define compile_c
$(call obj_of,$(1),$(2)): $(2)
	$$(Q)mkdir -p $$(@D)
	@echo "  CC    $$<"
	$$(Q)$$(CC) -c $$(CFLAGS_COMMON) $(3) -o $$@ $$<
endef

# Compile a .S file  ($(3) = extra flags, e.g. -I paths for .i includes)
define compile_s
$(call obj_of,$(1),$(2)): $(2)
	$$(Q)mkdir -p $$(@D)
	@echo "  AS    $$<"
	$$(Q)$$(CC) -c $$(CFLAGS_COMMON) $(3) -o $$@ $$<
endef

# Build a static library
define build_lib
$(1): $(2)
	$$(Q)mkdir -p $$(@D)
	@echo "  AR    $$@"
	$$(Q)$$(AR) rcs $$@ $$^
endef

# ============================================================
# Startup object — compiled per-scheme (same source, different build dir)
# and linked DIRECTLY into each ELF (not via .a — see mk/qemu.mk for why).
# ============================================================
define gen_startup_obj
$(call obj_of,$(1),$(STARTUP_SOURCE)): $(STARTUP_SOURCE)
	$$(Q)mkdir -p $$(@D)
	@echo "  AS    $$<"
	$$(Q)$$(CC) -c $$(CFLAGS_COMMON) -o $$@ $$<
endef

# ============================================================
# Common library (libcommon.a) — per scheme build dir
# ============================================================
define gen_common_lib
COMMON_OBJS_$(1) := $$(foreach s,$$(COMMON_SOURCES),$$(call obj_of,$(1),$$(s)))

$$(foreach s,$$(filter %.c,$$(COMMON_SOURCES)),\
    $$(eval $$(call compile_c,$(1),$$(s),)))

$$(eval $$(call build_lib,$$(BUILD)/$(1)/libcommon.a,$$(COMMON_OBJS_$(1))))
endef

# ============================================================
# Scheme discovery — non-interactive key exchange (NIKE), e.g. CTIDH
# ============================================================
NIKE_DIRS := $(patsubst crypto_nike/%/Makefile,%,$(wildcard crypto_nike/*/Makefile))

.PHONY: nike
nike: $(addprefix nike-,$(NIKE_DIRS))

# ============================================================
# Per-scheme NIKE rule generator
# ============================================================
define gen_nike_scheme

SCHEME_SOURCES     :=
SCHEME_SOURCES_EXT :=
SCHEME_CFLAGS      :=
include crypto_nike/$(1)/Makefile

_NIKE_SRC_$(1) := $$(addprefix crypto_nike/$(1)/,$$(SCHEME_SOURCES)) $$(SCHEME_SOURCES_EXT)
NIKE_OBJS_$(1) := $$(foreach s,$$(_NIKE_SRC_$(1)),$$(call obj_of,$(1),$$(s)))
SCHEME_CFLAGS_$(1) := $$(SCHEME_CFLAGS)

$$(foreach s,$$(filter %.c,$$(_NIKE_SRC_$(1))),\
    $$(eval $$(call compile_c,$(1),$$(s),$$(SCHEME_CFLAGS) -Icrypto_nike/$(1))))

$$(foreach s,$$(filter %.S %.s,$$(_NIKE_SRC_$(1))),\
    $$(eval $$(call compile_s,$(1),$$(s),$$(SCHEME_CFLAGS) -Icrypto_nike/$(1))))

$$(eval $$(call build_lib,$$(BUILD)/$(1)/libscheme.a,$$(NIKE_OBJS_$(1))))

$(call obj_of,$(1),test/test_nike.c): test/test_nike.c
	$$(Q)mkdir -p $$(@D)
	@echo "  CC    $$<"
	$$(Q)$$(CC) -c $$(CFLAGS_COMMON) -Icrypto_nike/$(1) -o $$@ $$<

$(call obj_of,$(1),test/bench_nike.c): test/bench_nike.c
	$$(Q)mkdir -p $$(@D)
	@echo "  CC    $$<"
	$$(Q)$$(CC) -c $$(CFLAGS_COMMON) $$(NIKE_BENCH_CPPFLAGS) -Icrypto_nike/$(1) -o $$@ $$<

_NIKE_STARTUP_$(1) := $$(call obj_of,$(1),$$(STARTUP_SOURCE))

$(BUILD)/$(1)/test.elf: \
        $$(_NIKE_STARTUP_$(1)) \
        $$(call obj_of,$(1),test/test_nike.c) \
        $$(BUILD)/$(1)/libscheme.a \
        $$(BUILD)/$(1)/libcommon.a
	$$(Q)mkdir -p $$(@D)
	@echo "  LD    $$@"
	$$(Q)$$(CC) $$(CFLAGS_COMMON) \
	    -Wl,--gc-sections \
	    $$(PLATFORM_LDFLAGS) \
	    -Wl,-Map,$$(BUILD)/$(1)/test.map \
	    -o $$@ \
	    $$(_NIKE_STARTUP_$(1)) \
	    $$(call obj_of,$(1),test/test_nike.c) \
	    -Wl,--start-group \
	    $$(BUILD)/$(1)/libscheme.a \
	    $$(BUILD)/$(1)/libcommon.a \
	    -Wl,--end-group

$(BUILD)/$(1)/bench.elf: \
        $$(_NIKE_STARTUP_$(1)) \
        $$(call obj_of,$(1),test/bench_nike.c) \
        $$(BUILD)/$(1)/libscheme.a \
        $$(BUILD)/$(1)/libcommon.a
	$$(Q)mkdir -p $$(@D)
	@echo "  LD    $$@"
	$$(Q)$$(CC) $$(CFLAGS_COMMON) \
	    -Wl,--gc-sections \
	    $$(PLATFORM_LDFLAGS) \
	    -Wl,-Map,$$(BUILD)/$(1)/bench.map \
	    -o $$@ \
	    $$(_NIKE_STARTUP_$(1)) \
	    $$(call obj_of,$(1),test/bench_nike.c) \
	    -Wl,--start-group \
	    $$(BUILD)/$(1)/libscheme.a \
	    $$(BUILD)/$(1)/libcommon.a \
	    -Wl,--end-group

.PHONY: nike-$(1)
nike-$(1): $(BUILD)/$(1)/test.elf $(BUILD)/$(1)/bench.elf

endef

# ============================================================
# Instantiate rules for all parameter sets
# ============================================================
$(foreach name,$(NIKE_DIRS),$(eval $(call gen_startup_obj,$(name))))
$(foreach name,$(NIKE_DIRS),$(eval $(call gen_common_lib,$(name))))
$(foreach name,$(NIKE_DIRS),$(eval $(call gen_nike_scheme,$(name))))

# ============================================================
# Convenience targets (require SCHEME= on the command line)
# ============================================================
.PHONY: test bench run-test run-bench

test:  $(BUILD)/$(SCHEME)/test.elf
bench: $(BUILD)/$(SCHEME)/bench.elf

# What the run-* targets hand to qemu_run: the ELF for QEMU, the flashable
# image for boards that can run tests unattended (mk/dabao.mk sets bin).
RUN_IMAGE ?= elf

run-test: $(BUILD)/$(SCHEME)/test.$(RUN_IMAGE)
	@echo "  RUN   $<"
	$(call qemu_run,$<)

run-bench: $(BUILD)/$(SCHEME)/bench.$(RUN_IMAGE)
	@echo "  RUN   $<"
	$(call qemu_run,$<)


# ============================================================
# Run all tests / benchmarks sequentially
# ============================================================
.PHONY: run-all-nike
run-all-nike: $(foreach n,$(NIKE_DIRS),$(BUILD)/$(n)/test.$(RUN_IMAGE))
	$(foreach n,$(NIKE_DIRS), \
	    echo "=== $(n) ===" && \
	    $(call qemu_run,$(BUILD)/$(n)/test.$(RUN_IMAGE)) ; )

# Every scheme's benchmark, one after the other (on the Dabao: unattended,
# results collected in BENCH_CSV).
.PHONY: run-all-bench
run-all-bench: $(foreach n,$(NIKE_DIRS),$(BUILD)/$(n)/bench.$(RUN_IMAGE))
	@$(foreach n,$(NIKE_DIRS), \
	    echo "=== $(n) ===" && \
	    $(call qemu_run,$(BUILD)/$(n)/bench.$(RUN_IMAGE)) ; )


# ============================================================
# Size report
# ============================================================
.PHONY: size
size: $(foreach n,$(NIKE_DIRS),$(BUILD)/$(n)/test.elf)
	$(SIZE) $^

# ============================================================
# Clean
# ============================================================
.PHONY: clean
clean:
	rm -rf $(BUILD)


# ============================================================
# Help
# ============================================================
.PHONY: help
help:
	@echo ""
	@echo "CTIDH on 32-bit RISC-V"
	@echo ""
	@echo "Parameter sets found:"
	@$(foreach n,$(NIKE_DIRS), echo "  $(n)";)
	@echo ""
	@echo "Targets:"
	@echo "  nike                             build test + bench for all sets"
	@echo "  SCHEME=<name> test               build test ELF"
	@echo "  SCHEME=<name> bench              build bench ELF"
	@echo "  SCHEME=<name> run-test           build + run test (QEMU, or the board via mk/*.mk)"
	@echo "  SCHEME=<name> run-bench          build + run bench"
	@echo "  run-all-nike                     run all tests"
	@echo "  run-all-bench                    run all benchmarks"
	@echo "  CTIDH_FP_SCHEME=<name> run-test-ctidh-fp"
	@echo "                                   field-arithmetic test and timing"
	@echo "  PLATFORM=esp32c3 CTIDH_HWMUL=0 CTIDH_FP_SCHEME=<name> test-rsa-phases"
	@echo "                                   RSA accelerator phase test (ESP32-C3)"
	@echo "  SCHEME=<name> bin-test/bin-bench flashable image (ESP32-C3, Dabao)"
	@echo "  SCHEME=<name> flash-test/flash-bench"
	@echo "  size                             print ELF sizes"
	@echo "  clean                            remove the build directory"
	@echo ""
	@echo "Options:"
	@echo "  PLATFORM=qemu|esp32c3|dabao      target (default: qemu)"
	@echo "  V=1                              verbose output"
	@echo "  PREFIX=<triplet>                 toolchain prefix (default: riscv64-unknown-elf)"
	@echo "  QEMU_EXTRA=<flags>               extra QEMU flags, e.g. \"-icount shift=0\""
	@echo "  NIKE_BENCH_CPPFLAGS=<flags>      e.g. \"-DNBENCH=2 -DNIKE_BENCH_STACK_PAINT\""
	@echo ""

# ============================================================
# Binary image generation (ESP32 platforms)
# ============================================================
%.bin: %.elf
	$(call elf2bin,$<)

.PHONY: bin-test bin-bench
bin-test:  $(BUILD)/$(SCHEME)/test.bin
bin-bench: $(BUILD)/$(SCHEME)/bench.bin

# Intel-hex images (nRF52840: drag-and-drop to the J-Link drive, FIT IoT-LAB)
%.hex: %.elf
	@echo "  HEX   $@"
	$(Q)$(OBJCOPY) -O ihex $< $@

# ============================================================
# Hardware flash targets
# ============================================================
.PHONY: flash-test flash-bench
flash-test: $(BUILD)/$(SCHEME)/test.bin
	$(call flash_bin,$<)

flash-bench: $(BUILD)/$(SCHEME)/bench.bin
	$(call flash_bin,$<)

.PHONY: bin-all-nike
bin-all-nike: $(foreach n,$(NIKE_DIRS),$(BUILD)/$(n)/test.bin)

# ============================================================
# CTIDH field arithmetic self-test / micro-benchmark
#   make run-test-ctidh-fp [CTIDH_FP_SCHEME=ctidh-511]
#   (QEMU: QEMU_EXTRA="-icount shift=0" -> 1 tick = 100 instructions)
# ============================================================
CTIDH_FP_SCHEME ?= ctidh-511

$(BUILD)/$(CTIDH_FP_SCHEME)/obj/test_ctidh_fp.c.o: test/test_ctidh_fp.c
	$(Q)mkdir -p $(@D)
	@echo "  CC    $<"
	$(Q)$(CC) -c $(CFLAGS_COMMON) $(SCHEME_CFLAGS_$(CTIDH_FP_SCHEME)) \
	    $(if $(CT_SAMPLES),-DCT_SAMPLES=$(CT_SAMPLES)) \
	    $(if $(CT_ACTIONS),-DCT_ACTIONS=$(CT_ACTIONS)) \
	    -Icrypto_nike/$(CTIDH_FP_SCHEME) -o $@ $<

$(BUILD)/$(CTIDH_FP_SCHEME)/test_ctidh_fp.elf: \
        $(call obj_of,$(CTIDH_FP_SCHEME),$(STARTUP_SOURCE)) \
        $(BUILD)/$(CTIDH_FP_SCHEME)/obj/test_ctidh_fp.c.o \
        $(BUILD)/$(CTIDH_FP_SCHEME)/libscheme.a \
        $(BUILD)/$(CTIDH_FP_SCHEME)/libcommon.a
	$(Q)mkdir -p $(@D)
	@echo "  LD    $@"
	$(Q)$(CC) $(CFLAGS_COMMON) \
	    -Wl,--gc-sections \
	    $(PLATFORM_LDFLAGS) \
	    -o $@ \
	    $(call obj_of,$(CTIDH_FP_SCHEME),$(STARTUP_SOURCE)) \
	    $(BUILD)/$(CTIDH_FP_SCHEME)/obj/test_ctidh_fp.c.o \
	    -Wl,--start-group \
	    $(BUILD)/$(CTIDH_FP_SCHEME)/libscheme.a \
	    $(BUILD)/$(CTIDH_FP_SCHEME)/libcommon.a \
	    -Wl,--end-group

.PHONY: test-ctidh-fp run-test-ctidh-fp
test-ctidh-fp: $(BUILD)/$(CTIDH_FP_SCHEME)/test_ctidh_fp.$(RUN_IMAGE)
run-test-ctidh-fp: $(BUILD)/$(CTIDH_FP_SCHEME)/test_ctidh_fp.$(RUN_IMAGE)
	@echo "  RUN   $<"
	$(call qemu_run,$<)

# ESP32-C3 RSA accelerator: phases of one call, CPU overlap, operand-read window
#   make PLATFORM=esp32c3 CTIDH_HWMUL=0 CTIDH_FP_SCHEME=ctidh-1024 test-rsa-phases
$(BUILD)/$(CTIDH_FP_SCHEME)/obj/test_rsa_phases.c.o: test/test_rsa_phases.c
	$(Q)mkdir -p $(@D)
	@echo "  CC    $<"
	$(Q)$(CC) -c $(CFLAGS_COMMON) $(SCHEME_CFLAGS_$(CTIDH_FP_SCHEME)) \
	    -Icrypto_nike/$(CTIDH_FP_SCHEME) -o $@ $<

$(BUILD)/$(CTIDH_FP_SCHEME)/test_rsa_phases.elf: \
        $(call obj_of,$(CTIDH_FP_SCHEME),$(STARTUP_SOURCE)) \
        $(BUILD)/$(CTIDH_FP_SCHEME)/obj/test_rsa_phases.c.o \
        $(BUILD)/$(CTIDH_FP_SCHEME)/libscheme.a \
        $(BUILD)/$(CTIDH_FP_SCHEME)/libcommon.a
	$(Q)mkdir -p $(@D)
	@echo "  LD    $@"
	$(Q)$(CC) $(CFLAGS_COMMON) -Wl,--gc-sections $(PLATFORM_LDFLAGS) -o $@ \
	    $(call obj_of,$(CTIDH_FP_SCHEME),$(STARTUP_SOURCE)) \
	    $(BUILD)/$(CTIDH_FP_SCHEME)/obj/test_rsa_phases.c.o \
	    -Wl,--start-group $(BUILD)/$(CTIDH_FP_SCHEME)/libscheme.a \
	    $(BUILD)/$(CTIDH_FP_SCHEME)/libcommon.a -Wl,--end-group

.PHONY: test-rsa-phases
test-rsa-phases: $(BUILD)/$(CTIDH_FP_SCHEME)/test_rsa_phases.$(RUN_IMAGE)

