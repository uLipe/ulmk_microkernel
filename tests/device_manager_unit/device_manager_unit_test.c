/* SPDX-License-Identifier: MIT */
#include <setjmp.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>

#include "device_internal.h"
#include "protocol_dummy.h"
#include <ulmk_device.h>
#include <ulmk_device_display.h>
#include <ulmk_device_input.h>

static int tests_run;
static int tests_failed;

#define CHECK(cond, msg) \
	do { \
		tests_run++; \
		if (!(cond)) { \
			tests_failed++; \
			printf("  FAIL [line %d] %s\n", __LINE__, (msg)); \
		} else { \
			printf("  PASS %s\n", (msg)); \
		} \
	} while (0)

#define MGR_EP		1u
#define DEV_EP		2u
#define DEV_TID		3u
#define GRANT_ADDR	0x80054000u

/* Independent wire vectors: embedded zero, high bits and a partial word. */
static const uint8_t payload[] = {
	0x80, 0, 0x43, 0xff, 0x55, 0x10, 0x20, 0x30, 0x40, 0x50,
	0x60, 0x70, 0x80, 0x90, 0xa0, 0xb0, 0xc0, 0xd0, 0xe0, 0xf0
};
static const uint32_t words[] = {
	0xff430080u, 0x30201055u, 0x70605040u, 0xb0a09080u, 0xf0e0d0c0u
};

static jmp_buf replied;
static void (*manager)(void *);
static const struct ulmk_dev_ops *adapter;
static ulmk_msg_t request;
static ulmk_msg_t reply;
static ulmk_tid_t caller = 10u;
static ulmk_tid_t manager_tid;
static int creates;
static int destroys;
static int destroy_error;
static int ipc_error;
static int grant_error;
static int calls;
static int grants;
static int revokes;
static int result;
static uint32_t seen_op;
static uint32_t seen_flags;
static size_t seen_len;
static uintptr_t seen_addr;
static uint8_t seen_data[ULMK_DEV_INLINE_BYTES];

ulmk_ep_t ulmk_ep_create(void)
{
	creates++;
	return MGR_EP;
}

int ulmk_ep_destroy(ulmk_ep_t ep)
{
	CHECK(ep == MGR_EP, "destroy manager endpoint");
	destroys++;
	return destroy_error;
}

ulmk_tid_t ulmk_thread_create(const ulmk_thread_attr_t *attr)
{
	manager = attr->entry;
	return manager_tid;
}

int ulmk_ep_recv(ulmk_ep_t ep, ulmk_msg_t *msg, ulmk_tid_t *sender)
{
	*msg = request;
	*sender = caller;
	return ULMK_OK;
}

int ulmk_ep_reply(ulmk_tid_t sender, const ulmk_msg_t *msg)
{
	reply = *msg;
	longjmp(replied, 1);
}

/* Stop after one real recv/dispatch/reply, without a test hook in either loop. */
int ulmk_ep_call(ulmk_ep_t ep, ulmk_msg_t *msg)
{
	calls++;
	request = *msg;
	if (ipc_error) {
		return ipc_error;
	}
	if (setjmp(replied) == 0) {
		if (ep == MGR_EP) {
			manager(NULL);
		} else if (ep == DEV_EP && adapter) {
			ulmk_dev_serve(ep, adapter, &seen_op);
		} else if (ep != DEV_EP) {
			return ULMK_EINVAL;
		}
	}
	*msg = reply;
	return ULMK_OK;
}

int ulmk_mem_grant(void *addr, size_t size, ulmk_tid_t target, uint32_t perms)
{
	grants++;
	CHECK(target == DEV_TID && perms == (ULMK_PERM_READ | ULMK_PERM_WRITE),
	      "grant targets adapter with RW");
	return grant_error;
}

int ulmk_mem_revoke(void *addr, ulmk_tid_t target)
{
	revokes++;
	return ULMK_OK;
}

static int record(void *ctx, uint32_t op, const void *buf, size_t len)
{
	*(uint32_t *)ctx = op;
	seen_len = len;
	seen_addr = (uintptr_t)buf;
	if (buf && len && len <= sizeof(payload) && seen_addr != GRANT_ADDR) {
		memcpy(seen_data, buf, len);
	}
	return result;
}

