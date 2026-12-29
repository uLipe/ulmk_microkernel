/* SPDX-License-Identifier: MIT */
#include <stddef.h>
#include "device_internal.h"

/* Component builds need userspace storage; standalone tests have no domain. */
#ifdef ULMK_MODULE_NAME
#include <ulmk/linker.h>
#define DEV_BSS		ULMK_PRIVATE
#else
#define DEV_BSS
#endif

DEV_BSS ulmk_ep_t g_ulmk_dev_mgr_ep;

static DEV_BSS struct ulmk_dev_entry g_tab[ULMK_DEV_MAX];
static DEV_BSS char g_pending_path[ULMK_DEV_PATH_MAX];
static DEV_BSS ulmk_tid_t g_pending_tid;

int ulmk_dev_path_ok(const char *path)
{
	uint32_t i;

	if (!path || path[0] != '/') {
		return 0;
	}
	/* Leave room for the trailing NUL inside the inline window. */
	for (i = 0u; i < ULMK_DEV_INLINE_BYTES; i++) {
		if (path[i] == '\0') {
			return i > 1u;
		}
	}
	return 0;
}

void ulmk_dev_msg_pack_path(ulmk_msg_t *msg, const char *path)
{
	uint32_t i;

	for (i = 0u; i < ULMK_MSG_WORDS; i++) {
		msg->words[i] = 0u;
	}
	for (i = 0u; i < ULMK_DEV_INLINE_BYTES && path[i]; i++) {
		dev_put_byte(msg, i, (uint8_t)path[i]);
	}
}

void ulmk_dev_msg_unpack_path(const ulmk_msg_t *msg, char *dst)
{
	uint32_t i;

	for (i = 0u; i < ULMK_DEV_INLINE_BYTES; i++) {
		dst[i] = (char)dev_get_byte(msg, i);
		if (dst[i] == '\0') {
			return;
		}
	}
	dst[ULMK_DEV_INLINE_BYTES] = '\0';
}

int ulmk_dev_path_eq(const char *a, const char *b)
{
	uint32_t i;

	for (i = 0u; i < ULMK_DEV_PATH_MAX; i++) {
		if (a[i] != b[i]) {
			return 0;
		}
		if (a[i] == '\0') {
			return 1;
		}
	}
	return 1;
}

void ulmk_dev_path_copy(char *dst, const char *src)
{
	uint32_t i;

	for (i = 0u; i < ULMK_DEV_PATH_MAX - 1u; i++) {
		dst[i] = src[i];
		if (src[i] == '\0') {
			return;
		}
	}
	dst[ULMK_DEV_PATH_MAX - 1u] = '\0';
}

int ulmk_dev_table_register(struct ulmk_dev_entry *tab, uint32_t max,
			    const char *path, ulmk_ep_t ep, ulmk_tid_t server,
			    uint16_t class, uint8_t instance)
{
	uint32_t i;
	uint32_t free_slot = max;

	if (!tab || !ulmk_dev_path_ok(path) || ep == ULMK_EP_INVALID) {
		return ULMK_EINVAL;
	}

	for (i = 0u; i < max; i++) {
		if (tab[i].ep != ULMK_EP_INVALID) {
			if (ulmk_dev_path_eq(tab[i].path, path)) {
				return ULMK_EINVAL;
			}
		} else if (free_slot == max) {
			free_slot = i;
		}
	}
	if (free_slot == max) {
		return ULMK_ENOSPC;
	}

	ulmk_dev_path_copy(tab[free_slot].path, path);
	tab[free_slot].ep = ep;
	tab[free_slot].server = server;
	tab[free_slot].class = class;
	tab[free_slot].instance = instance;
	return ULMK_OK;
}

static uint32_t find_slot(const struct ulmk_dev_entry *tab, uint32_t max,
			  const char *path)
{
	uint32_t i;

	for (i = 0u; i < max; i++) {
		if (tab[i].ep != ULMK_EP_INVALID &&
		    ulmk_dev_path_eq(tab[i].path, path)) {
			return i;
		}
	}
	return max;
}

int ulmk_dev_table_unregister(struct ulmk_dev_entry *tab, uint32_t max,
			      const char *path)
{
	uint32_t i;

	if (!tab || !ulmk_dev_path_ok(path)) {
		return ULMK_EINVAL;
	}
	i = find_slot(tab, max, path);
	if (i == max) {
		return ULMK_ESRCH;
	}
	tab[i].ep = ULMK_EP_INVALID;
	return ULMK_OK;
}

int ulmk_dev_table_lookup(const struct ulmk_dev_entry *tab, uint32_t max,
			  const char *path, struct ulmk_dev_entry *out)
{
	uint32_t i;

	if (!tab || !out || !ulmk_dev_path_ok(path)) {
		return ULMK_EINVAL;
	}
	i = find_slot(tab, max, path);
	if (i == max) {
		return ULMK_ESRCH;
	}
	*out = tab[i];
	return ULMK_OK;
}

