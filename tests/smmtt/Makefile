CROSS_COMPILE ?= riscv64-unknown-elf-
CC = $(CROSS_COMPILE)gcc
OBJCOPY = $(CROSS_COMPILE)objcopy
OBJDUMP = $(CROSS_COMPILE)objdump

CFLAGS = -march=rv64gch -mabi=lp64d -mcmodel=medany -nostdlib -ffreestanding -O2 -Wall \
         -Icommon -fno-stack-protector -fno-asynchronous-unwind-tables
LDFLAGS = -T common/link.ld

COMMON_SRCS = common/start.S common/test_main.c
COMMON_HDRS = $(wildcard common/*.h)
# Everything a change to which must rebuild the binaries.
COMMON_DEPS = $(COMMON_SRCS) $(COMMON_HDRS) common/link.ld
OUTDIR = build

# 1. Automatically find all test source files
TEST_SRCS = $(wildcard tests/test_*.c)

# 2. Extract module IDs (e.g., mmpt, msdcfg, mpt_perm, mfence, mpt_cache, mpt_invalid)
MODULES = $(patsubst tests/test_%.c,%,$(TEST_SRCS))

.PHONY: all clean $(MODULES)

all: $(OUTDIR)/smmtt-all.bin

# Macro rule for compiling individual modules
define make-module-target
$(1): $$(OUTDIR)/smmtt-$(1).bin

$$(OUTDIR)/smmtt-$(1).bin: tests/test_$(1).c $$(COMMON_DEPS) | $$(OUTDIR)
	$$(CC) $$(CFLAGS) $$(COMMON_SRCS) tests/test_$(1).c $$(LDFLAGS) -o $$(OUTDIR)/smmtt-$(1).elf
	$(call check_no_fp,$$(OUTDIR)/smmtt-$(1).elf)
	$$(OBJCOPY) -O binary $$(OUTDIR)/smmtt-$(1).elf $$@
endef

$(OUTDIR):
	mkdir -p $(OUTDIR)

# trap_entry and run_in_priv do not save the floating-point registers, so the
# image must not contain any FP instruction (fence, sfence and hfence do not
# match the pattern).
FP_INSN = '^[[:space:]]*[0-9a-f]+:[[:space:]]+[0-9a-f]+[[:space:]]+(c\.f[a-z]|f[a-df-z][a-z0-9.]*)'
define check_no_fp
@if $(OBJDUMP) -d $(1) | grep -q -E $(FP_INSN); then \
	echo "$(1): floating-point instruction in the image, but trap_entry does not save FP registers:"; \
	$(OBJDUMP) -d $(1) | grep -m 5 -E $(FP_INSN); exit 1; \
fi
endef

# Monolithic all-in-one suite target
$(OUTDIR)/smmtt-all.bin: $(TEST_SRCS) $(COMMON_DEPS) | $(OUTDIR)
	$(CC) $(CFLAGS) $(COMMON_SRCS) $(TEST_SRCS) $(LDFLAGS) -o $(OUTDIR)/smmtt-all.elf
	$(call check_no_fp,$(OUTDIR)/smmtt-all.elf)
	$(OBJCOPY) -O binary $(OUTDIR)/smmtt-all.elf $@

# Automatically generate targets for all discovered modules!
$(foreach mod,$(MODULES),$(eval $(call make-module-target,$(mod))))

clean:
	rm -rf $(OUTDIR)
