/* SPDX-License-Identifier: MIT */
/*
 * cap_neg — CAP/privilege EPERM matrix (sdk_suite promotion of silicon_cap_neg).
 */
#include "sdk_test_util.h"
#include "board_config.h"

#include <ulmk/resources.h>

#define OWN_ID		ULMK_RESOURCE_ID_CONSOLE
#define OTHER_ID	2u	/* timer or RTC on every CI board */
#define PROBE_ARMED	0x40u
#define PROBE_ALIVE	0x80u

static int g_pass;
static int g_fail;
static ulmk_notif_t g_done;
static volatile int g_user_spawn_eperm;
static volatile int g_user_kill_eperm;
static volatile int g_user_sus_eperm;
static volatile int g_user_irq_eperm;
static volatile int g_user_heap_eperm;
static volatile int g_user_mmap_eperm;
static volatile int g_user_cap_eperm;
static volatile int g_drv_spawn_eperm;
static volatile int g_drv_kill_eperm;
static volatile int g_drv_cap_eperm;
static volatile int g_drv_irq_ok;
static volatile int g_drv_mmap_ok;
static volatile int g_drv_other_denied;
static volatile int g_drv_kind_denied;
static const ulmk_boot_resource_t *g_other;
static ulmk_tid_t g_victim;

static void check(const char *name, int ok)
{
	sdk_puts(ok ? ".ok " : ".FAIL ");
	sdk_puts(name);
	sdk_puts("\n");
	if (ok)
		g_pass++;
	else
		g_fail++;
}

#define CHECK(name, cond) check((name), (cond) ? 1 : 0)

static int is_eperm(int rc)
{
	return rc == ULMK_EPERM;
}

static int tid_is_eperm(ulmk_tid_t tid)
{
	return (int32_t)(uintptr_t)tid == ULMK_EPERM;
}

static void idle_victim(void *arg)
{
	(void)arg;
	for (;;)
		ulmk_thread_yield();
}

static void user_probe(void *arg)
{
	ulmk_thread_attr_t a = {0};
	ulmk_notif_t       n;
	void              *p;
	ulmk_tid_t         tid;

	(void)arg;
	a.name       = "x";
	a.entry      = idle_victim;
	a.arg        = NULL;
	a.priority   = 200u;
	a.stack_size = 512u;
	a.privilege  = ULMK_PRIV_USER;
	tid = ulmk_thread_create(&a);
	g_user_spawn_eperm = tid_is_eperm(tid);
	g_user_kill_eperm = is_eperm(ulmk_thread_kill(g_victim));
	g_user_sus_eperm  = is_eperm(ulmk_thread_suspend(g_victim));
	n = ulmk_notif_create();
	g_user_irq_eperm = is_eperm(ulmk_irq_bind(5u, n, 0u));
	if (n != ULMK_NOTIF_INVALID)
		ulmk_notif_destroy(n);
	g_user_heap_eperm = (ulmk_malloc(64u) == NULL);
	p = ulmk_mem_map_resource(OWN_ID, ULMK_PERM_READ);
	g_user_mmap_eperm = (p == NULL);
	g_user_cap_eperm = is_eperm(ulmk_cap_grant(g_victim, ULMK_CAP_SPAWN));
	ulmk_notif_signal(g_done, 0x1u);
	ulmk_thread_exit();
}

static void driver_probe(void *arg)
{
	ulmk_thread_attr_t a = {0};
	ulmk_notif_t       n;
	void              *p;
	ulmk_tid_t         tid;

	(void)arg;
	a.name       = "y";
	a.entry      = idle_victim;
	a.arg        = NULL;
	a.priority   = 200u;
	a.stack_size = 512u;
	a.privilege  = ULMK_PRIV_USER;
	tid = ulmk_thread_create(&a);
	g_drv_spawn_eperm = tid_is_eperm(tid);
	g_drv_kill_eperm = is_eperm(ulmk_thread_kill(g_victim));
	g_drv_cap_eperm  = is_eperm(ulmk_cap_grant(g_victim, ULMK_CAP_SPAWN));
	n = ulmk_notif_create();
	g_drv_irq_ok = (n != ULMK_NOTIF_INVALID) &&
		       (ulmk_irq_bind(6u, n, 0u) == ULMK_OK);
	if (n != ULMK_NOTIF_INVALID)
		ulmk_notif_destroy(n);
	g_drv_other_denied = !ulmk_mem_map_resource(OTHER_ID, ULMK_PERM_READ) &&
		!ulmk_mem_map((void *)g_other->base, g_other->size, ULMK_PERM_READ,
			      ULMK_MMAP_PERIPH) &&
		!ulmk_mem_map_resource(ULMK_RESOURCE_ID_SHARED_RAM, ULMK_PERM_READ);
	g_drv_kind_denied = !ulmk_mem_map((void *)ULMK_DT_CONSOLE_BASE,
					  ULMK_DT_CONSOLE_SIZE, ULMK_PERM_READ,
					  ULMK_MMAP_SHARED);
	/* doc:start driver-map */
	p = ulmk_mem_map_resource(OWN_ID, ULMK_PERM_READ | ULMK_PERM_WRITE);
	g_drv_mmap_ok = (uintptr_t)p == ULMK_DT_CONSOLE_BASE &&
			ulmk_mem_unmap(p, ULMK_DT_CONSOLE_SIZE) == ULMK_OK;
	/* doc:end driver-map */
	ulmk_notif_signal(g_done, 0x2u);
	ulmk_thread_exit();
}