static int on_open(void *ctx)
{
	return record(ctx, ULMK_DEV_REQ_OPEN, NULL, 0u);
}

static int on_close(void *ctx)
{
	return record(ctx, ULMK_DEV_REQ_CLOSE, NULL, 0u);
}

static int on_write(void *ctx, const void *buf, size_t len, uint32_t flags)
{
	seen_flags = flags;
	return record(ctx, ULMK_DEV_REQ_WRITE, buf, len);
}

static int on_submit(void *ctx, const void *buf, size_t len)
{
	return record(ctx, ULMK_DEV_REQ_SUBMIT, buf, len);
}

static int produce(void *ctx, uint32_t op, void *buf, size_t len)
{
	if (buf && len <= sizeof(payload) && (uintptr_t)buf != GRANT_ADDR) {
		memcpy(buf, payload, len);
	}
	return record(ctx, op, buf, len);
}

static int on_read(void *ctx, void *buf, size_t len, uint32_t flags)
{
	seen_flags = flags;
	return produce(ctx, ULMK_DEV_REQ_READ, buf, len);
}

static int on_wait(void *ctx, void *buf, size_t len)
{
	return produce(ctx, ULMK_DEV_REQ_WAIT, buf, len);
}

static int on_info(void *ctx, uint32_t *out, uint32_t nout)
{
	seen_len = nout;
	out[0] = 42u;
	out[4] = 99u;
	return result;
}

static int on_ioctl(void *ctx, uint32_t op, uint32_t *args, uint32_t nargs)
{
	seen_op = op;
	seen_len = nargs;
	args[0] = 7u;
	args[1] = args[4] + 1u;
	return result;
}

static const struct ulmk_dev_ops ops = {
	.open = on_open, .close = on_close, .read = on_read, .write = on_write,
	.submit = on_submit, .wait = on_wait, .info = on_info, .ioctl = on_ioctl,
};

