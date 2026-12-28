/* SPDX-License-Identifier: MIT */
/*
 * Shared kernel resources. Never wait for another CPU while holding one.
 *
 * Lock order (never invert):
 *   thread registry → irq → area → mem
 * Ready queues, IPC and timeouts have a single writer.
 */

#ifndef UL_KLOCK_H
#define UL_KLOCK_H

#include <ulmk_arch.h>

extern ulmk_spinlock_t g_ulmk_lock_thread;
extern ulmk_spinlock_t g_ulmk_lock_irq;
/*
 * Per-thread area sets.  The fault handler resolves and loads a window
 * under it, so a revoke cannot slip between the lookup and the load.
 */
extern ulmk_spinlock_t g_ulmk_lock_area;
extern ulmk_spinlock_t g_ulmk_lock_mem;

#endif /* UL_KLOCK_H */
