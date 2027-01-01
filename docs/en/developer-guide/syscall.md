# A syscall has two returns

[![Leia esta documentação em Português (Brasil)](../../assets/icons/pt-BR.svg)](../../pt-BR/developer-guide/syscall.md)

The server has started a conversion on channel 3. It calls
`ulmk_notif_wait_timeout(n, 1u, &bits, 20u)` and will read the device only
if the call succeeds and bit 0 is set. Put a breakpoint at the return from
the kernel's notification handler. It returns zero, yet the server may
eventually see `ULMK_ETIMEOUT`. Both observations can be correct.

The handler returns to the kernel when it has finished **registering** the
wait. The wrapper returns to the application when the server **resumes**.
There is only one return to userspace.

![The wrapper enters the kernel, the router registers a wait, and the resumed thread receives the final result at trap exit.](../../assets/diagrams/syscall.en.png)

[Draw.io source](../../assets/diagrams/syscall.en.drawio)

## Cross the boundary

The public wrapper `ulmk_notif_wait_timeout` in `microkernel.h` passes a
syscall number and four words through `ULMK_SYSCALL_4`: the notification
handle, the mask, the address of `bits` and the timeout in milliseconds.
The third word is an address, not a copy of the output. The server must
keep that storage valid throughout the wait.

`syscall_abi.h` selects the port's
calling convention. On trap entry the port preserves the interrupted
context and presents the same number and argument array to
`ulmk_kern_trap_syscall`. Local interrupts
stay masked through the kernel path. A blocking handler cannot wait here
for a local interrupt to make progress.

`ulmk_syscall_router` rejects
out-of-range numbers and calls from an IRQ attach callback. It applies
operation-specific gates: a notification wait needs no driver privilege,
whereas binding the source requires both driver privilege and `ULMK_CAP_IRQ`.
The router sends this wait to `ulmk_kern_notif_wait_timeout`, which converts
the ABI words to the types used by the implementation.

## Follow the two outputs

In `notif.c`, `notif_wait_timeout_impl`
converts the delay from milliseconds to ticks once. Zero milliseconds means
one tick. An out-of-range delay fails before any pending bits are consumed.
Timed and untimed waits then follow the same registration path.

* **Already signalled.** If `n` holds `0x5`, mask `0x1` consumes only bit 0.
  The server gets `bits = 1`; bit 2 stays pending. There is no timer to cancel.
* **Not yet signalled.** The handler records the mask and `notif_bits_outptr`
  in the TCB, marks it `BLOCKED`, registers the waiter and rechecks the bits.
  If still unmatched, `ulmk_timeout_arm_ticks` puts the thread's timeout on the
  timer wheel. The handler can now
  return zero without writing `bits`.

The port calls `ulmk_kern_sched_dispatch(false)` before returning the result.
If the server is still blocked, dispatch
selects a different thread. Two paths can now finish this wait:

| Winner | What changes before the server is made ready |
|---|---|
| `notif_signal_impl` | Consumes matching bits, clears the waiter, disarms the timeout and writes through the saved pointer. |
| `notif_wait_timeout_cb` | Checks that the thread is still waiting, removes the waiter and sets `block_status = ULMK_ETIMEOUT`. |

The wait must finish only once. On SMP, CPU0 orders registration, signal
and expiry, even when the server runs elsewhere. An internal ACK can
therefore arrive while the server still has no sample.

## Finish the original trap

When the server runs again,
`ulmk_kern_syscall_ret_resolve` first
consumes any nonzero `block_status` and clears staged output pointers.
Otherwise a valid `syscall_wake_ret` can override the router's word, as
when a notification wins a combined receive. Without either override,
the original word stands. The port returns it to the wrapper as an `int`.
On error, do not interpret a previous value of `bits` as a new sample.

Compare with `ulmk_thread_self()`: its handler can supply the final TID
immediately. Even then, exit still checks whether another thread should run.
See the same call order in the ARM,
RISC-V and TriCore
ports by locating `ulmk_kern_trap_syscall`.

The SDK timeout case
deliberately leaves the notification silent. At 1 kHz, 20 ms converts to
20 ticks in `ulmk_ms_to_ticks`. This bounds
the requested wait in ticks, not the latency until the server next runs.
The router's cycle counter also excludes time spent off CPU after dispatch.

## Reference

- API: [microkernel.h](../../../include/ulmk/microkernel.h) · [syscall_nr.h](../../../include/ulmk/syscall_nr.h) · [syscall_abi.h](../../../include/ulmk/syscall_abi.h)
- Kernel: [kernel_main.c](../../../kernel/kernel_main.c) · [syscall_router.c](../../../kernel/syscall/syscall_router.c) · [notif.c](../../../kernel/notif/notif.c) · [timer_wheel.c](../../../kernel/time/timer_wheel.c) · [sched.c](../../../kernel/sched/sched.c) · [sleep.c](../../../kernel/time/sleep.c)
- Ports: [arm](../../../arch/arm/arch.c) · [riscv](../../../arch/riscv/arch.c) · [tricore](../../../arch/tricore/arch.c)
- SDK: [notif_timeout](../../../tests/sdk_suite/notif_timeout/root_thread.c)

[Guide](index.md) · Next: [The life of a thread](threads.md)
