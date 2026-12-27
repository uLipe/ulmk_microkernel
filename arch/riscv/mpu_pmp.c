/* SPDX-License-Identifier: MIT */
/*
 * RISC-V PMP memory protection — arch/riscv/mpu_pmp.c
 *
 * ulmk_arch_mpu_* backend for ULMK_CONFIG_MMU=0; mmu_sv32.c is the page-table
 * alternative.  Selected by cmake/arch_sources.cmake.
 */

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <ulmk/microkernel.h>
#include <ulmk/config.h>
#include <ulmk_arch.h>
#include <ulmk/board.h>

#define PMP_R	0x01u
#define PMP_W	0x02u
#define PMP_X	0x04u
#define PMP_A_TOR	0x08u
#define PMP_A_NAPOT	0x18u

/*
 * Harts with paging may cache PMP checks even in Bare mode. The supported
 * S-mode harts implement Sv32; a Bare-only S-mode port must opt out.
 */
static void pmp_sync(void)
{
#ifndef ULMK_BOARD_HAVE_SV32
	uint32_t misa;

	__asm__ volatile("csrr %0, misa" : "=r"(misa));
	if (!(misa & (1u << 18))) {
		return;
	}
#endif
#if !defined(ULMK_BOARD_HAVE_SV32) || ULMK_BOARD_HAVE_SV32
	__asm__ volatile("sfence.vma zero, zero" ::: "memory");
#endif
}

static inline uint32_t read_pmpcfg0(void)
{
	uint32_t val;

	__asm__ volatile("csrr %0, pmpcfg0" : "=r"(val));
	return val;
}

static inline void write_pmpcfg0(uint32_t val)
{
	__asm__ volatile("csrw pmpcfg0, %0" :: "r"(val));
}

static inline uint32_t read_pmpcfg1(void)
{
	uint32_t val;

	__asm__ volatile("csrr %0, pmpcfg1" : "=r"(val));
	return val;
}

static inline void write_pmpcfg1(uint32_t val)
{
	__asm__ volatile("csrw pmpcfg1, %0" :: "r"(val));
}

static inline uint32_t read_pmpcfg2(void)
{
	uint32_t val;

	__asm__ volatile("csrr %0, pmpcfg2" : "=r"(val));
	return val;
}

static inline void write_pmpcfg2(uint32_t val)
{
	__asm__ volatile("csrw pmpcfg2, %0" :: "r"(val));
}

static inline uint32_t read_pmpcfg3(void)
{
	uint32_t val;

	__asm__ volatile("csrr %0, pmpcfg3" : "=r"(val));
	return val;
}

static inline void write_pmpcfg3(uint32_t val)
{
	__asm__ volatile("csrw pmpcfg3, %0" :: "r"(val));
}

static void pmp_write_addr(uint8_t idx, uint32_t val)
{
	switch (idx) {
	case 0: __asm__ volatile("csrw pmpaddr0, %0" :: "r"(val)); break;
	case 1: __asm__ volatile("csrw pmpaddr1, %0" :: "r"(val)); break;
	case 2: __asm__ volatile("csrw pmpaddr2, %0" :: "r"(val)); break;
	case 3: __asm__ volatile("csrw pmpaddr3, %0" :: "r"(val)); break;
	case 4: __asm__ volatile("csrw pmpaddr4, %0" :: "r"(val)); break;
	case 5: __asm__ volatile("csrw pmpaddr5, %0" :: "r"(val)); break;
	case 6: __asm__ volatile("csrw pmpaddr6, %0" :: "r"(val)); break;
	case 7: __asm__ volatile("csrw pmpaddr7, %0" :: "r"(val)); break;
	case 8: __asm__ volatile("csrw pmpaddr8, %0" :: "r"(val)); break;
	case 9: __asm__ volatile("csrw pmpaddr9, %0" :: "r"(val)); break;
	case 10: __asm__ volatile("csrw pmpaddr10, %0" :: "r"(val)); break;
	case 11: __asm__ volatile("csrw pmpaddr11, %0" :: "r"(val)); break;
	case 12: __asm__ volatile("csrw pmpaddr12, %0" :: "r"(val)); break;
	case 13: __asm__ volatile("csrw pmpaddr13, %0" :: "r"(val)); break;
	case 14: __asm__ volatile("csrw pmpaddr14, %0" :: "r"(val)); break;
	case 15: __asm__ volatile("csrw pmpaddr15, %0" :: "r"(val)); break;
	default: break;
	}
}

