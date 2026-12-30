/* SPDX-License-Identifier: MIT */
#ifndef ULMK_MICROKERNEL_H
#define ULMK_MICROKERNEL_H

#include <stdint.h>
#include <stddef.h>

#define ULMK_OK		  0
#define ULMK_EINVAL	 -1
#define ULMK_ENOMEM	 -2
#define ULMK_EPERM	 -3
#define ULMK_ENOSPC	 -4
#define ULMK_EDEADLK	 -5
#define ULMK_ESRCH	 -6
#define ULMK_ETIMEOUT	 -7
#define ULMK_ECANCELED	 -8
#define ULMK_ENOTSUP	 -9

typedef uint32_t ulmk_ep_t;
typedef uint32_t ulmk_tid_t;
typedef struct ulmk_boot_info ulmk_boot_info_t;

#define ULMK_EP_INVALID		((ulmk_ep_t)0u)
#define ULMK_TID_INVALID	((ulmk_tid_t)0u)

#define ULMK_MSG_WORDS	6

typedef struct {
	uint32_t label;
	uint32_t words[ULMK_MSG_WORDS];
} ulmk_msg_t;

#define ULMK_PRIV_USER	0u
#define ULMK_CAP_NONE	0u
#define ULMK_PERM_READ	(1u << 0)
#define ULMK_PERM_WRITE	(1u << 1)

typedef struct {
	const char *name;
	void (*entry)(void *);
	void *arg;
	uint8_t priority;
	size_t stack_size;
	uint32_t privilege;
	uint32_t caps;
} ulmk_thread_attr_t;

ulmk_tid_t ulmk_thread_create(const ulmk_thread_attr_t *attr);
ulmk_ep_t ulmk_ep_create(void);
int ulmk_ep_destroy(ulmk_ep_t ep);
int ulmk_ep_call(ulmk_ep_t ep, ulmk_msg_t *msg);
int ulmk_ep_recv(ulmk_ep_t ep, ulmk_msg_t *msg, ulmk_tid_t *sender);
int ulmk_ep_reply(ulmk_tid_t sender, const ulmk_msg_t *reply);
int ulmk_mem_grant(void *addr, size_t size, ulmk_tid_t target, uint32_t perms);
int ulmk_mem_revoke(void *addr, ulmk_tid_t target);

#endif /* ULMK_MICROKERNEL_H */
