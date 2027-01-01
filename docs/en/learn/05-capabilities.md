# 05 · What can a driver ask the kernel to do?

[![Leia esta documentação em Português (Brasil)](../../assets/icons/pt-BR.svg)](../../pt-BR/learn/05-capabilities.md)

## Authority for one job

A driver needs to bind an interrupt to a notification. Should that also
give it the right to create threads, terminate another service's threads
or pass permissions on? To find out, separate three questions.

- **Privilege:** which category does the thread run in, for example
  `ULMK_PRIV_USER` or `ULMK_PRIV_DRIVER`?
- **Capability:** does the `caps` mask authorize the requested operation,
  such as `ULMK_CAP_IRQ` for handling interrupts?
- **Resource:** to map a peripheral, is its identifier also included in
  `resource_mask`?

Think of authorizing someone to operate a specific machine. The person's
role, the operation and the machine aren't interchangeable.

![Root delegates different rights to the application and driver; the kernel checks each request](../../assets/diagrams/05-capabilities.en.png)

[Draw.io source](../../assets/diagrams/05-capabilities.en.drawio)

## Experiment: why does a refusal print .ok?

From the root of `ulmk`, with `../ulmk_apps/` alongside it, run the matrix
in RISC-V QEMU. `silicon` names the application collection; no board is flashed.

```sh
python3 tools/dev.py tests silicon --board boards/qemu_riscv_virt --test silicon_cap_neg
```

Look for `> user/eperm`, `> drv/cap` and `> root/pos`. Expected results
include `.ok u_irq`, `.ok d_spawn`, `.ok d_irq_ok`, `.ok d_mmap_ok`,
`.ok r_spawn` and `SILICON_CAP_NEG: PASS`. Each `.ok` means the test's
comparison succeeded, including when it expected a refusal.

![silicon_cap_neg matrix showing user, driver and root checks on the console](../../assets/animations/05-capabilities.gif)

[Transcript](../../assets/animations/05-capabilities.txt) · Recorded excerpt with edited pauses.

## Walk through the matrix

The silicon program and the SDK case `cap_neg` ask the same three
questions. Root prepares a driver with the operations it needs and the
bit for its own resource, then creates the thread:

<!-- example: tests/sdk_suite/cap_neg/root_thread.c#driver-rights -->
```c
	ulmk_thread_attr_t a = {
		.name = "dprobe", .entry = driver_probe, .priority = 10u,
		.stack_size = 2048u, .privilege = ULMK_PRIV_DRIVER,
		.caps = ULMK_CAP_MAP_PERIPH | ULMK_CAP_MAP_SHARED | ULMK_CAP_IRQ,
		.resource_mask = UINT64_C(1) << OWN_ID,
	};
```

That child may map **only** the delegated bank:

<!-- example: tests/sdk_suite/cap_neg/root_thread.c#driver-map -->
```c
	p = ulmk_mem_map_resource(OWN_ID, ULMK_PERM_READ | ULMK_PERM_WRITE);
	g_drv_mmap_ok = (uintptr_t)p == ULMK_DT_CONSOLE_BASE &&
			ulmk_mem_unmap(p, ULMK_DT_CONSOLE_SIZE) == ULMK_OK;
```

1. `user_probe` receives `ULMK_CAP_NONE`. Trying to bind an IRQ should
   return `ULMK_EPERM`. For allocation and mapping the test checks for
   `NULL`: return conventions differ between APIs.
2. `driver_probe` receives `ULMK_CAP_MAP_PERIPH | ULMK_CAP_IRQ` and the bit
   for `PROBE_ID`. Binding an IRQ and mapping that resource should work.
   Creating a thread remains forbidden because `ULMK_CAP_SPAWN` is absent.
3. Root can create a user thread but not a `ULMK_PRIV_KERNEL` thread. The
   ASCLIN0 and P00 checks depend on both board resources being present.
   Don't count them as RISC-V `virt` coverage.

## Exercise: a zero mask

**Hypothesis.** Replacing `ULMK_CAP_NONE` with zero would change the intent
of the user test.

**Procedure.** Without changing the program, compare `ULMK_CAP_NONE` and
`ULMK_CAP_INHERIT` in `include/ulmk/microkernel.h`. Follow the `caps`
parameter of `spawn` to `a.caps`. Identify the positive control for `d_spawn`.

**Check.** Zero requests inheritance; `ULMK_CAP_NONE` explicitly requests
no capabilities. `.ok r_spawn` shows that creation works for an authorized
caller. We can't explain every refusal as a shortage of memory.

See the [public API](../../api_spec.md) and the
[reference](../reference/index.md).
Next: [06 · LEDs and GPIO](06-led.md).