static inline uint32_t pmp_addr_encode(uintptr_t addr)
{
	return (uint32_t)(addr >> 2);
}

static void pmp_write_cfg(uint8_t idx, uint8_t cfg)
{
	uint32_t v;
	uint8_t  byte;

	if (idx >= ULMK_ARCH_PMP_NUM && ULMK_ARCH_PMP_NUM != 0u)
		return;
	if (idx >= 16u)
		return;

	byte = idx & 3u;
	if (idx < 4u) {
		v = read_pmpcfg0();
		v = (v & ~(0xFFu << (byte * 8u))) |
		    ((uint32_t)cfg << (byte * 8u));
		write_pmpcfg0(v);
	} else if (idx < 8u) {
		v = read_pmpcfg1();
		v = (v & ~(0xFFu << (byte * 8u))) |
		    ((uint32_t)cfg << (byte * 8u));
		write_pmpcfg1(v);
	} else if (idx < 12u) {
		v = read_pmpcfg2();
		v = (v & ~(0xFFu << (byte * 8u))) |
		    ((uint32_t)cfg << (byte * 8u));
		write_pmpcfg2(v);
	} else {
		v = read_pmpcfg3();
		v = (v & ~(0xFFu << (byte * 8u))) |
		    ((uint32_t)cfg << (byte * 8u));
		write_pmpcfg3(v);
	}
}

static void pmp_clear_all(void)
{
	uint8_t i;
	uint8_t n = ULMK_ARCH_PMP_NUM;
	uint32_t cfg;

	if (n == 0u)
		n = 16u;

	/*
	 * Do not touch mseccfg (may be unimplemented on some SoCs).
	 * Skip Locked entries — boot firmware owns those.
	 */
	for (i = 0u; i < n && i < 16u; i++) {
		cfg = 0u;
		if (i < 4u) {
			uint32_t v;
			__asm__ volatile("csrr %0, pmpcfg0" : "=r"(v));
			cfg = (v >> ((i & 3u) * 8u)) & 0xFFu;
		} else if (i < 8u) {
			uint32_t v;
			__asm__ volatile("csrr %0, pmpcfg1" : "=r"(v));
			cfg = (v >> ((i & 3u) * 8u)) & 0xFFu;
		} else if (i < 12u) {
			uint32_t v;
			__asm__ volatile("csrr %0, pmpcfg2" : "=r"(v));
			cfg = (v >> ((i & 3u) * 8u)) & 0xFFu;
		} else {
			uint32_t v;
			__asm__ volatile("csrr %0, pmpcfg3" : "=r"(v));
			cfg = (v >> ((i & 3u) * 8u)) & 0xFFu;
		}
		if ((cfg & 0x80u) != 0u) /* PMP_L */
			continue;
		pmp_write_cfg(i, 0u);
		pmp_write_addr(i, 0u);
	}
}

static bool napot_valid(uintptr_t base, uintptr_t size)
{
	return size >= 8u && !(size & (size - 1u)) && !(base & (size - 1u));
}

static uint32_t napot_addr(uintptr_t base, uintptr_t size)
{
	/* The low log2(size/8) bits, not log2(size/4), encode the size. */
	return pmp_addr_encode(base) | ((uint32_t)(size >> 3u) - 1u);
}

static uint32_t pmp_read_addr(uint8_t idx);

static bool pmp_set_napot(uint8_t idx, uintptr_t base, uintptr_t size, uint8_t perm)
{
	uint32_t addr;

	if (idx >= 16u || idx >= ULMK_ARCH_PMP_NUM || !napot_valid(base, size)) {
		return false;
	}
	addr = napot_addr(base, size);
	pmp_write_cfg(idx, 0u);
	pmp_write_addr(idx, addr);
	pmp_write_cfg(idx, perm | PMP_A_NAPOT);
	/* A coarser hardware granule forces low bits to one in NAPOT mode. */
	if (pmp_read_addr(idx) != addr) {
		pmp_write_cfg(idx, 0u);
		return false;
	}
	return true;
}

