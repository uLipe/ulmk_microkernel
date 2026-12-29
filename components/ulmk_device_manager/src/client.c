/* SPDX-License-Identifier: MIT */
#include <stddef.h>
#include "device_internal.h"

#define DEV_COUNT_ERROR_MIN	(-16)

static void drop_grant(ulmk_dev_t *dev)
{
	if (dev->grant_addr && dev->server != ULMK_TID_INVALID) {
		(void)ulmk_mem_revoke(dev->grant_addr, dev->server);
	}
	dev->grant_addr = NULL;
	dev->grant_size = 0u;
}

static int pack_grant(ulmk_dev_t *dev, ulmk_msg_t *msg, const void *buf,
		      size_t len)
{
	uintptr_t addr = (uintptr_t)buf;
	uintptr_t base = (uintptr_t)dev->grant_addr;
	int rc;

	if (dev->server == ULMK_TID_INVALID) {
		return ULMK_EINVAL;
	}

	msg->words[0] = (uint32_t)addr;
	msg->words[1] = (uint32_t)len;
	if (dev->grant_addr) {
		/* Compare offsets: neither end address has to be representable. */
		if (addr >= base && len <= dev->grant_size &&
		    addr - base <= dev->grant_size - len) {
			return ULMK_OK;
		}
		drop_grant(dev);
	}

	rc = ulmk_mem_grant((void *)buf, len, dev->server,
			    ULMK_PERM_READ | ULMK_PERM_WRITE);
	if (rc == ULMK_OK) {
		dev->grant_addr = (void *)buf;
		dev->grant_size = len;
	} else if (rc == ULMK_EPERM) {
		/* Already shared memory need not be a grantable region base. */
		return ULMK_OK;
	}
	return rc;
}

static int send_buffer(ulmk_dev_t *dev, uint32_t op, const void *buf, size_t len)
{
	ulmk_msg_t msg = { .label = op };
	int rc;

	if (!dev || dev->ep == ULMK_EP_INVALID || (len && !buf)) {
		return ULMK_EINVAL;
	}
	if (len > ULMK_DEV_INLINE_BYTES) {
		rc = pack_grant(dev, &msg, buf, len);
		if (rc != ULMK_OK) {
			return rc;
		}
	} else if (len) {
		msg.label |= ULMK_DEV_REQ_F_INLINE;
		msg.words[0] = (uint32_t)len;
		dev_pack_inline(&msg, buf, len);
	} else if (op == ULMK_DEV_REQ_WRITE) {
		return ULMK_OK;
	}
	return dev_call_status(dev->ep, &msg);
}

static int unpack_count(const ulmk_msg_t *msg, void *buf, size_t len)
{
	int status = dev_status(msg);
	uint32_t count = msg->words[0] & DEV_COUNT_MASK;

	/* Only these signed values are errors in a count/flags reply. */
	if (status < 0 && status >= DEV_COUNT_ERROR_MIN) {
		return status;
	}
	if (buf && len && (len <= ULMK_DEV_INLINE_BYTES ||
			   (msg->words[0] & DEV_REPLY_INLINE))) {
		count = dev_inline_len(count);
		if (count > len) {
			count = (uint32_t)len;
		}
		dev_unpack_inline(msg, buf, count);
	}
	return (int)count;
}

static int receive_buffer(ulmk_dev_t *dev, uint32_t op, void *buf, size_t len)
{
	ulmk_msg_t msg = { .label = op };
	int rc;

	if (!dev || dev->ep == ULMK_EP_INVALID) {
		return ULMK_EINVAL;
	}
	if (!buf || !len) {
		if (op == ULMK_DEV_REQ_READ) {
			return len ? ULMK_EINVAL : ULMK_OK;
		}
		/* WAIT also supports a completion without an output buffer. */
	} else if (len > ULMK_DEV_INLINE_BYTES) {
		rc = pack_grant(dev, &msg, buf, len);
		if (rc != ULMK_OK) {
			return rc;
		}
	} else {
		msg.label |= ULMK_DEV_REQ_F_INLINE;
		msg.words[0] = (uint32_t)len;
	}
	rc = ulmk_ep_call(dev->ep, &msg);
	return rc == ULMK_OK ? unpack_count(&msg, buf, len) : rc;
}

