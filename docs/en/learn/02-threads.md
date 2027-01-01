# 02 · Why is the most urgent thread asleep?

[![Leia esta documentação em Português (Brasil)](../../assets/icons/pt-BR.svg)](../../pt-BR/learn/02-threads.md)

## The queue problem

Two workers have jobs, a supervisor coordinates them and a fourth thread
needs to react to a signal. If the fourth has higher priority, how will the
others ever get to run?

Think of three states. **Ready** means a thread can compete for the CPU.
**Running** means the CPU is executing its instructions. **Blocked** means
something is missing, perhaps a notification bit. Priority only ranks threads
that can run. In ulmk a smaller number means higher priority. A blocked
priority-5 thread doesn't prevent a priority-15 thread from working.

![The priority-5 thread blocks, the supervisor signals and the thread becomes eligible to run again](../../assets/diagrams/02-threads.en.png)

[Draw.io source](../../assets/diagrams/02-threads.en.drawio)

## Experiment: wake the priority-5 thread

From the root of `ulmk`, run the SDK case on single-CPU TriCore QEMU:

```sh
python3 tools/dev.py tests e2e --test sdk_suite/preempt
```

Look for these lines in order:

```text
preempt: start
preempt: signalling waiter
preempt: PASS
```

![Console of the preempt case from startup to the supervisor's confirmation](../../assets/animations/02-threads.gif)

[Transcript](../../assets/animations/02-threads.txt) · Recorded excerpt with edited pauses.

## Reconstruct the sequence

Root creates `supervisor` (15) and grants it `ULMK_CAP_SPAWN`. It creates
`worker_a` and `worker_b` (20) and `waiter` (5). Two notifications keep
the request separate from the acknowledgment.

The supervisor sends the request and checks the receipt. In `sdk_spawn`,
the argument after `NULL` is the priority, followed by stack size and capabilities.

<!-- example: tests/sdk_suite/preempt/root_thread.c#wake-request -->
```c
	g_wake_notif = ulmk_notif_create();
	g_done_notif = ulmk_notif_create();

	sdk_spawn("worker_a", worker, NULL, 20u, 1024u, 0u);
	sdk_spawn("worker_b", worker, NULL, 20u, 1024u, 0u);
	sdk_spawn("waiter", high_prio_waiter, NULL, 5u, 1024u, 0u);

	sdk_puts("preempt: signalling waiter\n");
	ulmk_notif_signal(g_wake_notif, BIT_WAKE);

	bits = 0u;
	ulmk_notif_wait(g_done_notif, BIT_DONE, &bits);
	g_stop = 1;

	if (g_preempt_seen)
		sdk_puts("preempt: PASS\n");
	else
		sdk_puts("preempt: FAIL\n");
```

Only the waiter sets the flag:

<!-- example: tests/sdk_suite/preempt/root_thread.c#wake-receipt -->
```c
static void high_prio_waiter(void *arg)
{
	uint32_t bits;

	(void)arg;
	ulmk_notif_wait(g_wake_notif, BIT_WAKE, &bits);
	g_preempt_seen = 1;
	ulmk_notif_signal(g_done_notif, BIT_DONE);
	ulmk_thread_exit();
}
```

1. `high_prio_waiter` waits for `BIT_WAKE` on `g_wake_notif`. If the bit
   hasn't arrived, the thread stops competing for the CPU.
2. The supervisor announces that it's about to signal and calls
   `ulmk_notif_signal`. Once the higher-priority thread is ready, the kernel
   can switch contexts on system call exit. That's preemption: the supervisor
   doesn't have to give up the CPU voluntarily.
3. The awakened thread writes `g_preempt_seen = 1` before signaling
   `BIT_DONE` on `g_done_notif`. The supervisor waits for that acknowledgment
   before stopping the workers and checking the variable.

The workers call `ulmk_thread_yield()`. Yielding leaves a thread eligible
to run; waiting for an absent bit blocks it. The test doesn't print a line
on every context switch.

## Exercise: what can PASS establish?

**Hypothesis.** The three messages can't pinpoint the instruction where the
supervisor lost the CPU.

**Procedure.** In `tests/sdk_suite/preempt/root_thread.c`, change only
`5u` to `16u` in the `sdk_spawn("waiter", …)` call above. Repeat the
command, then restore `5u`. Leave the two workers at 20.

**Check.** At 5, the waiter can run before the supervisor asks for the
receipt. At 16 it must wait for the supervisor at 15 to block; `BIT_WAKE`
is already pending when the waiter starts. Both runs print the same three
lines. The flag confirms a response, not preemption latency.

## Reference

[Complete preempt client](../../../tests/sdk_suite/preempt/root_thread.c)

Explore the [thread and notification API](../../api_spec.md) and the
[developer guide](../developer-guide/index.md).
Next: [03 · Request and reply](03-ipc.md).
