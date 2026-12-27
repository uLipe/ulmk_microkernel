/* SPDX-License-Identifier: MIT */
/*
 * boards/qemu_riscv_virt/board_config.h
 *
 * SoC constants for qemu-system-riscv32 -machine virt.
 * Consumed by arch/riscv via arch_config.h and board sources.
 */

#ifndef ULMK_BOARD_CONFIG_H
#define ULMK_BOARD_CONFIG_H

#include <ulmk/resources.h>

/*
 * QEMU -machine virt can run multiple harts (-smp N).  SMP builds use 2;
 * UP builds still compile with this constant but only hart 0 is started.
 */
#ifndef ULMK_ARCH_NUM_CPU
#define ULMK_ARCH_NUM_CPU		2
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
/* CLINT mtime timebase (QEMU virt default) for kernel tick */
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

/*
 * User RAM sits directly above kernel RAM and is not a naturally aligned
 * power of two, so NAPOT would round the window outwards over the kernel's
 * own data and hand it to U-mode.  TOR draws the line where the linker put
 * it, at the cost of slot 3 holding the lower bound.
 */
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
