/* SPDX-License-Identifier: MIT */
/*
 * Copyright (c) 2024-2026 Felipe Neves
 *
 * Memory handlers — kernel/mem/mem.c
 * Implements: kernel/syscall/syscall_router.h ulmk_kern_mem_* prototypes
 * Reference: docs/api_spec.md §9
 *
 * Mapping records an area. Ports with fault addresses load a window on
 * first touch; ports without them pin the physical area on switch.
 */

#include <stdint.h>
#include <stddef.h>
#include <ulmk/microkernel.h>
#include <ulmk/config.h>
#include <kernel/syscall/syscall_router.h>
#include <kernel/include/ulmk_thread_internal.h>
#include <kernel/include/ulmk_area_internal.h>
#include <kernel/include/ulmk_mem_internal.h>
#include <kernel/include/ulmk_klock.h>
#include <kernel/include/ulmk_sched.h>
#include <kernel/include/ulmk_percpu.h>
#include <kernel/include/ulmk_xcall.h>
#include <ulmk_arch.h>

#define MEM_PERMS	(ULMK_PERM_READ | ULMK_PERM_WRITE)

#if ULMK_CONFIG_BOARD_RESOURCES
#include <ulmk/resources.h>
extern const ulmk_boot_resource_t ulmk_board_resources[];
#endif

static bool data_perms_valid(uint32_t perms)
{
	return (perms & ULMK_PERM_READ) && !(perms & ~(MEM_PERMS | ULMK_PERM_USER));
}

static bool holds_resource(const ulmk_thread_t *th, uint32_t id)
{
	return id < ULMK_RESOURCE_LIMIT && (th->resource_mask & (UINT64_C(1) << id));
}

static bool can_map_type(const ulmk_thread_t *th, uint8_t type)
{
	if (type == ULMK_REGION_PERIPH) {
		return th->privilege == ULMK_PRIV_DRIVER &&
		       (th->cap_flags & ULMK_CAP_MAP_PERIPH);
	}
	return type == ULMK_REGION_SHARED && (th->cap_flags & ULMK_CAP_MAP_SHARED);
}

#if ULMK_CONFIG_BOARD_RESOURCES
#ifdef ULMK_RESOURCE_ID_USER_HEAP
#define BANK_BASE	ULMK_DT_USER_HEAP_BASE
#define BANK_SIZE	ULMK_DT_USER_HEAP_SIZE
#define GRANULE		ULMK_ARCH_REGION_ALIGN

_Static_assert((BANK_BASE | BANK_SIZE) % GRANULE == 0u, "unaligned USER_HEAP");
_Static_assert(BANK_SIZE <= UINT32_MAX - BANK_BASE, "USER_HEAP wraps");

/* Occupancy only: no placement decisions or free lists in the kernel. */
static uint32_t UL_KERNEL_BSS claims[(BANK_SIZE / GRANULE + 31u) / 32u];

enum claim_action {
	CLAIM_RESERVE,
	CLAIM_RELEASE,
};

/* Caller holds the area lock. On conflict undo only our completed words. */
static bool claim_range(uintptr_t addr, size_t size, enum claim_action action)
{
	uint32_t start = (addr - BANK_BASE) / GRANULE;
	uint32_t end = start + size / GRANULE;
	uint32_t first = start / 32u;
	uint32_t last = (end - 1u) / 32u;
	uint32_t mask;
	uint32_t i;

	for (i = first; i <= last; i++) {
		mask = i == first ? UINT32_MAX << (start % 32u) : UINT32_MAX;
		if (i == last) {
			mask &= UINT32_MAX >> (31u - ((end - 1u) % 32u));
		}
		if (action == CLAIM_RELEASE) {
			claims[i] &= ~mask;
		} else if (claims[i] & mask) {
			if (i != first) {
				claim_range(addr, (i * 32u - start) * GRANULE, CLAIM_RELEASE);
			}
			return false;
		} else {
			claims[i] |= mask;
		}
	}
	return true;
}

