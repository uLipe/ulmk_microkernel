/* SPDX-License-Identifier: MIT */
/*
 * boards/qemu_riscv_virt_smp4/board_config.h
 *
 * SoC constants for qemu-system-riscv32 -machine virt -smp 4.
 * Consumed by arch/riscv via arch_config.h and board sources.
 */

#ifndef ULMK_BOARD_CONFIG_H
#define ULMK_BOARD_CONFIG_H

#include <ulmk/resources.h>

/*
 * Sibling of qemu_riscv_virt for 4-hart SMP scale tests (CI + sdk_suite/smp4_*).
 * QEMU: -smp 4.  UP builds still compile with this constant but only hart 0
 * is started unless ULMK_CONFIG_ENABLE_SMP=1.
 */
#ifndef ULMK_ARCH_NUM_CPU
#define ULMK_ARCH_NUM_CPU		4
#endif

/* CLINT for MSIP soft-IRQ / IPI and kernel tick. */
#ifndef ULMK_ARCH_HAVE_CLINT
#define ULMK_ARCH_HAVE_CLINT		1
#endif

#ifndef ULMK_ARCH_HAVE_CLIC
#define ULMK_ARCH_HAVE_CLIC		0
#endif

#ifndef ULMK_ARCH_HAVE_PLIC
#define ULMK_ARCH_HAVE_PLIC		1
#endif

#define ULMK_BOARD_PLIC_BASE		ULMK_DT_PLIC_BASE

#ifndef ULMK_BOARD_CLINT_BASE
#define ULMK_BOARD_CLINT_BASE		ULMK_DT_CLINT_BASE
#endif

#define ULMK_BOARD_TIMER_RTC_BASE	ULMK_DT_RTC_BASE
#define ULMK_BOARD_TIMER_RTC_MAP_SIZE	ULMK_DT_RTC_SIZE
#define ULMK_BOARD_TIMER_PLIC_IRQ	11u
#define ULMK_BOARD_TIMER_HW_CLOCK_HZ	1000000000u
#define ULMK_BOARD_TICK_CLOCK_HZ	10000000u

/*
 * board_timer_now_ticks() reads the low word of CLINT mtime.  QEMU runs the
 * harts untimed, so the CPU clock is nominal and only feeds reports.
 */
#define ULMK_BOARD_FSTM_HZ		ULMK_BOARD_TICK_CLOCK_HZ
#define ULMK_BOARD_FCPU_HZ		100000000u

#ifndef ULMK_ARCH_HAVE_FPU
#define ULMK_ARCH_HAVE_FPU		0
#endif

#ifndef ULMK_ARCH_PMP_NUM
#define ULMK_ARCH_PMP_NUM		8
#endif

/* See qemu_riscv_virt: NAPOT rounds user RAM out over kernel RAM. */
#define ULMK_ARCH_PMP_URAM		4
#define ULMK_ARCH_PMP_URAM_TOR		1
#define ULMK_ARCH_PMP_MMIO		5

#ifndef ULMK_ARCH_IDLE_IS_WFI
#define ULMK_ARCH_IDLE_IS_WFI		0
#endif

/* Generic readable MMIO resource for ULMK_MMAP_PERIPH tests. */
#define ULMK_BOARD_PERIPH_BASE		ULMK_DT_RTC_BASE
#define ULMK_BOARD_PERIPH_SIZE		ULMK_DT_RTC_SIZE

#endif /* ULMK_BOARD_CONFIG_H */
