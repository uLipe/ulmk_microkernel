/* SPDX-License-Identifier: MIT */
/*
 * TriCore CSA early context test — kernel-side (runs before MPU enable).
 */

#include <stdint.h>
#include <ulmk/microkernel.h>
#include <ulmk_arch.h>
#include <kernel/include/ulmk_printk.h>

#define EXPECTED_ARG	((void *)0xC0FFEE42u)
#define CSA_LINK_MASK	0x000fffffu

static volatile uintptr_t g_ctx_early_result;
extern uint32_t csa_ctx_passes;

static ulmk_arch_ctx_t g_ctx_root;
static ulmk_arch_ctx_t g_ctx_worker;
static uint8_t g_worker_stack[2048] __attribute__((aligned(8)));

static void worker_fn(void *arg)
{
	g_ctx_early_result = (uintptr_t)arg;
	ulmk_arch_ctx_switch(&g_ctx_worker, &g_ctx_root);
	for (;;)
		;
}

void ulmk_kernel_pre_root_hook(void)
{
	volatile uint32_t *lower;
	uint32_t link;
	uint32_t word = 0u;
	ulmk_arch_irq_key_t key;

	key = ulmk_arch_cpu_irq_save();
	if (ulmk_arch_atomic_cas(&word, 0u, 1u) != 0u || word != 1u ||
	    ulmk_arch_cpu_irq_save() != key) {
		ulmk_printk("ctx_early_tricore: masked CAS — FAIL\n");
		return;
	}
	g_ctx_early_result = 0u;

	ulmk_arch_ctx_init(&g_ctx_worker,
			 worker_fn,
			 EXPECTED_ARG,
			 (uintptr_t)(g_worker_stack + sizeof(g_worker_stack)),
			 ULMK_PRIV_KERNEL);

	ulmk_arch_ctx_switch(&g_ctx_root, &g_ctx_worker);

	if (g_ctx_early_result == (uintptr_t)EXPECTED_ARG) {
		csa_ctx_passes = 1u;
		ulmk_printk("ctx_early_tricore: early arg pass — OK\n");
	} else {
		ulmk_printk("ctx_early_tricore: early arg pass — FAIL\n");
	}

	/*
	 * SDK mem_isolation: the recycled link 0x3fd70102 carried UL into
	 * a fresh lower context, causing CTYP on RSLCX. Inspect the saved
	 * lower -> upper link before any further CALL can reuse that CSA.
	 */
	link = g_ctx_worker.pcxi;
	lower = (volatile uint32_t *)(((link & 0xf0000u) << 12) |
				     ((link & 0xffffu) << 6));
	link = lower[0] & CSA_LINK_MASK;
	ulmk_arch_ctx_free(&g_ctx_worker);
	if (!link || lower[0] != link) {
		ulmk_printk("ctx_early_tricore: recycled CSA flags — FAIL\n");
		return;
	}
	g_ctx_early_result = 0u;
	ulmk_arch_ctx_init(&g_ctx_worker,
			    worker_fn,
			    EXPECTED_ARG,
			    (uintptr_t)(g_worker_stack + sizeof(g_worker_stack)),
			    ULMK_PRIV_KERNEL);
	ulmk_arch_ctx_switch(&g_ctx_root, &g_ctx_worker);
	ulmk_arch_ctx_free(&g_ctx_worker);
	if (g_ctx_early_result == (uintptr_t)EXPECTED_ARG) {
		csa_ctx_passes++;
	}
}
