# ulmk public C API

[![Leia esta documentação em Português (Brasil)](assets/icons/pt-BR.svg)](api_spec.pt-BR.md)

<!-- doc:reference -->

[Reference](en/reference/index.md) · [Application manual](application_development_guide.md) · [Device manager](device_manager_spec.md)

Include [`<ulmk/microkernel.h>`](../include/ulmk/microkernel.h). This reference
describes the current tree ([CMake project version 1.0.0](../CMakeLists.txt)),
not a promise of binary compatibility. Rebuild the SDK and consumers together:
`resource_mask` changed the thread attributes and anonymous mapping now uses
an explicit range at the syscall boundary.

**Find a contract:** [types](#2-types-and-constants) · [errors](#3-error-codes) ·
[privilege](#4-privilege-levels) · [capabilities](#5-capabilities) ·
[threads](#6-thread-api) · [IPC](#7-ipc-endpoint-api) ·
[notifications](#8-notification-api) · [memory](#9-memory-api) ·
[IRQs](#10-irq-api) · [time](#11-timekeeping--kernel-sleep-and-board-timer) ·
[syscall numbers](#12-syscall-number-table) · [delegation](#13-capability-grant-api) ·
[boot](#14-boot-entry-point).

## 1. Model

Call the C functions from a userspace thread. Most are inline syscall
wrappers; some compose other calls or run locally. For example,
`ulmk_boot_resource` just checks a descriptor, while `ulmk_malloc` runs
an allocator before requesting a mapping. Neither a descriptor nor a
pointer in a message transfers access rights.

Unless stated otherwise, a status-returning call succeeds with `ULMK_OK`.
Check the status **before** reading outputs. Keep buffers alive, accessible
and unmodified by other threads for the entire call, including blocked time.
Console services and named devices are separate userspace interfaces.

## 2. Types and Constants

`ulmk_tid_t`, `ulmk_ep_t` and `ulmk_notif_t` are opaque `uintptr_t` handles.
Their zero values are `ULMK_TID_INVALID`, `ULMK_EP_INVALID` and
`ULMK_NOTIF_INVALID`. Do not dereference, fabricate or reuse handles after
termination or destruction. A high address is not in itself an error.

### IPC message

```c
#define ULMK_MSG_WORDS 6
typedef struct {
	uint32_t label;
	uint32_t words[ULMK_MSG_WORDS];
} ulmk_msg_t;
```

The envelope is 28 bytes: one protocol-defined label and 24 bytes of data.
Initialize unused words. A request and its reply use the same layout.
For larger data, agree on a shared area, offset, length and lifetime (§9).

### Thread attributes

```c
typedef struct {
	const char *name;
	void (*entry)(void *arg);
	void *arg;
	uint8_t priority;
	size_t stack_size;
	ulmk_privilege_t privilege;
	uint32_t caps;
	uint8_t cpu;
	uint64_t resource_mask;
} ulmk_thread_attr_t;
```

Use a designated initializer so omitted fields are zero. Set `entry` and
a nonzero stack size in bytes. `arg` passes a value, not a deep copy.
Priority 0 is highest and 255 lowest. `cpu` fixes affinity; a uniprocessor
build uses CPU0, an SMP build rejects a nonexistent CPU. **Zero in both
permission fields means inheritance**, not an empty permission set.

### Boot information

`ulmk_boot_info_t` contains, in order:

| Field | Meaning |
|---|---|
| `mem[ULMK_BOOT_MAX_MEM_REGIONS]` | Up to four `{ uintptr_t base; size_t size; }` memory descriptions |
| `uint32_t mem_count` | Number of valid `mem` entries |
| `uintptr_t csa_pool_base`, `size_t csa_pool_size` | Reserved for binary compatibility. Both are zero on all current ports. |
| `const ulmk_boot_resource_t *resources` | Sparse catalogue indexed by stable board IDs, not by enumeration order |
| `uint64_t resource_mask` | Available IDs, bit *n* for ID *n*, possibly empty |

```c
const ulmk_boot_resource_t *ulmk_boot_resource(const ulmk_boot_info_t *info,
					       uint32_t id);
```

Returns `NULL` for missing information, a missing catalogue, an absent ID
or `id >= ULMK_RESOURCE_LIMIT` (64). Otherwise read `uintptr_t base`,
`size_t size` and `uint32_t kind`: `ULMK_RESOURCE_RAM` (1), `TCM` (2),
`SDRAM` (3) or `MMIO` (4), all with the `ULMK_RESOURCE_` prefix. Use the
generated `<ulmk/resources.h>` when supplied. The boot record has no
`tick_hz` field. See §14 for lifetime.

### Memory domain descriptor

`ulmk_domain_desc_t` has `const char *name`, `uintptr_t start`, `uintptr_t end`
and `uint32_t perms`. The static permission bits `ULMK_PERM_READ`,
`ULMK_PERM_WRITE`, `ULMK_PERM_EXEC` and `ULMK_PERM_USER` occupy bits 0–3.
[`<ulmk/linker.h>`](../include/ulmk/linker.h) defines placement macros
and `ULMK_DEFINE_DOMAIN`. Domain placement is not a dynamic grant.

## 3. Error Codes

| Constant | Value | Meaning |
|---|---:|---|
| `ULMK_OK` | 0 | Success |
| `ULMK_EINVAL` | -1 | Invalid argument, state or interrupted wait on a destroyed object |
| `ULMK_ENOMEM` | -2 | Allocation failed |
| `ULMK_EPERM` | -3 | Insufficient privilege, capability or access |
| `ULMK_ENOSPC` | -4 | No free slot or range |
| `ULMK_EDEADLK` | -5 | Deadlock indication; do not assume IPC cycles are detected |
| `ULMK_ESRCH` | -6 | Target not found |
| `ULMK_ETIMEOUT` | -7 | Wait expired |
| `ULMK_ECANCELED` | -8 | Operation cancelled |
| `ULMK_ENOTSUP` | -9 | Feature or operation not supported |

Use `rc != ULMK_OK` for status-only calls. Some immediate argument errors
in the current endpoint and notification implementations return `+1`
instead of `-1`. For the combined wait check outputs as well (§7). Handles,
addresses, priority queries and bit masks have their own result conventions.

## 4. Privilege Levels

`ulmk_privilege_t` distinguishes `ULMK_PRIV_USER` (0, ordinary applications),
`ULMK_PRIV_DRIVER` (1, root and privileged services in userspace) and
`ULMK_PRIV_KERNEL` (2, reserved). Only the first two can be requested at
creation. Driver privilege does not map hardware or imply every capability.

## 5. Capabilities

An operation flag answers **what may this thread do?** A resource ID answers
**to which block?** A mapping determines which bytes it can actually access.
Root starts with `ULMK_CAP_ALL` and the available resource IDs. Creation
derives authority from the immediate creator, not from editable boot data.

| `attr.caps` | `attr.resource_mask` | Child flags | Child IDs | Inherited areas |
|---|---|---|---|---|
| `ULMK_CAP_INHERIT` (0) | 0 | Creator's | Creator's | Creator's, except MMIO for `USER` |
| `ULMK_CAP_INHERIT` | Nonzero subset | Creator's | Requested | None |
| Explicit operation bits | Subset or 0 | Requested AND creator's | Requested | None |
| `ULMK_CAP_NONE` (bit 31) | 0 | None | None | None |

An unknown bit, an ID the creator lacks or combining `ULMK_CAP_NONE` with
other flags or IDs rejects creation. Use `UINT64_C(1) << id` for an ID
below 64. Use `ULMK_CAP_NONE` for a client that only needs IPC.

| Flag | Bit | Operation |
|---|---:|---|
| `ULMK_CAP_SPAWN` | 0 | Create threads |
| `ULMK_CAP_KILL` | 1 | Kill a thread |
| `ULMK_CAP_IRQ` | 2 | Bind, attach or detach interrupt sources |
| `ULMK_CAP_MAP_PERIPH` | 3 | Map delegated MMIO as a driver |
| `ULMK_CAP_GRANT_CAP` | 4 | Grant operation flags (§13) |
| `ULMK_CAP_MAP_SHARED` | 5 | Map delegated physical memory |
| `ULMK_CAP_HEAP` | 6 | Claim ranges of the delegated `USER_HEAP` bank |

`ULMK_CAP_ALL` is `0x7F`, not an ID mask. See the [capability cases](../tests/sdk_suite/cap_neg/root_thread.c).

## 6. Thread API

```c
ulmk_tid_t ulmk_thread_self(void);
uint32_t ulmk_cpu_id(void);
int ulmk_thread_yield(void);
__attribute__((noreturn)) void ulmk_thread_exit(void);
int ulmk_wcet_bind(volatile struct ulmk_syscall_wcet_slot *slot);
```

All threads may query their TID and CPU, yield or exit. Yield offers the
CPU to a ready peer of equal priority (FIFO); it does not make a lower
priority thread run. Block when waiting for something. Exit never returns.

With `ULMK_CONFIG_SYSCALL_WCET=1`, bind a writable, persistent
[sample slot](../include/ulmk/syscall_wcet.h) for this thread to avoid
other threads overwriting the per-CPU sample. Pass `NULL` to unbind before
releasing it. `magic`, `seq` and `nr` identify the sample; `delta` measures
`end - begin - blocked` in cycles, not round-trip latency. Disabled builds
return `ULMK_EINVAL`.

```c
ulmk_tid_t ulmk_thread_create(const ulmk_thread_attr_t *attr);
int ulmk_thread_kill(ulmk_tid_t tid);
int ulmk_thread_suspend(ulmk_tid_t tid);
int ulmk_thread_resume(ulmk_tid_t tid);
int ulmk_thread_priority_set(ulmk_tid_t tid, uint8_t prio);
int ulmk_thread_priority_get(ulmk_tid_t tid);
```

These six calls require `DRIVER`. An unknown target generally yields
`ULMK_ESRCH`.

- **Create** also requires `ULMK_CAP_SPAWN`. The child is runnable on
  success. Check both `tid == ULMK_TID_INVALID` (bad attributes or allocation
  failure) and `(int32_t)tid == ULMK_EPERM` (permission denied).
- **Kill** also requires `ULMK_CAP_KILL`. It removes pending waits; killing
  a server after receipt can wake its caller with `ULMK_ESRCH`.
- **Suspend/resume** keep the thread alive. Suspending a blocked thread
  defers its execution after wake; resuming does not complete the pending
  operation. Resuming a thread that is not suspended can return `ULMK_EINVAL`.
- **Priority** changes affect scheduling. Get returns the current priority
  (0–255) or a negative error. See [thread lifecycle](../tests/sdk_suite/thread_lifecycle/root_thread.c).

## 7. IPC Endpoint API

An endpoint pairs waiting callers and receivers in FIFO order. On delivery
the server inherits the higher priority (the **smaller** number) until
reply. Model one outstanding request per server and avoid call cycles.

### `ulmk_ep_create`

```c
ulmk_ep_t ulmk_ep_create(void);
int ulmk_ep_grant(ulmk_ep_t ep, ulmk_tid_t target);
int ulmk_ep_destroy(ulmk_ep_t ep);
```

Create before spawning the server; allocation failure returns `ULMK_EP_INVALID`.
`ulmk_ep_grant` currently validates endpoint and target; it does not establish
an enforced caller allowlist. Destroy wakes queued senders and receivers
with `ULMK_EINVAL`. Finish already accepted requests separately.

### `ulmk_ep_call`

```c
int ulmk_ep_call(ulmk_ep_t ep, ulmk_msg_t *msg);
int ulmk_ep_call_timeout(ulmk_ep_t ep, ulmk_msg_t *msg, uint32_t timeout_ms);
```

Both block for a reply that replaces `*msg`. `ULMK_OK` means transport
succeeded; interpret service status according to your protocol. Use a
positive timeout for the bounded variant and plain `call` for no deadline.
`ULMK_ETIMEOUT` ends the wait, **not** necessarily the operation. A server
may already have acted. See [timed IPC](../tests/sdk_suite/ipc_timeout/root_thread.c).

### `ulmk_ep_recv`

```c
int ulmk_ep_recv(ulmk_ep_t ep, ulmk_msg_t *msg, ulmk_tid_t *sender);
int ulmk_ep_reply(ulmk_tid_t sender, const ulmk_msg_t *reply);
int ulmk_ep_reply_recv(ulmk_ep_t ep, ulmk_tid_t sender,
		       const ulmk_msg_t *reply, ulmk_msg_t *next,
		       ulmk_tid_t *next_sender);
```

Receive blocks until a call arrives. Reply once to the returned `sender`,
including on protocol errors. `reply_recv` combines reply and the next
receive in one syscall; `ULMK_TID_INVALID` skips the reply. Use separate
calls if you need to check reply success independently.

### `ulmk_ep_recv_or_notif`

```c
int ulmk_ep_recv_or_notif(ulmk_ep_t ep, ulmk_notif_t notif, uint32_t mask,
			  ulmk_msg_t *msg, ulmk_tid_t *sender,
			  uint32_t *notif_bits);
```

Wait for either event. Already pending matching bits take precedence over
a queued call. Outputs can be `NULL`; keep `sender` and `notif_bits` to
distinguish these [two successful outcomes](../tests/sdk_suite/recv_or_notif_race/root_thread.c):

| Return | Outputs | Action |
|---|---|---|
| `0` | Valid sender, zero bits | Handle `msg` and reply |
| `1` | Invalid sender, nonzero bits | Handle the bits; do not reply |

Treat any other combination as a failure.

## 8. Notification API

```c
ulmk_notif_t ulmk_notif_create(void);
int ulmk_notif_signal(ulmk_notif_t notif, uint32_t bits);
uint32_t ulmk_notif_poll(ulmk_notif_t notif, uint32_t mask);
int ulmk_notif_wait(ulmk_notif_t notif, uint32_t mask, uint32_t *bits);
int ulmk_notif_wait_timeout(ulmk_notif_t notif, uint32_t mask,
			    uint32_t *bits, uint32_t timeout_ms);
int ulmk_notif_destroy(ulmk_notif_t notif);
```

A notification holds 32 pending flags and supports **one waiting thread**
at a time, including a combined wait. It is neither a broadcast nor a
counter: signaling the same bit twice before consumption leaves one set bit.

- Create returns `ULMK_NOTIF_INVALID` on allocation failure. Signal ORs in
  bits and wakes the waiter if any match.
- Poll returns and clears matching bits immediately, or returns zero.
  Wait blocks if needed and writes the consumed bits to `*bits`; supply a
  nonzero mask and valid output. Unmatched bits remain pending.
- A [timed wait](../tests/sdk_suite/notif_timeout/root_thread.c) can return
  `ULMK_ETIMEOUT`. Destroy wakes a pending waiter with `ULMK_EINVAL`.
  Never destroy a notification still in use by a hardware binding.

## 9. Memory API

### Areas and lazy MPU programming

A dynamic area describes `[base, base + size)` for one thread. Request
`ULMK_PERM_READ` alone or with `ULMK_PERM_WRITE`. Write-only and executable
areas are rejected. A mapping authorizes access; hardware windows may be
loaded only on first use. Access outside the permitted ranges can fault.
Static user data can be shared; do not assume every global is thread-private.

**Target limitation:** four-DPR TriCore QEMU pins one physical area per
thread and shares a static RAM window for stacks and heap. It exercises
claims and grants but cannot demonstrate physical heap isolation. Validate
that property on a target with private mappings.

### `ulmk_malloc` / `ulmk_free`

```c
void *ulmk_malloc(size_t size);
void *ulmk_heap_map(size_t size, uint32_t perms);
int ulmk_free(void *ptr);
```

`ulmk_malloc` requests an anonymous read/write area. The [SDK allocator](../components/ulmk_heap/heap.c)
rounds to the protection granule and tries aligned positions in `USER_HEAP`
using next fit. The cursor is a hint, not a reservation. A claim requires
both `ULMK_CAP_HEAP` and the bank's ID. Zero size, an absent bank, missing
rights, exhaustion or failure to find a contiguous range return `NULL`.
Fragmentation can increase search time; allocate outside critical paths.

Pass the original base to `ulmk_free`, which unmaps the block and revokes
derived grants. Thread death instead drops that thread's references; a
surviving grant can keep the block live. After the last reference and remote
invalidations, the range is cleared before reuse. See [heap cases](../tests/sdk_suite/mem_heap/root_thread.c).

### `ulmk_mem_map_resource` / `ulmk_mem_map`

```c
void *ulmk_mem_map_resource(uint32_t id, uint32_t perms);
void *ulmk_mem_map(void *hint, size_t size, uint32_t perms, uint32_t flags);
```

Prefer the ID helper for an entire resource. Both return the base or `NULL`.
Select exactly one flag. Physical mappings require a catalogue, a delegated
ID and the operation appropriate to its kind. An address-based request
must have aligned base and length and fit in **one** resource.

| Flag | Inputs and restrictions |
|---|---|
| `ULMK_MMAP_RESOURCE` | ID as `hint`, size 0; the helper selects this form. Kind determines the checks below. |
| `ULMK_MMAP_PERIPH` | Physical MMIO address and length; `DRIVER` and `ULMK_CAP_MAP_PERIPH` |
| `ULMK_MMAP_SHARED` | Physical memory address and length, e.g. SDRAM; `ULMK_CAP_MAP_SHARED` |
| `ULMK_MMAP_ANON` | C wrapper ignores `hint` and calls `ulmk_heap_map`. Only this mode can claim `USER_HEAP`. |

### `ulmk_mem_unmap`

```c
int ulmk_mem_unmap(void *addr, size_t size);
int ulmk_mem_grant(void *addr, size_t size, ulmk_tid_t target, uint32_t perms);
int ulmk_mem_revoke(void *addr, ulmk_tid_t target);
```

Use the exact base and pass the area size. **Neither unmap nor grant
selects a subrange**: both operate on the entire area found by base.
Grant creates an alias with requested permissions intersected with the
source's. A heap recipient needs no heap allocation rights. For a physical
grant the target already needs the ID, operation and any required privilege.

Revoke removes the target's derived area and all grants below it. It does
not withdraw an independent resource ID. Unmap removes the caller's area
and its descendants. Expect `ULMK_ESRCH` for a missing target, `ULMK_EPERM`
for an unauthorized grant or unrelated mapping, `ULMK_EINVAL` for a bad
argument or missing target area on revoke. See [cascading revocation](../tests/sdk_suite/mem_revoke/root_thread.c).

### D-cache maintenance

```c
int ulmk_dcache_clean(const void *addr, size_t size);
int ulmk_dcache_invalidate(const void *addr, size_t size);
int ulmk_dcache_clean_invalidate(const void *addr, size_t size);
```

`DRIVER` only; unsupported targets return `ULMK_ENOTSUP`. Clean writes
dirty lines back, invalidate drops cached copies, and the third combines
both. `clean(addr, 0)` requests a whole-cache clean. Follow the target's
DMA ownership rules; a grant alone does not make data coherent.

## 10. IRQ API

### `ulmk_irq_bind`

```c
int ulmk_irq_bind(uint8_t srpn, ulmk_notif_t notif, uint32_t bit);
int ulmk_irq_bind_hw(uint8_t srpn, ulmk_notif_t notif, uint32_t bit,
		     uintptr_t src_reg);
int ulmk_irq_enable(uint8_t srpn);
int ulmk_irq_disable(uint8_t srpn);
int ulmk_irq_ack(uint8_t srpn);
```

Use `DRIVER` with `ULMK_CAP_IRQ`. Binding requires both; the current
enable/disable/ack checks require `DRIVER` and a binding. Use the board's
source number (1–255) and a **bit index** (0–31), not a mask. `_hw` also
requires a nonzero fixed source-register address. Duplicate/invalid bindings
return `ULMK_EINVAL`; `ULMK_CONFIG_MAX_IRQ_BINDINGS` limits slots (`ULMK_ENOSPC`).

Bind, enable, then wait on `1u << bit` in the worker. Delivery masks the
source. Service the device and clear its condition **before** `ulmk_irq_ack`
reopens delivery. Disable stops delivery without freeing the binding.

### `ulmk_irq_attach` / `ulmk_irq_attach_hw`

```c
typedef bool (*ulmk_irq_attach_fn_t)(void *data);
ulmk_notif_t ulmk_irq_attach(uint8_t srpn, ulmk_irq_attach_fn_t fn, void *data);
ulmk_notif_t ulmk_irq_attach_hw(uint8_t srpn, ulmk_irq_attach_fn_t fn,
			       void *data, uintptr_t src_reg);
int ulmk_irq_detach(uint8_t srpn);
```

Trusted drivers only. All three require `DRIVER`, `ULMK_CAP_IRQ` and
`ULMK_CONFIG_IRQ_ATTACH=1` (otherwise `ULMK_ENOTSUP` for authorized callers).
Attach conflicts with any existing binding. Check **both** failure forms:
`n == ULMK_NOTIF_INVALID` or `((int32_t)n < 0 && (int32_t)n >= -16)`.

Enable the source and wait on bit 0 of the returned notification. `fn(data)`
runs in privileged interrupt context: keep data live; no syscalls, blocking,
loops, logging, vendor routines or cache maintenance. Return `true` for
acknowledgement and notification, `false` if the callback handled rearming
and no wake is needed. Detach disables an attachment and destroys its
notification; it is not an unbind for ordinary bindings. See [attach example](../tests/sdk_suite/irq_attach/root_thread.c).

## 11. Timekeeping — Kernel Sleep and Board Timer

```c
int ulmk_sleep_ms(uint32_t ms);
int ulmk_sleep_cancel(ulmk_tid_t tid);
void ulmk_tick_start(void);
```

`ulmk_sleep_ms(0)` waits for the next tick. Positive sleep rounds up to
ticks and adds one because the first may be partial. At 1 kHz, 1 ms expires
on the second tick; the maximum is 258047 ms. A larger request returns
`ULMK_EINVAL`. Becoming ready does not guarantee immediate execution.

`DRIVER` can cancel sleep (`ULMK_ESRCH` if missing, `ULMK_EINVAL` if not
sleeping). The sleeper sees `ULMK_ECANCELED`. Tick startup is a `DRIVER`
bring-up operation; normally board services handle it. Timed IPC and
notification waits use the same tick source without sleep's extra tick.
Use positive timeouts; zero is not a portable polling convention.

**Board example:** the [QEMU TC3xx timer](../boards/qemu_tc3xx/board_timer.c)
rounds `board_timer_sleep_us` to milliseconds. Neither that wrapper nor
the board console is a microkernel syscall.

## 12. Syscall Number Table

[`syscall_nr.h`](../include/ulmk/syscall_nr.h) defines the sparse ABI.
Read each row left to right, one symbol per consecutive number. Use the
wrappers, not hard-coded numbers. `ULMK_SYS_MAX` (128) is exclusive.

| Number | Symbol suffix after `ULMK_SYS_` |
|---|---|
| 1–3 | `MMAP`, `MUNMAP`, `MEM_GRANT` |
| 4–6 | `DCACHE_CLEAN`, `DCACHE_INVALIDATE`, `DCACHE_CLEAN_INV` |
| 7–8 | Retired |
| 9 | `MEM_REVOKE` |
| 10–15 | `YIELD`, `EXIT`, `SLEEP`, `SLEEP_CANCEL`, `EP_CALL_TIMEOUT`, `TICK_START` |
| 20–22 | `THREAD_SELF`, `CPU_ID`, `WCET_BIND` |
| 30–33 | `EP_CREATE`, `EP_CALL`, `EP_RECV`, `EP_REPLY` |
| 34–37 | `EP_REPLY_RECV`, `EP_GRANT`, `EP_RECV_OR_NOTIF`, `EP_DESTROY` |
| 40–45 | `NOTIF_CREATE`, `NOTIF_SIGNAL`, `NOTIF_WAIT`, `NOTIF_POLL`, `NOTIF_DESTROY`, `NOTIF_WAIT_TIMEOUT` |
| 60–63 | `IRQ_BIND`, `IRQ_ENABLE`, `IRQ_DISABLE`, `IRQ_ACK` |
| 64–67 | `IRQ_BIND_HW`, `IRQ_ATTACH`, `IRQ_ATTACH_HW`, `IRQ_DETACH` |
| 70–75 | `THREAD_SPAWN`, `THREAD_KILL`, `THREAD_SUSPEND`, `THREAD_RESUME`, `THREAD_SET_PRIO`, `THREAD_GET_PRIO` |
| 80–82 | `PROC_CREATE`, `PROC_DESTROY`, `PROC_ADD_REGION` (reserved) |
| 83 | `PROC_GRANT_CAP` |
| 84 | `PROC_GRANT_IRQ` (reserved) |

The raw anonymous `MMAP` request takes an aligned base and size chosen by
the SDK, unlike the public C `hint`. Register conventions belong to the
[porting documentation](en/porting/index.md).

## 13. Capability Grant API

```c
int ulmk_cap_grant(ulmk_tid_t target, uint32_t caps);
```

The caller needs `DRIVER`, `ULMK_CAP_GRANT_CAP` and every requested flag.
An unknown or unavailable bit returns `ULMK_EPERM` without a partial grant;
a missing target returns `ULMK_ESRCH`. Success adds flags only. It does not
raise privilege, add resource IDs or establish mappings. Set rights needed
at first use **before creation**, not in a racing follow-up call.

## 14. Boot Entry Point

```c
void ulmk_root_thread(const ulmk_boot_info_t *info);
```

Provide exactly one strong definition. Root is the first application
thread, running as `DRIVER` with all operation flags. Treat `info` as
borrowed for bootstrap only; copy needed values into persistent storage
before starting children. Start services in dependency order. Never return:
call `ulmk_thread_exit()` when done or continue serving requests.

Next: follow the [root example](../components/hello_world/src/root_thread.c),
[build an application](application_development_guide.md) or consult the
[developer guide](en/developer-guide/index.md) for implementation details.
