# Building applications and services with ulmk

[![Leia esta documentação em Português (Brasil)](assets/icons/pt-BR.svg)](application_development_guide.pt-BR.md)

<!-- doc:reference -->

[Overview](en/overview/index.md) · [Getting started](en/getting-started/index.md) · [User guide](en/user-guide/index.md) · [Reference](en/reference/index.md)

This manual starts where the first demo leaves off. It explains how to
turn an application into cooperating threads, decide who owns memory and
hardware, and integrate the result into a firmware build. For a complete
source example go to [§14](#14-worked-example); for a vendor IDE or external
Makefile go to [§15](#15-sdk-mode--integrating-ulmk-into-an-external-toolchain).

## 1. Concepts

The kernel, board support package (BSP) and application link into **one
ELF**. A component is a build unit. A thread is a unit of execution with a
stack, priority, CPU affinity, permissions and mappings. Compiling a library
creates neither a running service nor a new protection boundary.

Choose the simplest interface that preserves ownership:

| Need | Mechanism | Design decision |
|---|---|---|
| Pure calculation on caller-owned data | Ordinary C function | Runs on the caller's stack; budget for it there. |
| Serialized access to mutable state or a peripheral | Server thread and endpoint | The client sends a request and blocks for the reply. Only the server touches the state. |
| Wake one consumer when work is pending | Notification | Bits coalesce. Store counts or records separately if each event matters. |
| Transfer more than six data words | Shared area plus IPC | Define ownership and lifetime before sending an address. |
| Interchangeable devices across boards | [Device manager](device_manager_spec.md) | Agree on a pathname, class, instance and operations. |

The [public API](api_spec.md) specifies signatures, error values and
privilege checks. A board's console, device names and clock setup are not
part of that API.

## 2. Repository Layout for an Application

For a source build, keep portable applications in the optional sibling
`ulmk_apps`. Keep pin assignments, controller setup and kit demos with
the board. The following layout includes the example developed below:

```text
project/
  ulmk/
    components/hello_world/
    boards/qemu_tc3xx/
  ulmk_apps/
    one_ping/
      CMakeLists.txt
      src/root_thread.c
    sample_service/
      CMakeLists.txt
      include/sample_service.h
      src/client.c
      src/server.c
      src/_protocol.h
  ulmk_boards/
    my_board/
  build/
```

[CMake](../CMakeLists.txt) scans immediate children containing `CMakeLists.txt`
under `components/`, the selected board's `components/` and `../ulmk_apps/`.
An aggregator such as `ulmk_apps/silicon/` adds its own children. Do not
assume arbitrary recursion. The SDK path deliberately excludes sibling and
board application components.

## 3. Creating a Component

For `ulmk_apps/one_ping/CMakeLists.txt` use:

```cmake
ulmk_component_register(
	NAME one_ping
	ENABLED OFF
	SOURCES src/root_thread.c
	ROOT_THREAD
)

if(TARGET ulmk_comp_one_ping)
	target_include_directories(ulmk_comp_one_ping PRIVATE "${ULMK_CHIP_DIR}")
endif()
```

The example uses the selected board's public service headers. The private
include path makes them visible even when the board does not export its
top-level directory to components. The guard matters: a disabled component
has no target. See the real [hello manifest](../components/hello_world/CMakeLists.txt)
and [registration function](../cmake/component_api.cmake).

For a reusable service, omit `ROOT_THREAD`, list the two source files and
export `INCLUDE_DIRS include`. Add `REQUIRES sample_service` before
`ROOT_THREAD` in the consumer. `dev.py` resolves recognized dependencies
transitively; direct CMake users enable all required targets explicitly.
See [component packaging](component_spec.md) for the complete manifest.

### Service pattern (server + client)

Keep the endpoint and request labels in the private protocol. If separate
translation units share an endpoint, give it one definition and a matching
private declaration, or pass it to the client explicitly. A `static` object
in one file cannot satisfy `extern` in another.

- The public header describes initialization, units, ownership, blocking
  and error conventions. Initialization returns the real server TID when
  that is the service contract.
- The client validates arguments, initializes `ulmk_msg_t`, calls the
  endpoint and checks transport status before decoding the reply.
- The server validates label and bounds even if the client checked them.
  Reply to unknown operations too; otherwise the caller remains blocked.
- Create one hardware server per instance. Initialize each from root,
  give it only the necessary capabilities and keep MMIO out of the client.

## 4. Creating the Root Thread

Supply exactly one strong definition of
`void ulmk_root_thread(const ulmk_boot_info_t *info)`. There is no application
`main`, manual kernel initialization or separate scheduler start. The root
is already running in userspace as `ULMK_PRIV_DRIVER` with all operation
flags and the board's available IDs.

1. Copy any boot values that must survive startup. Do not retain `info`
   or pass the address of a root stack variable as long-lived worker state.
2. Call `board_services_init(info)` on boards that provide it, before using
   their console or timed waits.
3. Create endpoints and notifications, prepare persistent arguments and
   assign permissions **before** spawning the users of those objects.
4. Initialize providers before clients. A child can run immediately,
   particularly on another CPU. A successful creation says nothing about
   whether hardware initialization has completed: use an explicit readiness
   reply where necessary.
5. Check both `ULMK_TID_INVALID` and `(int32_t)tid == ULMK_EPERM`.
   Do not start dependent clients after failure. Release unused objects
   in reverse order and report the failing stage.
6. Call `ulmk_thread_exit()` when done or keep serving requests. Never
   return from root. Exiting a thread does not turn off a simulator.

The [built-in root](../components/hello_world/src/root_thread.c) and
[worker](../components/hello_world/src/hello_world.c) illustrate why the
simulator needs a completion notification: the worker prints before the
root asks the simulator to exit.

## 5. Memory: Capabilities, Areas and the Heap

### Choose rights before creation

Zero-initialization avoids stray bits, but zero in **both** `caps` and
`resource_mask` selects inheritance. Set `.caps = ULMK_CAP_NONE` for a
plain IPC client. Explicit flags or a nonzero ID mask prevent copying
existing dynamic areas. `ulmk_cap_grant` can add operation flags later,
not resource IDs. See the [inheritance table](api_spec.md#5-capabilities).

For a worker that allocates but never accesses peripherals, use this
initializer with `<ulmk/resources.h>` and a declared `worker_entry`:

```c
ulmk_thread_attr_t attr = {
	.name = "worker",
	.entry = worker_entry,
	.priority = 10u,
	.stack_size = 2048u,
	.privilege = ULMK_PRIV_USER,
	.caps = ULMK_CAP_HEAP,
	.resource_mask = UINT64_C(1) << ULMK_RESOURCE_ID_USER_HEAP,
};
```

This requires a board exporting `USER_HEAP`. Check availability at boot
with `ulmk_boot_resource(info, ULMK_RESOURCE_ID_USER_HEAP)` before relying
on it. If the board cannot supply that bank, use a fixed storage design
or select another board. An ID describes a resource; it does not map it.

### Choose storage by lifetime

| Storage | Appropriate use | Constraint |
|---|---|---|
| Thread stack | Local computation and synchronous message envelopes | Budget for the deepest call path. A pointer in a message does not share the stack. |
| Static user storage | Per-instance state and long-lived handles | Verify placement in the link map. `ULMK_PRIVATE` and `ULMK_PRIVATE_INIT` in `<ulmk/linker.h>` select component sections, not per-thread copies. |
| `ulmk_malloc` | Buffers with dynamic lifetimes | Requires the bank ID **and** `ULMK_CAP_HEAP`. Check `NULL` and the result of `ulmk_free`. |
| Physical mapping | A delegated controller or memory bank | The owner maps the resource by ID with the matching operation flag; MMIO also needs `DRIVER`. |

The [userspace allocator](../components/ulmk_heap/heap.c) is included in the
firmware and SDK; do not enable it as a standalone component. It chooses
aligned ranges in the dedicated bank. Each allocation creates an area.
Prefer a few reusable buffers over repeated small allocations on a critical
path. A board can run threads and IPC even without an application heap.

### Share a buffer, not just an address

Suppose a producer owns a 4096-byte block and a consumer needs 80 bytes.
Passing `80` as the grant size **does not isolate those bytes**. The grant
covers the area identified by its base. Allocate a separate area if the
consumer must not see the rest.

1. Allocate, initialize and grant the original base to the consumer TID.
   Request `ULMK_PERM_READ` unless the peer must write. Receiving a heap
   grant does not require allocation rights.
2. After a successful grant, send the base and valid length or a buffer ID.
   The consumer checks the bounds and replies when it has stopped using
   the data. If work continues asynchronously, define a separate completion.
3. On a timeout, resolve ownership before reusing the memory. Timeout is
   not proof that the server or a DMA engine has stopped.
4. Revoke with `ulmk_mem_revoke(base, tid)` before reusing the block privately,
   or free the original block to remove all its derived grants. Check each
   return. Do not rely on producer termination to revoke a surviving grant.

Compare [heap allocation](../tests/sdk_suite/mem_heap/root_thread.c),
[grant](../tests/sdk_suite/mem_grant/root_thread.c) and
[revocation](../tests/sdk_suite/mem_revoke/root_thread.c). Four-DPR TriCore
QEMU shares a static heap window; it cannot validate physical isolation.

## 6. Providing Board Services

From the application, depend on the BSP's public client functions. In the
[TC3xx QEMU example](../boards/qemu_tc3xx/board_services.c), root starts the
console before the timer. The [console](../boards/qemu_tc3xx/board_console.c)
maps the console resource on its own thread. Its client copies text into
20-byte chunks, so a string on the caller's stack is safe to print; do
not assume a long string is one atomic message.

For a new service, keep the hardware state in the server. Bind an interrupt
to a notification, enable it, wait in the worker, clear the device condition
and acknowledge the line. Use `ulmk_ep_recv_or_notif` if that same worker
must receive commands. A notification result is `1` with matching bits;
only the IPC result (`0` and a valid sender) takes a reply. See the
[combined wait case](../tests/sdk_suite/recv_or_notif_race/root_thread.c).

## 7. Creating a Custom Board (chip input)

Select an existing BSP by its directory, not by an individual source file.
If the hardware is new, use the [porting guide](en/porting/index.md) and
[linker reference](linker_spec.md). Before integrating the app, agree on:

- Which service headers and device paths are supplied and who starts them.
- Which resources are published, including any heap and shared RAM, and
  how much stack and static storage the image can afford.
- Which toolchain, boot image format, console and flash procedure to use.

For a concrete input set compare [board.cmake](../boards/qemu_tc3xx/board.cmake),
[memory.ld](../boards/qemu_tc3xx/memory.ld) and the [device tree](../boards/qemu_tc3xx/dts/board.dts).
Do not copy register addresses or startup hooks into an application.

## 8. Configuration Model (per layer)

| Decision | Source of truth |
|---|---|
| Enabled packages, dependencies, root provider | Component manifests and the selected build configuration |
| Thread priorities, affinity, stack sizes, grants | Application initialization code |
| Root stack, tick frequency, IRQ binding limit, optional features | [CMake settings](../cmake/config.cmake) and board overrides, validated by [gen_config.py](../tools/gen_config.py) |
| Available hardware, resource IDs and memory limits | Selected BSP and its generated resource header |

The generic defaults are 4096 bytes for the root stack, 1000 Hz for the
tick and 16 IRQ slots. Check the selected build before budgeting. `sleep_ms`
is a minimum delay, not a periodic deadline. Yield rotates equal-priority
peers; it cannot replace blocking. In SMP, set `.cpu` explicitly for each
worker. See [affinity](../tests/sdk_suite/smp_affinity/root_thread.c).
Do not include generated kernel policy headers in an external SDK app.

## 9. Build

From the `ulmk` checkout on the host, with the files from §§3 and 14:

```bash
python3 tools/dev.py components list --board boards/qemu_tc3xx
python3 tools/dev.py build --board boards/qemu_tc3xx --clean \
    --no-components --component one_ping
```

`--no-components` ignores saved choices for this invocation. Without it,
`--component` adds to the saved selection. Two enabled roots fail at
configuration; no root selects a stub, which can produce a valid but silent
image. Verify the `ROOT_THREAD` line. For direct CMake, configuration
overrides and toolchain selection see the [build reference](build_system_spec.md).

## 10. Output Artefacts

`dev.py` writes normal builds to `../build/ulipe-<arch>-<board>/` on the
host, mounted under `/build` in the container. For the example:

```text
../build/ulipe-tricore-qemu_tc3xx/
  ulmk
  ulmk.map
  libulmk_kernel.a
  generated/ulmk.ld
  generated/ulmk/config.h
  generated/ulmk/platform.h
  generated/ulmk/resources.h
```

Load `ulmk`, the final ELF. Use `ulmk.map` and the generated linker script
to check where code and buffers landed. Components build as separate
`libulmk_comp_<name>.a` archives. `resources.h` depends on the board input.
Never repair a layout by editing generated files.

## 11. Running on QEMU

```bash
python3 tools/dev.py build qemu --board boards/qemu_tc3xx
```

This can reuse the previous ELF. Run §9 again after edits. For §14 expect
`one_ping: PASS`, then an idle system; stop QEMU with Ctrl+C. For the
built-in `hello_world` expect the greeting and automatic exit instead.
To compare another board, change `--board` in **both** commands.

## 12. Running on Real Hardware

Build against the actual kit, never the QEMU memory layout. For example,
with the external TC275 Lite BSP installed:

```bash
python3 tools/dev.py build --board ../ulmk_boards/tc275_lite \
    --clean --no-components --component hello_world
```

Give `../build/ulipe-tricore-tc275_lite/ulmk` to that BSP's flash procedure.
Use its specified probe, reset sequence and UART settings. Start the
observation window after programming and core start. If a programmer
requires Intel HEX, convert the **hardware** ELF with the matching toolchain
(`tricore-elf-objcopy -O ihex ulmk ulmk.hex` in the build directory).
Check for the greeting, not simulator exit. If it is missing, verify the
selected root, board, console initialization and serial port first.

## 13. Device Manager (pathname I/O)

Add `REQUIRES ulmk_userspace_drivers` to the application manifest and select
the logical devices in its [image profile](device_manager_spec.md).
Call `ulmk_device_manager_init(info)` once in root and check its result
before starting clients. Include `<ulmk_device.h>` and the matching class
header, for example `<ulmk/can.h>`.

Each consumer opens its own `ulmk_dev_t` with `ulmk_device_open(path, &dev)`
and checks the result. For PURE, lookup uses the static registry without
IPC. Only the typed operations contact the real server endpoint. Check
`ulmk_device_close(&dev)` when finished. The [SDK example](../tests/sdk_suite/device_manager/root_thread.c)
exercises the separate, optional generic protocol for custom servers.

## 14. Worked Example

This single-use service follows the [SDK ping/pong exchange](../tests/sdk_suite/ipc/root_thread.c).
Root is the client. The server needs no device access, heap or inherited
areas. The endpoint itself fits in `arg`; no root stack pointer escapes.
Save as `ulmk_apps/one_ping/src/root_thread.c` beside the manifest in §3.

```c
#include <ulmk/microkernel.h>
#include <board_console.h>
#include <board_services.h>

#define LABEL_PING 0xA1u
#define LABEL_PONG 0xA2u

static void ping_server(void *arg)
{
	ulmk_ep_t ep = (ulmk_ep_t)(uintptr_t)arg;
	ulmk_msg_t req;
	ulmk_msg_t reply = { .label = 0u };
	ulmk_tid_t sender;

	if (ulmk_ep_recv(ep, &req, &sender) != ULMK_OK) {
		ulmk_thread_exit();
	}
	if (req.label == LABEL_PING && req.words[0] == 0xDEADu) {
		reply.label = LABEL_PONG;
		reply.words[0] = 0xBEEFu;
	}
	if (ulmk_ep_reply(sender, &reply) != ULMK_OK) {
		board_console_puts("one_ping: reply failed\n");
	}
	ulmk_thread_exit();
}

static int ping_once(ulmk_ep_t ep)
{
	ulmk_msg_t msg = { .label = LABEL_PING, .words = { 0xDEADu } };
	int rc;

	rc = ulmk_ep_call(ep, &msg);
	if (rc != ULMK_OK) {
		return rc;
	}
	if (msg.label != LABEL_PONG || msg.words[0] != 0xBEEFu) {
		return ULMK_EINVAL;
	}
	return ULMK_OK;
}

void ulmk_root_thread(const ulmk_boot_info_t *info)
{
	ulmk_thread_attr_t attr = {
		.name = "ping",
		.entry = ping_server,
		.priority = 10u,
		.stack_size = 2048u,
		.privilege = ULMK_PRIV_USER,
		.caps = ULMK_CAP_NONE,
	};
	ulmk_ep_t ep;
	ulmk_tid_t tid;
	int rc;

	board_services_init(info);
	ep = ulmk_ep_create();
	if (ep == ULMK_EP_INVALID) {
		board_console_puts("one_ping: no endpoint\n");
		ulmk_thread_exit();
	}
	attr.arg = (void *)(uintptr_t)ep;
	tid = ulmk_thread_create(&attr);
	if (tid == ULMK_TID_INVALID || (int32_t)tid == ULMK_EPERM) {
		board_console_puts("one_ping: spawn failed\n");
		rc = ULMK_EINVAL;
	} else {
		rc = ping_once(ep);
	}
	if (ulmk_ep_destroy(ep) != ULMK_OK) {
		board_console_puts("one_ping: destroy failed\n");
	} else {
		board_console_puts(rc == ULMK_OK ? "one_ping: PASS\n" :
				   "one_ping: FAIL\n");
	}
	ulmk_thread_exit();
}
```

`ping_once` blocks until the reply. The server never receives again, so
the client can destroy the endpoint after the exchange. A production
service that must tolerate a missing server needs a bounded call and a
shutdown protocol. For repeated requests keep the endpoint alive and
consider `ulmk_ep_reply_recv`. For periodic work, block between requests.

<a id="14-sdk-mode--integrating-ulmk-into-an-external-toolchain"></a>

## 15. SDK Mode — Integrating ulmk into an External Toolchain

### 15.1 Choose the build owner

Use the source build when ulmk selects the components and links the ELF.
Use an SDK when an existing build or IDE supplies application objects and
performs the final link. The result is still one firmware image. The SDK
is specific to the board, compiler ABI and configuration.

### 15.2 Produce the SDK

```bash
python3 tools/dev.py build --kernel --clean --board boards/qemu_tc3xx
```

`--board` is required. `--kernel` cannot run QEMU. The distribution is
`../build/ulipe-tricore-sdk/dist/ulmk/` on the host, not the validation
ELF that uses the stub root. This directory is per **architecture**:
save a copy before packaging another board for the same architecture.

| Inside the distribution | Purpose |
|---|---|
| `include/ulmk/`, `include/ulmk_syscall_abi.h` | Public API, target ABI and generated resources where available |
| `include/board/` | Public BSP and driver headers |
| `include/component/<name>/` | Headers of packaged components |
| `lib/libulmk_kernel_<tag>.a` | Kernel and architecture library |
| `lib/libulmk_board_<tag>.a` | Startup, vectors, board services, userspace entry and heap allocator |
| `lib/libulmk_comp_<name>_<tag>.a` | Component selected for this SDK |
| `linker/linker_<tag>.ld` | Processed script matching the shipped archive names |

The base tag is `<arch>_<board>_gcc`. [Packaging](../tools/sdk_build.sh)
can append `_smp`, `_irqattach`, `_mmu` in that order for enabled variants.
Use the names actually shipped; do not rename archives or mix configurations.

### 15.3 Supply the application

Compile one strong root definition, for example the §14 source as
`root_thread.c`. Keep `board_services_init(info)` and the public client
headers. Remove the IDE's default `main`, reset handler, vector table,
startup files and linker script. Do not link the SDK validation stub.

### 15.4 Compile and link

With the TriCore cross compiler available, point `SDK` at the distribution
and run in the directory containing `root_thread.c`:

```bash
TAG=tricore_qemu_tc3xx_gcc
tricore-elf-gcc -mcpu=tc39xx -ffreestanding -O2 -g \
    -I"$SDK/include" -I"$SDK/include/board" \
    -T "$SDK/linker/linker_${TAG}.ld" -nostartfiles \
    -Wl,--gc-sections -Wl,--no-warn-rwx-segments \
    root_thread.c -L"$SDK/lib" -Wl,--start-group \
    -lulmk_board_${TAG} -lulmk_kernel_${TAG} -Wl,--end-group \
    -lc -lgcc -o firmware.elf
```

Keep both libraries in a group for circular references. Add any component
archive inside the group and its public directory to the include paths.
`-nostartfiles` keeps the compiler runtime startup out; the SDK supplies
the entry point. Match target flags at compilation and link, including
the floating-point ABI on ARM and ISA/ABI options on RISC-V.

### 15.5 Reference consumer

Compare [sdk_case.mk](../tests/sdk_suite/sdk_case.mk) for the complete
per-target flags and [ABI smoke case](../tests/sdk_suite/abi_smoke/root_thread.c)
for a consumer. The suite's `_common` helpers are test infrastructure,
not SDK headers. When updating the SDK rebuild every consumer: a matching
filename alone does not establish ABI compatibility.

Next: [check the API](api_spec.md), [package a service](component_spec.md)
or follow the [developer guide](en/developer-guide/index.md) for validation.
