/* SPDX-License-Identifier: MIT */
/*
 * Kernel-side QEMU virt console hooks — boards/qemu_tc3xx/qemu_printk_hook.c
 *
 * Linked into libulmk_kernel.a; not userspace board code.
 */

#include <stdint.h>
#include <kernel/include/ulmk_printk.h>
#include <ulmk/resources.h>

void ulmk_printk_char_out(char c)
{
	volatile uint32_t *reg =
		(volatile uint32_t *)(uintptr_t)ULMK_DT_CONSOLE_BASE;

	*reg = (uint32_t)(uint8_t)c;
}

__attribute__((noreturn)) void ulmk_sim_exit(int code)
{
	volatile uint32_t *reg =
		(volatile uint32_t *)(uintptr_t)ULMK_DT_FINISHER_BASE;

	*reg = (uint32_t)code;
	for (;;)
		;
}
