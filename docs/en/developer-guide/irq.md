# From interrupt to driver

[![Leia esta documentação em Português (Brasil)](../../assets/icons/pt-BR.svg)](../../pt-BR/developer-guide/irq.md)

The first conversion works. The next one times out. Before looking at
timing, ask who reopened the interrupt source after the first sample.
The kernel can deliver an event without knowing how to clear the condition
that caused it. The driver knows how to clear it, but needs CPU time to do so.

The default contract divides that work: the interrupt service routine
(ISR) masks the source and signals a notification. A userspace server
services the device and acknowledges the interrupt. The client only sends
[IPC requests](ipc.md); it never handles the device on its own thread.

![An interrupt reaches the kernel, which masks the source and signals a notification; the driver services the device and acknowledges the line.](../../assets/diagrams/irq.en.png)

[Draw.io source](../../assets/diagrams/irq.en.drawio)

## Establish the route before starting work

Root initializes one server per device instance. Give the thread doing
the binding `ULMK_PRIV_DRIVER` and `ULMK_CAP_IRQ`; grant the server
[access to the device](memory.md) separately. Keep the endpoint,
notification and device state associated with that instance.

1. Create a notification with `ulmk_notif_create()` and check against
   `ULMK_NOTIF_INVALID`. Keep it alive while the binding refers to it.
2. Bind the board's line to **index** 0 with `ulmk_irq_bind(line, n, 0u)`.
   Use `ulmk_irq_bind_hw` when the board supplies a specific source
   register. Only after a successful bind call `ulmk_irq_enable(line)`.
   Check both results before accepting work.
3. The server starts the conversion and waits with **mask** `1u << 0`,
   using `ulmk_notif_wait` or the [timed variant](syscall.md). Passing
   the index 0 as a mask would match nothing.

The SDK helper used by `irq_stress` binds one line and enables it only
after the bind succeeds:

<!-- example: tests/sdk_suite/irq_stress/root_thread.c#bind-line -->
```c
static int bind_enable(uint8_t srpn, ulmk_notif_t n, uintptr_t src)
{
	int rc;

	rc = ulmk_irq_bind_hw(srpn, n, IRQ_BIT_IDX, src);
	if (rc != ULMK_OK)
		return rc;
	return ulmk_irq_enable(srpn);
}
```

In `irq.c`, `ulmk_kern_irq_bind` rejects a
duplicate line, line zero or a bit above 31 with `ULMK_EINVAL`. A full
binding table returns `ULMK_ENOSPC`. Binding creates a disabled entry;
enabling is a separate decision. When the board needs an extra routing
stage, the kernel invokes the board hook
at bind time. The client never programs the interrupt controller.

## What the interrupt actually delivers

The port passes the line to `ulmk_kern_irq_dispatch`. An unbound or
disabled line produces no notification. For a normal binding, dispatch
masks the source **before** signalling. A level-triggered device might
otherwise request another interrupt immediately on every return, leaving
the server no opportunity to remove the cause.

`notif_signal_impl` ORs the bit into
the pending word. If the conversion finished before the wait, the bit
stays there for the server. If the server is already waiting, the kernel
consumes the matching bits, fills its output, cancels any timeout and
enqueues it. The [scheduler](threads.md) can switch at ISR exit. Local
IRQs remain off in the handler; a higher hardware interrupt level is not
needed to schedule the server.

A notification has one waiter slot and a bitset, not a counter. Setting
bit 0 twice before consumption still gives `1`. If several samples can
accumulate, use device or buffer metadata to determine how many are ready.
Do not spin waiting for the next sample.

## Clear the cause, then reopen the source

On a successful wait, verify the bit, collect the result and clear the
device condition in the order required by the device. Then call
`ulmk_irq_ack(line)` and check the result before replying to the client.
`ulmk_kern_irq_ack` acknowledges the controller and re-enables a normal
binding only if it is still logically enabled. An explicit disable must
survive a late ACK.

Missing ACK explains a silent second conversion. Reopening a line with
the cause still asserted can instead produce repeated interrupts. A
timeout is neither an ACK nor proof that the device stopped: resolve the
outstanding operation before assigning a later event to a new request.
Compare the ready/wait/ack handshake in the
SDK IRQ stress case.

## The narrow exception: attach

When a measured latency requirement demands immediate action,
`ulmk_irq_attach` requires `ULMK_CONFIG_IRQ_ATTACH`, driver privilege and
`ULMK_CAP_IRQ`. A successful attach owns a notification on bit 0. Its
callback runs in kernel context: only a few bounded register operations,
no syscall, loop, logging, blocking, cache maintenance or vendor routine.
Returning `true` asks the kernel to acknowledge and signal; `false` leaves
acknowledgement and rearming to the callback and sends no signal.
Keep the actual service in the worker. `ulmk_irq_detach` tears down an
attach binding and its owned notification, not an ordinary bind. See the
SDK attach case.

## Reference

- Kernel: [irq.c](../../../kernel/irq/irq.c) · [notif.c](../../../kernel/notif/notif.c)
- API: [board.h](../../../include/ulmk/board.h)
- SDK: [irq_stress](../../../tests/sdk_suite/irq_stress/root_thread.c) · [irq_attach](../../../tests/sdk_suite/irq_attach/root_thread.c)

[Guide](index.md) · Next: [Delegation and isolation](memory.md)
