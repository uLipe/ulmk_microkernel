/* SPDX-License-Identifier: MIT */
#ifndef ULMK_DEVICE_INTERNAL_H
#define ULMK_DEVICE_INTERNAL_H

#include "ulmk_device.h"

#define DEV_PAYLOAD_WORDS	(ULMK_MSG_WORDS - 1u)
#define DEV_REPLY_INLINE	(ULMK_DEV_F_INLINE << 16)
#define DEV_COUNT_MASK		0xffffu

#if ULMK_DEV_INLINE_BYTES != 4u * DEV_PAYLOAD_WORDS
#error "Device payload must fit exactly in IPC words[1..5]"
#endif

enum {
	ULMK_DEV_MGR_REGISTER	= 1u,	/* ep/server/class/instance; path from PATH */
	ULMK_DEV_MGR_UNREGISTER	= 2u,	/* path inline in words[1..] */
	ULMK_DEV_MGR_LOOKUP	= 3u,	/* path inline in words[1..] */
	ULMK_DEV_MGR_PATH	= 4u,	/* set pending path for this sender */
};

static inline int dev_status(const ulmk_msg_t *msg)
{
	return (int32_t)msg->words[0];
}

static inline int dev_call_status(ulmk_ep_t ep, ulmk_msg_t *msg)
{
	int rc = ulmk_ep_call(ep, msg);

	return rc == ULMK_OK ? dev_status(msg) : rc;
}

static inline uint32_t dev_inline_len(uint32_t len)
{
	return len < ULMK_DEV_INLINE_BYTES ? len : ULMK_DEV_INLINE_BYTES;
}

/* The first byte is always the low byte of word 1, even for pathnames. */
static inline void dev_put_byte(ulmk_msg_t *msg, uint32_t i, uint8_t byte)
{
	msg->words[1u + i / 4u] |= (uint32_t)byte << ((i % 4u) * 8u);
}

static inline uint8_t dev_get_byte(const ulmk_msg_t *msg, uint32_t i)
{
	return (uint8_t)(msg->words[1u + i / 4u] >> ((i % 4u) * 8u));
}

/* Payload only: the caller supplies a zeroed message and sets its header. */
static inline void dev_pack_inline(ulmk_msg_t *msg, const uint8_t *src,
				   uint32_t len)
{
	uint32_t i;

	for (i = 0u; i < dev_inline_len(len); i++) {
		dev_put_byte(msg, i, src[i]);
	}
}

static inline void dev_unpack_inline(const ulmk_msg_t *msg, uint8_t *dst,
				     uint32_t len)
{
	uint32_t i;

	for (i = 0u; i < dev_inline_len(len); i++) {
		dst[i] = dev_get_byte(msg, i);
	}
}

/*
 * Pathnames cross domain boundaries in the message — never as a raw
 * pointer (MPU would fault the manager on the caller's .rodata).
 */
void ulmk_dev_msg_pack_path(ulmk_msg_t *msg, const char *path);
void ulmk_dev_msg_unpack_path(const ulmk_msg_t *msg, char *dst);

struct ulmk_dev_entry {
	ulmk_ep_t  ep;	/* ULMK_EP_INVALID marks a free slot */
	ulmk_tid_t server;
	uint16_t   class;
	uint8_t    instance;
	char       path[ULMK_DEV_PATH_MAX];
};

int ulmk_dev_path_ok(const char *path);
int ulmk_dev_path_eq(const char *a, const char *b);
void ulmk_dev_path_copy(char *dst, const char *src);

/* Table helpers — unit-tested with a caller-owned array. */
int ulmk_dev_table_register(struct ulmk_dev_entry *tab, uint32_t max,
			    const char *path, ulmk_ep_t ep, ulmk_tid_t server,
			    uint16_t class, uint8_t instance);
int ulmk_dev_table_unregister(struct ulmk_dev_entry *tab, uint32_t max,
			      const char *path);
int ulmk_dev_table_lookup(const struct ulmk_dev_entry *tab, uint32_t max,
			  const char *path, struct ulmk_dev_entry *out);

extern ulmk_ep_t g_ulmk_dev_mgr_ep;

#endif /* ULMK_DEVICE_INTERNAL_H */