static void test_manager(void)
{
	const char *path = "/123456789012345678";
	char dst[ULMK_DEV_PATH_MAX];
	ulmk_dev_t dev;
	ulmk_msg_t msg;

	memset(&msg, 0xff, sizeof(msg));
	ulmk_dev_msg_unpack_path(&msg, dst);
	CHECK(dst[20] == '\0' && !ulmk_dev_path_ok(dst), "unterminated path");
	ulmk_dev_msg_pack_path(&msg, path);
	CHECK(msg.words[0] == 0u && msg.words[1] == 0x3332312fu &&
	      msg.words[5] == 0x00383736u, "19-byte path vector");
	ulmk_dev_msg_unpack_path(&msg, dst);
	CHECK(ulmk_dev_path_ok(dst) && !strcmp(path, dst), "max path round trip");

	adapter = &ops;
	CHECK(ulmk_dev_manager_init() == ULMK_ENOMEM && destroys == 1 &&
	      g_ulmk_dev_mgr_ep == ULMK_EP_INVALID, "rollback failed registry spawn");
	destroy_error = ULMK_EPERM;
	CHECK(ulmk_dev_manager_init() == ULMK_EPERM && destroys == 2 &&
	      g_ulmk_dev_mgr_ep == ULMK_EP_INVALID, "report endpoint cleanup failure");
	destroy_error = ULMK_OK;
	CHECK(ulmk_open(path, &dev) == ULMK_EINVAL && !calls, "no IPC to failed manager");
	manager_tid = 4u;
	CHECK(ulmk_dev_manager_init() == ULMK_OK, "retry registry spawn");
	CHECK(ulmk_dev_manager_init() == ULMK_OK && creates == 3, "init is idempotent");
	msg.label = ULMK_DEV_MGR_PATH;
	CHECK(ulmk_ep_call(MGR_EP, &msg) == ULMK_OK && !msg.words[0], "stage path");
	caller++;
	msg.label = ULMK_DEV_MGR_REGISTER;
	msg.words[0] = DEV_EP;
	CHECK(ulmk_ep_call(MGR_EP, &msg) == ULMK_OK &&
	      (int32_t)msg.words[0] == ULMK_EINVAL, "register checks sender");
	caller--;
	msg = (ulmk_msg_t){ .label = 1u, .words = { DEV_EP, DEV_TID, 0x1234, 9 } };
	CHECK(ulmk_ep_call(MGR_EP, &msg) == ULMK_OK && !msg.label && !msg.words[0] &&
	      !msg.words[1] && !msg.words[2], "original sender owns pending path");
	CHECK(ulmk_dev_unregister(path) == ULMK_OK, "remove before replaying REGISTER");
	msg = (ulmk_msg_t){ .label = 1u, .words = { DEV_EP, DEV_TID } };
	CHECK(ulmk_ep_call(MGR_EP, &msg) == ULMK_OK &&
	      (int32_t)msg.words[0] == ULMK_EINVAL, "pending path consumed");
	CHECK(ulmk_dev_register(path, DEV_EP, DEV_TID, 0x1234, 9) == ULMK_OK,
	      "register through manager");
	msg.label = 3u;
	ulmk_dev_msg_pack_path(&msg, path);
	CHECK(ulmk_ep_call(MGR_EP, &msg) == ULMK_OK && !msg.label && !msg.words[0] &&
	      msg.words[1] == DEV_EP && msg.words[2] == DEV_TID && msg.words[3] == 0x1234 &&
	      msg.words[4] == 9 && !msg.words[5], "lookup wire vector");
	CHECK(ulmk_dev_register(path, DEV_EP, DEV_TID, 0x1234, 9) == ULMK_EINVAL,
	      "duplicate through manager");
	result = ULMK_EPERM;
	CHECK(ulmk_open(path, &dev) == ULMK_EPERM && dev.ep == ULMK_EP_INVALID,
	      "adapter open error invalidates endpoint");
	result = ULMK_OK;
	CHECK(ulmk_open(path, &dev) == ULMK_OK && seen_op == ULMK_DEV_REQ_OPEN &&
	      dev.server == DEV_TID && dev.class == 0x1234 && dev.instance == 9,
	      "lookup metadata then open");
	CHECK(ulmk_dev_unregister(path) == ULMK_OK && ulmk_close(&dev) == ULMK_OK &&
	      seen_op == ULMK_DEV_REQ_CLOSE, "unregister does not close handle");
	CHECK(ulmk_open(path, &dev) == ULMK_ESRCH, "missing lookup status");
}

static void test_inline(void)
{
	ulmk_dev_t dev = { .ep = DEV_EP, .server = DEV_TID };
	uint8_t buf[21] = { 0 };
	int before = calls;

	adapter = &ops;
	result = 7;
	CHECK(ulmk_read(&dev, NULL, 0) == 0 && ulmk_write(&dev, NULL, 0) == 0 &&
	      calls == before, "empty read/write skip IPC");
	CHECK(ulmk_dev_submit(&dev, NULL, 1) == ULMK_EINVAL && calls == before,
	      "nonempty submit needs data");
	CHECK(ulmk_dev_submit(&dev, NULL, 0) == 7 && seen_op == ULMK_DEV_REQ_SUBMIT &&
	      !seen_addr && !seen_len && request.label == 6u, "empty submit calls adapter");
	CHECK(ulmk_dev_wait(&dev, NULL, 32) == 7 && seen_op == ULMK_DEV_REQ_WAIT &&
	      !seen_addr && !seen_len && request.label == 7u, "wait without buffer");
	CHECK(ulmk_write(&dev, payload, 20) == 7 && request.label == 0x80000004u &&
	      request.words[0] == 20 && !memcmp(request.words + 1, words, sizeof(words)),
	      "write exact inline wire vector");
	CHECK(seen_op == ULMK_DEV_REQ_WRITE && seen_flags == ULMK_DEV_F_INLINE &&
	      seen_len == 20 && !memcmp(seen_data, payload, 20), "decode inline write");
	CHECK(ulmk_dev_submit(&dev, payload, 5) == 7 && request.label == 0x80000006u &&
	      request.words[2] == 0x55 && !request.words[3] && !request.words[5] &&
	      seen_len == 5 && !memcmp(seen_data, payload, 5), "partial word zero padding");
	result = 20;
	CHECK(ulmk_read(&dev, buf, 20) == 20 && request.label == 0x80000003u &&
	      reply.words[0] == 0x10014u && !memcmp(reply.words + 1, words, sizeof(words)) &&
	      !memcmp(buf, payload, 20) && !buf[20], "read exact inline wire vector");
	result = 5;
	CHECK(ulmk_dev_wait(&dev, buf, 8) == 5 && request.label == 0x80000007u &&
	      reply.words[0] == 0x10005u && reply.words[2] == 0x55 && !reply.words[5],
	      "short wait reply with zero padding");
	result = 20;
	CHECK(ulmk_read(&dev, buf, 5) == 5 && reply.words[0] == 0x10014u &&
	      reply.words[2] == 0x55 && !reply.words[3] && !reply.words[4] &&
	      !reply.words[5], "overreported read preserves count and pads past request");
	result = ULMK_EPERM;
	CHECK(ulmk_read(&dev, buf, 5) == ULMK_EPERM && !reply.words[1] &&
	      ulmk_dev_wait(&dev, buf, 5) == ULMK_EPERM, "inline error has no data");
	CHECK(!grants, "inline never grants");
}

