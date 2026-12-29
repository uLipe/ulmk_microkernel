/* SPDX-License-Identifier: MIT */
/*
 * TriCore CSA early context fabrication — userspace sentinel.
 * Core path runs in ctx_early_tricore_kernel.c before MPU enable.
 */

#include <stdint.h>
#include <ulmk/board.h>
#include <ulmk/microkernel.h>
#include <board_console.h>

/* Publish the result without a userspace call into kernel text. */
uint32_t csa_ctx_passes;

void ulmk_root_thread(const ulmk_boot_info_t *info)
{
	if (board_console_start(info) == ULMK_TID_INVALID) {
		ulmk_board_sim_exit(1);
	}
	if (csa_ctx_passes == 2u && !info->csa_pool_base && !info->csa_pool_size) {
		board_console_puts("ctx_early_tricore: PASS\n");
		ulmk_board_sim_exit(0);
	}

	board_console_puts("ctx_early_tricore: FAIL\n");
	ulmk_board_sim_exit(1);
}
