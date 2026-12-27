/* SPDX-License-Identifier: MIT */
/*
 * Copyright (c) 2024-2026 Felipe Neves
 *
 * Cross-CPU calls — kernel/sched/xcall.c
 *
 * Each source owns one producer index per destination. IRQs are off,
 * so the only re-entry is explicit service while waiting for a peer.
 */

#include <stdbool.h>
#include <stddef.h>
#include <ulmk/config.h>
#include <kernel/include/ulmk_percpu.h>
#include <kernel/include/ulmk_xcall.h>
#include <ulmk_arch.h>

#if ULMK_CONFIG_ENABLE_SMP
#include <kernel/include/ulmk_ipiq.h>
#include <kernel/include/ulmk_printk.h>

struct ulmk_completion {
	uint32_t rc;
	uint32_t done;
};

static struct ulmk_ipiq inbox[ULMK_NR_CPUS][ULMK_NR_CPUS - 1u];

static struct ulmk_ipiq *route(uint32_t src, uint32_t dst)
{
	return &inbox[dst][src - (src > dst)];
}

static void run_request(struct ulmk_request *req)
{
	struct ulmk_completion *reply = req->reply;
	uint32_t rc = req->fn(req->arg);

	/* An asynchronous callback may have consumed its own storage. */
	if (reply) {
		reply->rc = rc;
		ulmk_ipiq_publish(&reply->done, 1u);
	}
}

void ulmk_xcall_service(void)
{
	uint32_t me = ulmk_arch_cpu_id();
	uint32_t i;
	bool pending = false;

	for (i = 0u; i < ULMK_NR_CPUS - 1u; i++) {
		struct ulmk_ipiq *q = &inbox[me][i];
		struct ulmk_request *req;
		uint32_t count;

		for (count = 0u; count < ULMK_IPIQ_CAPACITY; count++) {
			req = ulmk_ipiq_pop(q);
			if (!req) {
				break;
			}
			run_request(req);
		}
		if (count == ULMK_IPIQ_CAPACITY && ulmk_ipiq_pending(q)) {
			pending = true;
		}
	}
	if (pending) {
		ulmk_arch_ipi_pulse_self();
	}
}

/*
 * Never abandon a published pointer or return a false shootdown ACK.
 * Failure of a CPU to progress is fatal; this is a poll budget, not time.
 */
static void progress(uint32_t cpu, uint32_t *budget)
{
	if (!--*budget) {
		ulmk_printk("IPIQ stalled on CPU%u\n", (unsigned)cpu);
		ulmk_kern_trap_panic();
	}
	ulmk_xcall_service();
}

void ulmk_xcall_post(uint32_t cpu, struct ulmk_request *req)
{
	uint32_t me = ulmk_arch_cpu_id();
	struct ulmk_ipiq *q;
	uint32_t budget = 1u << 20;

	if (cpu == me) {
		run_request(req);
		return;
	}
	q = route(me, cpu);
	while (!ulmk_ipiq_push(q, req)) {
		progress(cpu, &budget);
	}
	ulmk_arch_send_ipi(cpu);
}

uint32_t ulmk_xcall(uint32_t cpu, ulmk_xcall_fn_t fn, void *arg)
{
	struct ulmk_completion reply = { 0 };
	struct ulmk_request req = { fn, arg, &reply };
	uint32_t budget = 1u << 20;

	if (cpu == ulmk_arch_cpu_id()) {
		return fn(arg);
	}
	ulmk_xcall_post(cpu, &req);
	while (!ulmk_ipiq_observe(&reply.done)) {
		progress(cpu, &budget);
	}
	return reply.rc;
}

#endif /* ULMK_CONFIG_ENABLE_SMP */