static void test_grants(void)
{
	ulmk_dev_t dev = { .ep = DEV_EP, .server = DEV_TID };
	uint8_t buf[64] = { 0 };
	uint8_t other[21];
	int before;

	adapter = &ops;
	result = 21;
	CHECK(ulmk_write(&dev, buf, 64) == 21 && request.label == 4u &&
	      request.words[0] == (uint32_t)(uintptr_t)buf && request.words[1] == 64 &&
	      !seen_flags && grants == 1, "grant address/length");
	CHECK(ulmk_dev_submit(&dev, buf + 43, 21) == 21 && seen_op == 6 &&
	      seen_len == 21 && grants == 1 && !revokes, "reuse exact cache end");
	CHECK(ulmk_read(&dev, buf, 21) == 21 && !seen_flags && reply.words[0] == 21,
	      "21-byte read has no inline flag");
	CHECK(ulmk_dev_wait(&dev, other, 21) == 21 && seen_op == 7 && grants == 2 &&
	      revokes == 1 && dev.grant_addr == other, "replace grant");
	grant_error = ULMK_EPERM;
	CHECK(ulmk_write(&dev, buf, 21) == 21 && !dev.grant_addr && revokes == 2,
	      "EPERM proceeds uncached");
	before = calls;
	grant_error = ULMK_ENOMEM;
	CHECK(ulmk_read(&dev, buf, 21) == ULMK_ENOMEM && calls == before,
	      "grant failure prevents IPC");
	grant_error = ULMK_OK;
	CHECK(ulmk_write(&dev, buf, 21) == 21, "grant retry");
	ipc_error = ULMK_ECANCELED;
	CHECK(ulmk_close(&dev) == ULMK_ECANCELED && revokes == 3 &&
	      !dev.grant_addr && !dev.grant_size && !dev.server && !dev.ep,
	      "close invalidates even on IPC failure");
	ipc_error = ULMK_OK;
}

static void test_reply_decoder(void)
{
	ulmk_dev_t dev = { .ep = DEV_EP, .server = DEV_TID };
	uint8_t buf[32] = { 0 };

	adapter = NULL;
	memcpy(reply.words + 1, words, sizeof(words));
	reply.words[0] = (uint32_t)-16;
	CHECK(ulmk_read(&dev, buf, 5) == -16 && !buf[0], "last reserved error");
	reply.words[0] = (uint32_t)-17;
	CHECK(ulmk_dev_wait(&dev, NULL, 0) == 0xffef, "outside error range: low 16 bits");
	reply.words[0] = 19;
	CHECK(ulmk_read(&dev, buf, 5) == 5 && !memcmp(buf, payload, 5) && !buf[5],
	      "unflagged inline reply clips to request");
	reply.words[0] = 0x100ff;
	CHECK(ulmk_dev_wait(&dev, buf, 32) == 20 && !memcmp(buf, payload, 20) && !buf[20],
	      "flagged reply to grant clips to wire window");
	reply.words[0] = 0x20021;
	CHECK(ulmk_read(&dev, buf, 32) == 33, "grant count is low 16 bits, not clipped");
	CHECK(ulmk_close(&dev) == 0x20021, "plain status uses full word");
}

