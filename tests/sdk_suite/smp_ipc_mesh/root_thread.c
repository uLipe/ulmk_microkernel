/* SPDX-License-Identifier: MIT */
/* Offset 1 is the ring; offsets 2..N cover the other peers and loopback. */
#include <stdbool.h>
#include <stdint.h>
#include <ulmk/microkernel.h>
#include <board_config.h>
#include <board_console.h>
#include <board_services.h>

#define NCPU		ULMK_ARCH_NUM_CPU
#define BIT(cpu)	(1u << (cpu))
#define ALL_CPUS	(BIT(NCPU) - 1u)
#define PRODUCERS	(BIT(0) | BIT(NCPU - 1u))
#define FAN_IN		(NCPU + 1u)
#define ROUNDS		16u
#define FAILED		BIT(31)
#define REPLY		BIT(30)

_Static_assert(NCPU == EXPECT_CPUS && (NCPU == 2 || NCPU == 4),
	       "board and QEMU hart counts must match");

static ulmk_ep_t g_ep[NCPU];
static ulmk_tid_t g_client[NCPU];
static ulmk_notif_t g_go[NCPU];
static ulmk_notif_t g_done;

static void finish(uint32_t bits)
{
	if (ulmk_notif_signal(g_done, bits) != ULMK_OK) {
		ulmk_thread_exit();
	}
}

static bool collect(uint32_t pending)
{
	uint32_t bits;

	while (pending) {
		if (ulmk_notif_wait_timeout(g_done, pending | FAILED, &bits,
					    5000u) != ULMK_OK ||
		    !bits || (bits & FAILED)) {
			return false;
		}
		pending &= ~bits;
	}
	return true;
}

static bool serve(uint32_t dst, uint32_t step, uint32_t seq)
{
	ulmk_msg_t msg[2];
	ulmk_tid_t sender[2];
	uint32_t count = step == FAN_IN ? 2u : 1u;
	uint32_t expected = step == FAN_IN ? PRODUCERS :
			    BIT((dst + NCPU - step) % NCPU);
	uint32_t src;
	uint32_t i;

	/* In fan-in both producers must be blocked before either can finish. */
	for (i = 0u; i < count; i++) {
		if (ulmk_ep_recv(g_ep[dst], &msg[i], &sender[i]) != ULMK_OK ||
		    ulmk_cpu_id() != dst) {
			return false;
		}
		src = msg[i].words[0];
		if (src >= NCPU || !(expected & BIT(src)) ||
		    sender[i] != g_client[src] || msg[i].label != step ||
		    msg[i].words[1] != seq) {
			return false;
		}
		expected &= ~BIT(src);
	}
	for (i = 0u; i < count; i++) {
		msg[i].label |= REPLY;
		msg[i].words[2] = dst;
		if (ulmk_ep_reply(sender[i], &msg[i]) != ULMK_OK) {
			return false;
		}
	}
	return true;
}

static void server(void *arg)
{
	uint32_t dst = (uintptr_t)arg;
	uint32_t last = dst == 1u ? FAN_IN : NCPU;
	uint32_t src;
	uint32_t step;
	uint32_t i;

	g_ep[dst] = ulmk_ep_create();
	if (g_ep[dst] == ULMK_EP_INVALID) {
		goto fail;
	}
	for (src = 0u; src < NCPU; src++) {
		if (ulmk_ep_grant(g_ep[dst], g_client[src]) != ULMK_OK) {
			goto fail;
		}
	}
	finish(BIT(dst));
	for (step = 1u; step <= last; step++) {
		for (i = 0u; i < ROUNDS; i++) {
			if (!serve(dst, step, i)) {
				goto fail;
			}
		}
	}
	ulmk_thread_exit();
fail:
	finish(FAILED);
	ulmk_thread_exit();
}

static void client(void *arg)
{
	uint32_t src = (uintptr_t)arg;
	uint32_t last = (BIT(src) & PRODUCERS) ? FAN_IN : NCPU;
	uint32_t step;
	uint32_t dst;
	uint32_t bits;
	uint32_t i;

	for (step = 1u; step <= last; step++) {
		if (ulmk_notif_wait(g_go[src], BIT(step), &bits) != ULMK_OK ||
		    bits != BIT(step)) {
			goto fail;
		}
		dst = step == FAN_IN ? 1u : (src + step) % NCPU;
		for (i = 0u; i < ROUNDS; i++) {
			ulmk_msg_t msg = { .label = step, .words = { src, i } };

			if (ulmk_cpu_id() != src ||
			    ulmk_ep_call(g_ep[dst], &msg) != ULMK_OK ||
			    msg.label != (step | REPLY) || msg.words[0] != src ||
			    msg.words[1] != i || msg.words[2] != dst) {
				goto fail;
			}
			/* The first reply releases the next hop, ending at CPU0. */
			if (step == 1u && !i && dst &&
			    ulmk_notif_signal(g_go[dst], BIT(step)) != ULMK_OK) {
				goto fail;
			}
		}
		finish(BIT(src));
	}
	ulmk_thread_exit();
fail:
	finish(FAILED);
	ulmk_thread_exit();
}

static ulmk_tid_t spawn(uint32_t cpu, void (*entry)(void *))
{
	ulmk_thread_attr_t attr = {
		.name = entry == server ? "mesh_srv" : "mesh_cli",
		.entry = entry,
		.arg = (void *)(uintptr_t)cpu,
		.priority = 2u,
		.stack_size = 2048u,
		.privilege = ULMK_PRIV_USER,
		.caps = ULMK_CAP_NONE,
		.cpu = (uint8_t)cpu,
	};

	return ulmk_thread_create(&attr);
}

void ulmk_root_thread(const ulmk_boot_info_t *info)
{
	uint32_t cpu;
	uint32_t active;
	uint32_t step = 0u;

	board_services_init(info);
	board_console_printf("smp_ipc_mesh: begin cpus=%u\n", (uint32_t)NCPU);
	g_done = ulmk_notif_create();
	if (ulmk_cpu_id() != 0u || g_done == ULMK_NOTIF_INVALID) {
		goto fail;
	}
	for (cpu = 0u; cpu < NCPU; cpu++) {
		g_go[cpu] = ulmk_notif_create();
		if (g_go[cpu] == ULMK_NOTIF_INVALID) {
			goto fail;
		}
		g_client[cpu] = spawn(cpu, client);
		if (g_client[cpu] == ULMK_TID_INVALID) {
			goto fail;
		}
	}
	for (cpu = 0u; cpu < NCPU; cpu++) {
		if (spawn(cpu, server) == ULMK_TID_INVALID) {
			goto fail;
		}
	}
	if (!collect(ALL_CPUS)) {
		goto fail;
	}
	for (step = 1u; step <= FAN_IN; step++) {
		active = step == FAN_IN ? PRODUCERS : ALL_CPUS;
		for (cpu = 0u; cpu < (step == 1u ? 1u : NCPU); cpu++) {
			if ((active & BIT(cpu)) &&
			    ulmk_notif_signal(g_go[cpu], BIT(step)) != ULMK_OK) {
				goto fail;
			}
		}
		if (!collect(active)) {
			goto fail;
		}
	}
	board_console_puts("smp_ipc_mesh: PASS\n");
	ulmk_thread_exit();
fail:
	board_console_printf("smp_ipc_mesh: FAIL step=%u\n", step);
	ulmk_thread_exit();
}
