# Delegation and isolation

[![Leia esta documentação em Português (Brasil)](../../assets/icons/pt-BR.svg)](../../pt-BR/developer-guide/memory.md)

Change the request from one sample to 128 samples of 16 bits each. The
256-byte payload no longer fits in an IPC message. The server needs to
program the device and write samples. The client needs to read the samples,
but should never acquire access to the device. How can both use the same
bytes without sharing all of their rights?

Separate four questions. A **resource ID** names a board resource. A
**capability** permits a class of operations. An **area** records a range
and permissions for one thread. A **window** is how a port makes access
effective on the running CPU. Knowing a base address answers none of the
permission questions.

![Root delegates selected resources to a server, which maps a region, grants a restricted view to a client and later revokes it.](../../assets/diagrams/memory.en.png)

[Draw.io source](../../assets/diagrams/memory.en.drawio)

## Give the server what it needs

On a board with resource discovery, `ulmk_kern_main`
copies the boot resource mask to root. In
`microkernel.h`, `ulmk_boot_resource(info, id)`
checks membership before returning a descriptor. The board assigns stable
IDs from 0 to 63; a table may contain holes. A descriptor is not a mapping.

For this example, root selects the device and `USER_HEAP` IDs in the
server's `resource_mask`. It selects `ULMK_CAP_MAP_PERIPH` and
`ULMK_CAP_HEAP`, plus `ULMK_CAP_IRQ` if that server binds the line.
It starts the server with driver privilege. A client that only receives
a heap grant can start with `ULMK_CAP_NONE` and an empty mask.

Read `ulmk_kern_thread_spawn` carefully:

* `caps = 0` means `ULMK_CAP_INHERIT`. With an empty resource mask it
  inherits the parent's flags, IDs and areas, except MMIO areas for a
  user-privilege child. A zero-initialized attribute set is not a request
  for minimum authority.
* An explicit selection inherits no areas. Requested flags are intersected
  with the creator's; a resource mask outside the creator's set fails
  creation. `ULMK_CAP_NONE` requires an empty mask.
* Later, `ulmk_cap_grant` requires driver privilege and `ULMK_CAP_GRANT_CAP`.
  It adds only flags the grantor holds. It does not add resource IDs or
  create mappings.

## Translate authority into an area

`ulmk_mem_map_resource(id, perms)` takes an ID, not a bit mask.
`physical_area` checks membership and kind.
MMIO needs driver privilege and `ULMK_CAP_MAP_PERIPH`; shared physical
memory needs `ULMK_CAP_MAP_SHARED`. A mapping by address must fit entirely
within a single delegated resource of the right kind. Data mappings require
read permission, may allow write and cannot request execution. The public
mapping wrapper returns `NULL` on failure.

`USER_HEAP` is different: the kernel will not map the whole bank by ID.
For `ulmk_malloc(256)`, the userspace allocator
rounds to the port's granule and proposes an explicit range. `claim_area`
checks the delegated bank, bounds and alignment; `claim_range` reserves
the granules in a bitmap. Two threads may propose the same address, but
only one claim succeeds. On `ULMK_ENOSPC` the allocator tries another
position. Without the bank, allocation returns `NULL`.

`ulmk_area_insert` keeps each thread's
areas non-overlapping. On ports with a usable fault address,
`ulmk_kern_mem_fault` checks the requested access and loads a window
computed by `ulmk_area_window`. A window must never round outwards into
the next allocation. Ports using `ULMK_ARCH_MPU_EAGER_PHYS` instead pin
one physical area on switch; a second physical area returns `ULMK_ENOSPC`
internally. Area bookkeeping alone cannot guarantee hardware isolation
on a board that exposes the bank through a shared window.

## Lend the samples, not the device

After filling the block, the server calls
`ulmk_mem_grant(buf, 256u, sender, ULMK_PERM_READ)`. Check for `ULMK_OK`
before replying with the address and payload length. The receiver gets
an alias to the same storage, not a copy. Permissions are intersected
with the source's. For physical MMIO or shared memory, the recipient also
needs the corresponding ID and mapping authority.

The current implementation looks up the **exact base** and grants the
**entire area**; `size` does not carve out a smaller view. Keep unrelated
data out of that allocation, including any padding. Agree on a release
message so the server knows when the client has finished reading.

* `ulmk_mem_revoke(buf, sender)` checks ancestry and removes the recipient's
  subtree. The server keeps its area. `ulmk_free(buf)` unmaps the origin
  and removes all derived views. Unmap also operates by base, not length.
* Thread exit is different. `ulmk_area_set_release` drops the departing
  holder's views without revoking descendants. The block survives until
  its last view is gone.
* Before reuse, `mem_settle` waits outside
  the area lock for affected CPUs to invalidate live windows. Only then
  can `release_claim` zero the last backing block and free its bitmap bits.

Compare heap allocation
and remote revocation.
The key distinction is between removing a record and making sure no CPU
can still use the old view.

## Reference

- Kernel: [kernel_main.c](../../../kernel/kernel_main.c) · [thread.c](../../../kernel/thread/thread.c) · [mem.c](../../../kernel/mem/mem.c) · [area.c](../../../kernel/mem/area.c)
- API: [microkernel.h](../../../include/ulmk/microkernel.h)
- Userspace: [heap.c](../../../components/ulmk_heap/heap.c)
- SDK: [mem_heap](../../../tests/sdk_suite/mem_heap/root_thread.c) · [smp_mem_shootdown](../../../tests/sdk_suite/smp_mem_shootdown/root_thread.c)

[Guide](index.md) · Continue with [SMP ownership and measurements](../../smp_spec.md)