static int register_pending(const ulmk_msg_t *msg, ulmk_tid_t sender)
{
	int rc;

	if (g_pending_tid != sender) {
		return ULMK_EINVAL;
	}
	rc = ulmk_dev_table_register(g_tab, ULMK_DEV_MAX, g_pending_path,
				     (ulmk_ep_t)msg->words[0],
				     (ulmk_tid_t)msg->words[1],
				     (uint16_t)msg->words[2],
				     (uint8_t)msg->words[3]);
	g_pending_tid = ULMK_TID_INVALID;
	g_pending_path[0] = '\0';
	return rc;
}

static int mgr_dispatch(ulmk_msg_t *msg, ulmk_tid_t sender)
{
	uint32_t op = msg->label;
	struct ulmk_dev_entry ent;
	char path[ULMK_DEV_PATH_MAX];
	int rc;

	if (op == ULMK_DEV_MGR_REGISTER) {
		rc = register_pending(msg, sender);
		*msg = (ulmk_msg_t){ 0 };
		return rc;
	}
	ulmk_dev_msg_unpack_path(msg, path);
	*msg = (ulmk_msg_t){ 0 };
	switch (op) {
	case ULMK_DEV_MGR_PATH:
		if (!ulmk_dev_path_ok(path)) {
			return ULMK_EINVAL;
		}
		ulmk_dev_path_copy(g_pending_path, path);
		g_pending_tid = sender;
		return ULMK_OK;
	case ULMK_DEV_MGR_UNREGISTER:
		return ulmk_dev_table_unregister(g_tab, ULMK_DEV_MAX, path);
	case ULMK_DEV_MGR_LOOKUP:
		rc = ulmk_dev_table_lookup(g_tab, ULMK_DEV_MAX, path, &ent);
		if (rc == ULMK_OK) {
			msg->words[1] = (uint32_t)ent.ep;
			msg->words[2] = (uint32_t)ent.server;
			msg->words[3] = ent.class;
			msg->words[4] = ent.instance;
		}
		return rc;
	default:
		return ULMK_EINVAL;
	}
}

static void mgr_server(void *arg)
{
	ulmk_msg_t msg;
	ulmk_tid_t sender;

	(void)arg;
	for (;;) {
		if (ulmk_ep_recv(g_ulmk_dev_mgr_ep, &msg, &sender) != ULMK_OK) {
			continue;
		}
		msg.words[0] = (uint32_t)mgr_dispatch(&msg, sender);
		(void)ulmk_ep_reply(sender, &msg);
	}
}

int ulmk_dev_manager_init(void)
{
	ulmk_thread_attr_t attr = { 0 };
	ulmk_tid_t tid;
	int rc;

	if (g_ulmk_dev_mgr_ep != ULMK_EP_INVALID) {
		return ULMK_OK;
	}

	g_ulmk_dev_mgr_ep = ulmk_ep_create();
	if (g_ulmk_dev_mgr_ep == ULMK_EP_INVALID) {
		return ULMK_ENOMEM;
	}

	attr.name = "dev_mgr";
	attr.entry = mgr_server;
	attr.arg = NULL;
	attr.priority = 1u;
	attr.stack_size = 2048u;
	attr.privilege = ULMK_PRIV_USER;
	attr.caps = ULMK_CAP_NONE;
	tid = ulmk_thread_create(&attr);
	if (tid == ULMK_TID_INVALID) {
		rc = ulmk_ep_destroy(g_ulmk_dev_mgr_ep);
		g_ulmk_dev_mgr_ep = ULMK_EP_INVALID;
		return rc == ULMK_OK ? ULMK_ENOMEM : rc;
	}

	return ULMK_OK;
}

int ulmk_dev_register(const char *path, ulmk_ep_t ep, ulmk_tid_t server,
		      uint16_t class, uint8_t instance)
{
	ulmk_msg_t msg;
	int rc;

	if (g_ulmk_dev_mgr_ep == ULMK_EP_INVALID ||
	    !ulmk_dev_path_ok(path) || ep == ULMK_EP_INVALID) {
		return ULMK_EINVAL;
	}

	msg.label = ULMK_DEV_MGR_PATH;
	ulmk_dev_msg_pack_path(&msg, path);
	rc = dev_call_status(g_ulmk_dev_mgr_ep, &msg);
	if (rc != ULMK_OK) {
		return rc;
	}

	msg.label = ULMK_DEV_MGR_REGISTER;
	msg.words[0] = (uint32_t)ep;
	msg.words[1] = (uint32_t)server;
	msg.words[2] = class;
	msg.words[3] = instance;
	msg.words[4] = 0u;
	msg.words[5] = 0u;
	return dev_call_status(g_ulmk_dev_mgr_ep, &msg);
}

int ulmk_dev_unregister(const char *path)
{
	ulmk_msg_t msg;

	if (g_ulmk_dev_mgr_ep == ULMK_EP_INVALID || !ulmk_dev_path_ok(path)) {
		return ULMK_EINVAL;
	}

	msg.label = ULMK_DEV_MGR_UNREGISTER;
	ulmk_dev_msg_pack_path(&msg, path);
	return dev_call_status(g_ulmk_dev_mgr_ep, &msg);
}
