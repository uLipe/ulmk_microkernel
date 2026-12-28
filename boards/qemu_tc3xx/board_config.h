/* SPDX-License-Identifier: MIT */
/*
 * boards/qemu_tc3xx/board_config.h
 *
 * SoC / platform constants for QEMU KIT_AURIX_TC397B_TRB (Linumiz).
 * Consumed by arch/tricore via arch_config.h and by board sources.
 *
 * Real silicon boards supply their own board_config.h with TC27x addresses.
 */

#ifndef ULMK_BOARD_CONFIG_H
#define ULMK_BOARD_CONFIG_H

#include <ulmk/resources.h>

/* QEMU TriCore emulates CPU0 only. */
#ifndef ULMK_ARCH_NUM_CPU
#define ULMK_ARCH_NUM_CPU		1
#endif

/* ── IRQ: AURIX Service Request (SRC) block ─────────────────────────────── */

#define ULMK_BOARD_SRC_BASE		ULMK_DT_SRC_BASE
#define ULMK_BOARD_SRC_SRE_BIT		10u	/* QEMU tc4x_mode=0 */

/* STM0 compare-match → SRPN 50 (kernel arch tick; keep clear of low SRPNs) */
#define ULMK_BOARD_SRC_STM0_SR0		(ULMK_BOARD_SRC_BASE + 0x300u)
#define ULMK_BOARD_IRQ_TICK		50u
#define ULMK_BOARD_TICK_CLOCK_HZ	50000000u

/* ── Timer peripheral (STM0) ───────────────────────────────────────────── */

#define ULMK_BOARD_STM0_BASE		ULMK_DT_STM0_BASE

/* ── Memory map (MPU coarse regions; must match memory.ld ORIGIN) ──────── */

#define ULMK_BOARD_FLASH_BASE		ULMK_DT_KERNEL_FLASH_BASE
#define ULMK_BOARD_FLASH_SIZE		ULMK_DT_KERNEL_FLASH_SIZE
#define ULMK_BOARD_RAM_BASE		ULMK_DT_KERNEL_RAM_BASE
#define ULMK_BOARD_RAM_SIZE		ULMK_DT_KERNEL_RAM_SIZE

/* Generic readable MMIO resource for ULMK_MMAP_PERIPH tests. */
#define ULMK_BOARD_PERIPH_BASE		ULMK_DT_STM0_COUNT_BASE
#define ULMK_BOARD_PERIPH_SIZE		ULMK_DT_STM0_COUNT_SIZE

/* ── Arch build quirks for this emulation target ───────────────────────── */

#define ULMK_BOARD_IDLE_IS_WAIT		0	/* NOP idle — QEMU WAIT stalls */
#define ULMK_BOARD_MPU_NUM_DPR		4
#define ULMK_BOARD_MPU_NUM_CPR		4

/* TriCore ISA: QEMU TC397B models TC1.6.2 (TC3xx). */
#define ULMK_BOARD_TRICORE_ISA_MAJOR	1
#define ULMK_BOARD_TRICORE_ISA_MINOR	6
#define ULMK_BOARD_TRICORE_ISA_PATCH	2

#endif /* ULMK_BOARD_CONFIG_H */