static int claim_area(ulmk_thread_t *cur, uintptr_t addr, size_t size, uint32_t perms)
{
	ulmk_arch_irq_key_t key;
	int rc;

	if (!holds_resource(cur, ULMK_RESOURCE_ID_USER_HEAP)) {
		return ULMK_EPERM;
	}
	if (!size || (addr | size) % GRANULE || addr < BANK_BASE ||
	    size > BANK_SIZE || addr - BANK_BASE > BANK_SIZE - size) {
		return ULMK_EINVAL;
	}
	key = ulmk_arch_spin_lock_irqsave(&g_ulmk_lock_area);
	if (!claim_range(addr, size, CLAIM_RESERVE)) {
		rc = ULMK_ENOSPC;
	} else {
		rc = ulmk_area_insert(&cur->areas, addr, size, perms & MEM_PERMS,
				      ULMK_REGION_HEAP, ULMK_AREA_BACKED, NULL, NULL);
		if (rc != ULMK_OK) {
			claim_range(addr, size, CLAIM_RELEASE);
		}
	}
	ulmk_arch_spin_unlock_irqrestore(&g_ulmk_lock_area, key);
	return rc;
}

static void release_claim(const struct ulmk_area *a)
{
	volatile uint64_t *p = (volatile uint64_t *)a->base;
	size_t size = a->size;
	ulmk_arch_irq_key_t key;

	/*
	 * Free ranges are clean by construction. Keep the claim live across
	 * the scrub, but never hold the area lock for a payload-sized loop.
	 */
	_Static_assert(GRANULE % sizeof(*p) == 0u, "partial scrub");
	do {
		*p++ = 0u;
		size -= sizeof(*p);
	} while (size);

	key = ulmk_arch_spin_lock_irqsave(&g_ulmk_lock_area);
	claim_range(a->base, a->size, CLAIM_RELEASE);
	ulmk_arch_spin_unlock_irqrestore(&g_ulmk_lock_area, key);
}
#endif

/* Only the address-based API needs reverse lookup. Test membership before
 * indexing: sparse catalogues end at the highest exported ID, not at 63. */
static uint32_t resource_for_range(uint64_t mask, uintptr_t base, size_t size)
{
	const ulmk_boot_resource_t *r;
	uint32_t id;

	for (id = 0u; mask; id++, mask >>= 1) {
		if (!(mask & 1u)) {
			continue;
		}
		r = &ulmk_board_resources[id];
		if (base >= r->base && size <= r->size &&
		    base - r->base <= r->size - size) {
			return id;
		}
	}
	return ULMK_RESOURCE_LIMIT;
}

static int physical_area(const ulmk_thread_t *cur, uint32_t flags,
			 ulmk_arch_region_t *region, uint8_t *resource_id)
{
	const ulmk_boot_resource_t *r;
	uint32_t id;
	bool mmio;

	if (flags == ULMK_MMAP_RESOURCE && !region->size) {
		id = region->base;
	} else if ((flags == ULMK_MMAP_PERIPH || flags == ULMK_MMAP_SHARED) &&
		   region->size) {
		id = resource_for_range(cur->resource_mask, region->base, region->size);
	} else {
		return ULMK_EINVAL;
	}
	if (!holds_resource(cur, id)) {
		return ULMK_EPERM;
	}
#ifdef ULMK_RESOURCE_ID_USER_HEAP
	if (id == ULMK_RESOURCE_ID_USER_HEAP) {
		return ULMK_EPERM;
	}
#endif
	r = &ulmk_board_resources[id];
	mmio = r->kind == ULMK_RESOURCE_MMIO;
	region->type = mmio ? ULMK_REGION_PERIPH : ULMK_REGION_SHARED;
	if (!can_map_type(cur, region->type)) {
		return ULMK_EPERM;
	}
	if (flags == ULMK_MMAP_RESOURCE) {
		region->base = r->base;
		region->size = r->size;
	} else if (mmio != (flags == ULMK_MMAP_PERIPH)) {
		return ULMK_EPERM;
	}
	if (!region->base || ((region->base | region->size) & (ULMK_ARCH_MPU_WIN_MIN - 1u))) {
		return ULMK_EINVAL;
	}
	*resource_id = (uint8_t)id;
	return ULMK_OK;
}
#endif

