# Learn ulmk: from the first message to execution time

[![Leia esta documentação em Português (Brasil)](../../assets/icons/pt-BR.svg)](../../pt-BR/learn/index.md)

When a sentence appears on the console, who wrote to the device? Who had to
wait? Who had permission to do it? We'll follow these questions from an
application with a single task to two systems that cooperate without sharing
a scheduler.

You should be able to read C functions, pointers and bit masks. You don't
need to know the kernel internals. Start with the supplied programs and recordings.
Predict the result, run it unchanged and compare your output with the example.
Keep separate notes on what the console showed and what you inferred.

## Set up your lab

Follow [Getting started](../getting-started/index.md) to set up Python 3 and
Docker. Unless otherwise noted, run commands in a host terminal at the root
of `ulmk`. `python3 tools/dev.py` manages the development image, compilers
and QEMU. Building the image for the first time can take a while.

| Checkouts to place side by side | Lessons that use them |
|---|---|
| `ulmk/` | Kernel, built-in examples and SDK suite |
| `ulmk_apps/` | 03 and the optional `silicon_*` builds in 05, 09 and 11 |
| `ulmk_userspace_drivers/` | 06; TC275 Lite variants in 03 and 07; `silicon_*` in 05, 09 and 11 |
| `ulmk_boards/` | 06 and the optional TC275 Lite builds in 03, 05, 07, 09 and 11 |
| `ulmk_assymetric/` | 10: two firmware images in QEMU |

Use compatible revisions. Paths such as `../ulmk_apps/` start at `ulmk/`.
In 05, 09 and 11 the `silicon_*` applications require the driver component
and a board with the `base` profile. If you set `ULMK_EXTERNAL_COMPONENTS`, keep
`ulmk_userspace_drivers` in that list or unset the variable to use the default.
The SDK experiments in 05, 07 and 09 only need `ulmk/`.

No kit? Run 01–05 and 07–10 in QEMU, trace the LEDs on paper in 06 and
use the recorded measurements in 11. For any TC275 build install the
TC27D headers as described in [lesson 06](06-led.md). Building doesn't flash the kit.

## Course map

| Lesson | Question to take into the lab |
|---|---|
| [01 · First program](01-hello.md) | Who starts and ends the run? |
| [02 · Threads](02-threads.md) | When does priority matter? |
| [03 · IPC](03-ipc.md) | Who can proceed before the reply? |
| [04 · Isolation](04-isolation.md) | How can we tell that access was denied? |
| [05 · Capabilities](05-capabilities.md) | What is a driver allowed to do? |
| [06 · LEDs](06-led.md) | How does a request reach a pin? |
| [07 · Interrupts](07-irq.md) | How can we wait for an event without occupying the CPU? |
| [08 · Shared memory](08-shared-memory.md) | Who can change the same block, and when? |
| [09 · SMP](09-smp.md) | How do we control a thread running on another CPU? |
| [10 · AMP](10-amp.md) | How can we call a service in another image? |
| [11 · Execution time](11-timing.md) | What interval does the counter actually measure? |

## Reading the console

- `build qemu` can reuse the last executable for the board. Build the specified
  component first. Each demo provides its own root thread.
- `tests e2e` builds `tests/sdk_suite/<case>/<case>.elf` from the supplied
  client. `tests silicon` targets QEMU but can't supply missing board services.
  Expect exit status 0 for a passing case. Run variants in sequence: another
  build for the same case can overwrite the executable.
- The C excerpts are already in the programs. Don't paste them into a new
  project. For an optional edit, save the original line, change only the
  named file, rerun the command and put the line back before moving on.
- Check the case name and individual steps before reading the summary.
  `PASS` covers the checks that ran; `SKIP` supplies no evidence. A periodic
  demo can be working correctly without ever printing `PASS`.

For orientation, see the [overview](../overview/index.md) and
[reference](../reference/index.md). Start with the [first message](01-hello.md).
