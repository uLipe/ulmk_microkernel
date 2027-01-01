# 04 · Knowing the address isn't enough

[![Leia esta documentação em Português (Brasil)](../../assets/icons/pt-BR.svg)](../../pt-BR/learn/04-isolation.md)

## How do we observe an access that shouldn't complete?

A thread receives a block's address. It fits in a pointer, but may the
thread read that region? A **mapping** associates a memory range with
permitted operations. Protection hardware checks accesses in the context
of the running thread. Two threads can know the same address yet have
different permissions.

An allowed read can return a known value. A forbidden read may stop the
thread before the next instruction. If silence alone counted as success,
a thread that never started would pass too. We need a witness: another
thread that keeps running.

![The supervisor starts the attempt and distinguishes the signal before the access from the acknowledgment after it](../../assets/diagrams/04-isolation.en.png)

[Draw.io source](../../assets/diagrams/04-isolation.en.drawio)

## Experiment: positive and negative controls

From the root of `ulmk`, select single-CPU RISC-V `virt` QEMU to include
the fault scenarios:

```sh
python3 tools/dev.py tests e2e --board boards/qemu_riscv_virt --test sdk_suite/mem_isolation
```

Among the other lines, look for:

```text
mem_isolation: scenario 1 (anon mmap) PASS
mem_isolation: scenario 2 (grant read) PASS
mem_isolation: scenario 3 (unmap revoke) PASS
mem_isolation: scenario 6 (no inherited area) PASS
mem_isolation: PASS
```

![mem_isolation run reporting the outcome of each memory access scenario](../../assets/animations/04-isolation.gif)

[Transcript](../../assets/animations/04-isolation.txt) · Recorded excerpt with edited pauses.

## Read the test as a protocol

`supervisor` maps 128 bytes, writes the pattern `0xA5A5A5A5` and reads it
back. In a separate 64-byte area, it grants read access to `grant_reader`,
created without inheriting areas. These are two controls: memory works and
explicit authorization works.

The probe thread announces that it is about to touch the address, then
reads it. Only a thread that gets past the read can signal `BIT_ALIVE`:

<!-- example: tests/sdk_suite/mem_isolation/root_thread.c#probe-read -->
```c
static void addr_trigger(void *arg)
{
	volatile uint32_t val;
	uint32_t          bits = 0u;

	(void)arg;
	ulmk_notif_wait(g_sync, BIT_GO, &bits);
	ulmk_notif_signal(g_sync, BIT_ARMED);
	val = *g_probe_addr;
	(void)val;
	ulmk_notif_signal(g_sync, BIT_ALIVE);
	ulmk_thread_exit();
}
```

The supervisor starts the attempt with `BIT_GO` and treats a missing
acknowledgment as success for the negative cases:

<!-- example: tests/sdk_suite/mem_isolation/root_thread.c#probe-witness -->
```c
	ulmk_notif_signal(g_sync, BIT_GO);
	if (ulmk_notif_wait(g_sync, BIT_ARMED, &bits) != ULMK_OK) {
		sdk_puts("mem_isolation: FAIL arm ");
		sdk_puts(label);
		sdk_puts("\n");
		return 0;
	}

	bits = 0u;
	if (ulmk_notif_wait_timeout(g_sync, BIT_ALIVE, &bits,
				    PROBE_MS) == ULMK_ETIMEOUT) {
		sdk_puts("mem_isolation: ");
		sdk_puts(label);
		sdk_puts(" PASS\n");
		return 1;
	}

	sdk_puts("mem_isolation: FAIL ");
	sdk_puts(label);
	sdk_puts(" (access allowed)\n");
	return 0;
```

After `BIT_ARMED`, it waits up to 200 ms for `BIT_ALIVE`. The expected
result is `ULMK_ETIMEOUT`. This is indirect evidence, not a diagnosis of
the exact exception.

In scenario 3, the area was inherited and then released by its owner. In
scenario 6, it was never inherited. The same missing acknowledgment has
different histories.

## Exercise: compare coverage

**Hypothesis.** Two boards can print the same final `PASS` while checking
different properties.

**Procedure.** Repeat the command with `boards/qemu_tc3xx` as the board.
Sort the scenarios into two columns: executed and skipped.

**Check.** On TriCore QEMU the code keeps 1 and 2 but marks 5, 4, 3, 6 and
7 as `SKIP`. Protection emulation has limitations and a static window
includes the pool. Don't extrapolate this result to physical TC275 silicon.

Read the [linker specification](../../linker_spec.md) and the
[memory API](../../api_spec.md).
Next: [05 · Capabilities](05-capabilities.md).
