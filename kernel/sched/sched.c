/* SPDX-License-Identifier: MIT */
/*
 * Copyright (c) 2024-2026 Felipe Neves
 *
 * Scheduler core — kernel/sched/sched.c
 * Dispatches through ulmk_sched_class_t vtable; manages per-CPU current/idle.
 *
 * Context switches from syscall/IRQ hot paths happen only in
 * ulmk_sched_trap_dispatch() at trap/ISR exit.
 *
 * IRQs are already masked for the whole kernel/ISR gateway on every arch;
 * this file does not nest irq_save/restore.  Cross-CPU shared state uses
 * spin_lock_irqsave at the call sites that touch pools.
 */

#include <stddef.h>
#include <stdbool.h>
#include <ulmk/config.h>
#include <kernel/include/ulmk_sched.h>
#include <kernel/include/ulmk_thread_internal.h>
#include <kernel/include/ulmk_mem_internal.h>
#include <kernel/include/ulmk_percpu.h>
#if ULMK_CONFIG_ENABLE_SMP
#include <kernel/include/ulmk_ipiq.h>
#endif
#include <ulmk_arch.h>

static const ulmk_sched_class_t * UL_KERNEL_BSS sched_class;

void ulmk_sched_mpu_switch(const ulmk_thread_t *th)
{
#if ULMK_ARCH_MPU_EAGER_PHYS
	const ulmk_arch_region_t *pin = &th->areas.physical;
#else
	const ulmk_arch_region_t *pin = &th->stack_region;
#endif

	ulmk_arch_mpu_switch(pin, pin->size ? 1u : 0u,
			     th->privilege == ULMK_PRIV_KERNEL ? 0u : 1u);
}

static inline __attribute__((always_inline))
void sched_mark_preempt_if_higher(ulmk_thread_t *t)
{
	struct ulmk_percpu *pc;
	ulmk_thread_t      *cur;

	pc  = ulmk_percpu_of(t->cpu);
	cur = pc->current;
	if (!cur || (t != cur && t->priority < cur->priority)) {
		pc->needs_resched = true;
	}
}

static void sched_reap_dead(ulmk_thread_t *prev)
{
	struct ulmk_percpu *pc = ulmk_percpu();

	if (!pc->dead_for_cleanup || pc->dead_for_cleanup == prev)
		return;

	ulmk_arch_ctx_free(&pc->dead_for_cleanup->ctx);
	ulmk_thread_free(pc->dead_for_cleanup);
	pc->dead_for_cleanup = NULL;
}

static void sched_switch_to(struct ulmk_percpu *pc, ulmk_thread_t *prev,
			    unsigned int flags)
{
	ulmk_thread_t *next = sched_class->pick_next();

	if (!next) {
		next = pc->idle;
	}

	if (prev == next) {
		/* Some policies leave the selected node on the ready queue. */
		if (sys_dnode_is_linked(&prev->sched_node)) {
			sched_class->dequeue(prev);
		}
		prev->state = UL_THREAD_STATE_RUNNING;
		return;
	}

	ulmk_thread_ensure_ctx(next);
	ulmk_sched_mpu_switch(next);

	pc->current = next;
	next->state = UL_THREAD_STATE_RUNNING;
	ulmk_arch_sched_switch(&prev->ctx, &next->ctx, flags);
}

void ulmk_sched_set_dead_for_cleanup(ulmk_thread_t *th)
{
	struct ulmk_percpu *pc = ulmk_percpu();

	if (pc->dead_for_cleanup) {
		ulmk_arch_ctx_free(&pc->dead_for_cleanup->ctx);
		ulmk_thread_free(pc->dead_for_cleanup);
	}
	pc->dead_for_cleanup = th;
}

void ulmk_sched_init(void)
{
	ulmk_percpu_init();
	sched_class = NULL;
}

void ulmk_sched_set_class(const ulmk_sched_class_t *cls)
{
	sched_class = cls;
	cls->init();
}

