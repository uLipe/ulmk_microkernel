/* SPDX-License-Identifier: MIT */
/* Userspace placement policy. Only the kernel's range claims are trusted. */
#include <ulmk/config.h>
#include <ulmk/microkernel.h>
#include <arch_config.h>
#if ULMK_CONFIG_BOARD_RESOURCES
#include <ulmk/resources.h>
#endif

void *ulmk_heap_map(size_t size, uint32_t perms)
{
#ifdef ULMK_RESOURCE_ID_USER_HEAP
	static uint32_t cursor;
	const uint32_t step = ULMK_ARCH_REGION_ALIGN;
	const uint32_t span = ULMK_DT_USER_HEAP_SIZE;
	uint32_t off;
	uint32_t left;
	uint32_t addr;
	uint32_t rc;

	if (!size || size > span) {
		return NULL;
	}
	size = (size + step - 1u) & ~(step - 1u);
	/*
	 * Racing updates can lose a hint, never a reservation. No user lock
	 * survives the death or suspension of an allocating thread.
	 */
	off = __atomic_load_n(&cursor, __ATOMIC_RELAXED);
	if (off > span - size || off % step) {
		off = 0u;
	}
	for (left = span - size + step; left; left -= step) {
		addr = ULMK_DT_USER_HEAP_BASE + off;
		ULMK_SYSCALL_4(ULMK_SYS_MMAP, addr, size, perms, ULMK_MMAP_ANON, rc);
		if (rc == addr) {
			__atomic_store_n(&cursor, off + size, __ATOMIC_RELAXED);
			return (void *)(uintptr_t)addr;
		}
		if ((int32_t)rc != ULMK_ENOSPC) {
			break;
		}
		off += step;
		if (off > span - size) {
			off = 0u;
		}
	}
#else
	(void)size;
	(void)perms;
#endif
	return NULL;
}
