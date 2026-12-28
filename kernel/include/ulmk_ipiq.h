/* SPDX-License-Identifier: MIT */
#ifndef UL_IPIQ_H
#define UL_IPIQ_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ULMK_IPIQ_CAPACITY	4u

/*
 * One zero-initialized queue per directed CPU pair, in coherent shared RAM.
 * Only the producer advances head; only the consumer advances tail. Unsigned
 * distance preserves all four slots even when the counters wrap.
 */
struct ulmk_ipiq {
	uint32_t head;
	uint32_t tail;
	void *slots[ULMK_IPIQ_CAPACITY];
};

_Static_assert(__atomic_always_lock_free(sizeof(uint32_t), 0),
	       "IPIQ requires lock-free aligned 32-bit atomics");

static inline __attribute__((always_inline))
void ulmk_ipiq_publish(volatile uint32_t *p, uint32_t v)
{
	__atomic_store_n(p, v, __ATOMIC_RELEASE);
}

static inline __attribute__((always_inline))
uint32_t ulmk_ipiq_observe(const volatile uint32_t *p)
{
	return __atomic_load_n(p, __ATOMIC_ACQUIRE);
}

/* Send an IPI after every successful push, including into a nonempty queue. */
static inline __attribute__((always_inline))
bool ulmk_ipiq_push(struct ulmk_ipiq *q, void *ptr)
{
	uint32_t head = __atomic_load_n(&q->head, __ATOMIC_RELAXED);

	if (!ptr || head - ulmk_ipiq_observe(&q->tail) == ULMK_IPIQ_CAPACITY) {
		return false;
	}
	q->slots[head % ULMK_IPIQ_CAPACITY] = ptr;
	ulmk_ipiq_publish(&q->head, head + 1u);
	return true;
}

/* Releasing a slot does not release the request: ACK after its last use. */
static inline __attribute__((always_inline))
void *ulmk_ipiq_pop(struct ulmk_ipiq *q)
{
	uint32_t tail = __atomic_load_n(&q->tail, __ATOMIC_RELAXED);
	void *ptr;

	if (tail == ulmk_ipiq_observe(&q->head)) {
		return NULL;
	}
	ptr = q->slots[tail % ULMK_IPIQ_CAPACITY];
	ulmk_ipiq_publish(&q->tail, tail + 1u);
	return ptr;
}

/* Consumer-side check for a self-IPI after exhausting the drain budget. */
static inline __attribute__((always_inline))
bool ulmk_ipiq_pending(const struct ulmk_ipiq *q)
{
	uint32_t tail = __atomic_load_n(&q->tail, __ATOMIC_RELAXED);

	return tail != ulmk_ipiq_observe(&q->head);
}

#endif /* UL_IPIQ_H */
