/* SPDX-License-Identifier: MIT */
/*
 * Architecture abstraction layer — ARM Cortex-M (ARMv7-M / ARMv8-M)
 * Contract: docs/arch_api_spec.md
 */

#ifndef ULMK_ARCH_H
#define ULMK_ARCH_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <ulmk/microkernel.h>
#include <arch_config.h>

/*
 * Thread context handle.
 *
 * Syscall/IRQ handlers defer the context switch to trap/ISR exit
 * (ulmk_kern_sched_dispatch).  Suspension therefore happens on the per-thread
 * kernel stack while still inside the arch trap prologue — MSP == that
 * thread's ksp.  ulmk_arch_ctx_switch swaps MSP the same way the RISC-V port
 * swaps its single SP.
 *
 * Fields (offsets mirrored by .equ in ctx_switch.S — keep in sync):
 *   ksp         saved kernel SP (MSP) of a suspended coroutine
 *   kstack_top  top of this thread's private kernel stack (fresh launch)
 *   user_sp     top of this thread's user stack (thread-mode PSP)
 *   entry, arg  first-run entry point and argument
 *   control     CONTROL value for this thread (nPRIV | SPSEL)
 *   fresh       1 until the thread has run for the first time
 */
typedef struct {
	uint32_t ksp;
	uint32_t kstack_top;
	uint32_t user_sp;
	uint32_t entry;
	uint32_t arg;
	uint32_t control;
	uint32_t fresh;
} ulmk_arch_ctx_t;

typedef uint32_t ulmk_arch_irq_key_t;

typedef struct {
	uintptr_t base;
	size_t    size;
	uint32_t  perms;
	uint8_t   type;
} ulmk_arch_region_t;

#define ULMK_REGION_CODE	0
#define ULMK_REGION_DATA	1
#define ULMK_REGION_STACK	2
#define ULMK_REGION_HEAP	3
#define ULMK_REGION_PERIPH	4
#define ULMK_REGION_SHARED	5
#define ULMK_REGION_GRANT	6

typedef struct {
	volatile uint32_t locked;
} ulmk_spinlock_t;

#define ULMK_SPINLOCK_INIT	{ 0u }

ulmk_arch_irq_key_t ulmk_arch_cpu_irq_save(void);
void              ulmk_arch_cpu_irq_restore(ulmk_arch_irq_key_t key);
void              ulmk_arch_cpu_irq_enable(void);
void              ulmk_arch_cpu_irq_disable(void);
void              ulmk_arch_cpu_idle(void);
void              ulmk_arch_cpu_halt(void);
uint32_t          ulmk_arch_cpu_clz(uint32_t val);
uint32_t          ulmk_arch_cpu_id(void);

void              ulmk_arch_spin_lock(ulmk_spinlock_t *lock);
void              ulmk_arch_spin_unlock(ulmk_spinlock_t *lock);
ulmk_arch_irq_key_t ulmk_arch_spin_lock_irqsave(ulmk_spinlock_t *lock);
void              ulmk_arch_spin_unlock_irqrestore(ulmk_spinlock_t *lock,
						    ulmk_arch_irq_key_t key);

void              ulmk_arch_send_ipi(uint32_t cpu_id);
void              ulmk_arch_ipi_clear_self(void);
void              ulmk_arch_ipi_note_enter(void);
void              ulmk_arch_ipi_pulse_self(void);
void              ulmk_arch_secondary_init(void);
void              ulmk_arch_secondary_mark_ready(void);
void              ulmk_arch_start_secondary(uint32_t cpu_id, void (*entry)(void));
void              ulmk_arch_smp_mark_ready(void);
void              ulmk_arch_smp_park(void);

void     ulmk_arch_cycle_enable(void);
uint32_t ulmk_arch_cycle_read(void);

/* Periodic kernel tick (SysTick).  Called by kernel only. */
void ulmk_arch_tick_init(uint32_t tick_hz);
void ulmk_arch_tick_ack(void);
uint32_t ulmk_arch_timer_wheel_cpu(void);

void ulmk_arch_ctx_init(ulmk_arch_ctx_t *ctx,
		      void (*entry)(void *arg), void *arg,
		      uintptr_t stack_top, ulmk_privilege_t priv);

void ulmk_arch_ctx_switch(ulmk_arch_ctx_t *from, const ulmk_arch_ctx_t *to);
void ulmk_arch_ctx_free(ulmk_arch_ctx_t *ctx);

#define ULMK_SCHED_SWITCH_COOP		0u
#define ULMK_SCHED_SWITCH_PREEMPT_ISR	1u