static void test_grant_wrap(void)
{
	ulmk_dev_t dev = {
		.ep = DEV_EP, .server = DEV_TID,
		.grant_addr = (void *)(uintptr_t)GRANT_ADDR, .grant_size = 64u,
	};
	const void *buf = (const void *)(UINTPTR_MAX - 15u);
	int before = calls;

	grant_error = ULMK_EINVAL;
	CHECK(ulmk_write(&dev, buf, 32) == ULMK_EINVAL && calls == before &&
	      !dev.grant_addr, "wrapped end cannot hit cached grant");
	grant_error = ULMK_OK;
}

static void test_dispatch(void)
{
	static const struct ulmk_dev_ops empty;
	ulmk_dev_t dev = { .ep = DEV_EP, .server = DEV_TID };
	ulmk_msg_t msg;
	uint32_t args[6] = { 1, 2, 3, 4, 5, 6 };
	uint32_t op;
	int before;

	adapter = &empty;
	for (op = 1; op <= 7; op++) {
		msg = (ulmk_msg_t){ .label = op };
		CHECK(ulmk_ep_call(DEV_EP, &msg) == ULMK_OK && !msg.label &&
		      (int32_t)msg.words[0] == ULMK_ENOTSUP && !msg.words[1],
		      "missing callback");
	}
	CHECK(ulmk_ioctl(&dev, 0x40, NULL, 0) == ULMK_ENOTSUP, "missing ioctl");
	adapter = &ops;
	result = ULMK_OK;
	msg = (ulmk_msg_t){ .label = 0x80000007u, .words = { 0, 48 } };
	CHECK(ulmk_ep_call(DEV_EP, &msg) == ULMK_OK && !msg.words[0] &&
	      seen_op == 7 && !seen_addr && !seen_len, "zero WAIT overrides inline flag");
	msg = (ulmk_msg_t){ .label = 6u, .words = { 0, 48 } };
	CHECK(ulmk_ep_call(DEV_EP, &msg) == ULMK_OK && !msg.words[0] &&
	      seen_op == 6 && !seen_addr && !seen_len, "empty SUBMIT ignores stale length");
	for (op = 3; op <= 7; op++) {
		if (op == ULMK_DEV_REQ_INFO) {
			continue;
		}
		msg = (ulmk_msg_t){ .label = op, .words = { GRANT_ADDR, 48 } };
		CHECK(ulmk_ep_call(DEV_EP, &msg) == ULMK_OK && seen_op == op &&
		      seen_addr == GRANT_ADDR && seen_len == 48 && !msg.words[0],
		      "address bit 16 is not inline");
		msg = (ulmk_msg_t){ .label = op | 0x80000000u, .words = { 0xffff } };
		CHECK(ulmk_ep_call(DEV_EP, &msg) == ULMK_OK && seen_op == op &&
		      seen_len == 20, "oversized inline request bounded");
	}
	CHECK(ulmk_dev_info(&dev, args, 6) == ULMK_OK && seen_len == 5 &&
	      args[0] == 42 && args[4] == 99 && args[5] == 6, "info five-word limit");
	before = calls;
	CHECK(ulmk_ioctl(&dev, 0x3f, NULL, 0) == ULMK_EINVAL &&
	      ulmk_ioctl(&dev, 0x80000040u, NULL, 0) == ULMK_EINVAL &&
	      calls == before, "reserved ioctl labels rejected before IPC");
	msg = (ulmk_msg_t){ .label = 0x3f };
	CHECK(ulmk_ep_call(DEV_EP, &msg) == ULMK_OK &&
	      (int32_t)msg.words[0] == ULMK_ENOTSUP, "server rejects unknown opcode");
	CHECK(ulmk_ioctl(&dev, 0x40, args, 6) == ULMK_EINVAL, "ioctl client limit");
	CHECK(ulmk_ioctl(&dev, 0x40, args, 5) == 7 && seen_len == 6 && seen_op == 0x40 &&
	      !request.words[5] && args[1] == 100 && args[5] == 6, "ioctl callback words");
	result = ULMK_ESRCH;
	CHECK(ulmk_ioctl(&dev, 0x41, args, 2) == ULMK_ESRCH &&
	      (int32_t)args[0] == ULMK_ESRCH && args[1] == 1, "ioctl error overrides word 0");
	ipc_error = ULMK_ETIMEOUT;
	CHECK(ulmk_ioctl(&dev, 0x41, args, 2) == ULMK_ETIMEOUT &&
	      (int32_t)args[0] == ULMK_ESRCH, "IPC error skips copy back");
	ipc_error = ULMK_OK;
}

