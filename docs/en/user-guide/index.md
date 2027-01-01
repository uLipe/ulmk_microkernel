# From a greeting to a service

[![Leia esta documentação em Português (Brasil)](../../assets/icons/pt-BR.svg)](../../pt-BR/user-guide/index.md)

You have already run a program that finishes. A device server, by contrast,
must be ready for the next request. Before you write one, decide who starts
it, what it can touch and what happens to a client while it waits.

## 1. Choose the entry point

Can the greeting still reach the console with no delegated capabilities?
Start with the registration in `components/hello_world/CMakeLists.txt`:

<!-- example: components/hello_world/CMakeLists.txt -->
```cmake
ulmk_component_register(
    NAME         hello_world
    ENABLED      OFF
    SOURCES
        src/root_thread.c
        src/hello_world.c
    INCLUDE_DIRS include
    ROOT_THREAD
)
```

`SOURCES` includes both the application and its startup code. `ROOT_THREAD`
marks the component that supplies `ulmk_root_thread()`. A second service can
live in the same image without defining another root. Give it an initialization
function and call that function from the existing root after its dependencies.
Do not add a `main()`.

Copy `components/hello_world` to a new directory `components/my_console`.
In the copy change only `NAME` to `my_console` in the manifest. Keep
`src/hello_world.c` and the header names. In `hello_entry`, change the
last part of the greeting to `my_console!`. See [component registration](../../component_spec.md)
for discovery and how to split a reusable service from its startup code.

## 2. Choose what to delegate

The original initializer leaves two fields at zero:

<!-- example: components/hello_world/src/hello_world.c#spawn-hello -->
```c
ulmk_tid_t hello_world_init(const ulmk_boot_info_t *info)
{
	ulmk_thread_attr_t attr = {0};
	ulmk_tid_t         tid;
	static ULMK_PRIVATE int done;

	(void)info;

	if (done)
		return ULMK_TID_INVALID;
	done = 1;

	g_done = ulmk_notif_create();

	attr.name       = "hello";
	attr.entry      = hello_entry;
	attr.arg        = NULL;
	attr.priority   = 10u;
	attr.stack_size = 2048u;
	attr.privilege  = ULMK_PRIV_USER;

	tid = ulmk_thread_create(&attr);
	return tid;
}
```

Before giving out the ID or waiting for
the thread, check both failure results of `ulmk_thread_create()`:
`tid == ULMK_TID_INVALID` and `(int32_t)tid == ULMK_EPERM`. The latter means
the caller lacked permission to create the thread.

| Intention | What to put in the attributes |
|---|---|
| An ordinary client with no delegated capabilities | `ULMK_PRIV_USER`, `.caps = ULMK_CAP_NONE`, `.resource_mask = 0` |
| A driver for one register bank | `ULMK_PRIV_DRIVER`, the required operation flags including `ULMK_CAP_MAP_PERIPH`, and the resource bit for that bank |
| Inherit from the creator | Both masks zero. Existing areas follow the inheritance rules; user threads do not inherit MMIO mappings. |

Zero means **inheritance**, not an empty set. In the copy, insert
`attr.caps = ULMK_CAP_NONE;` after `attr.privilege` and leave `resource_mask`
at zero. With the [development environment](../getting-started/index.md)
ready, run these commands from `ulmk/` on the host. Enable just one root:

```bash
python3 tools/dev.py build --board boards/qemu_riscv_virt --clean \
    --no-components --component my_console
python3 tools/dev.py build qemu --board boards/qemu_riscv_virt
```

Expect `ulmk: hello from userspace — my_console!` and exit status 0.
The client can send a message without mapping the console. This proves
the call works, not that every unauthorized access fails.

### Give a driver access to one device

The `cap_neg` SDK program checks the opposite direction. Root prepares
these attributes, then calls `tid = ulmk_thread_create(&a);`. Here
`OWN_ID` is `ULMK_RESOURCE_ID_CONSOLE`. The probe also exercises IRQ and
shared-memory operations; omit those flags for a mapping-only driver.

<!-- example: tests/sdk_suite/cap_neg/root_thread.c#driver-rights -->
```c
	ulmk_thread_attr_t a = {
		.name = "dprobe", .entry = driver_probe, .priority = 10u,
		.stack_size = 2048u, .privilege = ULMK_PRIV_DRIVER,
		.caps = ULMK_CAP_MAP_PERIPH | ULMK_CAP_MAP_SHARED | ULMK_CAP_IRQ,
		.resource_mask = UINT64_C(1) << OWN_ID,
	};
```

Use a **bit** in the resource mask but an **ID** in the mapping call.
The child checks the address and immediately releases the mapping:

<!-- example: tests/sdk_suite/cap_neg/root_thread.c#driver-map -->
```c
	p = ulmk_mem_map_resource(OWN_ID, ULMK_PERM_READ | ULMK_PERM_WRITE);
	g_drv_mmap_ok = (uintptr_t)p == ULMK_DT_CONSOLE_BASE &&
			ulmk_mem_unmap(p, ULMK_DT_CONSOLE_SIZE) == ULMK_OK;
```

