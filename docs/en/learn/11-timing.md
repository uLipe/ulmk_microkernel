# 11 · What did the clock measure?

[![Leia esta documentação em Português (Brasil)](../../assets/icons/pt-BR.svg)](../../pt-BR/learn/11-timing.md)

## Does a fast call guarantee a fast response?

Imagine a client requesting a sensor reading. The kernel delivers the
message, the server waits for the device and eventually replies. The cost of
handling the call in the kernel and the time until the client receives the
reading are both valid measures, but they answer different questions.

Call the interval from client request to reply **latency**. If three
requests take 40, 43 and 49 µs, the difference between the largest and
smallest latency is 9 µs. That is one way to describe variation, or
*jitter*. These are illustrative numbers: this lesson's report measures
only the part inside the kernel.

WCET stands for *worst-case execution time* under defined conditions.
The largest value in a sample is the largest **observed** value. It doesn't
guarantee a bound for every possible input, cache state and workload. Let's
learn to read the report without confusing the two ideas.

![The measured kernel section occupies only part of the timeline between the client request and reply](../../assets/diagrams/11-timing.en.png)

[Draw.io source](../../assets/diagrams/11-timing.en.drawio)

## Experiment: read one row at a time

From the root of `ulmk`, with `../ulmk_apps/` present, use RISC-V QEMU with
**one hart**:

```sh
python3 tools/dev.py tests silicon --board boards/qemu_riscv_virt --test silicon_wcet
```

Look for `SILICON_WCET: REPORT`, `unit=cpu_cycles slot=kern_pure` and
`n=8 tol%=10 floor=` followed by the selected floor. Locate `thread_self`,
`ep_call` and `mem_map_size_o1`. If all checks pass, the program prints
`SILICON_WCET: PASS`. On failure, look for `o1=0` and error messages before
the summary.

![silicon_wcet report showing system call samples and tolerance checks](../../assets/animations/11-timing.gif)

[Transcript](../../assets/animations/11-timing.txt) · Recorded excerpt with edited pauses.

`tools/dev.py` enables instrumentation and uses `-icount shift=0` for this
case. Despite the `cpu_cycles` label, the emulated counter advances with
virtual instructions. Don't convert the numbers into microseconds on a TC275.
With SMP in QEMU, harts share the virtual clock and the runner skips this case.

## From the counter to the statistics

Each thread can bind a private slot. `seq` distinguishes successive
samples. `delta = (end - begin) - blocked` measures the instrumented
section:

<!-- example: include/ulmk/syscall_wcet.h#slot -->
```c
struct ulmk_syscall_wcet_slot {
	uint32_t magic;
	uint32_t seq;
	uint32_t nr;
	/*
	 * delta   = (end - begin) - blocked  — pure router/handler cycles
	 * blocked = legacy mid-handler switch pause (0 with deferred
	 *           trap-exit switch; ctx switch is outside begin..end)
	 * Wall of the timed section is end - begin (== delta when blocked=0).
	 */
	uint32_t delta;
	uint32_t begin;
	uint32_t end;
	uint32_t blocked;
};
```

1. With context switching at trap exit, waiting for a reply falls outside
   this section. Absence of `blk=` doesn't prove the client never blocked.
2. The silicon collector makes one warm-up call and then records eight
   samples for `thread_self`. `stats_from_samples` calculates the minimum,
   integer mean and maximum. `emit_row` prints the three values separated
   by slashes.
3. Watch for special rows. `mem_map_size_o1` contains **three means**, for
   64, 256 and 1024 bytes, compared against the first. `thread_exit` has
   zeros because the call doesn't return, not because it's free.

## Exercise: reproduce the decision

**Hypothesis.** You can predict the `o1` field of `thread_self` from the
row itself and the floor in the header.

**Procedure.** Copy the minimum, mean and maximum. Take the larger of `floor`
and 10% of the mean rounded down as the tolerance. Subtract the tolerance
from the mean and then add it to the mean to get the two bounds.

**Check.** If the minimum and maximum lie inside the interval, including
its endpoints, expect `o1=1`. Compare with `o1_ok`. This check measures
variation under the conditions exercised; it doesn't establish constant
complexity or guarantee the client's deadline.

## Next step

Revisit [ping-pong](03-ipc.md) and draw where a round-trip measurement would
start and stop. Identify the waits the kernel report leaves out. Use the
[developer guide](../developer-guide/index.md) and
[reference](../reference/index.md) to plan your measurement. You can also
return to the [course map](index.md).
