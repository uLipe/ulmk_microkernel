ARCH ?= tricore
ROOT := ../../../..
TARGET := ctx_early_tricore_test.elf

INTEG_KERNEL_EXTRA_CFLAGS := -DULMK_CSA_CTX_EARLY_TEST=1
INTEG_KERNEL_EXTRA_SRCS := $(CURDIR)/ctx_early_tricore_kernel.c
INTEG_CONFIG := --set ULMK_CONFIG_SIM_EXIT=1

TEST_SRCS := \
	$(ROOT)/components/ulmk_heap/heap.c \
	$(ROOT)/boards/qemu_tc3xx/board_console.c \
	$(ROOT)/boards/qemu_tc3xx/board_sim_exit.c \
	ctx_early_tricore_test.c

SENTINELS := "ctx_early_tricore: PASS"

QEMU_TIMEOUT := 60

include $(ROOT)/tests/integ_common.mk

# TriCore GCC otherwise emits .<symbol> instead of .bss.<symbol>.
CFLAGS += -fno-data-sections