int ulmk_open(const char *path, ulmk_dev_t *dev)
{
	ulmk_msg_t msg;
	int rc;

	if (!dev || !ulmk_dev_path_ok(path) ||
	    g_ulmk_dev_mgr_ep == ULMK_EP_INVALID) {
		return ULMK_EINVAL;
	}

	dev->ep = ULMK_EP_INVALID;
	dev->server = ULMK_TID_INVALID;
	dev->grant_addr = NULL;
	dev->grant_size = 0u;
	dev->flags = 0u;

	msg.label = ULMK_DEV_MGR_LOOKUP;
	ulmk_dev_msg_pack_path(&msg, path);
	rc = dev_call_status(g_ulmk_dev_mgr_ep, &msg);
	if (rc != ULMK_OK) {
		return rc;
	}

	dev->ep = (ulmk_ep_t)msg.words[1];
	dev->server = (ulmk_tid_t)msg.words[2];
	dev->class = (uint16_t)msg.words[3];
	dev->instance = (uint8_t)msg.words[4];

	msg = (ulmk_msg_t){ .label = ULMK_DEV_REQ_OPEN };
	rc = dev_call_status(dev->ep, &msg);
	if (rc != ULMK_OK) {
		dev->ep = ULMK_EP_INVALID;
	}
	return rc;
}

int ulmk_close(ulmk_dev_t *dev)
{
	ulmk_msg_t msg = { .label = ULMK_DEV_REQ_CLOSE };
	int rc;

	if (!dev || dev->ep == ULMK_EP_INVALID) {
		return ULMK_EINVAL;
	}

	drop_grant(dev);
	rc = dev_call_status(dev->ep, &msg);
	dev->ep = ULMK_EP_INVALID;
	dev->server = ULMK_TID_INVALID;
	return rc;
}

int ulmk_write(ulmk_dev_t *dev, const void *buf, size_t len)
{
	return send_buffer(dev, ULMK_DEV_REQ_WRITE, buf, len);
}

int ulmk_read(ulmk_dev_t *dev, void *buf, size_t len)
{
	return receive_buffer(dev, ULMK_DEV_REQ_READ, buf, len);
}

int ulmk_ioctl(ulmk_dev_t *dev, uint32_t req, uint32_t *args, uint32_t nargs)
{
	ulmk_msg_t msg = { .label = req };
	uint32_t i;
	int rc;

	if (!dev || dev->ep == ULMK_EP_INVALID || nargs > DEV_PAYLOAD_WORDS) {
		return ULMK_EINVAL;
	}
	for (i = 0u; i < nargs; i++) {
		msg.words[i] = args ? args[i] : 0u;
	}

	rc = ulmk_ep_call(dev->ep, &msg);
	if (rc != ULMK_OK) {
		return rc;
	}
	if (args) {
		for (i = 0u; i < nargs; i++) {
			args[i] = msg.words[i];
		}
	}
	return dev_status(&msg);
}

int ulmk_dev_info(ulmk_dev_t *dev, uint32_t *out, uint32_t nout)
{
	ulmk_msg_t msg = { .label = ULMK_DEV_REQ_INFO };
	uint32_t i;
	int rc;

	if (!dev || dev->ep == ULMK_EP_INVALID || !out || nout == 0u) {
		return ULMK_EINVAL;
	}

	msg.words[0] = nout;
	rc = dev_call_status(dev->ep, &msg);
	if (rc != ULMK_OK) {
		return rc;
	}
	for (i = 0u; i < nout && i < DEV_PAYLOAD_WORDS; i++) {
		out[i] = msg.words[1u + i];
	}
	return ULMK_OK;
}

int ulmk_dev_submit(ulmk_dev_t *dev, const void *buf, size_t len)
{
	return send_buffer(dev, ULMK_DEV_REQ_SUBMIT, buf, len);
}

int ulmk_dev_wait(ulmk_dev_t *dev, void *buf, size_t len)
{
	return receive_buffer(dev, ULMK_DEV_REQ_WAIT, buf, len);
}
