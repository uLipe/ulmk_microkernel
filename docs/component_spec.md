# Components: packaging an application or service

[![Leia esta documentação em Português (Brasil)](assets/icons/pt-BR.svg)](component_spec.pt-BR.md)

<!-- doc:reference -->

A component is a selectable unit of userspace code. Enabling it builds a static
library. It does **not** create a thread, start a service or grant access to
hardware. The root thread decides what runs, in which order and with which
capabilities.

[Reference index](en/reference/index.md) · [Application guide](application_development_guide.md) ·
[Build system](build_system_spec.md) · [Linker](linker_spec.md)

## 1. Choose a starting point

| Need | Example | Who starts it? |
|---|---|---|
| A complete application | [hello_world](../components/hello_world/CMakeLists.txt) | The kernel starts the application's `ROOT_THREAD`. |
| Reusable userspace infrastructure | `../ulmk_userspace_drivers/` | The application uses the [manager and typed clients](device_manager_spec.md). |
| A board-specific service | [TC3xx console](../boards/qemu_tc3xx/board_console.c) | The root calls `board_services_init(info)`. The BSP supplies the service as a board source. |
| A demo tied to a kit | `<board>/components/<name>/` | Select the board and the demo's root component. |

Run one application in isolation:

```bash
python3 tools/dev.py components list --board boards/qemu_riscv_virt
python3 tools/dev.py build --board boards/qemu_riscv_virt \
    --clean --no-components --component hello_world
python3 tools/dev.py build qemu --board boards/qemu_riscv_virt
```

The [hello root](../components/hello_world/src/root_thread.c) starts board
services, then calls `hello_world_init(info)`. The [worker](../components/hello_world/src/hello_world.c)
runs at `ULMK_PRIV_USER`, priority 10, with a 2048-byte stack. It prints via
`board_console_puts()`, signals completion and exits. With `ULMK_CONFIG_SIM_EXIT`,
the root waits for completion and stops the simulator with status 0.

If the sibling `ulmk_apps` repository is present, `ping_pong` supplies its
own root. It calls `ping_pong_init(info)` after board setup and demonstrates
periodic synchronous IPC. Expect repeated `ping_pong: round` output; stop it
manually. Build a separate ELF:

```bash
python3 tools/dev.py build --clean --no-components --component ping_pong
python3 tools/dev.py build qemu
```

`build qemu` can reuse the previous ELF. Run `build` first after changing
sources, board options or component selection.

## 2. Register a package

Put a `CMakeLists.txt` in the package directory. Keep the public C interface
in `include/`, implementations in `src/` and any shared private declarations
in a private header. The built-in demo's [manifest](../components/hello_world/CMakeLists.txt)
is a complete example:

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

For a reusable library, omit `ROOT_THREAD` and the root source. An application
using the device manager can add `REQUIRES ulmk_userspace_drivers` on its own
line before `ROOT_THREAD`. Use literal names and one registration per leaf
so the frontend can read the manifest without evaluating CMake.

| Argument | Contract in [component_api.cmake](../cmake/component_api.cmake) |
|---|---|
| `NAME` | Required. Choose a unique identifier suitable for a C macro, CMake target and linker symbol. |
| `ENABLED` | Required. `ON` or `OFF` initializes `ULMK_COMP_<name>_ENABLED` if unset. In-tree manifests default to `OFF`. |
| `SOURCES` | Supply the library's source files relative to the package directory. |
| `INCLUDE_DIRS` | Relative public include directories on `ulmk_comp_<name>`, not global search paths. |
| `REQUIRES` | Names of other components. Finalization adds private link dependencies, making their public headers available to this target. |
| `ROOT_THREAD` | Flag identifying the provider of `void ulmk_root_thread(const ulmk_boot_info_t *info)`. |
| `LINKER_FRAGMENT` | Accepted and logged only. The generator does not append this file. |

## 3. Understand discovery and selection

[CMake](../CMakeLists.txt) visits immediate children with `CMakeLists.txt` in
`components/`, then `<board>/components/`, then the optional `../ulmk_apps/`.
An aggregator such as `ulmk_apps/silicon/` adds its own subdirectories.
Board sources in `ULMK_BOARD_SOURCES` are independent of this scan.

[dev.py](../tools/dev.py) reads manifests as text. For in-tree and sibling
packages it also looks one level below an aggregator; for board packages
keep the registration directly under `<board>/components/<name>/`.

### Optional sibling libraries

For firmware, CMake visits each trusted sibling's root if both
`CMakeLists.txt` and `cmake/ulmk_component.cmake` exist. The first file
includes the second in component mode. Put one literal registration in the
second file so `dev.py` can discover it without running the standalone build.
The package is mounted read-only in Docker and defaults to `OFF`.

```bash
python3 tools/dev.py components list
python3 tools/dev.py build --board boards/qemu_riscv_virt \
    --no-components --component hello_world --component ulmk_assymetric
```

This builds the AMP host library alongside the demo. It does not start a
remote processor. A client that uses the library should declare `REQUIRES
ulmk_assymetric`; then select only the client. Without the checkout, other
builds still work, but explicitly requesting the missing component fails.

`ULMK_EXTERNAL_COMPONENTS` lists trusted **sibling directory names**, separated
by semicolons. It defaults to `ulmk_assymetric;ulmk_userspace_drivers`.
Quote the list in the shell. Set it in the environment
for `dev.py`, or pass `-DULMK_EXTERNAL_COMPONENTS=...` to CMake. An empty
list skips discovery altogether, e.g. `ULMK_EXTERNAL_COMPONENTS= python3
tools/dev.py build --no-components`. This does not affect `../ulmk_apps/`.