static void read_other(void *arg)
{
	if (ulmk_notif_signal(g_done, PROBE_ARMED) != ULMK_OK) {
		ulmk_thread_exit();
	}
	(void)*(volatile uint32_t *)arg;
	if (ulmk_notif_signal(g_done, PROBE_ALIVE) != ULMK_OK) {
		sdk_puts("cap_neg: FAIL\n");
	}
	ulmk_thread_exit();
}

static int access_faults(ulmk_thread_attr_t *attr)
{
	ulmk_tid_t tid;
	uint32_t bits;

	tid = ulmk_thread_create(attr);
	/* Load the owner's window immediately before switching to the probe. */
	(void)*(volatile uint32_t *)attr->arg;
	return tid && !tid_is_eperm(tid) &&
	       ulmk_notif_wait_timeout(g_done, PROBE_ARMED, &bits, 100u) == ULMK_OK &&
	       ulmk_notif_wait_timeout(g_done, PROBE_ALIVE, &bits, 50u) == ULMK_ETIMEOUT &&
	       ulmk_thread_priority_get(tid) == ULMK_ESRCH;
}

static void check_mmio(void)
{
	/* doc:start driver-rights */
	ulmk_thread_attr_t a = {
		.name = "dprobe", .entry = driver_probe, .priority = 10u,
		.stack_size = 2048u, .privilege = ULMK_PRIV_DRIVER,
		.caps = ULMK_CAP_MAP_PERIPH | ULMK_CAP_MAP_SHARED | ULMK_CAP_IRQ,
		.resource_mask = UINT64_C(1) << OWN_ID,
	};
	/* doc:end driver-rights */
	uint32_t bits;
	ulmk_tid_t tid;
	void *other;

	CHECK("mmio_extent", !ulmk_mem_map((void *)ULMK_DT_CONSOLE_BASE,
					   ULMK_DT_CONSOLE_SIZE * 2u,
					   ULMK_PERM_READ, ULMK_MMAP_PERIPH));
	CHECK("mmio_nx", !ulmk_mem_map_resource(OWN_ID, ULMK_PERM_READ | ULMK_PERM_EXEC));
	CHECK("bad_id", !ulmk_mem_map_resource(64u, ULMK_PERM_READ));
	other = ulmk_mem_map_resource(OTHER_ID, ULMK_PERM_READ);
	CHECK("mmio_owner", g_other && (uintptr_t)other == g_other->base);
	if (!g_other || (uintptr_t)other != g_other->base) {
		return;
	}
	tid = ulmk_thread_create(&a);
	CHECK("mmio_grant_denied", tid && !tid_is_eperm(tid) &&
	      ulmk_mem_grant(other, g_other->size, tid, ULMK_PERM_READ) == ULMK_EPERM);
	CHECK("dprobe", ulmk_notif_wait_timeout(g_done, 2u, &bits, 100u) == ULMK_OK);
	CHECK("d_spawn", g_drv_spawn_eperm);
	CHECK("d_kill", g_drv_kill_eperm);
	CHECK("d_cap", g_drv_cap_eperm);
	CHECK("d_irq_ok", g_drv_irq_ok);
	CHECK("d_mmap_ok", g_drv_mmap_ok);
	CHECK("mmio_other_denied", g_drv_other_denied);
	CHECK("mmio_kind_denied", g_drv_kind_denied);

	a.entry = read_other;
	a.arg = other;
	CHECK("mmio_direct_fault", access_faults(&a));
	a.privilege = ULMK_PRIV_USER;
	a.caps = ULMK_CAP_INHERIT;
	a.resource_mask = 0u;
	CHECK("mmio_user_inherit_fault", access_faults(&a));
	CHECK("mmio_unmap", ulmk_mem_unmap(other, g_other->size) == ULMK_OK);
}

