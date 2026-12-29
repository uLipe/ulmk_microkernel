/* SPDX-License-Identifier: MIT */
/*
 * Copyright (c) 2024-2026 Felipe Neves
 *
 * Unit tests for the RT-FIFO scheduler — runs on host with mocked arch.
 *
 * Covers: priority ordering, FIFO within same priority, enqueue/dequeue,
 * yield re-insertion, empty-queue idle switch, self-switch guard.
 */

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>

#include <kernel/include/ulmk_sched.h>
#include <kernel/include/ulmk_percpu.h>

/* =========================================================================
 * Arch stub — records context switches without executing any assembly
 * ========================================================================= */

static int switch_count;
static int map_count;
static unsigned int last_flags;
static ulmk_arch_ctx_t *last_from;
static const ulmk_arch_ctx_t *last_to;

void ulmk_arch_sched_switch(ulmk_arch_ctx_t *from, const ulmk_arch_ctx_t *to,
			    unsigned int flags)
{
	switch_count++;
	last_flags = flags;
	last_from = from;
	last_to   = to;
}

void ulmk_arch_ctx_free(ulmk_arch_ctx_t *c) { (void)c; }
void ulmk_arch_mpu_switch(const ulmk_arch_region_t *r, uint8_t n, uint8_t p)
{
	(void)r; (void)n; (void)p;
	map_count++;
}
void ulmk_arch_tick_init(uint32_t tick_hz) { (void)tick_hz; }
void ulmk_thread_free(ulmk_thread_t *t) { (void)t; }

/* =========================================================================
 * Test harness
 * ========================================================================= */

static int tests_run;
static int tests_failed;

#define CHECK(cond, msg) \
	do { \
		tests_run++; \
		if (!(cond)) { \
			tests_failed++; \
			printf("  FAIL [line %d] %s\n", __LINE__, (msg)); \
		} else { \
			printf("  PASS %s\n", (msg)); \
		} \
	} while (0)

static void sched_reset(void)
{
	switch_count = 0;
	map_count    = 0;
	last_from    = NULL;
	last_to      = NULL;
	ulmk_sched_init();
	ulmk_sched_set_class(&ulmk_bitmap_rt_class);
}

static void make_thread(ulmk_thread_t *t, uint8_t prio)
{
	memset(t, 0, sizeof(*t));
	t->tid      = (ulmk_tid_t)(uintptr_t)t;
	t->priority = prio;
	t->state    = UL_THREAD_STATE_READY;
	sys_dnode_init(&t->sched_node);
	sys_dnode_init(&t->ipc_node);
	sys_dnode_init(&t->reg_node);
}

/* =========================================================================
 * Test cases
 * ========================================================================= */

static void test_empty_queue(void)
{
	printf("\n[test_empty_queue]\n");
	sched_reset();
	CHECK(ulmk_sched_peek_next() == NULL, "peek_next on empty queue → NULL");
}

static void test_single_enqueue(void)
{
	ulmk_thread_t t;

	printf("\n[test_single_enqueue]\n");
	sched_reset();
	make_thread(&t, 5);
	ulmk_sched_enqueue(&t);
	CHECK(ulmk_sched_peek_next() == &t, "single thread picked");
	CHECK(t.state == UL_THREAD_STATE_READY, "enqueue sets READY");
}

static void test_priority_order(void)
{
	ulmk_thread_t lo, hi, mid;

	printf("\n[test_priority_order]\n");
	sched_reset();
	make_thread(&lo,  10);
	make_thread(&hi,  1);
	make_thread(&mid, 5);

	ulmk_sched_enqueue(&lo);
	ulmk_sched_enqueue(&hi);
	ulmk_sched_enqueue(&mid);

	CHECK(ulmk_sched_peek_next() == &hi, "prio=1 picked over prio=5 and prio=10");
}

static void test_bitmap_levels(void)
{
	static ulmk_thread_t threads[256];
	ulmk_thread_t peer;
	uint32_t i;

	sched_reset();
	for (i = 256u; i > 0u; i--) {
		make_thread(&threads[i - 1u], (uint8_t)(i - 1u));
		ulmk_sched_enqueue(&threads[i - 1u]);
	}
	/* The last priority in group 0 still has a FIFO peer after dequeue. */
	make_thread(&peer, 31u);
	ulmk_sched_enqueue(&peer);
	for (i = 0u; i < 256u; i++) {
		if (ulmk_sched_peek_next() != &threads[i]) {
			break;
		}
		if (i & 1u) {
			ulmk_sched_dequeue(&threads[i]);
		} else if (ulmk_bitmap_rt_class.pick_next() != &threads[i]) {
			break;
		}
		if (i == 31u) {
			CHECK(ulmk_bitmap_rt_class.pick_next() == &peer,
			      "retain group until the last FIFO peer is removed");
		}
	}
	CHECK(i == 256u, "all priorities across eight bitmap groups, including idle");
	CHECK(!ulmk_sched_peek_next(), "last group removed");
	ulmk_sched_enqueue(&threads[128]);
	CHECK(ulmk_bitmap_rt_class.pick_next() == &threads[128],
	      "repopulate an empty group");
}