static void test_pure_protocol(void)
{
	ulmk_dev_t dev = {
		.ep = DEV_EP, .server = DEV_TID, .flags = ULMK_DEV_F_PURE,
	};
	uint8_t buf[32];
	uint32_t info;
	int before = calls;
	int granted = grants;

	CHECK(ulmk_read(&dev, buf, sizeof(buf)) == ULMK_ENOTSUP &&
	      ulmk_write(&dev, buf, sizeof(buf)) == ULMK_ENOTSUP &&
	      ulmk_dev_submit(&dev, buf, sizeof(buf)) == ULMK_ENOTSUP &&
	      ulmk_dev_wait(&dev, buf, sizeof(buf)) == ULMK_ENOTSUP &&
	      grants == granted, "custom transfers never grant to a PURE endpoint");
	CHECK(ulmk_dev_info(&dev, &info, 1u) == ULMK_ENOTSUP &&
	      ulmk_ioctl(&dev, ULMK_DEV_REQ_IOCTL, NULL, 0u) == ULMK_ENOTSUP &&
	      calls == before, "no custom requests on a PURE endpoint");
	CHECK(ulmk_close(&dev) == ULMK_OK && dev.ep == ULMK_EP_INVALID &&
	      calls == before, "close PURE handle without a custom CLOSE");
}

static void test_path_ok(void)
{
	char longp[ULMK_DEV_INLINE_BYTES + 4];
	uint32_t i;

	CHECK(ulmk_dev_path_ok("/dev/echo0") == 1, "path ok");
	CHECK(ulmk_dev_path_ok(NULL) == 0, "null path");
	CHECK(ulmk_dev_path_ok("") == 0, "empty path");
	CHECK(ulmk_dev_path_ok("dev/echo") == 0, "no leading slash");
	CHECK(ulmk_dev_path_ok("/") == 0, "slash only");

	longp[0] = '/';
	for (i = 1u; i < ULMK_DEV_INLINE_BYTES; i++) {
		longp[i] = 'a';
	}
	longp[ULMK_DEV_INLINE_BYTES] = '\0';
	CHECK(ulmk_dev_path_ok(longp) == 0, "path too long for wire");
}

static void test_register_lookup(void)
{
	struct ulmk_dev_entry tab[4];
	struct ulmk_dev_entry out;
	int rc;

	memset(tab, 0, sizeof(tab));

	rc = ulmk_dev_table_register(tab, 4, "/dev/echo0", (ulmk_ep_t)10u,
				     (ulmk_tid_t)20u, ULMK_DEV_CLASS_ECHO, 0u);
	CHECK(rc == ULMK_OK, "register echo0");

	rc = ulmk_dev_table_lookup(tab, 4, "/dev/echo0", &out);
	CHECK(rc == ULMK_OK, "lookup echo0");
	CHECK(out.ep == (ulmk_ep_t)10u, "ep matches");
	CHECK(out.server == (ulmk_tid_t)20u, "server matches");
	CHECK(out.class == ULMK_DEV_CLASS_ECHO, "class matches");

	rc = ulmk_dev_table_lookup(tab, 4, "/dev/missing", &out);
	CHECK(rc == ULMK_ESRCH, "lookup missing");
}