static ulmk_thread_t *set_owner(struct ulmk_area_set *s)
{
	return (ulmk_thread_t *)((uint8_t *)s - offsetof(ulmk_thread_t, areas));
}

#if ULMK_CONFIG_ENABLE_SMP
/* A concurrent drop may have detached an alias but not yet received its ACK. */
static uint32_t flushing[ULMK_NR_CPUS];
#endif

/*
 * Windows are only ever live on the CPU running their thread, and a switch
 * drops them, so leaving the set is enough unless that thread is running.
 * Another CPU running it is flushed by mem_settle() once the lock is gone.
 */
void ulmk_kern_area_dropped(struct ulmk_area_set *s)
{
	ulmk_thread_t *th = set_owner(s);

	if (th == ulmk_sched_current()) {
#if ULMK_ARCH_MPU_EAGER_PHYS
		ulmk_sched_mpu_switch(th);
#else
		ulmk_arch_mpu_flush();
#endif
		return;
	}
#if ULMK_CONFIG_ENABLE_SMP
	if (th->cpu != (uint8_t)ulmk_arch_cpu_id() &&
	    ulmk_percpu_of(th->cpu)->current == th &&
	    !(ulmk_percpu()->mpu_shootdown & (1u << th->cpu))) {
		__atomic_fetch_add(&flushing[th->cpu], 1u, __ATOMIC_RELEASE);
		ulmk_percpu()->mpu_shootdown |= 1u << th->cpu;
	}
#endif
}

void ulmk_kern_area_retire(struct ulmk_area *a)
{
	struct ulmk_percpu *pc = ulmk_percpu();

	a->next = pc->area_retired;
	pc->area_retired = a;
}

#if ULMK_CONFIG_ENABLE_SMP
static uint32_t mpu_flush_xcall(void *arg)
{
	(void)arg;
#if ULMK_ARCH_MPU_EAGER_PHYS
	ulmk_sched_mpu_switch(ulmk_sched_current());
#else
	ulmk_arch_mpu_flush();
#endif
	return 0u;
}
#endif

/*
 * Finish a drop: flush the CPUs still running a thread that lost an area,
 * then release the claims retired meanwhile. Called with no lock held. The
 * list is detached first so a nested settle (from a request served while
 * waiting) cannot free a block this one has not shot down yet.
 */
static void mem_settle(void)
{
	struct ulmk_percpu *pc = ulmk_percpu();
	struct ulmk_area *a;
	struct ulmk_area *n;
#if ULMK_CONFIG_ENABLE_SMP
	uint32_t mask;
	uint32_t cpu;
#endif

	a = pc->area_retired;
	pc->area_retired = NULL;
#if ULMK_CONFIG_ENABLE_SMP
	mask = pc->mpu_shootdown;
	pc->mpu_shootdown = 0u;
	for (cpu = 0u; cpu < ULMK_NR_CPUS && (a || mask); cpu++, mask >>= 1) {
		if ((mask & 1u) || (a && __atomic_load_n(&flushing[cpu], __ATOMIC_ACQUIRE))) {
			(void)ulmk_xcall(cpu, mpu_flush_xcall, NULL);
		}
		if (mask & 1u) {
			__atomic_fetch_sub(&flushing[cpu], 1u, __ATOMIC_RELEASE);
		}
	}
#endif
	for (; a; a = n) {
#ifdef ULMK_RESOURCE_ID_USER_HEAP
		release_claim(a);
#endif
		n = a->next;
		ulmk_heap_free(a);
	}
}