static void test_fifo_within_priority(void)
{
	ulmk_thread_t a, b, c;

	printf("\n[test_fifo_within_priority]\n");
	sched_reset();
	make_thread(&a, 3);
	make_thread(&b, 3);
	make_thread(&c, 3);

	ulmk_sched_enqueue(&a);
	ulmk_sched_enqueue(&b);
	ulmk_sched_enqueue(&c);

	CHECK(ulmk_sched_peek_next() == &a,
	      "first enqueued is head of same-priority group");
}

static void test_dequeue(void)
{
	ulmk_thread_t a, b;

	printf("\n[test_dequeue]\n");
	sched_reset();
	make_thread(&a, 1);
	make_thread(&b, 2);

	ulmk_sched_enqueue(&a);
	ulmk_sched_enqueue(&b);
	ulmk_sched_dequeue(&a);

	CHECK(ulmk_sched_peek_next() == &b, "dequeued thread no longer picked");
	CHECK(!sys_dnode_is_linked(&a.sched_node), "dequeued thread node cleared");
}

static void test_dequeue_not_enqueued(void)
{
	ulmk_thread_t a, b;

	printf("\n[test_dequeue_not_enqueued]\n");
	sched_reset();
	make_thread(&a, 2);
	make_thread(&b, 3);

	ulmk_sched_enqueue(&b);
	ulmk_sched_dequeue(&a); /* a never enqueued — must not corrupt */

	CHECK(ulmk_sched_peek_next() == &b, "queue intact after spurious dequeue");
}

static void test_yield_reorder(void)
{
	ulmk_thread_t a, b;

	printf("\n[test_yield_reorder]\n");
	sched_reset();
	make_thread(&a, 5);
	make_thread(&b, 5);

	ulmk_sched_enqueue(&a);
	ulmk_sched_enqueue(&b);

	ulmk_sched_dequeue(&a);
	ulmk_sched_enqueue(&a);

	CHECK(ulmk_sched_peek_next() == &b,
	      "after yield, peer at same priority becomes head");
}

static void test_sched_start(void)
{
	ulmk_thread_t a, idle;

	printf("\n[test_sched_start]\n");
	sched_reset();
	make_thread(&a,    3);
	make_thread(&idle, 255);

	ulmk_sched_enqueue(&idle);
	ulmk_sched_enqueue(&a);
	ulmk_sched_trap_dispatch(true);
	CHECK(!switch_count && !map_count, "no dispatch before startup");
	ulmk_sched_start();

	CHECK(switch_count == 1,  "ulmk_sched_start triggers one switch");
	CHECK(last_from == &ulmk_percpu()->startup_ctx &&
	      last_flags == ULMK_SCHED_SWITCH_COOP, "startup uses the boot context");
	CHECK(last_to == &a.ctx,  "switched TO thread a");
	CHECK(ulmk_sched_current() == &a,             "sched_current = a after start");
	CHECK(a.state == UL_THREAD_STATE_RUNNING,   "thread state = RUNNING");
}

static void test_schedule_to_idle_on_empty(void)
{
	ulmk_thread_t a, idle;

	printf("\n[test_schedule_to_idle_on_empty]\n");
	sched_reset();
	make_thread(&a,    3);
	make_thread(&idle, 255);

	ulmk_sched_enqueue(&idle);
	ulmk_sched_enqueue(&a);
	ulmk_sched_start();
	switch_count = 0;

	/* a exits: dequeue and schedule → idle is the only remaining thread */
	a.state = UL_THREAD_STATE_DEAD;
	ulmk_sched_dequeue(&a);
	ulmk_sched_request_resched();
	CHECK(!switch_count, "reschedule request leaves the fault frame active");
	ulmk_sched_trap_dispatch(false);

	CHECK(switch_count == 1,         "schedule with no work → one switch");
	CHECK(last_to == &idle.ctx,      "switch to idle thread");
	CHECK(ulmk_sched_current() == &idle, "sched_current = idle");
}