/* The preceding OFF slot supplies the lower bound for [lo, hi). */
static void pmp_set_tor(uint8_t idx, uintptr_t lo, uintptr_t hi, uint8_t perm)
{
	if (!idx || idx >= 16u || idx >= ULMK_ARCH_PMP_NUM || ((lo | hi) & 3u)) {
		ulmk_kern_trap_panic();
		return;
	}

	pmp_write_cfg(idx - 1u, 0u);
	pmp_write_addr(idx - 1u, pmp_addr_encode(lo));
	pmp_write_cfg(idx, 0u);
	pmp_write_addr(idx, pmp_addr_encode(hi));
	if (pmp_read_addr(idx - 1u) != pmp_addr_encode(lo) ||
	    pmp_read_addr(idx) != pmp_addr_encode(hi)) {
		ulmk_kern_trap_panic();
		return;
	}
	pmp_write_cfg(idx, perm | PMP_A_TOR);
}

static void pmp_set_uram(uintptr_t lo, uintptr_t hi)
{
#if ULMK_ARCH_PMP_URAM_TOR
	pmp_set_tor(ULMK_ARCH_PMP_URAM, lo, hi, PMP_R | PMP_W);
#else
	if (!pmp_set_napot(ULMK_ARCH_PMP_URAM, lo, hi - lo, PMP_R | PMP_W)) {
		ulmk_kern_trap_panic();
	}
#endif
}

static uint8_t perms_to_pmp(uint32_t perms)
{
	uint8_t p = 0u;

	if (perms & ULMK_PERM_READ)
		p |= PMP_R;
	if (perms & ULMK_PERM_WRITE)
		p |= PMP_W;
	if (perms & ULMK_PERM_EXEC)
		p |= PMP_X;
	return p;
}

int ulmk_arch_pmp_set_napot(uint8_t slot, uintptr_t base, size_t size,
			    uint32_t perms)
{
	bool ok;

	if (ULMK_ARCH_PMP_NUM == 0u) {
		return ULMK_ENOTSUP;
	}
	ok = pmp_set_napot(slot, base, size, perms_to_pmp(perms));
	pmp_sync();
	return ok ? ULMK_OK : ULMK_EINVAL;
}

int ulmk_arch_pmp_map_temp(uintptr_t base, size_t size, uint32_t perms)
{
	static uint8_t next;

	if (ULMK_ARCH_PMP_NUM == 0u)
		return -1;
	if (size == 0u)
		return -1;

	if (next == 0u)
		next = (uint8_t)ULMK_ARCH_PMP_TEMP0;
	else if (next == (uint8_t)ULMK_ARCH_PMP_TEMP0)
		next = (uint8_t)ULMK_ARCH_PMP_TEMP1;
	else
		next = (uint8_t)ULMK_ARCH_PMP_TEMP0;

	if (ulmk_arch_pmp_set_napot(next, base, size, perms) != ULMK_OK) {
		return -1;
	}
	return (int)next;
}

void ulmk_arch_pmp_unmap_temp(int slot)
{
	if (slot < 0 || ULMK_ARCH_PMP_NUM == 0u)
		return;
	if ((uint8_t)slot >= ULMK_ARCH_PMP_NUM)
		return;
	pmp_write_cfg((uint8_t)slot, 0u);
	pmp_write_addr((uint8_t)slot, 0u);
	pmp_sync();
}

/* =========================================================================
 * PMP (ulmk_arch_mpu_* API)
 * ========================================================================= */

/*
 * Board-supplied protection entries.  Reapplied on every rebuild of the
 * protection state, so the board's implementation has to be idempotent.
 */
static inline void pmp_board_extra(void)
{
#if ULMK_CONFIG_BOARD_PMP_EXTRA
	ulmk_board_pmp_extra();
#endif
}

/*
 * M-mode is not subject to unlocked PMP entries, so the kernel needs no
 * layout of its own: every entry describes what the current U-mode thread
 * may touch.  Static windows (user text, user .data/.bss) and the
 * pinned stack are written on a switch; everything else the thread maps is
 * loaded into the dynamic slots on its first access fault.
 */
#define PMP_BIT(n)	(1u << (n))
#define PMP_UTEXT_SLOTS	(PMP_BIT(ULMK_ARCH_PMP_UTEXT) | \
			 PMP_BIT(ULMK_ARCH_PMP_UTEXT - 1))

#if ULMK_ARCH_PMP_URAM_TOR
#define PMP_URAM_SLOTS	(PMP_BIT(ULMK_ARCH_PMP_URAM) | \
			 PMP_BIT(ULMK_ARCH_PMP_URAM - 1))
