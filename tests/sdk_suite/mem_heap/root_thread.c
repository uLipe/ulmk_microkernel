/* SPDX-License-Identifier: MIT */
/*
 * mem_heap — userspace allocation from the delegated USER_HEAP bank.
 *
 * One large block plus more live small blocks than any port has protection
 * slots: every access is faulted in on demand and the windows are recycled,
 * so the data must survive eviction and reload.
 */
#include "sdk_test_util.h"
#include <ulmk/resources.h>

#define HEAP_SIZE	4096u
#define N_SMALL		24u
#define PATTERN		0x5A5A0000u
#define HEAP_BIT	(UINT64_C(1) << ULMK_RESOURCE_ID_USER_HEAP)
#define HEAP_RW		(ULMK_PERM_READ | ULMK_PERM_WRITE)

static volatile int g_pass;
static volatile int g_fail;
static ulmk_notif_t g_done;
static uint32_t g_bits;

#define CHECK(cond) do { if (cond) g_pass++; else g_fail++; } while (0)

static int in_heap(const volatile void *ptr, size_t size)
{
	uintptr_t addr = (uintptr_t)ptr;

	return ptr && addr >= ULMK_DT_USER_HEAP_BASE &&
	       size <= ULMK_DT_USER_HEAP_SIZE &&
	       addr - ULMK_DT_USER_HEAP_BASE <= ULMK_DT_USER_HEAP_SIZE - size;
}

static void heap_denied(void *arg)
{
	void *p;

	(void)arg;
	p = ulmk_malloc(64u);
	CHECK(p == NULL);
	if (p) {
		CHECK(ulmk_free(p) == ULMK_OK);
	}
	p = ulmk_mem_map(NULL, 64u, HEAP_RW, ULMK_MMAP_ANON);
	CHECK(p == NULL);
	if (p) {
		CHECK(ulmk_mem_unmap(p, 64u) == ULMK_OK);
	}
	if (ulmk_notif_signal(g_done, 1u) != ULMK_OK) {
		g_fail++;
	}
	ulmk_thread_exit();
}

/* Allocate more than the bank cumulatively, without assuming first fit. */
static int heap_reuse(void)
{
	size_t i;
	void *p;

	for (i = 0; i <= ULMK_DT_USER_HEAP_SIZE / HEAP_SIZE; i++) {
		p = ulmk_malloc(HEAP_SIZE);
		if (!in_heap(p, HEAP_SIZE) || ulmk_free(p) != ULMK_OK) {
			return 0;
		}
		p = ulmk_mem_map(NULL, HEAP_SIZE, HEAP_RW, ULMK_MMAP_ANON);
		if (!in_heap(p, HEAP_SIZE) ||
		    ulmk_mem_unmap(p, HEAP_SIZE) != ULMK_OK) {
			return 0;
		}
	}
	return 1;
}

/* Force a collision after several free bitmap words, then reclaim the bank. */
static void check_claims(void)
{
	const uintptr_t base = ULMK_DT_USER_HEAP_BASE;
	const size_t span = ULMK_DT_USER_HEAP_SIZE;
	uintptr_t end = base + span - HEAP_SIZE;
	uint32_t rc;
	volatile uint32_t *p;

	ULMK_SYSCALL_4(ULMK_SYS_MMAP, base - HEAP_SIZE, HEAP_SIZE, HEAP_RW,
		       ULMK_MMAP_ANON, rc);
	CHECK((int32_t)rc == ULMK_EINVAL);
	ULMK_SYSCALL_4(ULMK_SYS_MMAP, end, HEAP_SIZE, HEAP_RW, ULMK_MMAP_ANON, rc);
	CHECK(rc == end);
	if (rc != end) {
		return;
	}
	*(volatile uint32_t *)end = PATTERN;
	CHECK(ulmk_malloc(span) == NULL);
	CHECK(*(volatile uint32_t *)end == PATTERN);
	CHECK(ulmk_free((void *)end) == ULMK_OK);
	p = ulmk_malloc(span);
	CHECK((uintptr_t)p == base);
	if (p) {
		CHECK(*(volatile uint32_t *)end == 0u);
		CHECK(ulmk_free((void *)p) == ULMK_OK);
	}
}