static void test_dup_and_full(void)
{
	struct ulmk_dev_entry tab[2];
	int rc;

	memset(tab, 0, sizeof(tab));
	CHECK(ulmk_dev_table_register(tab, 2, "/a", (ulmk_ep_t)1u,
				      (ulmk_tid_t)1u, 1u, 0u) == ULMK_OK,
	      "slot0");
	CHECK(ulmk_dev_table_register(tab, 2, "/a", (ulmk_ep_t)2u,
				      (ulmk_tid_t)2u, 1u, 0u) == ULMK_EINVAL,
	      "dup rejected");
	CHECK(ulmk_dev_table_register(tab, 2, "/b", (ulmk_ep_t)2u,
				      (ulmk_tid_t)2u, 1u, 0u) == ULMK_OK,
	      "slot1");
	rc = ulmk_dev_table_register(tab, 2, "/c", (ulmk_ep_t)3u,
				     (ulmk_tid_t)3u, 1u, 0u);
	CHECK(rc == ULMK_ENOSPC, "table full");
	CHECK(ulmk_dev_table_unregister(tab, 2, "/a") == ULMK_OK &&
	      ulmk_dev_table_register(tab, 2, "/b", 2u, 2u, 1u, 0u) == ULMK_EINVAL,
	      "hole before duplicate does not hide it");
}

static void test_unregister(void)
{
	struct ulmk_dev_entry tab[2];
	struct ulmk_dev_entry out;

	memset(tab, 0, sizeof(tab));
	CHECK(ulmk_dev_table_register(tab, 2, "/dev/x", (ulmk_ep_t)5u,
				      (ulmk_tid_t)6u, 1u, 0u) == ULMK_OK,
	      "reg");
	CHECK(ulmk_dev_table_unregister(tab, 2, "/dev/x") == ULMK_OK, "unreg");
	CHECK(ulmk_dev_table_lookup(tab, 2, "/dev/x", &out) == ULMK_ESRCH,
	      "gone after unreg");
	CHECK(ulmk_dev_table_unregister(tab, 2, "/dev/x") == ULMK_ESRCH,
	      "unreg missing");
	CHECK(ulmk_dev_table_register(tab, 2, "/dev/x", (ulmk_ep_t)7u,
				      (ulmk_tid_t)8u, 1u, 0u) == ULMK_OK,
	      "reuse slot");
}

static void test_bad_args(void)
{
	struct ulmk_dev_entry tab[1];
	struct ulmk_dev_entry out;

	memset(tab, 0, sizeof(tab));
	CHECK(ulmk_dev_table_register(NULL, 1, "/a", (ulmk_ep_t)1u,
				      (ulmk_tid_t)1u, 0u, 0u) == ULMK_EINVAL,
	      "null tab");
	CHECK(ulmk_dev_table_register(tab, 1, "/a", ULMK_EP_INVALID,
				      (ulmk_tid_t)1u, 0u, 0u) == ULMK_EINVAL,
	      "bad ep");
	CHECK(ulmk_dev_table_lookup(tab, 1, NULL, &out) == ULMK_EINVAL,
	      "null path lookup");
}

