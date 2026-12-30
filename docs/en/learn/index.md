# Learn ulmk: from the first message to execution time

[![Leia esta documentação em Português (Brasil)](../../assets/icons/pt-BR.svg)](../../pt-BR/learn/index.md)

When a sentence appears on the console, who wrote to the device? Who had to
wait? Who had permission to do it? We'll follow these questions from an
application with a single task to two systems that cooperate without sharing
a scheduler.

You should be able to read C functions, pointers and bit masks. You don't
need to know the kernel internals. In each lesson, read the problem, make a
prediction, then compare the run with the code. Keep separate notes on what
the console showed and what you had to infer from the implementation.

## Set up your lab

Follow [Getting started](../getting-started/index.md) to set up Python 3 and
Docker. Unless otherwise noted, run commands in a host terminal at the root
of `ulmk`. `python3 tools/dev.py` manages the development image, compilers
and QEMU. Building the image for the first time can take a while.

| Checkouts to place side by side | Lessons that use them |
|---|---|
| `ulmk/` | Kernel, built-in examples and SDK suite |
| `ulmk_apps/` | 03, 05, 09 and 11 |
| `ulmk_userspace_drivers/` | 06 and 07: TC275 Lite device profiles |
| `ulmk_boards/` | 06: TC275 Lite board support package and application |
| `ulmk_assymetric/` | 10: two firmware images in QEMU |

Use compatible revisions. Paths such as `../ulmk_apps/` start at `ulmk/`.
If you don't have a board, follow the recording in lesson 06 and do the
exercise on paper. The other ten experiments use emulation.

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
- `tests e2e` builds an SDK client; `tests silicon` can also run validation
  applications in QEMU. Run one case at a time: `dev.py tests` stops other
  containers based on the same image before starting.
- Check the case name and individual steps before reading the summary.
  `PASS` covers the checks that ran; `SKIP` supplies no evidence. A periodic
  demo can be working correctly without ever printing `PASS`.

For orientation, see the [overview](../overview/index.md) and
[reference](../reference/index.md). Start with the [first message](01-hello.md).