static void heap_test(void *arg)
{
	static volatile uint32_t *small[N_SMALL];
	volatile uint8_t  *heap;
	size_t             i;
	int                ok;

	(void)arg;
	CHECK(ulmk_malloc(0u) == NULL);
	CHECK(ulmk_malloc(SIZE_MAX) == NULL);
	CHECK(ulmk_mem_map(NULL, 0u, HEAP_RW, ULMK_MMAP_ANON) == NULL);
	CHECK(ulmk_mem_map(NULL, SIZE_MAX, HEAP_RW, ULMK_MMAP_ANON) == NULL);
	heap = (volatile uint8_t *)ulmk_malloc(HEAP_SIZE);
	if (!in_heap(heap, HEAP_SIZE)) {
		g_fail++;
		goto out;
	}

	for (i = 0; i < HEAP_SIZE; i++)
		heap[i] = (uint8_t)(i & 0xFFu);
	ok = 1;
	for (i = 0; i < HEAP_SIZE; i++) {
		if (heap[i] != (uint8_t)(i & 0xFFu)) {
			ok = 0;
			break;
		}
	}
	CHECK(ok);

	for (i = 0; i < N_SMALL; i++) {
		small[i] = (volatile uint32_t *)ulmk_malloc(64u);
		if (in_heap(small[i], 64u)) {
			small[i][0] = PATTERN | (uint32_t)i;
		} else {
			g_fail++;
			small[i] = NULL;
		}
	}
	ok = 1;
	for (i = 0; i < N_SMALL; i++) {
		if (small[i] && small[i][0] != (PATTERN | (uint32_t)i))
			ok = 0;
	}
	CHECK(ok);

	for (i = 0; i < N_SMALL; i++) {
		if (small[i])
			CHECK(ulmk_free((void *)small[i]) == ULMK_OK);
	}
	CHECK(ulmk_free((void *)heap) == ULMK_OK);
	CHECK(ulmk_free((void *)heap) != ULMK_OK);
	CHECK(heap_reuse());
	check_claims();

out:
	if (ulmk_notif_signal(g_done, 1u) != ULMK_OK) {
		g_fail++;
	}
	ulmk_thread_exit();
}

static int run_user(void (*entry)(void *), uint32_t caps, uint64_t mask)
{
	ulmk_thread_attr_t attr = {
		.name = "heap", .entry = entry, .priority = 1u,
		.stack_size = 1024u, .privilege = ULMK_PRIV_USER,
		.caps = caps, .resource_mask = mask,
	};
	ulmk_tid_t tid;

	tid = ulmk_thread_create(&attr);
	return tid != ULMK_TID_INVALID && (intptr_t)tid != ULMK_EPERM &&
	       ulmk_notif_wait_timeout(g_done, 1u, &g_bits, 1000u) == ULMK_OK;
}

void ulmk_root_thread(const ulmk_boot_info_t *info)
{
	board_services_init(info);
	sdk_puts("mem_heap: start\n");
	CHECK(ulmk_mem_map_resource(ULMK_RESOURCE_ID_USER_HEAP, HEAP_RW) == NULL);
	CHECK(ulmk_mem_map((void *)ULMK_DT_USER_HEAP_BASE, ULMK_DT_USER_HEAP_SIZE,
			   HEAP_RW, ULMK_MMAP_SHARED) == NULL);
	g_done = ulmk_notif_create();
	/* A nonzero unrelated flag avoids inheriting the root's HEAP flag. */
	CHECK(g_done != ULMK_NOTIF_INVALID &&
	      run_user(heap_denied, ULMK_CAP_HEAP, 0u) &&
	      run_user(heap_denied, ULMK_CAP_MAP_SHARED, HEAP_BIT) &&
	      run_user(heap_test, ULMK_CAP_HEAP, HEAP_BIT));

	if (g_fail == 0)
		sdk_puts("mem_heap: PASS\n");
	else
		sdk_puts("mem_heap: FAIL\n");
	ulmk_thread_exit();
}