### Selection

| Selection | Effect on a firmware build |
|---|---|
| `python3 tools/dev.py components status` | Compare manifest defaults and saved choices. Add `--board PATH` for board-local names. |
| `python3 tools/dev.py components enable hello_world` | Save the name in `.ulmk/components.conf` for later builds. |
| `python3 tools/dev.py components disable hello_world` | Remove the saved choice. A dependent can still pull it in. |
| `build --component NAME` | Add a name for one build; repeat for more. |
| `build --no-components` | Ignore the saved list. With no explicit names the root stub runs. |

The frontend expands recognized `REQUIRES` transitively and passes explicit
`ON`/`OFF` cache values for discovered names. Direct CMake uses existing
cache values or manifest defaults: enable each dependency yourself.
`ulmk_components_finalize()` ignores disabled consumers, rejects an unknown
or disabled dependency of an enabled consumer, and rejects two enabled roots.
With no root, [the default implementation](../stub/root_thread_stub.c) exits.
A manifest flag cannot supply a missing C definition.

**SDK mode** scans `components/` and explicitly enabled trusted siblings.
[The packaging script](../tools/sdk_build.sh) does not use the firmware's
application selection. Selected
libraries ship as `libulmk_comp_<name>_<tag>.a` with headers under
`include/component/<name>/`. The validation ELF uses the stub, and the SDK
consumer provides the real root. See [SDK integration](build_system_spec.md).

## 4. Start services from the root

The [kernel](../kernel/kernel_main.c) starts one userspace root at driver
privilege with the initial capabilities and available resource IDs. There is
no `main()` or automatic list of initializers. Use the boot information during
bootstrap and copy fields needed later.

1. For a device profile, call `ulmk_device_manager_init(info)` and check
   its result. For a native example such as `hello_world`, use
   `board_services_init(info)` instead.
2. Initialize shared services before their clients. Do not start the same
   services twice or start drivers from another server.
3. Create application threads with only the rights they need. Finish with
   `ulmk_thread_exit()` or remain active if the root has a supervisory role.

![Board services, application clients and the privileged BSP hooks](diagrams/board_bsp_split.png)

[Editable diagram](diagrams/board_bsp_split.drawio). The actual service list
depends on the BSP. [TC3xx board services](../boards/qemu_tc3xx/board_services.c)
start the console and timer. `ulmk_board_init()` is a separate, early hardware
hook that runs before C data initialization. Neither hook relies on a weak
fallback.

### A driver is a server, not a client library

Keep one endpoint, server thread and state record per controller instance.
The initializer checks the instance and repeated calls, creates the endpoint
before the thread, sets `attr.caps` and `attr.resource_mask` as needed and
returns the real TID or `ULMK_TID_INVALID`. Unwind partial setup on failure.
Endpoint creation allows a call to queue; use a readiness notification if
clients must know that hardware initialization succeeded.

The public header exposes operations, not endpoint handles. For example,
the private client can encode a single argument and distinguish transport
failure from the server's status in the reply:

```c
static int send_value(ulmk_ep_t ep, uint32_t value)
{
	ulmk_msg_t msg = { .label = MSG_SET_VALUE };
	int rc;

	msg.words[0] = value;
	rc = ulmk_ep_call(ep, &msg);
	if (rc != ULMK_OK) {
		return rc;
	}
	return (int32_t)msg.words[0];
}
```

`MSG_SET_VALUE` and the reply format are private protocol choices. The
[endpoint API](../include/ulmk/microkernel.h) overwrites the request in place.
The server checks `ulmk_ep_recv(ep, &msg, &sender)`, validates the label and
payload, performs the operation and checks `ulmk_ep_reply(sender, &reply)`.
Reply even to unsupported requests. Only the server touches MMIO; it waits on
IRQ notifications and acknowledges the interrupt after servicing the device.

The [TC3xx console](../boards/qemu_tc3xx/board_console.c) illustrates this
split. Its server maps `ULMK_RESOURCE_ID_CONSOLE` with `ULMK_CAP_MAP_PERIPH`.
`board_console_putc()` sends one character. `puts` and `printf` send inline
chunks: `words[0]` holds the length and the remaining five words carry up to
20 bytes. The server never dereferences a caller's string pointer.

## 5. Check placement in the link map

An enabled target gets private `ULMK_MODULE_NAME` and `ULMK_APP_NAME`
definitions. The [linker API](../cmake/linker_api.cmake) requests a
`.comp_<name>_text` section and automatically registered `KERNEL_RAM` domain.
The component is not a separate executable or a private address space.
Unreferenced archive members need not appear in the final image.

```c
#include <ulmk/linker.h>

static ULMK_PRIVATE ulmk_notif_t completion;
```

`ULMK_PRIVATE` places this object in `.domain_<name>.bss`. The current
[domain template](../linker/snippets/domain_data.ld.in) is `NOLOAD` even for
`.domain_<name>.data`. Assign nonzero domain values during initialization;
do not depend on `ULMK_PRIVATE_INIT` preserving an initializer. For ordinary
initialized userspace data, use normal `.data`. See the
[linker specification](linker_spec.md) for copy and zero ranges.