#else
#define PMP_URAM_SLOTS	PMP_BIT(ULMK_ARCH_PMP_URAM)
#endif

#if (PMP_UTEXT_SLOTS & PMP_URAM_SLOTS) || \
	((PMP_UTEXT_SLOTS | PMP_URAM_SLOTS) & ULMK_ARCH_PMP_RESERVED_MASK)
#error "Static PMP ranges overlap each other or reserved slots"
#endif

#define PMP_FREE_SLOTS	((uint32_t)(((1ull << ULMK_ARCH_PMP_NUM) - 1u) & \
			 ~(uint64_t)(ULMK_ARCH_PMP_RESERVED_MASK | \
				     PMP_UTEXT_SLOTS | PMP_URAM_SLOTS | \
				     PMP_BIT(ULMK_ARCH_PMP_TEMP0) | \
				     PMP_BIT(ULMK_ARCH_PMP_TEMP1))))

extern uint8_t _ulmk_user_text_start[];
extern uint8_t _ulmk_user_text_end[];
extern uint8_t _ulmk_user_ram_start[];
extern uint8_t _ulmk_user_pool_start[];

/*
 * PMP CSRs are per-hart, and so is the layout they hold.  @pinned is the
 * key: it is the TCB's own pinned list, so the same thread coming back
 * keeps its dynamic windows and any other thread gets a fresh layout.
 */
struct pmp_cpu {
	const ulmk_arch_region_t *pinned;
	uint32_t dyn;
	uint8_t  next;
};

static struct pmp_cpu g_pmp_cpu[ULMK_ARCH_NUM_CPU];

static struct pmp_cpu *pmp_cpu(void)
{
	uint32_t cpu = ulmk_arch_cpu_id();

	return &g_pmp_cpu[cpu < (uint32_t)ULMK_ARCH_NUM_CPU ? cpu : 0u];
}

static void pmp_off(uint8_t idx)
{
	pmp_write_cfg(idx, 0u);
	pmp_write_addr(idx, 0u);
}

static void pmp_static_user(void)
{
	uintptr_t lo;
	uintptr_t hi;

	lo = (uintptr_t)_ulmk_user_text_start;
	hi = (uintptr_t)_ulmk_user_text_end;
	if (hi > lo) {
		pmp_set_tor(ULMK_ARCH_PMP_UTEXT, lo, hi, PMP_R | PMP_X);
	}

	/* The pool above user .data/.bss is kernel heap: areas only. */
	lo = (uintptr_t)_ulmk_user_ram_start;
	hi = (uintptr_t)_ulmk_user_pool_start;
	if (hi > lo) {
		pmp_set_uram(lo, hi);
	}
}

static bool pmp_covered_by_uram(const ulmk_arch_region_t *r)
{
	return r->base >= (uintptr_t)_ulmk_user_ram_start &&
	       r->base < (uintptr_t)_ulmk_user_pool_start &&
	       r->size <= (uintptr_t)_ulmk_user_pool_start - r->base;
}

static void pmp_user_layout(struct pmp_cpu *c,
			    const ulmk_arch_region_t *pinned, uint8_t count)
{
	uint32_t free = PMP_FREE_SLOTS;
	uint8_t  slot;
	uint8_t  i;

	pmp_clear_all();
	pmp_static_user();

	for (i = 0u; pinned && i < count && free; i++) {
		const ulmk_arch_region_t *r = &pinned[i];

		if (!r->size || pmp_covered_by_uram(r)) {
			continue;
		}
		slot = (uint8_t)__builtin_ctz(free);
		free &= ~PMP_BIT(slot);
		if (r->type != ULMK_REGION_STACK ||
		    !pmp_set_napot(slot, r->base, r->size, PMP_R | PMP_W)) {
			ulmk_kern_trap_panic();
		}
	}

	pmp_board_extra();
	pmp_sync();
	c->dyn  = free;
	c->next = 0u;
}

void ulmk_arch_mpu_init(void)
{
	if (ULMK_ARCH_PMP_NUM == 0u)
		return;
	pmp_clear_all();
	pmp_board_extra();
	pmp_sync();
}

void ulmk_arch_mpu_enable(void)
{
}

void ulmk_arch_mpu_disable(void)
{
	if (ULMK_ARCH_PMP_NUM == 0u)
		return;
	pmp_clear_all();
	pmp_sync();
}

