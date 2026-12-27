/* SPDX-License-Identifier: MIT */
#define _POSIX_C_SOURCE 200809L

#include <pthread.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <kernel/include/ulmk_ipiq.h>

#define PRODUCERS	3u
#define REQUESTS	50000u
#define WINDOW		(ULMK_IPIQ_CAPACITY + 1u)

#define CHECK(expr) do {							\
	if (!(expr)) {							\
		fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expr);	\
		exit(EXIT_FAILURE);					\
	}								\
} while (0)

struct request {
	struct ulmk_ipiq *source;
	uint32_t seq;
	uint32_t result;
	volatile uint32_t ack;
};

static struct ulmk_ipiq queues[PRODUCERS];
static pthread_barrier_t start;

static void test_wrap(void)
{
	struct ulmk_ipiq q = { 0 };
	uint32_t items[6];
	uint32_t i;

	CHECK(ULMK_IPIQ_CAPACITY == 4u);
	CHECK(!ulmk_ipiq_push(&q, NULL));
	CHECK(!ulmk_ipiq_pending(&q));
	CHECK(ulmk_ipiq_pop(&q) == NULL);

	q.head = UINT32_MAX - 1u;
	q.tail = q.head;
	for (i = 0; i < 4u; i++) {
		CHECK(ulmk_ipiq_push(&q, &items[i]));
		CHECK(ulmk_ipiq_pending(&q));
	}
	CHECK(q.head == 2u);
	CHECK(!ulmk_ipiq_push(&q, &items[4]));
	for (i = 0; i < 2u; i++) {
		CHECK(ulmk_ipiq_pop(&q) == &items[i]);
		CHECK(ulmk_ipiq_push(&q, &items[i + 4u]));
	}
	CHECK(q.tail == 0u);
	CHECK(!ulmk_ipiq_push(&q, &items[0]));
	for (i = 2u; i < 6u; i++) {
		CHECK(ulmk_ipiq_pop(&q) == &items[i]);
	}
	CHECK(!ulmk_ipiq_pending(&q));
	CHECK(ulmk_ipiq_pop(&q) == NULL);
}

static void test_coalescing(void)
{
	struct ulmk_ipiq q = { 0 };
	uint32_t items[5];
	uint32_t next = 0;
	uint32_t interrupts = 0;
	bool ipi = false;
	uint32_t i;

	/* Four pulses latch a single interrupt. Clear on entry, not on exit. */
	for (i = 0; i < 4u; i++) {
		CHECK(ulmk_ipiq_push(&q, &items[i]));
		ipi = true;
	}
	while (ipi) {
		ipi = false;
		interrupts++;
		CHECK(interrupts <= 3u);
		for (i = 0; i < 2u; i++) {
			void *ptr = ulmk_ipiq_pop(&q);

			if (!ptr) {
				break;
			}
			CHECK(next < 5u && ptr == &items[next]);
			next++;
		}
		if (ulmk_ipiq_pending(&q)) {
			ipi = true;
		}
		/* A pulse after the last empty check must survive ISR exit. */
		if (interrupts == 2u) {
			CHECK(!ipi && next == 4u);
			CHECK(ulmk_ipiq_push(&q, &items[4]));
			ipi = true;
		}
	}
	CHECK(interrupts == 3u && next == 5u);
	CHECK(ulmk_ipiq_pop(&q) == NULL);
}

static void wait_for_start(void)
{
	int rc = pthread_barrier_wait(&start);

	CHECK(rc == 0 || rc == PTHREAD_BARRIER_SERIAL_THREAD);
}

static void *produce(void *arg)
{
	struct ulmk_ipiq *q = arg;
	struct request calls[WINDOW] = { 0 };
	uint32_t i;

	wait_for_start();
	/* One more request than slots: slot reuse need not wait for its ACK. */
	for (i = 0; i < REQUESTS + WINDOW; i++) {
		struct request *r = &calls[i % WINDOW];

		if (i >= WINDOW) {
			uint32_t seq = i - WINDOW + 1u;

			while (ulmk_ipiq_observe(&r->ack) != seq) {
				CHECK(sched_yield() == 0);
			}
			CHECK(r->result == ~seq);
		}
		if (i < REQUESTS) {
			r->source = q;
			r->seq = i + 1u;
			while (!ulmk_ipiq_push(q, r)) {
				CHECK(sched_yield() == 0);
			}
		}
	}
	return NULL;
}

static void test_concurrent(void)
{
	pthread_t threads[PRODUCERS];
	uint32_t received[PRODUCERS] = { 0 };
	uint32_t total = 0;
	uint32_t i;

	CHECK(pthread_barrier_init(&start, NULL, PRODUCERS + 1u) == 0);
	for (i = 0; i < PRODUCERS; i++) {
		CHECK(pthread_create(&threads[i], NULL, produce, &queues[i]) == 0);
	}
	wait_for_start();
	while (total < PRODUCERS * REQUESTS) {
		uint32_t before = total;

		for (i = 0; i < PRODUCERS; i++) {
			struct request *r = ulmk_ipiq_pop(&queues[i]);

			if (!r) {
				continue;
			}
			CHECK(r->source == &queues[i]);
			received[i]++;
			CHECK(r->seq == received[i]);
			r->result = ~r->seq;
			ulmk_ipiq_publish(&r->ack, r->seq);
			total++;
		}
		if (before == total) {
			CHECK(sched_yield() == 0);
		}
	}
	for (i = 0; i < PRODUCERS; i++) {
		CHECK(pthread_join(threads[i], NULL) == 0);
		CHECK(received[i] == REQUESTS);
		CHECK(!ulmk_ipiq_pending(&queues[i]));
	}
	CHECK(pthread_barrier_destroy(&start) == 0);
}

int main(void)
{
	test_wrap();
	test_coalescing();
	test_concurrent();
	puts("IPIQ UNIT: PASS");
	return 0;
}
