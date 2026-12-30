ARCH ?= tricore
ROOT := ../../../..
TARGET := ctx_early_tricore_test.elf

INTEG_KERNEL_EXTRA_CFLAGS := -DUL_KERNEL_PRE_ROOT_HOOK=1
# integ_kernel.mk maps ROOT-relative sources into its cleanable object tree.
INTEG_KERNEL_EXTRA_SRCS := $(ROOT)/tests/sdk_suite/arch_whitebox/ctx_early_tricore/ctx_early_tricore_kernel.c
INTEG_CONFIG := --set ULMK_CONFIG_SIM_EXIT=1

TEST_SRCS := \
	$(ROOT)/components/ulmk_heap/heap.c \
	$(ROOT)/boards/qemu_tc3xx/board_console.c \
	$(ROOT)/boards/qemu_tc3xx/board_sim_exit.c \
	ctx_early_tricore_test.c

SENTINELS := "ulmk Microkernel v" "ctx_early_tricore: PASS"

QEMU_TIMEOUT := 60

include $(ROOT)/tests/integ_common.mk

# TriCore GCC otherwise emits .<symbol> instead of .bss.<symbol>.
CFLAGS += -fno-data-sections

# QEMU runs the primary CSA test; CPU2 objects never enter its ELF.
.PHONY: check_boot_cpu check_csa_mpu
run: check_boot_cpu check_csa_mpu
check_boot_cpu: $(TARGET)
	@python3 check_boot_cpu.py $(ROOT) $(CC) $(INTEG_KERNEL_CFLAGS)

check_csa_mpu: csa_mpu.S | gen_config
	$(CC) $(ARCH_CFLAGS) -nostdlib $(LDFLAGS) $< -o $(GEN_INC)/csa_mpu.elf
	timeout --kill-after=2 5 $(QEMU) -machine $(MACHINE) -nographic \
		-kernel $(GEN_INC)/csa_mpu.elf </dev/null
	@echo "ctx_early_tricore: implicit CSA and explicit MPU check PASS"
