/* SPDX-License-Identifier: MIT */
/*
 * Copyright (c) 2024-2026 Felipe Neves
 *
 * Simulator exit — boards/qemu_riscv_virt_smp4/board_sim_exit.c
 *
 * The virt machine exposes the SiFive test finisher; writing PASS with a
 * status in the upper half powers the machine down.  Runs at driver privilege
 * out of the board archive, so it maps the register itself.
 */

#include <stdint.h>
#include <ulmk/microkernel.h>
#include <ulmk/board.h>
#include <ulmk/resources.h>

#define FINISHER_BASE   ULMK_DT_FINISHER_BASE
#define FINISHER_PASS   0x5555U

__attribute__((noreturn)) void ulmk_board_sim_exit(int code)
{
	volatile uint32_t *fin;

	fin = ulmk_mem_map_resource(ULMK_RESOURCE_ID_FINISHER,
				    ULMK_PERM_READ | ULMK_PERM_WRITE);
	if ((uintptr_t)fin != FINISHER_BASE) {
		ulmk_thread_exit();
	}

	*fin = FINISHER_PASS | ((uint32_t)(code & 0xFF) << 16);

	for (;;)
		;
}