static void test_display_protocol(void)
{
	struct proto_msg msg;
	struct ulmk_disp_rect rects[1];

	memset(&msg, 0, sizeof(msg));
	msg.label = ULMK_DEV_REQ_OPEN;
	CHECK(proto_disp_handle(&msg) == ULMK_OK, "disp open");
	CHECK(msg.words[0] == (uint32_t)ULMK_OK, "disp open rc");

	memset(&msg, 0, sizeof(msg));
	msg.label = ULMK_DEV_REQ_INFO;
	CHECK(proto_disp_handle(&msg) == ULMK_OK, "disp info");
	CHECK(msg.words[1] == 1024u && msg.words[2] == 600u, "disp geom");
	CHECK(msg.words[3] == 16u && msg.words[5] == 2u, "disp bpp/nfb");

	memset(&msg, 0, sizeof(msg));
	msg.label = ULMK_DISP_IOCTL_GET_FB;
	msg.words[0] = 0u;
	CHECK(proto_disp_handle(&msg) == ULMK_OK, "disp get_fb0");
	CHECK(msg.words[1] == (uint32_t)(uintptr_t)proto_disp_fb0(),
	      "disp fb0 ptr");

	memset(&msg, 0, sizeof(msg));
	msg.label = ULMK_DISP_IOCTL_ON;
	msg.words[0] = 1u;
	CHECK(proto_disp_handle(&msg) == ULMK_OK, "disp on");
	CHECK(proto_disp_on_state() == 1, "disp on state");

	rects[0].x = 0;
	rects[0].y = 0;
	rects[0].w = 10;
	rects[0].h = 10;
	{
		uint8_t payload[ULMK_DEV_INLINE_BYTES];
		struct ulmk_disp_present_hdr *hdr =
			(struct ulmk_disp_present_hdr *)payload;
		size_t need = sizeof(*hdr) + sizeof(rects);

		memset(payload, 0, sizeof(payload));
		hdr->fb_ptr = 0x1000u;
		hdr->n_rects = 1u;
		memcpy(hdr + 1, rects, sizeof(rects));
		memset(&msg, 0, sizeof(msg));
		msg.label = ULMK_DEV_REQ_WRITE | ULMK_DEV_REQ_F_INLINE;
		msg.words[0] = (uint32_t)need;
		memcpy(&msg.words[1], payload, need);
		CHECK(proto_disp_handle(&msg) == ULMK_OK, "disp write present");
		CHECK(proto_disp_last_present() == 0x1000u, "present fb");
		CHECK(proto_disp_last_n_rects() == 1u, "present n_rects");
	}

	/*
	 * Granted write whose buffer address has bit 16 set (the ANON block
	 * the Sv32 e2e run got at 0x80054000): words[0] is an address, not
	 * len | INLINE << 16, and must not be decoded as an inline present.
	 */
	memset(&msg, 0, sizeof(msg));
	msg.label = ULMK_DEV_REQ_WRITE;
	msg.words[0] = 0x80054000u;
	msg.words[1] = 48u;
	CHECK(proto_disp_handle(&msg) == ULMK_EINVAL,
	      "grant write with bit 16 in the address is not inline");

	memset(&msg, 0, sizeof(msg));
	msg.label = ULMK_DEV_REQ_READ;
	CHECK(proto_disp_handle(&msg) == ULMK_ENOTSUP, "disp read enotsup");

	memset(&msg, 0, sizeof(msg));
	msg.label = ULMK_DEV_REQ_CLOSE;
	CHECK(proto_disp_handle(&msg) == ULMK_OK, "disp close");
}

static void test_input_protocol(void)
{
	struct proto_msg msg;
	struct ulmk_input_event ev;

	memset(&msg, 0, sizeof(msg));
	msg.label = ULMK_DEV_REQ_OPEN;
	CHECK(proto_input_handle(&msg) == ULMK_OK, "input open");

	memset(&msg, 0, sizeof(msg));
	msg.label = ULMK_DEV_REQ_READ;
	CHECK(proto_input_handle(&msg) == ULMK_OK, "input read");
	CHECK((msg.words[0] & 0xFFFFu) == sizeof(ev), "input size");
	CHECK(((msg.words[0] >> 16) & ULMK_DEV_F_INLINE) != 0u,
	      "input inline");
	ev.x = (int16_t)(msg.words[1] & 0xFFFFu);
	ev.y = (int16_t)((msg.words[1] >> 16) & 0xFFFFu);
	ev.state = (uint8_t)msg.words[2];
	CHECK(ev.x == 100 && ev.y == 200, "input xy");
	CHECK(ev.state == ULMK_INPUT_STATE_PRESSED, "input pressed");

	memset(&msg, 0, sizeof(msg));
	msg.label = ULMK_DEV_REQ_WRITE;
	CHECK(proto_input_handle(&msg) == ULMK_ENOTSUP, "input write enotsup");

	memset(&msg, 0, sizeof(msg));
	msg.label = ULMK_DEV_REQ_CLOSE;
	CHECK(proto_input_handle(&msg) == ULMK_OK, "input close");
}

int main(void)
{
	printf("--- device_manager unit tests ---\n");
	test_path_ok();
	test_register_lookup();
	test_dup_and_full();
	test_unregister();
	test_bad_args();
	test_display_protocol();
	test_input_protocol();
	test_manager();
	test_inline();
	test_grants();
	test_grant_wrap();
	test_reply_decoder();
	test_dispatch();
	test_pure_protocol();
	printf("ran=%d failed=%d\n", tests_run, tests_failed);
	if (tests_failed) {
		return 1;
	}
	printf("DEVICE_MANAGER UNIT TEST: PASS\n");
	return 0;
}
