/* SPDX-License-Identifier: MIT */
#ifndef UL_IPC_OWNER_H
#define UL_IPC_OWNER_H

#include <ulmk/config.h>
#include <kernel/include/ulmk_sched.h>

/* A dual wait and both timeout paths must share one serialization point. */
#define ULMK_IPC_CPU	0u

#if ULMK_CONFIG_ENABLE_SMP
ulmk_thread_t *ulmk_ipc_caller(void);
uint32_t ulmk_ipc_forward(uint32_t nr, uint32_t a0, uint32_t a1,
			  uint32_t a2, uint32_t a3);
#else
#define ulmk_ipc_caller() ulmk_sched_current()
#endif

#endif /* UL_IPC_OWNER_H */
