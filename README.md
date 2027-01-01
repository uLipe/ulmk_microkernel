# ulmk

[![Leia esta documentação em Português (Brasil)](docs/assets/icons/pt-BR.svg)](README.pt-BR.md)

ulmk is a microkernel for microcontrollers. It lets an application use a device
without giving the application permission to touch the device registers.

![ulmk boot and four rounds of ping_pong on a TC275 Lite](docs/assets/animations/tc275-ping-pong.gif)

`ping` sends a number, `pong` echoes it back, and `ping` asks the console
driver to print the round number. Both threads and the driver exchange
messages through the kernel. Only the driver needs access to the console registers.

Recorded over UART on a TC275 Lite with edited pauses.
[Transcript](docs/assets/animations/tc275-ping-pong.txt) · [Run ping-pong without a board](docs/en/learn/03-ipc.md)

## Print one line without touching the device

In the built-in `hello_world` program, the root thread starts the board
services, creates a notification (`g_done`) and launches `hello_entry`.
The new thread asks the console server to print, then signals root:

<!-- example: components/hello_world/src/hello_world.c#greeting -->
```c
#define HELLO_DONE_BIT	(1u << 0)

static ULMK_PRIVATE ulmk_notif_t g_done;

static void hello_entry(void *arg)
{
	(void)arg;

	board_console_puts("ulmk: hello from userspace — hello world!\n");
	(void)ulmk_notif_signal(g_done, HELLO_DONE_BIT);
	ulmk_thread_exit();
}

void hello_world_wait(void)
{
	uint32_t bits;

	if (g_done != ULMK_NOTIF_INVALID)
		(void)ulmk_notif_wait(g_done, HELLO_DONE_BIT, &bits);
}
```

On QEMU RISC-V, look for `ulmk: hello from userspace — hello world!`
and exit status 0. Check **both**: if notification creation fails,
`hello_world_wait()` skips the wait and the simulator may exit too early.
In a service, report startup failure before launching the worker and
check the signal result so a waiting client cannot be left stranded.

## What makes ulmk different?

- **Memory isolation.** Hardware memory protection lets you restrict each
  driver's access to just the peripherals it controls.
- **Real-time predictability.** The preemptive scheduler selects the next
  ready thread in constant time, O(1). When a high-priority client waits for
  a reply, the server can inherit its priority to finish the request.
- **Policy in userspace.** The application's first thread, the *root thread*,
  chooses which services to start and which permissions to delegate. The
  kernel checks those permissions when an operation requires them.

## Development environment

With Git, Python and Docker on Linux, you can build and run the first example
without a physical board. `tools/dev.py` prepares a container with the
compilers, simulator and debugging tools.

**[Set up your environment and run your first program](docs/en/getting-started/index.md)** ·
[See how the pieces fit](docs/en/overview/index.md) ·
[Take the 11 practical lessons](docs/en/learn/index.md)

## Choose a starting point

| I want to… | Start here |
|---|---|
| Choose a board, configure a build or generate the SDK | [Build system](docs/build_system_spec.md) |
| Write an application and decide who may use a device | [User guide](docs/en/user-guide/index.md) |
| Follow a call from C into the kernel and back | [Developer guide](docs/en/developer-guide/index.md) |
| Bring up new hardware | [Porting guide](docs/en/porting/index.md) |
| Look up an operation, build option or measurement | [Reference](docs/en/reference/index.md) |
| Check an unfamiliar term | [Bilingual glossary](docs/en/glossary/index.md) |

## Companion projects

The first program is included here. Add a sibling checkout only when you need it:
`ulmk_apps` for applications and services, `ulmk_boards` for physical boards
and hardware backends, `ulmk_userspace_drivers` for the [device manager and
typed clients](docs/device_manager_spec.md), or `ulmk_assymetric` to talk
to independently booted firmware.

License: MIT. See the SPDX identifiers in the sources.
