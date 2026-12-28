/* SPDX-License-Identifier: MIT */
/*
 * Copyright (c) 2024-2026 Felipe Neves
 *
 * Simulator exit — boards/qemu_tc3xx/board_sim_exit.c
 *
 * Userspace side of the Linumiz virt console: writing the exit register makes
 * QEMU leave with that status.  The kernel has its own path to the same
 * register in qemu_printk_hook.c; that one is supervisor-only, so a demo
 * running at driver privilege cannot reach it and maps the region itself.
 */

#include <stdint.h>
#include <ulmk/microkernel.h>
#include <ulmk/board.h>
#include <ulmk/resources.h>

__attribute__((noreturn)) void ulmk_board_sim_exit(int code)
{
	volatile uint32_t *reg;

	reg = ulmk_mem_map_resource(ULMK_RESOURCE_ID_FINISHER,
				    ULMK_PERM_READ | ULMK_PERM_WRITE);
	if ((uintptr_t)reg != ULMK_DT_FINISHER_BASE) {
		ulmk_thread_exit();
	}

	*reg = (uint32_t)code;

	for (;;)
		;
}
