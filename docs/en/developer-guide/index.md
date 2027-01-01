# Developer guide: follow a request through the kernel

[![Leia esta documentação em Português (Brasil)](../../assets/icons/pt-BR.svg)](../../pt-BR/developer-guide/index.md)

An application asks a sampling service for channel 3. The client sees one
function call. Before it returns, the processor may run the server, an
unrelated worker and an interrupt handler. Which of them is allowed to write
the answer? What keeps the client's stack alive while nobody is running its
code? What if the device never finishes?

This guide follows that example through the implementation. The sampling
protocol is illustrative; the linked functions and SDK cases are real.
Start with one CPU and an already initialized service. Each chapter then
changes one assumption so you can see which guarantees still hold.

## Reading path

1. [A syscall has two returns](syscall.md). Start inside the server, waiting
   for a sample. Trace the result word and the output buffer separately.
2. [The life of a thread](threads.md). Rewind to boot. Find out who creates
   the server, where its suspended execution lives and what makes it run.
3. [A message and a borrowed priority](ipc.md). Follow the client into the
   server's queue, then reverse the arrival order. See when priority changes.
4. [From interrupt to driver](irq.md). Follow the completion event back to
   the waiting server. Explain why the second interrupt needs an ACK.
5. [Delegation and isolation](memory.md). Replace one sample with a block
   of samples. Decide who can map the device, read the block and reclaim it.

Then put the client on CPU0 and the server on CPU1. The
[SMP specification](../../smp_spec.md) follows the same handoffs across
CPUs, including request lifetimes, cost and measured latency.

## System map

An example layout. The services and memory regions depend on the configuration.

![Where a request crosses into the kernel](../../diagrams/architecture.png)

[Draw.io source](../../diagrams/architecture.drawio)

## How to read the source

Keep three questions next to each trace: **whose state changes, who may
change it, and when can the change be observed?** A thread control block
(TCB) records the thread's state even when its CPU is running someone else.
For example, when a server blocks, its TCB retains the address of the
output buffer. The CPU's `current` changes to the next running thread.
Writing a result to `current` instead of the waiter would target the
wrong thread.

For the contract visible to applications, use the [user guide](../user-guide/index.md)
and [public API](../../api_spec.md). For a new port, start at the
[architecture boundary](../../arch_api_spec.md) and the
[porting guide](../porting/index.md). Register layouts and controller
programming belong there; they do not determine what a successful call means.

## Reproduce the transitions

With the [development environment](../getting-started/index.md) ready, run
these independent SDK programs from `ulmk/` on the host. The runner uses
the dev container and stops other containers using the same image.

```bash
for case_name in notif_timeout sched_order preempt thread_lifecycle ipc_pi irq_stress cap_neg; do
    python3 tools/dev.py tests e2e --board boards/qemu_riscv_virt \
        --test "sdk_suite/$case_name" || break
done
```

Expect `<case_name>: PASS` for each. Each chapter explains the intermediate
checks. These programs isolate one transition at a time; none measures
the end-to-end latency of the illustrative sampling service.

## Reviewing a change across layers

* **Name the transition.** Killing a thread can unlink a sender or a receiver.
  Use the role shared by both queues, and make units explicit: zero
  milliseconds requests one tick, not an untimed wait.
* **Keep mechanisms with their owners.** The scheduler selects a thread;
  the port restores it. A driver client encodes a transfer; only the server
  operates the controller. Test the wire format separately from the hardware.
* **Check what readers will learn.** Review headers, both languages, examples
  and diagram sources against the same behavior. Rerun affected examples and
  compare footprint using identical board, toolchain and build options. Keep
  behavior or ABI changes separate from refactoring.

From the kernel checkout in the dev container, run
`python3 tools/check_boundaries.py`. Add `--boards ../ulmk_boards`,
`--apps ../ulmk_apps`, `--amp ../ulmk_assymetric` and
`--drivers ../ulmk_userspace_drivers` for mounted siblings. The driver check
requires a client, codec, server and conformance test for each class.
Use `--drivers-build DIR` on a build configured with
`-DCMAKE_EXPORT_COMPILE_COMMANDS=ON` to check compiled sources against the
board inventory. Use `--native-build DIR` for a kernel without drivers.
Errors block the check. Notes flag code to review, not mandatory rewrites.
The checker inspects direct includes and source tokens, not expanded macros
or indirect calls.

## Reference

- Kernel: [ulmk_thread_internal.h](../../../kernel/include/ulmk_thread_internal.h) · [ulmk_percpu.h](../../../kernel/include/ulmk_percpu.h)

Start with [the server's wait](syscall.md) or return to the [overview](../overview/index.md).
