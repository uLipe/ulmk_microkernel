/* SPDX-License-Identifier: MIT */
#include <stddef.h>
#include "device_internal.h"

static int dispatch_buffer(const struct ulmk_dev_ops *ops, void *ctx,
			   uint32_t op, ulmk_msg_t *msg)
{
	uint8_t data[ULMK_DEV_INLINE_BYTES] = { 0 };
	uint32_t first = msg->words[0];
	uint32_t flags = 0u;
	uint32_t len;
	void *buf;
	int rc;

	/* A zero WAIT is bufferless even with the request flag set. */
	if (!first && op == ULMK_DEV_REQ_WAIT) {
		buf = NULL;
		len = 0u;
	} else if (msg->label & ULMK_DEV_REQ_F_INLINE) {
		flags = ULMK_DEV_F_INLINE;
		len = dev_inline_len(first & DEV_COUNT_MASK);
		buf = data;
		if (op == ULMK_DEV_REQ_WRITE || op == ULMK_DEV_REQ_SUBMIT) {
			dev_unpack_inline(msg, data, len);
		}
	} else {
		buf = (void *)(uintptr_t)first;
		len = !first && op == ULMK_DEV_REQ_SUBMIT ? 0u : msg->words[1];
	}

	*msg = (ulmk_msg_t){ 0 };
	switch (op) {
	case ULMK_DEV_REQ_WRITE:
		return ops->write ? ops->write(ctx, buf, len, flags) : ULMK_ENOTSUP;
	case ULMK_DEV_REQ_SUBMIT:
		return ops->submit ? ops->submit(ctx, buf, len) : ULMK_ENOTSUP;
	case ULMK_DEV_REQ_READ:
		rc = ops->read ? ops->read(ctx, buf, len, flags) : ULMK_ENOTSUP;
		break;
	case ULMK_DEV_REQ_WAIT:
		rc = ops->wait ? ops->wait(ctx, buf, len) : ULMK_ENOTSUP;
		break;
	default:
		return ULMK_ENOTSUP;
	}
	if (flags && rc >= 0) {
		/* Preserve the reported count, but never send beyond the request. */
		dev_pack_inline(msg, data, (uint32_t)rc < len ? (uint32_t)rc : len);
		return rc | DEV_REPLY_INLINE;
	}
	return rc;
}

/* Reuse the request as the reply. Only ioctl keeps all six input words. */
static int dispatch(const struct ulmk_dev_ops *ops, void *ctx, ulmk_msg_t *msg)
{
	uint32_t op = msg->label & ~ULMK_DEV_REQ_F_INLINE;
	uint32_t nout;
	int rc;

	switch (op) {
	case ULMK_DEV_REQ_OPEN:
		rc = ops->open ? ops->open(ctx) : ULMK_ENOTSUP;
		break;
	case ULMK_DEV_REQ_CLOSE:
		rc = ops->close ? ops->close(ctx) : ULMK_ENOTSUP;
		break;
	case ULMK_DEV_REQ_INFO:
		nout = msg->words[0];
		if (nout > DEV_PAYLOAD_WORDS) {
			nout = DEV_PAYLOAD_WORDS;
		}
		*msg = (ulmk_msg_t){ 0 };
		return ops->info ? ops->info(ctx, msg->words + 1, nout) : ULMK_ENOTSUP;
	case ULMK_DEV_REQ_WRITE:
	case ULMK_DEV_REQ_READ:
	case ULMK_DEV_REQ_SUBMIT:
	case ULMK_DEV_REQ_WAIT:
		return dispatch_buffer(ops, ctx, op, msg);
	default:
		if (op < ULMK_DEV_REQ_IOCTL || !ops->ioctl) {
			rc = ULMK_ENOTSUP;
			break;
		}
		msg->label = 0u;
		rc = ops->ioctl(ctx, op, msg->words, ULMK_MSG_WORDS);
		return rc == ULMK_OK ? dev_status(msg) : rc;
	}
	*msg = (ulmk_msg_t){ 0 };
	return rc;
}

void ulmk_dev_serve(ulmk_ep_t ep, const struct ulmk_dev_ops *ops, void *ctx)
{
	ulmk_msg_t msg;
	ulmk_tid_t sender;

	if (ep == ULMK_EP_INVALID || !ops) {
		return;
	}
	for (;;) {
		if (ulmk_ep_recv(ep, &msg, &sender) != ULMK_OK) {
			continue;
		}
		msg.words[0] = (uint32_t)dispatch(ops, ctx, &msg);
		(void)ulmk_ep_reply(sender, &msg);
	}
}