/* Handler mode uses the same synchronous switch on the private MSP. */
static inline void ulmk_arch_sched_switch(ulmk_arch_ctx_t *from,
					  const ulmk_arch_ctx_t *to,
					  unsigned int flags)
{
	(void)flags;
	ulmk_arch_ctx_switch(from, to);
}

void ulmk_arch_mpu_init(void);
void ulmk_arch_mpu_enable(void);
void ulmk_arch_mpu_disable(void);

/* L1 cache (no-op / ENOTSUP when ULMK_ARCH_HAS_CACHE=0). DRIVER syscall. */
void ulmk_arch_cache_enable(void);
void ulmk_arch_dcache_clean_all(void);
void ulmk_arch_dcache_invalidate_all(void);
void ulmk_arch_dcache_clean_invalidate_all(void);
void ulmk_arch_icache_invalidate_all(void);
void ulmk_arch_dcache_clean(void *addr, size_t len); /* len==0 → clean all */
void ulmk_arch_dcache_invalidate(void *addr, size_t len);
void ulmk_arch_dcache_clean_invalidate(void *addr, size_t len);
void ulmk_arch_mpu_configure(uint8_t prs, const ulmk_arch_region_t *regions,
			   uint8_t count);
void ulmk_arch_mpu_switch(const ulmk_arch_region_t *regions, uint8_t count,
			uint8_t prs);
bool ulmk_arch_mpu_addr_permitted(uintptr_t addr, size_t size, uint32_t perms);

/*
 * Lazy windows.  mpu_switch installs the static user map plus the pinned
 * regions and drops every dynamic window; the rest is loaded one window at
 * a time from a protection fault.  load returns false when @win cannot be
 * encoded or is already live (the access is a real violation).
 */
bool ulmk_arch_mpu_load(const ulmk_arch_region_t *win);
void ulmk_arch_mpu_flush(void);

void ulmk_arch_irq_vectors_init(uintptr_t btv, uintptr_t biv, uintptr_t isp_top);
void ulmk_arch_irq_src_configure(uint8_t srpn, uint8_t priority, uint8_t cpu_id);
void ulmk_arch_irq_src_register(uint8_t srpn, uint32_t src_reg_addr);
void ulmk_arch_irq_src_enable(uint8_t srpn);
void ulmk_arch_irq_src_disable(uint8_t srpn);
void ulmk_arch_irq_src_ack(uint8_t srpn);
bool ulmk_arch_irq_src_is_pending(uint8_t srpn);
void ulmk_arch_irq_src_trigger(uint8_t srpn);

bool ulmk_arch_irq_attach_call(ulmk_irq_attach_fn_t fn, void *data,
			       const ulmk_arch_region_t *regions,
			       uint8_t count);

uint32_t ulmk_arch_atomic_cas(volatile uint32_t *ptr,
			    uint32_t expected, uint32_t desired);
uint32_t ulmk_arch_atomic_add(volatile uint32_t *ptr, uint32_t val);

/*
 * ulmk_kern_start - common C runtime bring-up (kernel/init/init.c); no return.
 * Entered from startup.S after the CPU prologue (stack) with interrupts off;
 * relocates .data, clears BSS, then calls board_init/arch_init/kern_main.
 */
void ulmk_kern_start(void);

/*
 * Board-level hardware setup, called by ulmk_kern_start() before the .data
 * copy.  A definition must always be linked (board board_services.c or
 * stub/board_init_stub.c).  Not weak: under SDK static-library packaging a
 * weak reference fails to pull the board definition from the archive and
 * silently resolves to address 0, crashing at boot.
 */
void ulmk_board_init(void);

void ulmk_arch_init(ulmk_boot_info_t *info);

void ulmk_arch_syscall_entry(void);
void ulmk_arch_trap_entry(uint8_t trap_class, uint8_t tin);
void ulmk_arch_trap_dump(uint8_t trap_class, uint8_t tin);

void ulmk_printk_char_out(char c);

void ulmk_kern_irq_dispatch(uint8_t srpn);
void ulmk_kern_ipi_resched(void);
void ulmk_kern_timer_tick(void);
void ulmk_kern_sched_dispatch(bool from_isr);
void ulmk_kern_secondary_main(void);
uint32_t ulmk_kern_syscall_ret_resolve(uint32_t ret);
uint32_t ulmk_kern_trap_syscall(uint8_t tin, uint32_t args[4]);
void ulmk_kern_trap_recoverable(void);
void ulmk_kern_trap_panic(void);
bool ulmk_irq_in_attach(void);
void ulmk_kern_trap_mpu_restore(void);
/* User protection fault: true once a window is loaded and the access can retry. */
bool ulmk_kern_mem_fault(uintptr_t addr, uint32_t access);
void ulmk_kern_main(const ulmk_boot_info_t *info);

#endif /* ULMK_ARCH_H */
