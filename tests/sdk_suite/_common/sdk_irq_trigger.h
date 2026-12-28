/* SPDX-License-Identifier: MIT */
#ifndef SDK_IRQ_TRIGGER_H
#define SDK_IRQ_TRIGGER_H

#include <stdint.h>
#include <ulmk/microkernel.h>
#include <ulmk/resources.h>
#include <board_config.h>

#if defined(ULMK_BOARD_SRC_BASE)
#define SDK_IRQ_SRC(slot, line)	(ULMK_DT_IRQ_TRIGGER_BASE + (slot) * 4u)
#elif defined(ULMK_BOARD_CLINT_BASE) && (ULMK_BOARD_CLINT_BASE != 0u)
/* Both test bindings use MSIP0. */
#define SDK_IRQ_SRC(slot, line)	ULMK_DT_IRQ_TRIGGER_BASE
#elif defined(__ARM_ARCH)
/* The bind ABI tags the NVIC line; STIR uses the untagged number. */
#define SDK_IRQ_SRC(slot, line)	(0x8000u | (line))
#else
#error "Unsupported software IRQ source"
#endif

static inline bool sdk_irq_map_trigger(void)
{
#if defined(__ARM_ARCH)
	/* STIR is gated by CCR.USERSETMPEND, not an MPU-mapped NVIC page. */
	return true;
#else
	void *base;

	base = ulmk_mem_map_resource(ULMK_RESOURCE_ID_IRQ_TRIGGER,
				     ULMK_PERM_READ | ULMK_PERM_WRITE);
	return (uintptr_t)base == ULMK_DT_IRQ_TRIGGER_BASE;
#endif
}

static inline void sdk_irq_trigger(uintptr_t src)
{
#if defined(ULMK_BOARD_SRC_BASE)
	*(volatile uint32_t *)src |= 1u << 26; /* SETR */
#elif defined(__ARM_ARCH)
	*(volatile uint32_t *)(uintptr_t)0xE000EF00u = src & 0x7fffu;
#else
	*(volatile uint32_t *)src = 1u;
#endif
}

static inline ulmk_tid_t sdk_spawn_trigger(const char *name,
					   void (*entry)(void *),
					   uint8_t prio, uint32_t caps)
{
	ulmk_thread_attr_t attr = {
		.name = name,
		.entry = entry,
		.priority = prio,
		.stack_size = 2048u,
		.privilege = ULMK_PRIV_DRIVER,
#if defined(__ARM_ARCH)
		.caps = caps ? caps : ULMK_CAP_NONE,
#else
		.caps = caps | ULMK_CAP_MAP_PERIPH,
		.resource_mask = UINT64_C(1) << ULMK_RESOURCE_ID_IRQ_TRIGGER,
#endif
	};

	return ulmk_thread_create(&attr);
}

#endif /* SDK_IRQ_TRIGGER_H */
