# 03 · One conversation at a time with IPC

[![Leia esta documentação em Português (Brasil)](../../assets/icons/pt-BR.svg)](../../pt-BR/learn/03-ipc.md)

## How do we share a timer?

`ping` and `pong` use the same timer service. We want each to wait its turn
without constantly checking a variable. A bit isn't enough this time: we also
want to send a number and return it to the sender.

IPC means interprocess communication. Here two threads meet at an
**endpoint**, the kernel object that accepts requests. A synchronous call
has two potential waits: finding a receiver and obtaining a reply. Even
after the server receives the request, the client can't yet proceed on the
normal path. That interval gives the server its turn with the timer.

![Ping calls the endpoint and waits while pong receives, uses the timer and replies](../../assets/diagrams/03-ipc.en.png)

[Draw.io source](../../assets/diagrams/03-ipc.en.drawio)

## Experiment: count rounds

With `../ulmk_apps/` present, run from the root of `ulmk` on TriCore QEMU.
The external time limit uses GNU coreutils `timeout` on the host.

```sh
python3 tools/dev.py build --clean --no-components --component ping_pong
timeout --kill-after=5 25 python3 tools/dev.py build qemu
```

Look for `ping_pong: round 1`, then `ping_pong: round 2` and so on. The
demo is periodic. Exit status 124 from `timeout` after visible progress is
expected; a timeout without a single round establishes nothing.

![ping_pong console counting successive rounds](../../assets/animations/03-ipc.gif)

[Transcript](../../assets/animations/03-ipc.txt) · Recorded excerpt with edited pauses.

To reproduce the [README recording](../../../README.md) on a TC275 Lite,
follow the [kit setup and flashing instructions](06-led.md). In the build
command, replace `--component board_blinky` with `--component ping_pong
--enable-smp`. The console shows the same rounds after the boot banner.

## Read both ends of the call

In the demo, root starts board services and calls `ping_pong_init`. That
initializer creates the endpoint before either worker runs. The SDK case
`ipc_pi` uses the same rendezvous without the timer. The client fills a
label and blocks until the reply overwrites the buffer:

<!-- example: tests/sdk_suite/ipc_pi/root_thread.c#call -->
```c
	m.label = 0x42u;
	g_call_ok = (ulmk_ep_call(g_ep, &m) == ULMK_OK && m.label == 0xA11u);
```

The server receives that request, records its priority during service and
replies to **that caller**, not to the endpoint handle:

<!-- example: tests/sdk_suite/ipc_pi/root_thread.c#receive-reply -->
```c
	if (ulmk_ep_recv(g_ep, &m, &sender) != ULMK_OK)
		ulmk_thread_exit();
	g_prio_during = ulmk_thread_priority_get(ulmk_thread_self());
	m.label = 0xA11u;
	(void)ulmk_ep_reply(sender, &m);
```

1. `pong_entry` waits in `ulmk_ep_recv`, which supplies the message and the
   sender's identity, `sender`.
2. `ping_entry` calls `board_timer_sleep_us`, sets `label` to 1 and executes
   `msg.words[0] = seq++`. The first message carries 0 and `seq` becomes 1.
   `ulmk_ep_call` blocks the client.
3. `pong` waits on the timer, copies the word into the reply and calls
   `ulmk_ep_reply(sender, &reply)`. The destination is the sender of that
   request. `ping` prints its local counter after the call returns and
   sleeps again.

Rounds indicate progress. The demo doesn't compare the echo with the number
sent or check every call's return value; don't treat the count as proof of
data integrity.

## Exercise: two seconds or three?

**Hypothesis.** There are two programmed waits before the first print but
three between consecutive prints.

**Procedure.** Mark each `board_timer_sleep_us` in both functions. Start at
the first print, cross the loop boundary and stop at the second print.

**Check.** Count the final wait in `ping`, the initial wait on its next
iteration and the wait in `pong`. Each requests `1000000` µs. Their sum
is requested time, not a promise of three seconds on the host clock.

See the [endpoint API](../../api_spec.md) and the
[user guide](../user-guide/index.md).
Next: [04 · Isolation](04-isolation.md).