bool ulmk_kern_mem_fault(uintptr_t addr, uint32_t access)
{
	ulmk_thread_t *cur = ulmk_sched_current();
	ulmk_arch_irq_key_t key;
	struct ulmk_area *a;
	ulmk_arch_region_t win;
	bool ok = false;

	if (!cur || cur->privilege == ULMK_PRIV_KERNEL)
		return false;

	key = ulmk_arch_spin_lock_irqsave(&g_ulmk_lock_area);
	a = ulmk_area_find(&cur->areas, addr);
	if (a && (a->perms & access) == access &&
	    ulmk_area_window(a, addr, &win) == ULMK_OK)
		ok = ulmk_arch_mpu_load(&win);
	ulmk_arch_spin_unlock_irqrestore(&g_ulmk_lock_area, key);
	return ok;
}

uint32_t ulmk_kern_mem_map(uint32_t hint, uint32_t size,
			   uint32_t perms, uint32_t flags)
{
	ulmk_thread_t *cur = ulmk_sched_current();
#if ULMK_CONFIG_BOARD_RESOURCES
	ulmk_arch_irq_key_t key;
	ulmk_arch_region_t region = { .base = hint, .size = size };
	struct ulmk_area *area;
	uint8_t id = UINT8_MAX;
	int rc;
#endif

	if (!cur || !data_perms_valid(perms)) {
		return (uint32_t)(int32_t)ULMK_EINVAL;
	}
#if ULMK_CONFIG_BOARD_RESOURCES
#ifdef ULMK_RESOURCE_ID_USER_HEAP
	if (flags == ULMK_MMAP_ANON) {
		rc = claim_area(cur, hint, size, perms);
		return rc == ULMK_OK ? hint : (uint32_t)rc;
	}
#endif
	rc = physical_area(cur, flags, &region, &id);
	if (rc != ULMK_OK) {
		return (uint32_t)rc;
	}

	key = ulmk_arch_spin_lock_irqsave(&g_ulmk_lock_area);
	rc = ulmk_area_insert(&cur->areas, region.base, region.size, perms & MEM_PERMS,
			      region.type, 0u, NULL, &area);
	if (rc == ULMK_OK) {
		area->resource_id = id;
#if ULMK_ARCH_MPU_EAGER_PHYS
		if (id != UINT8_MAX) {
			ulmk_sched_mpu_switch(cur);
		}
#endif
	}
	ulmk_arch_spin_unlock_irqrestore(&g_ulmk_lock_area, key);

	return rc == ULMK_OK ? (uint32_t)region.base : (uint32_t)rc;
#else
	(void)hint;
	(void)size;
	(void)flags;
	return (uint32_t)ULMK_EPERM;
#endif
}

/*
 * Dropping an area takes everything derived from it along; for an origin
 * that includes the backing block once the last grant is gone.
 */
uint32_t ulmk_kern_mem_unmap(uint32_t addr, uint32_t size)
{
	ulmk_thread_t *cur = ulmk_sched_current();
	ulmk_arch_irq_key_t key;
	struct ulmk_area *a;

	(void)size;
	if (!cur || addr == 0u)
		return (uint32_t)(int32_t)ULMK_EINVAL;

	key = ulmk_arch_spin_lock_irqsave(&g_ulmk_lock_area);
	a = ulmk_area_find_base(&cur->areas, (uintptr_t)addr);
	if (a)
		ulmk_area_revoke(a);
	ulmk_arch_spin_unlock_irqrestore(&g_ulmk_lock_area, key);
	mem_settle();

	return a ? (uint32_t)ULMK_OK : (uint32_t)(int32_t)ULMK_EINVAL;
}