Do not dereference `NULL`. The same call for resource 2 returns `NULL`:
the descriptor exists but its bit is missing. Grant initial rights before
creation, since a child on another CPU can run before the creator returns.

To add an operation later, a driver with `ULMK_CAP_GRANT_CAP` can pass
on a flag it holds. Here `g_victim` is a live user thread and `CHECK`
records whether the expression succeeded:

<!-- example: tests/sdk_suite/cap_neg/root_thread.c#grant-flag -->
```c
	CHECK("r_cap", ulmk_cap_grant(g_victim, ULMK_CAP_SPAWN) == ULMK_OK);
```

This does not change privilege, assign IDs or create mappings. A user
thread still cannot spawn: that also requires driver privilege. Passing
`ULMK_CAP_NONE` returns `ULMK_EPERM`; it does **not** revoke a flag.

## 3. Choose how to move the data

For a short request, use an endpoint: the caller sends a message and waits for
a reply. For “the transfer finished”, use a notification. For a buffer, grant
access before notifying the other thread. A pointer by itself only names a
location. Decide who may write to it and wait for the last user before
revoking access or freeing it.

In `mem_grant`, root creates notification `g_done` and maps 256 anonymous
bytes for reading and writing. `sdk_spawn` wraps thread creation. The peer
waits for bit 0, reads `0xC0FFEE`, writes `0xBEEF` and signals bit 1:

<!-- example: tests/sdk_suite/mem_grant/root_thread.c#lend-page -->
```c
	page[0] = MAGIC_OWNER;
	g_shared = page;

	/* No inherited areas: the grant is the peer's only way in. */
	peer = sdk_spawn("peer", peer_entry, NULL, 10u, 1024u, ULMK_CAP_NONE);
	CHECK("peer", peer != ULMK_TID_INVALID);
	rc = ulmk_mem_grant((void *)page, 256u, peer,
			    ULMK_PERM_READ | ULMK_PERM_WRITE);
	CHECK("grant", rc == ULMK_OK);

	ulmk_notif_signal(g_done, 0x1u);
	bits = 0u;
	ulmk_notif_wait(g_done, 0x2u, &bits);
	CHECK("peer_read", g_peer_read_ok);
	CHECK("peer_wrote", g_peer_wrote);
	CHECK("owner_sees", page[0] == MAGIC_PEER);
```

`g_shared = page` publishes the address; `ulmk_mem_grant` gives access.
`owner_sees` checks the data, not just the syscall. Unlike `CHECK`, a
service must stop on failure: never signal permission to start after a
failed grant, or reuse the block without confirmation.

In a separate exchange, `mem_revoke` keeps the peer alive. The peer grants
read access to `g_gc`. After both readers confirm, root revokes the peer:

<!-- example: tests/sdk_suite/mem_revoke/root_thread.c#revoke-subtree -->
```c
	rc = ulmk_mem_revoke((void *)page, peer);
	CHECK("revoke", rc == ULMK_OK);
	rc = ulmk_mem_revoke((void *)page, peer);
	CHECK("revoke_gone", rc != ULMK_OK);
	CHECK("revoke_cascade",
	      ulmk_mem_revoke((void *)page, g_gc) != ULMK_OK);
```

Both later revocations fail because the first removed the whole subtree.
Root can still read the original and release it with
`ulmk_mem_unmap(page, 256u)`. A grant covers the whole area at that base,
so keep unrelated data in another allocation.

## 4. Make the failure visible

Test the successful request, an invalid destination and the end of the
server's lifetime. If the service never started, report that at startup;
otherwise a client that waits forever may look like a scheduler failure.
Keep the device registers on the server side even while debugging.

Run the three independent programs from the host:

```bash
for case_name in cap_neg mem_grant mem_revoke; do
    python3 tools/dev.py tests e2e --board boards/qemu_riscv_virt \
        --test "sdk_suite/$case_name" || break
done
```

Look for `cap_neg: PASS`, `mem_grant: PASS` and `mem_revoke: PASS`.
Check `d_mmap_ok` against `mmio_other_denied`, then `owner_sees` and
`revoke_cascade` against `owner_still`. These are simulated results.

[Build an application](../../application_development_guide.md) ·
[Find a service by name](../../device_manager_spec.md) ·
[Follow a call inside the kernel](../developer-guide/index.md)

## Reference

- Userspace: [hello_world/CMakeLists.txt](../../../components/hello_world/CMakeLists.txt)
- API: [microkernel.h](../../../include/ulmk/microkernel.h)
- SDK: [cap_neg](../../../tests/sdk_suite/cap_neg/root_thread.c) · [mem_grant](../../../tests/sdk_suite/mem_grant/root_thread.c) · [mem_revoke](../../../tests/sdk_suite/mem_revoke/root_thread.c)

---

[ulmk](../../../README.md) · [Reference](../reference/index.md) · [Glossary](../glossary/index.md)