static void delegate_probe(void *arg)
{
	ulmk_thread_attr_t a = {
		.name = "leaf", .entry = idle_victim, .priority = 200u,
		.stack_size = 1024u, .privilege = ULMK_PRIV_USER,
		.caps = ULMK_CAP_MAP_SHARED, .resource_mask = UINT64_C(1),
	};
	ulmk_tid_t leaf;
	uint32_t result = 0x4u;

	(void)arg;
	leaf = ulmk_thread_create(&a);
	if (leaf != ULMK_TID_INVALID && !tid_is_eperm(leaf) &&
	    ulmk_thread_kill(leaf) == ULMK_OK) {
		result |= 0x8u;
	}
	/* doc:start delegation-limits */
	a.resource_mask |= UINT64_C(2);
	if (ulmk_thread_create(&a) == ULMK_TID_INVALID) {
		result |= 0x10u;
	}
	if (ulmk_cap_grant(g_victim, ULMK_CAP_IRQ) == ULMK_EPERM) {
		result |= 0x20u;
	}
	/* doc:end delegation-limits */
	if (ulmk_notif_signal(g_done, result) != ULMK_OK) {
		sdk_puts("cap_neg: delegate signal failed\n");
	}
	ulmk_thread_exit();
}

/* doc:start delegate */
static void check_delegation(void)
{
	ulmk_thread_attr_t a = {
		.name = "delegate", .entry = delegate_probe, .priority = 10u,
		.stack_size = 2048u, .privilege = ULMK_PRIV_DRIVER,
		.caps = ULMK_CAP_SPAWN | ULMK_CAP_KILL | ULMK_CAP_GRANT_CAP |
			ULMK_CAP_MAP_SHARED,
		.resource_mask = UINT64_C(1),
	};
	ulmk_tid_t tid;
	uint32_t bits;

	tid = ulmk_thread_create(&a);
	CHECK("delegate", tid != ULMK_TID_INVALID && !tid_is_eperm(tid) &&
	      ulmk_notif_wait_timeout(g_done, 0x3cu, &bits, 100u) == ULMK_OK &&
	      bits == 0x3cu);
}
/* doc:end delegate */

void ulmk_root_thread(const ulmk_boot_info_t *info)
{
	uint32_t bits = 0u;
	const int has_pair = info && (info->resource_mask & 3u) == 3u;

	g_other = ulmk_boot_resource(info, OTHER_ID);
	board_services_init(info);
	sdk_puts("cap_neg: begin\n");
	g_pass = 0;
	g_fail = 0;
	g_done = ulmk_notif_create();
	g_victim = sdk_spawn_priv("victim", idle_victim, NULL, 200u, 1024u,
				  ULMK_CAP_NONE,
				  ULMK_PRIV_USER);
	CHECK("victim", g_victim != ULMK_TID_INVALID);

	sdk_spawn_priv("uprobe", user_probe, NULL, 10u, 1024u, ULMK_CAP_NONE,
		       ULMK_PRIV_USER);
	bits = 0u;
	ulmk_notif_wait(g_done, 0x1u, &bits);
	CHECK("u_spawn", g_user_spawn_eperm);
	CHECK("u_kill", g_user_kill_eperm);
	CHECK("u_sus", g_user_sus_eperm);
	CHECK("u_irq", g_user_irq_eperm);
	CHECK("u_heap", g_user_heap_eperm);
	CHECK("u_mmap", g_user_mmap_eperm);
	CHECK("u_cap", g_user_cap_eperm);

	check_mmio();

	CHECK("r_spawn",
	      sdk_spawn_priv("ok", idle_victim, NULL, 200u, 1024u, 0u,
			     ULMK_PRIV_USER) != ULMK_TID_INVALID);
	/* doc:start grant-flag */
	CHECK("r_cap", ulmk_cap_grant(g_victim, ULMK_CAP_SPAWN) == ULMK_OK);
	/* doc:end grant-flag */
	/* Root runs as DRIVER: a KERNEL child would escape its privilege. */
	CHECK("r_priv_esc",
	      sdk_spawn_priv("k", idle_victim, NULL, 200u, 1024u, 0u,
			     ULMK_PRIV_KERNEL) == ULMK_TID_INVALID);
	CHECK("r_grant_mask",
	      ulmk_cap_grant(g_victim, ULMK_CAP_NONE) == ULMK_EPERM);
	CHECK("boot_resources", has_pair);
	if (has_pair) {
		check_delegation();
	}

	sdk_puts("cap_neg: pass=");
	sdk_put_u32((uint32_t)g_pass);
	sdk_puts(" fail=");
	sdk_put_u32((uint32_t)g_fail);
	sdk_puts("\n");
	sdk_puts(g_fail == 0 ? "cap_neg: PASS\n" : "cap_neg: FAIL\n");
	ulmk_thread_exit();
}