void ulmk_sched_start(void)
{
	struct ulmk_percpu *pc = ulmk_percpu();
	ulmk_thread_t      *first = sched_class->pick_next();

	ulmk_thread_ensure_ctx(first);

	/*
	 * Publish current before online/armed.  A remote enqueue IPI that
	 * lands with current==NULL only arms needs_resched; sched_start
	 * must keep that flag on SMP so the first trap/ISR exit can switch.
	 */
	pc->current  = first;
	first->state = UL_THREAD_STATE_RUNNING;
	pc->online   = true;
#if ULMK_CONFIG_ENABLE_SMP
	if (ulmk_arch_cpu_id() != 0u) {
		ulmk_arch_secondary_mark_ready();
	}
#else
	pc->needs_resched = false;
#endif
	ulmk_sched_mpu_switch(first);
	ulmk_arch_sched_switch(&pc->startup_ctx, &first->ctx,
			       ULMK_SCHED_SWITCH_COOP);
}

void ulmk_sched_request_resched(void)
{
	ulmk_percpu()->needs_resched = true;
}

static void enqueue_local(ulmk_thread_t *t)
{
	if (t->suspend_on_wake) {
		t->suspend_on_wake = false;
		t->state = UL_THREAD_STATE_SUSPENDED;
		return;
	}
	sched_class->enqueue(t);
	sched_mark_preempt_if_higher(t);
}

#if ULMK_CONFIG_ENABLE_SMP
static uint32_t wake_local(void *arg)
{
	ulmk_thread_t *t = arg;

	if (t->state == UL_THREAD_STATE_READY) {
		enqueue_local(t);
	}
	ulmk_ipiq_publish(&t->wake_pending, 0u);
	return 0u;
}
#endif

void ulmk_sched_enqueue(ulmk_thread_t *t)
{
#if ULMK_CONFIG_ENABLE_SMP
	/* Only the bootstrap CPU initializes a secondary's offline idle RQ. */
	if (t->cpu != ulmk_arch_cpu_id() && t != ulmk_percpu_of(t->cpu)->idle) {
		t->wake = (struct ulmk_request){ wake_local, t, NULL };
		ulmk_ipiq_publish(&t->wake_pending, 1u);
		ulmk_xcall_post(t->cpu, &t->wake);
		return;
	}
#endif
	enqueue_local(t);
}

void ulmk_sched_dequeue(ulmk_thread_t *t)
{
#if ULMK_CONFIG_ENABLE_SMP
	/* A proxy blocking the remote syscall caller never owns a ready node. */
	if (t->cpu != ulmk_arch_cpu_id()) {
		return;
	}
#endif
	sched_class->dequeue(t);
}

void ulmk_sched_enqueue_locked(ulmk_thread_t *t)
{
	ulmk_sched_enqueue(t);
}

void ulmk_sched_dequeue_locked(ulmk_thread_t *t)
{
	ulmk_sched_dequeue(t);
}

ulmk_thread_t *ulmk_sched_current(void)
{
	return ulmk_percpu()->current;
}

ulmk_thread_t *ulmk_sched_peek_next(void)
{
	return sched_class ? sched_class->peek_next() : NULL;
}

void ulmk_sched_trap_dispatch(bool from_isr)
{
	struct ulmk_percpu *pc = ulmk_percpu();
	ulmk_thread_t      *cur = pc->current;
	ulmk_thread_t      *next;
	bool                want;

	if (!cur || !sched_class) {
		return;
	}

	want = pc->needs_resched;
	pc->needs_resched = false;

	if (cur->state != UL_THREAD_STATE_RUNNING) {
		sched_reap_dead(cur);
		sched_switch_to(pc, cur, ULMK_SCHED_SWITCH_COOP);
		return;
	}

	if (!want) {
		next = sched_class->peek_next();
		if (!next || next == cur || next->priority >= cur->priority) {
			return;
		}
	}

	if (sys_dnode_is_linked(&cur->sched_node)) {
		sched_class->dequeue(cur);
	}
	cur->state = UL_THREAD_STATE_READY;
	sched_class->enqueue(cur);

	sched_switch_to(pc, cur, from_isr ? ULMK_SCHED_SWITCH_PREEMPT_ISR :
					    ULMK_SCHED_SWITCH_COOP);
}