void ulmk_arch_mpu_configure(uint8_t prs, const ulmk_arch_region_t *regions,
			   uint8_t count)
{
	(void)prs;
	(void)regions;
	(void)count;
}

void ulmk_arch_mpu_switch(const ulmk_arch_region_t *regions, uint8_t count,
			uint8_t prs)
{
	struct pmp_cpu *c;

	if (ULMK_ARCH_PMP_NUM == 0u)
		return;

	c = pmp_cpu();
	if (prs == ULMK_ARCH_PRS_KERNEL) {
		if (c->dyn) {
			ulmk_arch_mpu_flush();
			c->dyn = 0u;
		}
		c->pinned = NULL;
		return;
	}
	if (c->pinned == regions && regions)
		return;

	pmp_user_layout(c, regions, count);
	c->pinned = regions;
}

void ulmk_arch_mpu_flush(void)
{
	struct pmp_cpu *c;
	uint32_t m;

	if (ULMK_ARCH_PMP_NUM == 0u)
		return;

	c = pmp_cpu();
	for (m = c->dyn; m; m &= m - 1u)
		pmp_off((uint8_t)__builtin_ctz(m));
	pmp_sync();
}

static uint32_t pmp_read_addr(uint8_t idx)
{
	uint32_t v = 0u;

	switch (idx) {
	case 0: __asm__ volatile("csrr %0, pmpaddr0" : "=r"(v)); break;
	case 1: __asm__ volatile("csrr %0, pmpaddr1" : "=r"(v)); break;
	case 2: __asm__ volatile("csrr %0, pmpaddr2" : "=r"(v)); break;
	case 3: __asm__ volatile("csrr %0, pmpaddr3" : "=r"(v)); break;
	case 4: __asm__ volatile("csrr %0, pmpaddr4" : "=r"(v)); break;
	case 5: __asm__ volatile("csrr %0, pmpaddr5" : "=r"(v)); break;
	case 6: __asm__ volatile("csrr %0, pmpaddr6" : "=r"(v)); break;
	case 7: __asm__ volatile("csrr %0, pmpaddr7" : "=r"(v)); break;
	case 8: __asm__ volatile("csrr %0, pmpaddr8" : "=r"(v)); break;
	case 9: __asm__ volatile("csrr %0, pmpaddr9" : "=r"(v)); break;
	case 10: __asm__ volatile("csrr %0, pmpaddr10" : "=r"(v)); break;
	case 11: __asm__ volatile("csrr %0, pmpaddr11" : "=r"(v)); break;
	case 12: __asm__ volatile("csrr %0, pmpaddr12" : "=r"(v)); break;
	case 13: __asm__ volatile("csrr %0, pmpaddr13" : "=r"(v)); break;
	case 14: __asm__ volatile("csrr %0, pmpaddr14" : "=r"(v)); break;
	case 15: __asm__ volatile("csrr %0, pmpaddr15" : "=r"(v)); break;
	default: break;
	}
	return v;
}

bool ulmk_arch_mpu_load(const ulmk_arch_region_t *win)
{
	struct pmp_cpu *c;
	uint32_t addr;
	uint32_t m;
	uint8_t  n;
	uint8_t  slot;
	uint8_t  i;

	if (ULMK_ARCH_PMP_NUM == 0u || !(win->perms & ULMK_PERM_READ) ||
	    (win->perms & ULMK_PERM_EXEC) || !napot_valid(win->base, win->size)) {
		return false;
	}
	addr = napot_addr(win->base, win->size);

	c = pmp_cpu();
	if (!c->dyn)
		return false;

	/* The window is live yet the access faulted: a real violation. */
	for (m = c->dyn; m; m &= m - 1u) {
		if (pmp_read_addr((uint8_t)__builtin_ctz(m)) == addr)
			return false;
	}

	n = (uint8_t)__builtin_popcount(c->dyn);
	m = c->dyn;
	for (i = 0u; i < c->next % n; i++)
		m &= m - 1u;
	slot = (uint8_t)__builtin_ctz(m);
	c->next = (uint8_t)((c->next + 1u) % n);

	return ulmk_arch_pmp_set_napot(slot, win->base, win->size,
				       win->perms) == ULMK_OK;
}

bool ulmk_arch_mpu_addr_permitted(uintptr_t addr, size_t size, uint32_t perms)
{
	(void)addr;
	(void)size;
	(void)perms;
	return true;
}