uint32_t ulmk_kern_mem_grant(uint32_t addr, uint32_t size,
			     uint32_t target_tid, uint32_t perms)
{
	ulmk_thread_t *cur = ulmk_sched_current();
	ulmk_thread_t *target;
	ulmk_arch_irq_key_t key;
	struct ulmk_area *a;
	uint8_t type;
	int rc;

	(void)size;
	if (!cur || addr == 0u || !data_perms_valid(perms)) {
		return (uint32_t)(int32_t)ULMK_EINVAL;
	}

	target = ulmk_thread_by_tid((ulmk_tid_t)target_tid);
	if (!target)
		return (uint32_t)(int32_t)ULMK_ESRCH;

	key = ulmk_arch_spin_lock_irqsave(&g_ulmk_lock_area);
	a = ulmk_area_find_base(&cur->areas, (uintptr_t)addr);
	if (!a || ((a->type == ULMK_REGION_PERIPH || a->type == ULMK_REGION_SHARED) &&
		   (!holds_resource(target, a->resource_id) || !can_map_type(target, a->type)))) {
		rc = ULMK_EPERM;
	} else {
		/*
		 * The alias keeps the owner's memory type: an arch that derives
		 * cacheability from it would otherwise give two views of one
		 * page different policies.  Heap becomes GRANT only to mark
		 * that the holder does not own the block.
		 */
		type = (a->type == ULMK_REGION_HEAP) ? ULMK_REGION_GRANT :
						       a->type;
		rc = ulmk_area_insert(&target->areas, a->base, a->size,
				      perms & a->perms, type, 0u, a, NULL);
	}
	ulmk_arch_spin_unlock_irqrestore(&g_ulmk_lock_area, key);

	return (uint32_t)(int32_t)rc;
}

uint32_t ulmk_kern_mem_revoke(uint32_t addr, uint32_t target_tid)
{
	ulmk_thread_t *cur = ulmk_sched_current();
	ulmk_thread_t *target;
	ulmk_arch_irq_key_t key;
	struct ulmk_area *a;
	struct ulmk_area *t;
	struct ulmk_area *p;
	int rc = ULMK_OK;

	if (!cur || addr == 0u)
		return (uint32_t)(int32_t)ULMK_EINVAL;

	target = ulmk_thread_by_tid((ulmk_tid_t)target_tid);
	if (!target)
		return (uint32_t)(int32_t)ULMK_ESRCH;

	key = ulmk_arch_spin_lock_irqsave(&g_ulmk_lock_area);
	a = ulmk_area_find_base(&cur->areas, (uintptr_t)addr);
	t = ulmk_area_find_base(&target->areas, (uintptr_t)addr);
	if (!a) {
		rc = ULMK_EPERM;
	} else if (!t) {
		rc = ULMK_EINVAL;
	} else {
		for (p = t->parent; p && p != a; p = p->parent)
			;
		if (p)
			ulmk_area_revoke(t);
		else
			rc = ULMK_EPERM;
	}
	ulmk_arch_spin_unlock_irqrestore(&g_ulmk_lock_area, key);
	mem_settle();

	return (uint32_t)(int32_t)rc;
}

void ulmk_mem_thread_release(ulmk_thread_t *th)
{
	ulmk_arch_irq_key_t key;

	key = ulmk_arch_spin_lock_irqsave(&g_ulmk_lock_area);
	ulmk_area_set_release(&th->areas);
	ulmk_arch_spin_unlock_irqrestore(&g_ulmk_lock_area, key);
	mem_settle();
}

int ulmk_mem_thread_inherit(ulmk_thread_t *child, const ulmk_thread_t *parent)
{
	ulmk_arch_irq_key_t key;
	int rc;

	key = ulmk_arch_spin_lock_irqsave(&g_ulmk_lock_area);
	rc = ulmk_area_inherit(&child->areas, &parent->areas,
			       child->privilege == ULMK_PRIV_DRIVER);
	ulmk_arch_spin_unlock_irqrestore(&g_ulmk_lock_area, key);
	return rc;
}
