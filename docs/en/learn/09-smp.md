# 09 · SMP: one kernel on multiple CPUs

[![Leia esta documentação em Português (Brasil)](../../assets/icons/pt-BR.svg)](../../pt-BR/learn/09-smp.md)

## What if the reader is still running?

In the previous lesson, the reader signaled that it was done. Now imagine
it keeps reading on a second CPU and the owner needs to withdraw access.
Is changing a table on CPU0 enough if CPU1 has already loaded the old
permissions?

In symmetric multiprocessing (SMP), one kernel instance manages multiple
CPUs. In RISC-V each hardware execution context is called a *hart*.
**Affinity** assigns a thread to a CPU. An interprocessor interrupt (IPI)
lets one CPU request action from another even when the running thread makes
no system calls.

![CPU0 and CPU1 share one kernel; revocation requires updating protection on the remote processor](../../assets/diagrams/09-smp.en.png)

[Draw.io source](../../assets/diagrams/09-smp.en.drawio)

## Experiment: confirm where the thread ran

From the root of `ulmk`, with `../ulmk_apps/` present, use two-hart RISC-V QEMU:

```sh
python3 tools/dev.py tests silicon --board boards/qemu_riscv_virt \
  --enable-smp --test silicon_smp_smoke
```

Look for this sequence:

```text
SILICON_SMP_SMOKE: cpus=2
SILICON_SMP_SMOKE: cpu1 ok
SILICON_SMP_SMOKE: cpu1 revoke+kill ok
SILICON_SMP_SMOKE: PASS
```

Without `--enable-smp`, this test command skips the case. `SKIP` doesn't
verify affinity. This course uses RISC-V for emulated SMP, not TriCore or
ARM QEMU.

![silicon_smp_smoke reporting CPU identification and remote control results](../../assets/animations/09-smp.gif)

[Transcript](../../assets/animations/09-smp.txt) · Recorded excerpt with edited pauses.

## From affinity to revocation

The silicon smoke program places workers by CPU. The SDK case
`smp_mem_shootdown` shows the same remote grant, revoke and kill on
another hart. The owner publishes a page, grants read access, waits for
traffic, then withdraws the grant before changing the word:

<!-- example: tests/sdk_suite/smp_mem_shootdown/root_thread.c#remote-reader -->
```c
	tid = spawn_cpu1("reader", reader, ULMK_CAP_NONE);
	if (tid == ULMK_TID_INVALID)
		fail("spawn reader");
	if (ulmk_mem_grant((void *)g_page, 256u, tid, ULMK_PERM_READ) !=
	    ULMK_OK)
		fail("grant");
	ulmk_notif_signal(g_go, 0x1u);

	for (i = 0u; i < 100u && g_reads < 1000u; i++)
		ulmk_sleep_ms(1u);
	if (g_reads < 1000u)
		fail("reader never ran");

	if (ulmk_mem_revoke((void *)g_page, tid) != ULMK_OK)
		fail("revoke");
	g_page[0] = 2u;
	ulmk_sleep_ms(20u);
	if (g_leak)
		fail("reader saw a write made after revoke");
	if (ulmk_thread_priority_get(tid) != ULMK_ESRCH)
		fail("reader not killed");
	board_console_puts("smp_mem_shootdown: revoke ok\n");
```

1. Root checks that it's on CPU0 and sets `attr.cpu` for each secondary.
   `worker` stores `ulmk_cpu_id() + 1` in the requested slot. Zero means
   “hasn't run yet”; a value of 2 shows execution on CPU1.
2. In `remote_revoke`, the owner writes 1 and grants read access. After at
   least a thousand reads, it revokes the grant and only then writes 2.
   The reader must not see the change. Its next unauthorized read should
   fault; looking up the thread ID should return `ULMK_ESRCH`.
3. `remote_kill` checks that a terminated thread's counter stops advancing.
   `remote_timeout` also tests timed waits with suspension, resumption or
   termination. The `revoke+kill ok` line comes after all three stages.

The load loops in this test deliberately keep the CPU busy. In applications,
wait for events using notifications, as in [lesson 07](07-irq.md).

## Exercise: scale the prediction

**Hypothesis.** Four harts should produce three affinity confirmations and
three remote control confirmations.

**Procedure.** Change only the board to `boards/qemu_riscv_virt_smp4`.
Before running, draw the expected values of `g_seen[1]` through `g_seen[3]`.

**Check.** Look for `cpus=4` and both kinds of lines for CPU1, CPU2 and
CPU3. The expected internal values are 2, 3 and 4. Running on more CPUs
doesn't demonstrate a speedup.

Read the [SMP specification](../../smp_spec.md) and the
[developer guide](../developer-guide/index.md).
Next: [10 · AMP](10-amp.md).
