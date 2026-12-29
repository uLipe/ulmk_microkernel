/* SPDX-License-Identifier: MIT */
/*
 * Copyright (c) 2024-2026 Felipe Neves
 *
 * Non-cascading hierarchical timing wheel — kernel/time/timer_wheel.c
 *
 * Inspired by Linux 4.8 timer wheel (Gleixner): timers stay in their level
 * bucket until that coarser clock reaches the slot — no cascade storms.
 * Insert/cancel use bitmask math + intrusive dlist (O(1)).
 */

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <ulmk/microkernel.h>
#include <kernel/include/ulmk_timer.h>

struct timer_wheel {
	sys_dlist_t buckets[ULMK_TIMER_LVL_DEPTH][ULMK_TIMER_LVL_SIZE];
	uint64_t    clk;
	/* Bit i set ⇒ bucket i of that level is non-empty. */
	uint64_t    pending[ULMK_TIMER_LVL_DEPTH];
};

/* Only the IPC owner arms, cancels or expires a timeout. */
static struct timer_wheel wheel;

static unsigned int expiry_bucket(uint64_t expires, unsigned int lvl)
{
	uint64_t idx;

	/*
	 * Round up expiry to the next level granularity so a timer never
	 * fires before its requested time (slack only afterward).
	 */
	expires = (expires + ULMK_TIMER_LVL_GRAN(lvl) - 1u) &
		  ~(uint64_t)(ULMK_TIMER_LVL_GRAN(lvl) - 1u);
	idx = (expires >> ULMK_TIMER_LVL_SHIFT(lvl)) & ULMK_TIMER_LVL_MASK;
	return (unsigned int)idx;
}

static unsigned int level_for_delay(uint32_t delta_ticks)
{
	unsigned int lvl;

	for (lvl = 0u; lvl + 1u < ULMK_TIMER_LVL_DEPTH; lvl++) {
		uint32_t cutoff;

		/*
		 * Level n covers deltas < (LVL_SIZE << LVL_SHIFT(n)).
		 * Level 0: < 64, level 1: < 512, … level 4: < 262144.
		 */
		cutoff = ULMK_TIMER_LVL_SIZE << ULMK_TIMER_LVL_SHIFT(lvl);
		if (delta_ticks < cutoff) {
			return lvl;
		}
	}

	return lvl;
}

void ulmk_timer_init(void)
{
	unsigned int lvl;
	unsigned int b;

	wheel.clk = 0u;
	for (lvl = 0u; lvl < ULMK_TIMER_LVL_DEPTH; lvl++) {
		wheel.pending[lvl] = 0u;
		for (b = 0u; b < ULMK_TIMER_LVL_SIZE; b++) {
			sys_dlist_init(&wheel.buckets[lvl][b]);
		}
	}
}

int ulmk_timer_add(struct ulmk_timeout *to, uint32_t delta_ticks)
{
	unsigned int lvl;
	unsigned int bucket;

	if (!to || !to->cb)
		return ULMK_EINVAL;
	if (delta_ticks == 0u)
		delta_ticks = 1u;
	if (delta_ticks > ULMK_TIMER_TIMEOUT_MAX)
		return ULMK_EINVAL;

	if (sys_dnode_is_linked(&to->node)) {
		sys_dlist_remove(&to->node);
	}

	to->expires = wheel.clk + delta_ticks;
	lvl = level_for_delay(delta_ticks);
	bucket = expiry_bucket(to->expires, lvl);
	sys_dlist_append(&wheel.buckets[lvl][bucket], &to->node);
	wheel.pending[lvl] |= (1ull << bucket);

	return ULMK_OK;
}

bool ulmk_timer_cancel(struct ulmk_timeout *to)
{
	bool removed = false;

	if (!to)
		return false;

	if (sys_dnode_is_linked(&to->node)) {
		sys_dlist_remove(&to->node);
		sys_dnode_init(&to->node);
		removed = true;
		/*
		 * Leave pending bit set — empty buckets are cheap to scan;
		 * clearing would require a full bucket walk.
		 */
	}
	return removed;
}

uint64_t ulmk_timer_jiffies(void)
{
	return wheel.clk;
}

static void collect_bucket(struct timer_wheel *w, unsigned int lvl,
			   unsigned int bucket, sys_dlist_t *out)
{
	sys_dlist_t *src = &w->buckets[lvl][bucket];
	sys_dnode_t *node;
	sys_dnode_t *next;

	SYS_DLIST_FOR_EACH_NODE_SAFE(src, node, next) {
		sys_dlist_remove(node);
		sys_dlist_append(out, node);
	}
	w->pending[lvl] &= ~(1ull << bucket);
}

static void expire_list(sys_dlist_t *list)
{
	/*
	 * Drain by pop-head, not FOR_EACH_NODE_SAFE.  A callback may
	 * cancel another timer still on this pending list; SAFE keeps a
	 * stale "next" that becomes self-linked after cancel and loops
	 * forever with IRQs masked (kills the tick).
	 */
	while (!sys_dlist_is_empty(list)) {
		sys_dnode_t *node = sys_dlist_get(list);
		struct ulmk_timeout *to =
			SYS_DLIST_CONTAINER_OF(node, struct ulmk_timeout, node);
		void (*cb)(struct ulmk_timeout *) = to->cb;

		sys_dnode_init(node);
		if (cb)
			cb(to);
	}
}

void ulmk_timer_run(void)
{
	sys_dlist_t pending;
	unsigned int lvl;

	sys_dlist_init(&pending);

	for (lvl = 0u; lvl < ULMK_TIMER_LVL_DEPTH; lvl++) {
		uint64_t gran = ULMK_TIMER_LVL_GRAN(lvl);
		unsigned int bucket;

		/* Every coarser clock edge is also an edge of this level. */
		if (wheel.clk & (gran - 1u)) {
			break;
		}
		bucket = (wheel.clk >> ULMK_TIMER_LVL_SHIFT(lvl)) & ULMK_TIMER_LVL_MASK;
		if (wheel.pending[lvl] & (1ull << bucket)) {
			collect_bucket(&wheel, lvl, bucket, &pending);
		}
	}

	expire_list(&pending);
}

void ulmk_timer_tick(void)
{
	wheel.clk++;
	ulmk_timer_run();
}