static void test_self_switch_guard(void)
{
	ulmk_thread_t a, idle;

	printf("\n[test_self_switch_guard]\n");
	sched_reset();
	make_thread(&a,    5);
	make_thread(&idle, 255);

	ulmk_sched_enqueue(&idle);
	ulmk_sched_enqueue(&a);
	ulmk_sched_start();
	switch_count = 0;

	/* Yield of only thread at its priority: from == to → no switch */
	a.state = UL_THREAD_STATE_READY;
	ulmk_sched_dequeue(&a);
	ulmk_sched_enqueue(&a);
	ulmk_sched_trap_dispatch(false);

	CHECK(switch_count == 0,
	      "from==to guard skips switch when only one thread");
	ulmk_sched_request_resched();
	ulmk_sched_trap_dispatch(true);
	CHECK(!switch_count && map_count == 1, "self-preemption keeps the active map");
	CHECK(a.state == UL_THREAD_STATE_RUNNING && !sys_dnode_is_linked(&a.sched_node),
	      "self-preemption removes current from the ready queue");
}

static void test_isr_preempt(void)
{
	ulmk_thread_t a;
	ulmk_thread_t b;

	sched_reset();
	make_thread(&a, 5);
	make_thread(&b, 3);
	ulmk_sched_enqueue(&a);
	ulmk_sched_start();
	ulmk_sched_enqueue(&b);
	ulmk_sched_trap_dispatch(true);
	CHECK(switch_count == 2 && map_count == 2 && last_from == &a.ctx &&
	      last_to == &b.ctx && last_flags == ULMK_SCHED_SWITCH_PREEMPT_ISR,
	      "IRQ exit hands one preemption to the port");
	CHECK(ulmk_sched_current() == &b && ulmk_sched_peek_next() == &a,
	      "preempted thread remains ready");
	ulmk_sched_trap_dispatch(true);
	CHECK(switch_count == 2 && map_count == 2, "lower priority cannot preempt");
	b.state = UL_THREAD_STATE_BLOCKED;
	ulmk_sched_trap_dispatch(true);
	CHECK(switch_count == 3 && last_flags == ULMK_SCHED_SWITCH_COOP &&
	      last_to == &a.ctx, "non-running current is not an ISR preemption");
}

static void test_trap_dispatch_blocked(void)
{
	ulmk_thread_t a, b, idle;

	printf("\n[test_trap_dispatch_blocked]\n");
	sched_reset();
	make_thread(&a,    5);
	make_thread(&b,    3);
	make_thread(&idle, 255);

	ulmk_sched_enqueue(&idle);
	ulmk_sched_enqueue(&a);
	ulmk_sched_start();
	switch_count = 0;

	/* Simulate deferred block: a leaves READY queue, b is woken. */
	a.state = UL_THREAD_STATE_BLOCKED;
	ulmk_sched_dequeue(&a);
	ulmk_sched_enqueue(&b);

	ulmk_sched_trap_dispatch(false);

	CHECK(switch_count == 1, "blocked current → switch at trap exit");
	CHECK(last_flags == ULMK_SCHED_SWITCH_COOP, "blocking trap is cooperative");
	CHECK(ulmk_sched_current() == &b, "switched to higher-prio ready b");
	CHECK(b.state == UL_THREAD_STATE_RUNNING, "b is RUNNING");
}

static void test_trap_dispatch_request_resched(void)
{
	ulmk_thread_t a, b, idle;

	printf("\n[test_trap_dispatch_request_resched]\n");
	sched_reset();
	make_thread(&a,    5);
	make_thread(&b,    5);
	make_thread(&idle, 255);

	ulmk_sched_enqueue(&idle);
	ulmk_sched_enqueue(&a);
	ulmk_sched_enqueue(&b);
	ulmk_sched_start();
	switch_count = 0;

	/* Yield rotation at equal prio — request_resched forces pick. */
	a.state = UL_THREAD_STATE_READY;
	ulmk_sched_dequeue(&a);
	ulmk_sched_enqueue(&a);
	ulmk_sched_request_resched();
	ulmk_sched_trap_dispatch(false);

	CHECK(switch_count == 1, "request_resched → switch at trap exit");
	CHECK(ulmk_sched_current() == &b, "FIFO peer b runs next");
}

/* =========================================================================
 * Main
 * ========================================================================= */

int main(void)
{
	printf("=== sched unit tests ===\n");

	test_empty_queue();
	test_single_enqueue();
	test_priority_order();
	test_bitmap_levels();
	test_fifo_within_priority();
	test_dequeue();
	test_dequeue_not_enqueued();
	test_yield_reorder();
	test_sched_start();
	test_schedule_to_idle_on_empty();
	test_self_switch_guard();
	test_isr_preempt();
	test_trap_dispatch_blocked();
	test_trap_dispatch_request_resched();

	printf("\n=== results: %d/%d passed ===\n",
	       tests_run - tests_failed, tests_run);

	return tests_failed ? 1 : 0;
}
