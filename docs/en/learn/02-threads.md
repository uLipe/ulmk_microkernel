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

Open `tests/sdk_suite/preempt/root_thread.c`. Root creates `supervisor` (15)
and grants it `ULMK_CAP_SPAWN`. It creates `worker_a` and `worker_b` (20)
and `waiter` (5). Two notifications keep the request separate from the
acknowledgment.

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

**Procedure.** Draw two sequences: in one, `waiter` responds before the
supervisor calls `ulmk_notif_wait`; in the other, the supervisor is already
waiting for the acknowledgment. Mark the calls to `sdk_puts`. Compare with
the recording.

**Check.** Both sequences explain the same three lines. The wait and the
variable show that a response arrived; priority policy explains the expected
ordering. Measuring latency would require another observation.

Explore the [thread and notification API](../../api_spec.md) and the
[developer guide](../developer-guide/index.md).
Next: [03 · Request and reply](03-ipc.md).
