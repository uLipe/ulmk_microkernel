# A message and a borrowed priority

[![Leia esta documentação em Português (Brasil)](../../assets/icons/pt-BR.svg)](../../pt-BR/developer-guide/ipc.md)

The client wants one reading. Suppose the protocol assigns `label = 0x42`
to a request and puts channel `3` in `words[0]`. A successful response
has `label = 0xA11` and the sample in `words[0]`. The kernel knows neither
label. It connects the two threads and moves an
`ulmk_msg_t`: one 32-bit label and
six 32-bit words. The server must validate the operation and channel.

`ulmk_ep_call(ep, &msg)` uses the **same buffer** for request and reply.
The client checks the syscall status first, then the reply label. Transport
success alone does not mean the conversion succeeded.

![Client and server meet at an endpoint, the server inherits the client's priority, replies and recovers its previous priority.](../../assets/diagrams/ipc.en.png)

[Draw.io source](../../assets/diagrams/ipc.en.drawio)

## The queue holds threads

An endpoint is a rendezvous, not a mailbox full of independent message
copies. Timed and untimed calls share `call_endpoint` in
`ep.c`. It records `UL_BLOCKED_IPC_CALL`, the endpoint and the client's buffer
address in the TCB. Follow the two possible arrival orders:

* **Client first.** The kernel appends the client's `ipc_node` to
  `send_queue`. When the server calls `ulmk_ep_recv`, `ep_recv_impl` takes
  the oldest waiting caller and copies `caller_request(caller)` into the
  server's buffer. Until then another thread must not reuse the client's
  request storage.
* **Server first.** `ep_recv_impl` saves the server's output addresses,
  links it into `recv_queue` and blocks. The arriving call removes the
  first receiver. `prepare_server_delivery` records the sender TID, copies
  the message and clears the wait before the server is made ready.

In both cases the server has its own copy and the client's TID. The client
is **still blocked**, now waiting for a reply, even though it is no longer
on `send_queue`. A pointer in a message word transfers its numeric value
only. Use a [memory grant](memory.md) for access to a larger buffer.

## Why donation starts at the rendezvous

Assume the server at priority 100 is already waiting. The client at 10
calls it just as an unrelated worker at 50 becomes ready on the same CPU.
Without priority inheritance (PI), the worker could run ahead of the
server and indirectly delay the higher-priority client.

`apply_prio_inherit` saves 100 in `saved_prio` and sets the server's
priority to 10 before enqueue. The worker now loses the selection.
If the server blocks for the conversion, it cannot run at any priority;
the worker can use the CPU until the [interrupt](irq.md) arrives.

Both delivery paths apply PI, **not** the act of queueing a caller.
If the client arrives first, a busy worker at 50 can still delay a server
at 100 that has not reached receive. FIFO order is not priority order.
The implementation saves one priority per server; do not assume a stack
of donations or a bound on nested service chains.

## Return the result

`ulmk_ep_reply(sender, &reply)` names the caller, not the endpoint.
`ep_reply_impl` checks for a caller still blocked in a call, restores the
server's saved priority, writes the reply through the client's staged
pointer, disarms its timer and enqueues it. At trap exit the client may
preempt the server. The SDK PI example
checks both 10 during service and 100 after reply.

For a server handling one outstanding request at a time,
`ulmk_ep_reply_recv` combines reply and the next receive in one trap.
If a server must also react to unsolicited events, `ulmk_ep_recv_or_notif`
checks pending matching bits before queued callers. With neither ready,
it registers both waits. A message clears the notification waiter;
`notif_signal_impl` removes the endpoint
node if the signal wins. Exactly one path supplies the result.

## When a reply never arrives

* A timed call can
  expire even after delivery. `ep_call_timeout_cb` releases the client;
  it does not undo device work. A late reply cannot complete a caller
  no longer waiting. Use a protocol sequence number before retrying an
  operation with side effects.
* `ep_destroy_impl` wakes threads **still queued** with `ULMK_EINVAL`.
  A request already accepted is a different case. When the server is
  killed mid-request,
  `detach_waiter` can wake its blocked
  caller with `ULMK_ESRCH`.
* `ep_grant_impl` currently checks that the endpoint and target exist;
  it does not install a per-client access list. Do not treat a successful
  grant as proof that the kernel filters callers.

On [SMP](../../smp_spec.md), CPU0 orders the rendezvous and the wait
queues. The server still runs on its own CPU.

## Reference

- API: [microkernel.h](../../../include/ulmk/microkernel.h)
- Kernel: [ep.c](../../../kernel/ipc/ep.c) · [notif.c](../../../kernel/notif/notif.c) · [thread.c](../../../kernel/thread/thread.c)
- SDK: [ipc_pi](../../../tests/sdk_suite/ipc_pi/root_thread.c) · [ipc_timeout](../../../tests/sdk_suite/ipc_timeout/root_thread.c) · [kill_rendezvous](../../../tests/sdk_suite/kill_rendezvous/root_thread.c)

[Guide](index.md) · Next: [From interrupt to driver](irq.md)
